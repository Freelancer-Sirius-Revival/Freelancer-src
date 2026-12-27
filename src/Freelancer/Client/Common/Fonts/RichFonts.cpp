// The fonts and styles of rich text (rich_fonts.ini).
//
// Retail: freelancer.exe, the rich_fonts.ini loader.

#include "RichFonts.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Core/Globals.h"
#include "IDsRdl.h"

#include <string.h>
#include <windows.h>

namespace
{
    const unsigned int STANDARD_FONT_COUNT = 0x20;
} // namespace

namespace
{
    // CRC-16/CCITT with the start value 0xffff. Only the low word is valid.
    unsigned int HashStyleName(char const* name)
    {
        unsigned int crc = 0xffff;
        size_t length = strlen(name);
        unsigned char const* cursor = reinterpret_cast<unsigned char const*>(name);
        while (length != 0)
        {
            unsigned int const swapped = ((crc & 0xff) << 8) | ((crc >> 8) & 0xff);
            crc = (crc & 0xffff0000) | *cursor;
            crc ^= swapped;
            crc ^= (crc & 0xff) >> 4;
            crc ^= crc << 12;
            crc ^= (crc & 0xff) << 5;
            ++cursor;
            --length;
        }
        return crc;
    }

    void AppendJustify(RenderDisplayList& styleList, TextJustify mode)
    {
        CJustifyNode node(mode);
        styleList.Append(node);
    }

    void ReadStyleBit(INIReader const& reader, TextAttr bit, unsigned int& packed, unsigned int& mask)
    {
        if (reader.GetValueBool(0))
            packed |= bit;
        else
            packed &= ~(unsigned int)bit;
        mask |= bit;
    }

    // "font = index, face name, size"
    void ReadTrueTypeSection(INIReader& reader)
    {
        char faceName[0x80];
        faceName[0] = '\0';
        while (reader.ReadValue())
        {
            if (!reader.IsValue("font"))
                continue;

            unsigned int const index = (unsigned int)reader.GetValueInt(0);
            char const* const face = reader.GetValueString(1);
            if (face == nullptr)
            {
                faceName[0] = '\0';
            }
            else
            {
                CopyBoundedString(faceName, sizeof(faceName), face);
            }

            CTextRenderContext::FontDesc desc = {};
            desc.Name = faceName;
            desc.Size = (unsigned long)reader.GetValueInt(2);
            if (index < STANDARD_FONT_COUNT)
                SetStandardFont((int)index, desc);
        }
    }

    // Without a "name" line, styleID stays as it is.
    void ReadStyleSection(INIReader& reader, unsigned int& styleID)
    {
        // White, regular; mask marks the attributes that the section sets.
        unsigned int packed = TEXT_ATTR_COLOR_MASK;
        unsigned int mask = 0;
        RenderDisplayList styleList;

        while (reader.ReadValue())
        {
            if (reader.IsValue("name"))
            {
                styleID = HashStyleName(reader.GetValueString());
            }
            else if (reader.IsValue("font"))
            {
                unsigned char const font = (unsigned char)reader.GetValueInt(0);
                unsigned char const flags = (unsigned char)packed;
                unsigned char const newFlags =
                    (unsigned char)((font << TEXT_ATTR_FONT_SHIFT) ^
                                    (flags & TEXT_ATTR_STYLE_MASK));
                packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                mask |= TEXT_ATTR_FONT_MASK;
            }
            else if (reader.IsValue("bold"))
            {
                ReadStyleBit(reader, TEXT_ATTR_BOLD, packed, mask);
            }
            else if (reader.IsValue("italic"))
            {
                ReadStyleBit(reader, TEXT_ATTR_ITALIC, packed, mask);
            }
            else if (reader.IsValue("underline"))
            {
                ReadStyleBit(reader, TEXT_ATTR_UNDERLINE, packed, mask);
            }
            else if (reader.IsValue("color"))
            {
                unsigned int const red = (unsigned char)reader.GetValueInt(0);
                unsigned int const green = (unsigned char)reader.GetValueInt(1);
                unsigned int const blue = (unsigned char)reader.GetValueInt(2);
                packed = (packed & (TEXT_ATTR_STYLE_MASK | TEXT_ATTR_FONT_MASK)) |
                         (red << TEXT_ATTR_RED_SHIFT) | (green << TEXT_ATTR_GREEN_SHIFT) |
                         (blue << TEXT_ATTR_BLUE_SHIFT);
                mask |= TEXT_ATTR_COLOR_MASK;
            }
            else if (reader.IsValue("justify"))
            {
                char const* const justify = reader.GetValueString();
                if (_stricmp(justify, "left") == 0)
                    AppendJustify(styleList, TEXT_JUSTIFY_LEFT);
                else if (_stricmp(justify, "center") == 0)
                    AppendJustify(styleList, TEXT_JUSTIFY_CENTER);
                else if (_stricmp(justify, "right") == 0)
                    AppendJustify(styleList, TEXT_JUSTIFY_RIGHT);
            }
        }

        // The attributes come after the justification.
        {
            TextRenderAttributes attrs;
            attrs.Packed = packed;
            CTRANode node(attrs, mask, 0);
            styleList.Append(node);
        }

        StyleCollection::SetStyle((unsigned short)styleID, styleList);
    }
} // namespace

// Retail: 0x0057e310
void LoadRichFontsFromINI(char const* relPath, IFileSystem* filesys)
{
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, relPath, filesys);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;
    if (!reader.ReadHeader())
        return;
    reader.WarnUnknownNames();

    // A [Style] without a "name" replaces the one before it.
    unsigned int styleID = 0;

    do
    {
        if (reader.IsHeader("TrueType"))
            ReadTrueTypeSection(reader);
        else if (reader.IsHeader("Style"))
            ReadStyleSection(reader, styleID);
    } while (reader.ReadHeader());
}
