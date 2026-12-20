// Loader for rich_fonts.ini: registers the standard fonts and turns each [Style] into a
// RenderDisplayList stored under the CRC-16 of its name.
//
// Retail: freelancer.exe, the rich_fonts.ini loader.

#include "RichFonts.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Core/Globals.h"
#include "IDsRdl.h"

#include <string.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The number of standard fonts SetStandardFont takes.
    const unsigned int STANDARD_FONT_COUNT = 0x20;
} // namespace

// Helpers local to this file.
namespace
{
    // The style id is a CRC-16/CCITT of the "name" value, seeded 0xffff, byte-wise, with no
    // final xor. It is kept in 32 bits and only the low word is replaced, so the upper half
    // accumulates bits from the << 12 -- they never reach the low word, and
    // StyleCollection::SetStyle takes an unsigned short.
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
        RdlAppendNode(styleList, node.Clone());
    }
} // namespace

// Register each style under the last name read, appending its attributes after
// all of its justification nodes.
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

    // The face name as a length-prefixed 0x80-byte string; the length is never read again.
    unsigned int faceLength = 0;
    char faceName[0x80];

    // The style id. Written only by a "name" line and never reset per section.
    // A [Style] with no "name" registers under the previous section's id. It starts at 0.
    unsigned int styleID = 0;

    do
    {
        if (reader.IsHeader("TrueType"))
        {
            faceLength = 0;
            faceName[0] = '\0';
            if (!reader.ReadValue())
                continue;
            do
            {
                if (!reader.IsValue("font"))
                    continue;

                unsigned int const index = (unsigned int)reader.GetValueInt(0);
                char const* const face = reader.GetValueString(1);
                if (face == nullptr)
                {
                    faceLength = 0;
                    faceName[0] = '\0';
                }
                else
                {
                    faceLength = CopyBoundedString(faceName, sizeof(faceName), face);
                }

                // The three style bytes are always 0.
                CTextRenderContext::FontDesc desc = {};
                desc.Name = faceName;
                desc.Size = (unsigned long)reader.GetValueInt(2);
                desc.Bold = 0;
                desc.Italic = 0;
                desc.Underline = 0;
                // The index compare is unsigned.
                if (index < STANDARD_FONT_COUNT)
                    SetStandardFont((int)index, desc);
            } while (reader.ReadValue());
            (void)faceLength;
        }
        else if (reader.IsHeader("Style"))
        {
            // Attributes {flags 0, R/G/B 0xff}, the "given" mask 0.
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
                    // The font index goes into bits 3..7 of the flag byte.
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
                    unsigned char const value = (unsigned char)reader.GetValueBool(0);
                    unsigned char const flags = (unsigned char)packed;
                    unsigned char const newFlags =
                        (unsigned char)(flags ^ ((value ^ flags) & TEXT_ATTR_BOLD));
                    packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                    mask |= TEXT_ATTR_BOLD;
                }
                else if (reader.IsValue("italic"))
                {
                    unsigned char const value = (unsigned char)reader.GetValueBool(0);
                    unsigned char const flags = (unsigned char)packed;
                    unsigned char const newFlags =
                        (unsigned char)(flags ^ (((value << 1) ^ flags) & TEXT_ATTR_ITALIC));
                    packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                    mask |= TEXT_ATTR_ITALIC;
                }
                else if (reader.IsValue("underline"))
                {
                    unsigned char const value = (unsigned char)reader.GetValueBool(0);
                    unsigned char const flags = (unsigned char)packed;
                    unsigned char const newFlags =
                        (unsigned char)(flags ^ (((value << 2) ^ flags) & TEXT_ATTR_UNDERLINE));
                    packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                    mask |= TEXT_ATTR_UNDERLINE;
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

            // The TRANode goes after any justify nodes.
            {
                TextRenderAttributes attrs;
                attrs.Packed = packed;
                CTRANode node(attrs, mask, 0);
                RdlAppendNode(styleList, node.Clone());
            }

            // The list is copied into the registry.
            StyleCollection::SetStyle((unsigned short)styleID, styleList);
        }
    } while (reader.ReadHeader());
}
