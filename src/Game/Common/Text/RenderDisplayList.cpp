// The display list, the text styles, the layout of rich text and LexCompare.
//
// Retail: Common.dll, Common\RichDisplayList.cpp.

#include "TextInternal.h"
#include "DACOM/DACOM.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <deque>
#include <list>
#include <vector>
#include <windows.h>

// Constants local to this file.
namespace
{
    // The font of the dot that marks a cut line.
    const unsigned long ELLIPSIS_FONT_STYLE = 2;
    const float DIMENSIONS_START_MINIMUM = 100000.0f;
} // namespace

// Types and helpers local to this file.
namespace
{
    // A position in one of the nested lists.
    struct LayoutFrame
    {
        RdlListNode* Cur;
        RdlListNode* End;
    };

    struct LayoutLineEntry
    {
        VisualSize Size;
        CRDLNode* Content;
        bool ParagraphEnd;
    };

    void PushLayoutFrame(std::deque<LayoutFrame>& frames, RenderDisplayList const& list)
    {
        RdlListNode* const sentinel = list.GetNodeList();
        LayoutFrame frame = { sentinel->Next, sentinel };
        frames.push_back(frame);
    }

    // Null at the end. A style and a list reference are replaced by their nodes.
    CRDLNode* TakeNextLayoutNode(std::deque<LayoutFrame>& frames)
    {
        while (frames.size() != 0)
        {
            LayoutFrame& top = frames.back();
            if (top.Cur == top.End)
            {
                frames.pop_back();
                continue;
            }
            CRDLNode* const node = top.Cur->Node;
            top.Cur = top.Cur->Next;

            CRDLRefNode* const ref = node->operator CRDLRefNode*();
            if (ref != nullptr)
            {
                PushLayoutFrame(frames, ref->GetList());
                continue;
            }
            CStyleNode* const style = node->operator CStyleNode*();
            if (style != nullptr)
            {
                PushLayoutFrame(frames, StyleCollection::GetStyle(style->GetStyleID()));
                continue;
            }
            return node;
        }
        return nullptr;
    }

    VisualSize MeasureTextNode(CTextRenderContext& ctx, CTRANode& attrNode, CTextNode const& textNode)
    {
        ctx.PushState();
        attrNode.Execute(ctx, false);
        VisualSize size;
        const std::wstring& text = textNode.GetText();
        ctx.GetTextVisualSize(text.c_str(), size, (int)text.size());
        ctx.PopState();
        return size;
    }

    // The height is the greatest ascent plus the greatest descent of the entries.
    VisualSize MeasureLine(std::list<LayoutLineEntry> const& line)
    {
        VisualSize total = { 0, 0, 0, 0 };
        for (LayoutLineEntry const& entry : line)
        {
            const int descent = entry.Size.Height - entry.Size.Ascent;
            if (descent > total.Descent)
            {
                total.Descent = descent;
            }
            if (entry.Size.Ascent > total.Ascent)
            {
                total.Ascent = entry.Size.Ascent;
            }
            total.Width += entry.Size.Width;
        }
        total.Height = total.Descent + total.Ascent;
        return total;
    }

    // Nodes with a width get a position in front. hCursor is the left edge of the line.
    void CommitLine(RenderDisplayList& outRdl, std::list<LayoutLineEntry> const& line, int hCursor,
                    int baseline)
    {
        RdlListNode* const outSentinel = outRdl.GetNodeList();
        for (LayoutLineEntry const& entry : line)
        {
            if (!entry.ParagraphEnd)
            {
                if (entry.Size.Width > 0)
                {
                    CPositionNode pos;
                    pos.SetPos((float)hCursor, (float)(baseline - entry.Size.Ascent));
                    CRDLNode* const posClone = pos.Clone();
                    InsertRdlCloneBefore(outRdl, outSentinel, posClone);
                    delete posClone;
                }
                CRDLNode* const contentClone = entry.Content->Clone();
                InsertRdlCloneBefore(outRdl, outSentinel, contentClone);
                delete contentClone;
            }
            hCursor += entry.Size.Width;
        }
    }

    // An empty CTextNode leaves outText as it is.
    void ReadTextRun(CRDLNode* node, wchar_t const*& outText, int& outLength)
    {
        CTextNode* const asText = node->operator CTextNode*();
        CTextPtrNode* const asPtr = node->operator CTextPtrNode*();
        if (asText != nullptr)
        {
            outLength = (int)asText->GetText().size();
            if (outLength != 0)
            {
                outText = asText->GetText().c_str();
            }
        }
        else if (asPtr != nullptr)
        {
            outLength = asPtr->GetTextLength();
            outText = asPtr->GetText();
        }
    }

    // Without caseSensitive both characters are changed to lower case.
    int CompareCharacters(wchar_t a, wchar_t b, bool caseSensitive)
    {
        if (caseSensitive)
        {
            return (int)(unsigned short)a - (int)(unsigned short)b;
        }
        return (int)(unsigned short)towlower(a) - (int)(unsigned short)towlower(b);
    }
} // namespace

namespace CmnText
{
    // Stores a clone of value.
    // Retail: 0x0632c490
    void InsertRdlCloneBefore(RenderDisplayList& rdl, RdlListNode* where, CRDLNode* const& value)
    {
        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* prev = where->Prev;
        newEntry->Next = where;
        if (prev == nullptr)
        {
            prev = newEntry;
        }
        newEntry->Prev = prev;
        where->Prev = newEntry;
        newEntry->Prev->Next = newEntry;
        newEntry->Node = value->Clone();
        rdl.IncrementCount();
    }
}

// A line is written when it is complete, because the largest ascent in it gives the baseline. A
// node that does not fit is split between words, or moved to the next line, or split between
// characters. When none of this works it stands out of the line, or is left out with singleLine.
// Retail: 0x06326600
bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl, int maxWidth, RenderDisplayList& outRdl, int originH, int originV, bool singleLine, int* outHeight, bool wordWrap)
{
    bool result = false;
    std::list<CRDLNode*> fragments;        // the parts of split nodes, deleted at the end

    ctx.PushState();
    const int fullWidth = maxWidth;

    CTextNode ellipsis;
    ellipsis.SetText(L".", TEXT_TO_TERMINATOR);
    TextRenderAttributes ellipsisAttrs;
    ellipsisAttrs.Packed = ELLIPSIS_FONT_STYLE << TEXT_ATTR_FONT_SHIFT;
    CTRANode ellipsisAttrNode;
    ellipsisAttrNode.SetAttributes(ellipsisAttrs, TEXT_ATTR_FONT_MASK | TEXT_ATTR_STYLE_MASK);
    ellipsisAttrNode.SetDefaultMask(0);

    const VisualSize ellipsisSize = MeasureTextNode(ctx, ellipsisAttrNode, ellipsis);

    if (singleLine && ellipsisSize.Width < maxWidth)
    {
        maxWidth -= ellipsisSize.Width;
    }

    std::list<LayoutLineEntry> line;
    int justifyMode = TEXT_JUSTIFY_LEFT;
    int vCursor = originV;
    int remaining = maxWidth;               // width left in the line
    std::deque<LayoutFrame> frames;
    PushLayoutFrame(frames, rdl);
    CRDLNode* node = nullptr;

    for (;;)
    {
        if (node == nullptr)
        {
            node = TakeNextLayoutNode(frames);
        }
        if (node == nullptr && line.size() == 0)
        {
            break;
        }

        bool broken = false;
        if (node != nullptr)
        {
            CParagraphNode* const paragraph = node->operator CParagraphNode*();
            CJustifyNode* const justify = node->operator CJustifyNode*();
            if (paragraph != nullptr)
            {
                node->Execute(ctx, false);
                LayoutLineEntry entry;
                node->GetVisualSize(ctx, entry.Size);
                entry.Content = node;
                entry.ParagraphEnd = true;
                line.push_back(entry);
                node = nullptr;
            }
            else if (justify != nullptr)
            {
                justifyMode = (int)justify->GetJustify();
                node->Execute(ctx, false);
                node = nullptr;
                continue;
            }
            else
            {
                VisualSize size;
                node->GetVisualSize(ctx, size);
                if (size.Width <= remaining)
                {
                    node->Execute(ctx, false);
                    LayoutLineEntry entry = { size, node, false };
                    line.push_back(entry);
                    remaining -= size.Width;
                    node = nullptr;
                    continue;
                }

                broken = true;
                result = true;
                const bool canWrap = wordWrap && !singleLine;
                CRDLNode* left = nullptr;
                CRDLNode* right = nullptr;
                bool split = canWrap && node->SplitAtSize(ctx, remaining, SPLIT_AT_WORD, left, right);
                const bool deferred = !split && canWrap && remaining != maxWidth;
                if (!split && !deferred)
                {
                    split = node->SplitAtSize(ctx, remaining, SPLIT_AT_CHARACTER, left, right);
                }

                if (split)
                {
                    fragments.push_back(left);
                    fragments.push_back(right);
                    left->GetVisualSize(ctx, size);
                    LayoutLineEntry entry = { size, left, false };
                    line.push_back(entry);
                    node = right;
                }
                else if (singleLine)
                {
                    node = nullptr;
                }
                else if (!deferred) // too wide
                {
                    LayoutLineEntry entry = { size, node, false };
                    line.push_back(entry);
                    node = nullptr;
                }
            }
        }

        // When not even the dot fits, only the dot is kept.
        if (singleLine && broken)
        {
            if (ellipsisSize.Width >= fullWidth)
            {
                line.clear();
            }
            LayoutLineEntry spacer = { { 0, 0, 0, 0 }, &ellipsisAttrNode, false };
            line.push_back(spacer);
            LayoutLineEntry dot = { ellipsisSize, &ellipsis, false };
            line.push_back(dot);
        }

        const VisualSize lineSize = MeasureLine(line);
        int hCursor = originH;
        if (justifyMode == TEXT_JUSTIFY_CENTER)
        {
            hCursor = (fullWidth - lineSize.Width) / 2 + originH;
        }
        else if (justifyMode == TEXT_JUSTIFY_RIGHT)
        {
            hCursor = fullWidth - lineSize.Width + originH;
        }

        CommitLine(outRdl, line, hCursor, vCursor + lineSize.Ascent);

        vCursor += lineSize.Height;
        line.clear();
        remaining = maxWidth;
        if (singleLine)
        {
            break;
        }
    }

    for (CRDLNode* fragment : fragments)
    {
        delete fragment;
    }

    ctx.PopState();

    if (outHeight != nullptr)
    {
        *outHeight = vCursor - originV;
    }
    return result;
}

// Compares characters by their code. A text that goes on after the end of the other is greater.
// Retail: 0x0632a020
int __cdecl LexCompare(RenderDisplayList const& a, RenderDisplayList const& b, bool caseSensitive)
{
    RdlListNode* const aSentinel = a.GetNodeList();
    RdlListNode* const bSentinel = b.GetNodeList();
    RdlListNode* aCur = aSentinel->Next;
    RdlListNode* bCur = bSentinel->Next;

    const wchar_t* aText = nullptr;
    int aLen = 0;
    const wchar_t* bText = nullptr;
    int bLen = 0;

    for (;;)
    {
        while (aText == nullptr && aCur != aSentinel)
        {
            ReadTextRun(aCur->Node, aText, aLen);
            aCur = aCur->Next;
        }

        while (bText == nullptr)
        {
            if (bCur == aSentinel || bCur == bSentinel)
            {
                return aText != nullptr ? 1 : 0;
            }
            CRDLNode* const node = bCur->Node;
            ReadTextRun(node, bText, bLen);
            if (bText != nullptr)
            {
                break;
            }
            // A CTextPtrNode without a text ends b.
            if (node->operator CTextPtrNode*() != nullptr)
            {
                return aText != nullptr ? 1 : 0;
            }
            bCur = bCur->Next;
        }

        if (aText == nullptr)
        {
            return -1;
        }

        while (aLen > 0 && bLen > 0)
        {
            const int diff = CompareCharacters(*aText, *bText, caseSensitive);
            if (diff != 0)
            {
                return diff;
            }
            ++aText;
            ++bText;
            --aLen;
            --bLen;
        }

        if (aLen <= 0)
        {
            aText = nullptr;
            aLen = 0;
        }
        if (bLen <= 0)
        {
            bCur = bCur->Next;
            bText = nullptr;
            bLen = 0;
        }
    }
}

std::map<unsigned short, StyleCollection::Style> StyleCollection::s_Styles;

// Helpers local to this file.
namespace
{
    void EraseAllStyleNodes(RenderDisplayList& rdl)
    {
        RdlListNode* const sentinel = rdl.GetNodeList();
        RdlListNode* cur = sentinel->Next;
        while (cur != sentinel)
        {
            RdlListNode* const next = cur->Next;
            RdlListNode* const prev = cur->Prev;
            prev->Next = next;
            next->Prev = prev;
            CRDLNode* node = cur->Node;
            delete node;
            free(cur);
            rdl.DecrementCount();
            cur = next;
        }
    }
} // namespace

// Retail: 0x0632a2f0
void StyleCollection::Style::ResetToAttributes(TextRenderAttributes const& attrs)
{
    EraseAllStyleNodes(*this);
    CTRANode temp(attrs, TEXT_ATTR_STYLE_MASK | TEXT_ATTR_FONT_MASK | TEXT_ATTR_COLOR_MASK, 0);
    CRDLNode* const firstClone = temp.Clone();
    InsertRdlCloneBefore(*this, GetNodeList(), firstClone);
    delete firstClone;
}

// With the style's own list as rdl the style becomes empty.
// Retail: 0x0632a3f0
void __cdecl StyleCollection::SetStyle(unsigned short id, const RenderDisplayList& rdl)
{
    Style& entry = s_Styles[id];
    EraseAllStyleNodes(entry);
    RdlListNode* const srcSentinel = rdl.GetNodeList();
    for (RdlListNode* srcCur = srcSentinel->Next; srcCur != srcSentinel; srcCur = srcCur->Next)
    {
        InsertRdlCloneBefore(entry, entry.GetNodeList(), srcCur->Node);
    }
}

void __cdecl StyleCollection::SetStyle(unsigned short id, const TextRenderAttributes& attrs)
{
    s_Styles[id].ResetToAttributes(attrs);
}

// An unknown style is an empty list.
// Retail: 0x0632a4d0
RenderDisplayList& __cdecl StyleCollection::GetStyle(unsigned short id)
{
    std::map<unsigned short, Style>::iterator it = s_Styles.find(id);
    if (it != s_Styles.end())
    {
        return it->second;
    }
    static RenderDisplayList s_EmptyStyle;
    return s_EmptyStyle;
}

// Retail: 0x06325bb0
RenderDisplayList::RenderDisplayList()
{
    m_Allocator = 0;
    RdlListNode* const sentinel = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    m_NodeList = sentinel;
    m_Count = 0;
}

// Retail: 0x06325be0
RenderDisplayList::RenderDisplayList(const RenderDisplayList& other)
{
    m_Allocator = other.m_Allocator;
    RdlListNode* const sentinel = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    m_NodeList = sentinel;
    m_Count = 0;

    RdlListNode* const otherSentinel = other.m_NodeList;
    for (RdlListNode* otherCur = otherSentinel->Next; otherCur != otherSentinel; otherCur = otherCur->Next)
    {
        CRDLNode* srcNode = otherCur->Node;

        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* tail = sentinel->Prev;
        if (tail == nullptr) tail = newEntry;
        newEntry->Next = sentinel;
        newEntry->Prev = tail;
        sentinel->Prev = newEntry;
        tail->Next = newEntry;
        newEntry->Node = srcNode->Clone();
        m_Count++;
    }
}

// Retail: 0x06325d90
RenderDisplayList::~RenderDisplayList()
{
    RdlListNode* const sentinel = m_NodeList;
    RdlListNode* cur = sentinel->Next;
    while (cur != sentinel)
    {
        RdlListNode* const next = cur->Next;
        RdlListNode* const prev = cur->Prev;
        prev->Next = next;
        next->Prev = prev;
        delete cur->Node;
        free(cur);
        cur = next;
    }
    free(sentinel);
}

// Retail: 0x06325cb0
RenderDisplayList& RenderDisplayList::operator=(const RenderDisplayList& other)
{
    if (this == &other)
    {
        return *this;
    }

    RdlListNode* const sentinel = m_NodeList;
    RdlListNode* const otherSentinel = other.m_NodeList;
    RdlListNode* cur = sentinel->Next;
    RdlListNode* otherCur = otherSentinel->Next;

    while (cur != sentinel && otherCur != otherSentinel)
    {
        CRDLNode* const old = cur->Node;
        CRDLNode* const src = otherCur->Node;
        cur->Node = (src != nullptr) ? src->Clone() : nullptr;
        delete old;
        cur = cur->Next;
        otherCur = otherCur->Next;
    }

    while (cur != sentinel)
    {
        RdlListNode* const next = cur->Next;
        RdlListNode* const prev = cur->Prev;
        prev->Next = next;
        next->Prev = prev;
        delete cur->Node;
        free(cur);
        --m_Count;
        cur = next;
    }

    while (otherCur != otherSentinel)
    {
        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* tail = sentinel->Prev;
        if (tail == nullptr)
        {
            tail = newEntry;
        }
        newEntry->Next = sentinel;
        newEntry->Prev = tail;
        sentinel->Prev = newEntry;
        tail->Next = newEntry;
        newEntry->Node = otherCur->Node->Clone();
        ++m_Count;
        otherCur = otherCur->Next;
    }
    return *this;
}

// Retail: 0x06329cd0
void RenderDisplayList::Execute(CTextRenderContext& ctx, bool draw)
{
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        cur->Node->Execute(ctx, draw);
    }
}

// Retail: 0x06329d00
void RenderDisplayList::Update(float dt)
{
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        cur->Node->Update(dt);
    }
}

// The range of the pen positions after each node. The depth is the largest ascent.
// Retail: 0x06329d30
void RenderDisplayList::GetDimensions(CTextRenderContext& ctx, float& outWidth,
                                        float& outHeight, float& outDepth)
{
    VisualSize nodeSize;
    nodeSize.Ascent = ctx.GetPosV();
    ctx.PushState();


    ctx.ResetToDefault();
    ctx.SetPos(0, 0);

    float minV = DIMENSIONS_START_MINIMUM;
    float maxAscent = 0.0f;
    float minH = DIMENSIONS_START_MINIMUM;

    float maxH = 0.0f;
    float maxV = 0.0f;

    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        CRDLNode* const node = cur->Node;

        // A CRDLRefNode does not set its size: the ascent of the node before it counts again.
        node->GetVisualSize(ctx, nodeSize);
        node->Execute(ctx, false);

        const double curH = (double)ctx.GetPosH();
        const float curV = (float)ctx.GetPosV();

        if (!(maxH > curH))
        {
            maxH = (float)curH;
        }
        if (!(minH < curH))
        {
            minH = (float)curH;
        }
        if (!(maxV > curV))
        {
            maxV = curV;
        }
        if (!(minV < curV))
        {
            minV = curV;
        }
        const double ascent = (double)nodeSize.Ascent;
        if (!(maxAscent > ascent))
        {
            maxAscent = (float)ascent;
        }
    }

    ctx.PopState();

    outWidth = maxH - minH;
    outHeight = maxV - minV;
    outDepth = maxAscent;
}

// The characters and images, not the nodes.
// Retail: 0x06329f30
int RenderDisplayList::GetElementCount() const
{
    int total = 0;
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        int nodeSize = 0;
        cur->Node->GetElementSize(nodeSize);
        total += nodeSize;
    }
    return total;
}

// An index past the end gives the last pen position.
// Retail: 0x06329f70
bool RenderDisplayList::GetElementPos(CTextRenderContext& ctx, int index,
                                         float& outH, float& outV, float& outDepth)
{
    int localPos = 0;
    RdlListNode* const sentinel = m_NodeList;
    for (RdlListNode* cur = sentinel->Next; cur != sentinel; cur = cur->Next)
    {
        CRDLNode* const node = cur->Node;
        int size = 0;
        node->GetElementSize(size);
        if (index < size)
        {
            node->GetElementPos(index, ctx, localPos);
            break;
        }
        node->Execute(ctx, false);
        index -= size;
    }

    outH = (float)(ctx.GetPosH() + localPos);
    outV = (float)ctx.GetPosV();
    outDepth = (float)ctx.GetCellHeight();
    return true;
}
