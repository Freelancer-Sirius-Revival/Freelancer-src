// Turns a string resource (IDS) or a wide text into a RenderDisplayList.
//
// Retail: freelancer.exe, the IDS text-to-RDL helpers.

#include "IDsRdl.h"
#include "IDsStrings.h"

#include <stdlib.h>

namespace
{
    // Takes the place of an empty line before an LF or a VT, but not before a CR.
    const wchar_t EMPTY_LINE_TEXT[] = L" ";
} // namespace

namespace
{
    void EmitRun(RenderDisplayList& rdl, const wchar_t* start, const wchar_t* end,
                 bool useTextPtr)
    {
        const int len = (int)(end - start);
        if (len <= 0)
            return;

        if (useTextPtr)
        {
            CTextPtrNode node(start, len);
            rdl.Append(node);
        }
        else
        {
            CTextNode node(start, len);
            rdl.Append(node);
        }
    }

    void EmitEmptyLine(RenderDisplayList& rdl)
    {
        CTextNode node(EMPTY_LINE_TEXT, -1);
        rdl.Append(node);
    }

    void EmitParagraph(RenderDisplayList& rdl)
    {
        CParagraphNode node;
        rdl.Append(node);
    }
} // namespace

// Retail: 0x0057e2c0
void AppendTextMaybeXMLRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                           bool useTextPtr)
{
    CXMLReader reader;
    if (reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text), count * sizeof(wchar_t)))
        return;
    AppendTextAsRdl(text, count, rdl, useTextPtr);
}

// Each CR, LF or VT is a line break; CR LF and LF CR count as one.
// Retail: 0x0057db50
void AppendTextAsRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                     bool useTextPtr)
{
    if (count == 0)
        return;

    const wchar_t* runStart = text;
    const wchar_t* cursor = text;
    unsigned int index = 0;

    while (index < count)
    {
        const wchar_t ch = *cursor;

        if (ch == L'\r')
        {
            EmitRun(rdl, runStart, cursor, useTextPtr);
            EmitParagraph(rdl);

            ++cursor;
            ++index;
            if (index < count && *cursor == L'\n')
            {
                ++cursor;
                ++index;
            }
            runStart = cursor;
            continue;
        }

        if (ch == L'\n' || ch == L'\v')
        {
            if (runStart == cursor)
                EmitEmptyLine(rdl);
            else
                EmitRun(rdl, runStart, cursor, useTextPtr);

            EmitParagraph(rdl);

            ++cursor;
            ++index;

            if (ch == L'\n' && index < count && *cursor == L'\r')
            {
                ++cursor;
                ++index;
            }
            runStart = cursor;
            continue;
        }

        ++cursor;
        ++index;
    }

    EmitRun(rdl, runStart, cursor, useTextPtr);
}

// Plain text nodes keep a pointer into the resource, which stays loaded.
// Retail: 0x0057da40
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl)
{
    const HMODULE module = GetIDsResourceModule(ids);
    if (module == nullptr)
        return false;

    const unsigned int lowID = ids & IDS_STRING_MASK;

    std::wstring_view text = FindIDsHtmlText(module, lowID);
    if (text.data() == nullptr)
        text = FindIDsTableText(module, lowID);
    if (text.data() == nullptr)
        return false;

    CXMLReader reader;
    if (!reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text.data()),
                           text.length() * sizeof(wchar_t)))
        AppendTextAsRdl(text.data(), (unsigned int)text.length(), rdl, true);
    return true;
}

bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText)
{
    if (LoadIDsIntoRdl(ids, rdl))
    {
        rdl.RemoveLastParagraph();
        return true;
    }

    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    rdl.Append(justify);

    if (debugText != nullptr)
    {
        CTextNode text(debugText, -1);
        rdl.Append(text);
    }
    return false;
}

void LoadIDs(RenderDisplayList& rdl, unsigned ids)
{
    rdl.Clear();
    LoadIDsIntoRdl(ids, rdl);
}

void LoadIDsCut(RenderDisplayList& rdl, unsigned ids)
{
    rdl.Clear();
    if (LoadIDsIntoRdl(ids, rdl))
        rdl.RemoveLastParagraph();
}

void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids)
{
    rdl.Clear();
    {
        const CStyleNode node(style);
        rdl.Append(node);
    }
    if (LoadIDsIntoRdl(ids, rdl))
        rdl.RemoveLastParagraph();
}

// Retail: 0x00571220
TextRenderAttributes PackTextAttributes(unsigned char bold, unsigned char italic,
                                        unsigned char underline, unsigned char fontIndex,
                                        unsigned long rgb)
{
    const unsigned char flags = (unsigned char)(
        (bold & 1u) | ((italic & 1u) << 1) | ((underline & 1u) << 2) |
        ((fontIndex << TEXT_ATTR_FONT_SHIFT) & TEXT_ATTR_FONT_MASK));
    TextRenderAttributes attrs;
    attrs.Packed = (unsigned long)flags |
                   ((rgb & (TEXT_ATTR_COLOR_MASK >> TEXT_ATTR_RED_SHIFT)) << TEXT_ATTR_RED_SHIFT);
    return attrs;
}
