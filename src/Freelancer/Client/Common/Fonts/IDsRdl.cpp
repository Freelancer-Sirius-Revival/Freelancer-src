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

void RdlAppendNode(RenderDisplayList& rdl, CRDLNode* node)
{
    // The list is a ring through a sentinel; its first cell has a null Prev. Common frees the cells
    // with free.
    RdlListNode* const sentinel = rdl.GetNodeList();
    RdlListNode* const tail = sentinel->Prev;
    RdlListNode* const cell = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    if (cell == nullptr)
    {
        delete node;
        return;
    }
    cell->Next = sentinel;
    cell->Prev = tail != nullptr ? tail : cell;
    sentinel->Prev = cell;
    cell->Prev->Next = cell;
    cell->Node = node;
    rdl.IncrementCount();
}

void RdlAppendClone(RenderDisplayList& rdl, CRDLNode const& node)
{
    CRDLNode* const temp = node.Clone();
    RdlAppendNode(rdl, temp->Clone());
    delete temp;
}

void RdlAppendCopy(RenderDisplayList& dst, RenderDisplayList const& source)
{
    if (source.GetCount() == 0)
        return;
    RdlListNode* const sentinel = source.GetNodeList();
    for (RdlListNode* cell = sentinel->Next; cell != sentinel; cell = cell->Next)
    {
        RdlAppendNode(dst, cell->Node->Clone());
    }
}

// Retail: 0x0046bb50
void RdlClear(RenderDisplayList& rdl)
{
    RdlListNode* const sentinel = rdl.GetNodeList();
    RdlListNode* cur = sentinel->Next;
    while (cur != sentinel)
    {
        RdlListNode* const cell = cur;
        cur = cur->Next;
        cell->Prev->Next = cell->Next;
        cell->Next->Prev = cell->Prev;
        CRDLNode* const node = cell->Node;
        if (node != nullptr)
        {
            delete node;
            cell->Node = nullptr;
        }
        free(cell);
        rdl.DecrementCount();
    }
}

// Retail: 0x0057eb40
bool RdlRemoveLastParagraph(RenderDisplayList& rdl)
{
    RdlListNode* const sentinel = rdl.GetNodeList();
    RdlListNode* cur = sentinel->Prev;

    while (cur != sentinel)
    {
        CRDLNode* const node = cur->Node;
        if (node->operator CParagraphNode*() != nullptr)
        {
            RdlListNode* const next = cur->Next;
            RdlListNode* const prev = cur->Prev;
            prev->Next = next;
            next->Prev = prev;

            delete node;
            free(cur);
            rdl.DecrementCount();
            return true;
        }

        if (cur == sentinel->Next)
            break;
        cur = cur->Prev;
    }

    return false;
}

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
            RdlAppendNode(rdl, node.Clone());
        }
        else
        {
            CTextNode node(start, len);
            RdlAppendNode(rdl, node.Clone());
        }
    }

    void EmitEmptyLine(RenderDisplayList& rdl)
    {
        CTextNode node(EMPTY_LINE_TEXT, -1);
        RdlAppendNode(rdl, node.Clone());
    }

    void EmitParagraph(RenderDisplayList& rdl)
    {
        CParagraphNode node;
        RdlAppendNode(rdl, node.Clone());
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

namespace
{
    // Can stand at the start of a text resource.
    const unsigned short UTF16_BOM = 0xfeff;

    const wchar_t* LockRdlResource(HMODULE module, unsigned int lowID, unsigned int& outCount)
    {
        HRSRC const info = FindResourceExA(module, RT_HTML, MAKEINTRESOURCEA(lowID),
                                           IDS_RESOURCE_LANGUAGE);
        if (info == nullptr)
            return nullptr;

        const DWORD bytes = SizeofResource(module, info);
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        const wchar_t* cursor = static_cast<const wchar_t*>(LockResource(data));
        if (cursor == nullptr)
            return nullptr;

        outCount = bytes / sizeof(wchar_t);
        if (outCount != 0 && *reinterpret_cast<const unsigned short*>(cursor) == UTF16_BOM)
        {
            outCount -= 1;
            cursor += 1;
        }
        return cursor;
    }

    const wchar_t* LockStringTableEntry(HMODULE module, unsigned int lowID,
                                        unsigned int& outCount)
    {
        const unsigned int blockIndex = (lowID >> STRING_TABLE_BLOCK_SHIFT) + 1;
        const unsigned int entryIndex = lowID & STRING_TABLE_ENTRY_MASK;

        HRSRC const info = FindResourceExA(module, RT_STRING, MAKEINTRESOURCEA(blockIndex),
                                           IDS_RESOURCE_LANGUAGE);
        if (info == nullptr)
            return nullptr;
        HGLOBAL const data = LoadResource(module, info);
        if (data == nullptr)
            return nullptr;
        const unsigned short* cursor = static_cast<const unsigned short*>(LockResource(data));
        if (cursor == nullptr)
            return nullptr;

        for (unsigned int skip = entryIndex; skip != 0; --skip)
            cursor = cursor + cursor[0] + 1;

        outCount = cursor[0];
        return reinterpret_cast<const wchar_t*>(cursor + 1);
    }
} // namespace

// Plain text nodes keep a pointer into the resource, which stays loaded.
// Retail: 0x0057da40
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl)
{
    HMODULE const module = GetIDsResourceModule(ids);
    if (module == nullptr)
        return false;

    const unsigned int lowID = ids & IDS_STRING_MASK;

    unsigned int count = 0;
    const wchar_t* text = LockRdlResource(module, lowID, count);
    if (text == nullptr)
        text = LockStringTableEntry(module, lowID, count);
    if (text == nullptr)
        return false;

    CXMLReader reader;
    if (!reader.ReadBuffer(rdl, reinterpret_cast<const char*>(text), count * sizeof(wchar_t)))
        AppendTextAsRdl(text, count, rdl, true);
    return true;
}

bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText)
{
    if (LoadIDsIntoRdl(ids, rdl))
    {
        RdlRemoveLastParagraph(rdl);
        return true;
    }

    CJustifyNode justify(TEXT_JUSTIFY_CENTER);
    RdlAppendNode(rdl, justify.Clone());

    if (debugText != nullptr)
    {
        CTextNode text(debugText, -1);
        RdlAppendNode(rdl, text.Clone());
    }
    return false;
}

void LoadIDs(RenderDisplayList& rdl, unsigned ids)
{
    RdlClear(rdl);
    LoadIDsIntoRdl(ids, rdl);
}

void LoadIDsCut(RenderDisplayList& rdl, unsigned ids)
{
    RdlClear(rdl);
    if (LoadIDsIntoRdl(ids, rdl))
        RdlRemoveLastParagraph(rdl);
}

void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids)
{
    RdlClear(rdl);
    {
        CStyleNode const node(style);
        RdlAppendClone(rdl, node);
    }
    if (LoadIDsIntoRdl(ids, rdl))
        RdlRemoveLastParagraph(rdl);
}

// Retail: 0x00571220
TextRenderAttributes PackTextAttributes(unsigned char bold, unsigned char italic,
                                        unsigned char underline, unsigned char fontIndex,
                                        unsigned long rgb)
{
    unsigned char const flags = (unsigned char)(
        (bold & 1u) | ((italic & 1u) << 1) | ((underline & 1u) << 2) |
        ((fontIndex << TEXT_ATTR_FONT_SHIFT) & TEXT_ATTR_FONT_MASK));
    TextRenderAttributes attrs;
    attrs.Packed = (unsigned long)flags |
                   ((rgb & (TEXT_ATTR_COLOR_MASK >> TEXT_ATTR_RED_SHIFT)) << TEXT_ATTR_RED_SHIFT);
    return attrs;
}
