// RenderDisplayList (the rich text display list), StyleCollection, the LayoutRichText layout
// pass and LexCompare.
//
// Execute draws or measures the list through a CTextRenderContext and Update steps its nodes
// (Optimize is empty). The node classes are in RDLNodes.cpp, the
// readers and writers in XMLReader.cpp and BinaryRDLReader.cpp.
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
    // The font style index of the "." LayoutRichText marks a truncated single line with.
    const unsigned long ELLIPSIS_FONT_STYLE = 2;
    // The start of GetDimensions' minimum searches, above every pen position.
    const float DIMENSIONS_START_MINIMUM = 100000.0f;
} // namespace

// LayoutRichText. Lays rdl out into outRdl as lines no wider than maxWidth: every committed
// node is cloned into outRdl behind a CPositionNode that places it. originH / originV are the
// H/V origin, singleLine is single-line mode (truncate with a "." marker), outHeight receives
// the laid-out height, wordWrap allows word wrap. The result is true when anything was split,
// deferred or dropped.
//
// The "." is measured in the font of its CTRANode (ELLIPSIS_FONT_STYLE, mask
// TEXT_ATTR_FONT_BYTE); in single-line mode
// a dot narrower than maxWidth reserves its width. CRDLRefNode and CStyleNode push a frame over
// their list and are not laid out themselves. A node that does not fit tries, in order: a word
// split (SPLIT_AT_WORD, only with wordWrap and not singleLine), a deferral to the next line
// (wordWrap and the line not empty), a hard split (SPLIT_AT_CHARACTER); a node that cannot be
// split is committed

// whole (dropped in single-line mode). TEXT_JUSTIFY_CENTER centres, TEXT_JUSTIFY_RIGHT
// right-aligns, anything else is left. Each node is cloned into a temporary before the outRdl
// insert (InsertRdlCloneBefore) and the temporary is deleted after.
// Types and helpers local to this file.
namespace
{
    // One frame of the layout's frame deque: the next list node and the list's sentinel.
    struct LayoutFrame
    {
        RdlListNode* Cur;
        RdlListNode* End;
    };

    // One line entry: its VisualSize, its content and a tag byte (1 = paragraph end, not
    // emitted).
    struct LayoutLineEntry
    {
        VisualSize Size;
        CRDLNode* Content;
        unsigned char ParagraphEnd;
    };
} // namespace

namespace CmnText
{
    // RenderDisplayList insert before where (a null prev link is replaced by the new node
    // itself); the payload is a Clone() of *value.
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

// Expand referenced lists in place. Keep a whole line until its maximum ascent and descent are
// known so mixed fonts share a baseline.
// Retail: 0x06326600
bool __cdecl LayoutRichText(CTextRenderContext& ctx, RenderDisplayList const& rdl, int maxWidth, RenderDisplayList& outRdl, int originH, int originV, bool singleLine, int* outHeight, bool wordWrap)
{
    bool result = false;
    std::list<CRDLNode*> fragments;        // split fragments, deleted at the end

    CTextRenderContext::State savedState;
    ctx.GetState(savedState);
    ctx.m_StateStack.push_front(savedState);
    const int fullWidth = maxWidth;

    CTextNode ellipsis;
    ellipsis.SetText(L".", TEXT_TO_TERMINATOR);
    TextRenderAttributes ellipsisAttrs;
    ellipsisAttrs.Packed = ELLIPSIS_FONT_STYLE << TEXT_ATTR_FONT_SHIFT;
    CTRANode ellipsisAttrNode;
    ellipsisAttrNode.SetAttributes(ellipsisAttrs, TEXT_ATTR_FONT_MASK | TEXT_ATTR_STYLE_MASK);
    ellipsisAttrNode.SetDefaultMask(0);

    ctx.GetState(savedState);
    ctx.m_StateStack.push_front(savedState);
    {
        // CTRANode::Execute inlined.
        const unsigned long current = ctx.m_CurrentAttrs.Packed;
        const unsigned long defaultValue = ctx.GetDefaultAttributes().Packed;
        const unsigned long defMask = ellipsisAttrNode.GetDefaultMask();
        const unsigned long mask = ellipsisAttrNode.GetMask();
        const unsigned long attrs = ellipsisAttrNode.GetAttributes().Packed;
        ctx.m_CurrentAttrs.Packed = ((((~defMask) & attrs) | (defMask & defaultValue)) & mask) | ((~mask) & current);
    }
    VisualSize ellipsisSize;
    {
        const std::wstring& dot = ellipsis.GetText();
        ctx.GetTextVisualSize(dot.c_str(), ellipsisSize, (int)dot.size());
    }
    ctx.SetState(ctx.m_StateStack.front());
    ctx.m_StateStack.pop_front();

    if (singleLine && ellipsisSize.Width < maxWidth)
    {
        maxWidth -= ellipsisSize.Width;
    }

    std::list<LayoutLineEntry> line;
    int justifyMode = TEXT_JUSTIFY_LEFT;
    int vCursor = originV;
    int remaining = maxWidth;               // width left on the line
    std::deque<LayoutFrame> frames;
    {
        RdlListNode* const sentinel = rdl.GetNodeList();
        LayoutFrame root = { sentinel->Next, sentinel };
        frames.push_back(root);
    }
    CRDLNode* node = nullptr;              // the pending node

    for (;;)
    {
        if (frames.size() == 0 && node == nullptr && line.size() == 0)
        {
            break;
        }
        bool broken = false;
        bool flush = false;

        if (node == nullptr)
        {
            if (frames.size() == 0)
            {
                flush = true;
            }
            else
            {
                LayoutFrame& top = frames.back();
                if (top.Cur == top.End)
                {
                    frames.pop_back();
                    continue;
                }
                node = top.Cur->Node;
                top.Cur = top.Cur->Next;

                CRDLRefNode* const ref = node->operator CRDLRefNode*();
                if (ref != nullptr)
                {
                    RdlListNode* const sentinel = ref->GetList().GetNodeList();
                    LayoutFrame frame = { sentinel->Next, sentinel };
                    frames.push_back(frame);
                    node = nullptr;
                    continue;
                }
                CStyleNode* const style = node->operator CStyleNode*();
                if (style != nullptr)
                {
                    RenderDisplayList& styleList = StyleCollection::GetStyle(style->GetStyleID());
                    RdlListNode* const sentinel = styleList.GetNodeList();
                    LayoutFrame frame = { sentinel->Next, sentinel };
                    frames.push_back(frame);
                    node = nullptr;
                    continue;
                }
            }
        }

        if (!flush)
        {
            CParagraphNode* const paragraph = node->operator CParagraphNode*();
            CJustifyNode* const justify = node->operator CJustifyNode*();
            if (paragraph != nullptr)
            {
                node->Execute(ctx, false);
                LayoutLineEntry entry;
                node->GetVisualSize(ctx, entry.Size);
                entry.Content = node;
                entry.ParagraphEnd = 1;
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
                    LayoutLineEntry entry = { size, node, 0 };
                    line.push_back(entry);
                    remaining -= size.Width;
                    node = nullptr;
                    continue;
                }

                CRDLNode* left = nullptr;
                CRDLNode* right = nullptr;
                bool done = false;
                if (!singleLine)
                {
                    if (wordWrap && node->SplitAtSize(ctx, remaining, SPLIT_AT_WORD, left, right))
                    {
                        fragments.push_back(left);
                        fragments.push_back(right);
                        left->GetVisualSize(ctx, size);
                        LayoutLineEntry entry = { size, left, 0 };
                        line.push_back(entry);
                        node = right;
                        broken = true;
                        result = true;
                        done = true;
                    }
                    else if (remaining != maxWidth && wordWrap)
                    {
                        broken = true;   // the node waits for the next line
                        result = true;
                        done = true;
                    }
                }
                if (!done)
                {
                    if (node->SplitAtSize(ctx, remaining, SPLIT_AT_CHARACTER, left, right))
                    {
                        fragments.push_back(left);
                        fragments.push_back(right);
                        left->GetVisualSize(ctx, size);
                        LayoutLineEntry entry = { size, left, 0 };
                        line.push_back(entry);
                        node = right;
                    }
                    else if (singleLine) // dropped
                    {
                        node = nullptr;
                    }
                    else // committed whole, overflowing
                    {
                        LayoutLineEntry entry = { size, node, 0 };
                        line.push_back(entry);
                        node = nullptr;
                    }
                    broken = true;
                    result = true;
                }
            }
        }

        // Line flush. In single-line mode the whole line is dropped when even the dot does not
        // fit.
        if (singleLine && broken)
        {
            if (ellipsisSize.Width >= fullWidth)
            {
                line.clear();
            }
            LayoutLineEntry spacer = { { 0, 0, 0, 0 }, &ellipsisAttrNode, 0 };
            line.push_back(spacer);
            LayoutLineEntry dot = { ellipsisSize, &ellipsis, 0 };
            line.push_back(dot);
        }

        int lineWidth = 0;
        int maxBelow = 0;
        int maxAscent = 0;
        for (std::list<LayoutLineEntry>::const_iterator it = line.begin(); it != line.end(); ++it)
        {
            const int below = it->Size.Height - it->Size.Ascent;
            if (below > maxBelow)
            {
                maxBelow = below;
            }
            if (it->Size.Ascent > maxAscent)
            {
                maxAscent = it->Size.Ascent;
            }
            lineWidth += it->Size.Width;
        }
        const int lineHeight = maxBelow + maxAscent;

        int hCursor = originH;
        if (justifyMode == TEXT_JUSTIFY_CENTER)
        {
            hCursor = (fullWidth - lineWidth) / 2 + originH;
        }
        else if (justifyMode == TEXT_JUSTIFY_RIGHT)
        {
            hCursor = fullWidth - lineWidth + originH;
        }

        RdlListNode* const outSentinel = outRdl.GetNodeList();
        for (std::list<LayoutLineEntry>::const_iterator it = line.begin(); it != line.end(); ++it)
        {
            if (it->ParagraphEnd == 0)
            {
                if (it->Size.Width > 0)
                {
                    CPositionNode pos;
                    pos.SetPos((float)hCursor,
                                (float)(maxAscent - it->Size.Ascent + vCursor));
                    CRDLNode* const posClone = pos.Clone();
                    InsertRdlCloneBefore(outRdl, outSentinel, posClone);
                    delete posClone;
                }
                CRDLNode* const contentClone = it->Content->Clone();
                InsertRdlCloneBefore(outRdl, outSentinel, contentClone);
                delete contentClone;
            }
            hCursor += it->Size.Width;
        }

        vCursor += lineHeight;
        line.clear();
        remaining = maxWidth;
        if (singleLine)
        {
            break;
        }
    }

    for (std::list<CRDLNode*>::iterator it = fragments.begin(); it != fragments.end(); ++it)
    {
        if (*it != nullptr)
        {
            delete *it;
        }
    }
    fragments.clear();

    {
        const CTextRenderContext::State& first = ctx.m_StateStack.front();
        ctx.m_CurrentAttrs.Packed = first.Attributes;
        ctx.SetPos(first.PosH, first.PosV);
        ctx.SetClipRect(first.ClipRect);
        ctx.m_StateStack.pop_front();
    }

    if (outHeight != nullptr)
    {
        *outHeight = vCursor - originV;
    }
    return result;
}

// Compares the text runs (CTextNode / CTextPtrNode) of two display lists, raw when
// caseSensitive is set, through towlower otherwise; returns the first difference (unsigned
// 16-bit code units subtracted).
// b's cursor steps past a consumed run, so equal texts compare as 0 and a longer than b gives 1
// (the original re-read the run and compared equal texts as -1). b's end test compares b's
// cursor with a's sentinel; the walk also stops at b's own sentinel (same result as reaching
// the end).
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
        bText = nullptr;
        bLen = 0;
        for (;;)
        {
            while (aText == nullptr && aCur != aSentinel)
            {
                CRDLNode* const node = aCur->Node;
                CTextNode* const asText = node->operator CTextNode*();
                CTextPtrNode* const asPtr = node->operator CTextPtrNode*();
                if (asText != nullptr)
                {
                    aLen = (int)asText->GetText().size();
                    if (aLen != 0)
                    {
                        aText = asText->GetText().c_str();
                    }
                }
                else if (asPtr != nullptr)
                {
                    aLen = asPtr->GetTextLength();
                    aText = asPtr->GetText();
                }
                aCur = aCur->Next;
            }

            if (bText == nullptr)
            {
                for (;;)
                {
                    if (bCur == aSentinel || bCur == bSentinel)
                    {
                        return aText != nullptr ? 1 : 0;
                    }
                    CRDLNode* const node = bCur->Node;
                    CTextNode* const asText = node->operator CTextNode*();
                    CTextPtrNode* const asPtr = node->operator CTextPtrNode*();
                    if (asText != nullptr)
                    {
                        bLen = (int)asText->GetText().size();
                        if (bLen != 0)
                        {
                            bText = asText->GetText().c_str();
                            break; // cursor stays on this node
                        }
                    }
                    else if (asPtr != nullptr)
                    {
                        bText = asPtr->GetText();
                        bLen = asPtr->GetTextLength();
                        if (bText == nullptr)
                        {
                            return aText != nullptr ? 1 : 0;
                        }
                        break; // cursor stays on this node
                    }
                    bCur = bCur->Next;
                }
            }

            if (aText == nullptr)
            {
                return -1;
            }

            bool aExhausted = true;
            while (aLen > 0)
            {
                if (bLen <= 0)
                {
                    aExhausted = false; // A still has characters
                    break;
                }
                unsigned int charA = 0;
                unsigned int charB = 0;
                if (caseSensitive)
                {
                    charA = (unsigned short)*aText;
                    charB = (unsigned short)*bText;
                }
                else
                {
                    charA = (unsigned short)towlower(*aText);
                    charB = (unsigned short)towlower(*bText);
                }
                const int diff = (int)charA - (int)charB;
                if (diff != 0)
                {
                    return diff;
                }
                ++aText;
                ++bText;
                --aLen;
                --bLen;
            }
            if (aExhausted)
            {
                aText = nullptr;
                aLen = 0;
            }

            if (bLen > 0)
            {
                continue; // B keeps its run
            }
            // The cursor steps past the consumed run.
            bCur = bCur->Next;
            break; // B's run is dropped
        }
    }
}

// ============================================================================
// StyleCollection -- static style registry.
// ============================================================================

std::map<unsigned short, StyleCollection::Style> StyleCollection::s_Styles;

// Helpers local to this file.
namespace
{
    // The erase-everything loop of SetStyle(id, rdl) and Style::ResetToAttributes. The
    // sentinel stays.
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

// Decomp-only: rdl's first node is read after the erase loop, so passing the entry itself
// (SetStyle(id, GetStyle(id))) leaves the entry empty. The original read it before the loop
// and walked freed nodes.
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

// A lookup, not operator[]: a miss inserts nothing and returns a function-local static
// empty list.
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

// Retail: 0x062a8920
void __cdecl StyleCollection::RemoveStyle(unsigned short)
{
    // Never removes a style.
}

// ============================================================================
// RenderDisplayList -- linked list of CRDLNode pointers.
// ============================================================================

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

// Creates a separate list and clones each node in source order.
// Retail: 0x06325be0
RenderDisplayList::RenderDisplayList(const RenderDisplayList& other)
{
    m_Allocator = other.m_Allocator;
    RdlListNode* const sentinel = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    m_NodeList = sentinel;
    m_Count = 0;

    // Append in order (sentinel->Prev is the tail).
    RdlListNode* const otherSentinel = other.m_NodeList;
    for (RdlListNode* otherCur = otherSentinel->Next; otherCur != otherSentinel; otherCur = otherCur->Next)
    {
        CRDLNode* srcNode = otherCur->Node;

        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* tail = sentinel->Prev;
        if (tail == nullptr) tail = newEntry;   // degenerate-head fixup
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
    // m_Allocator is not touched.
    RdlListNode* const sentinel = m_NodeList;
    RdlListNode* cur = sentinel->Next;
    while (cur != sentinel)
    {
        RdlListNode* const next = cur->Next;
        RdlListNode* const prev = cur->Prev;
        prev->Next = next;
        next->Prev = prev;
        if (cur->Node != nullptr)
        {
            delete cur->Node;
            cur->Node = nullptr;
        }
        free(cur);
        --m_Count;
        cur = next;
    }
    free(sentinel);
    m_NodeList = nullptr;
    m_Count = 0;
}

// Reuses existing list links where possible, cloning each replacement before deleting the old node.
// Retail: 0x06325cb0
RenderDisplayList& RenderDisplayList::operator=(const RenderDisplayList& other)
{
    // m_Allocator is not touched (only the copy constructor copies it).
    //
    // Step 1 deletes the old node and clones other's node into the slot, so the two lists never
    // share CRDLNode objects. The original copied the pointer, a double delete once both lists
    // were gone.
    if (this == &other)
    {
        return *this;
    }

    RdlListNode* const sentinel = m_NodeList;
    RdlListNode* const otherSentinel = other.m_NodeList;
    RdlListNode* cur = sentinel->Next;
    RdlListNode* otherCur = otherSentinel->Next;

    // 1. Common prefix.
    while (cur != sentinel && otherCur != otherSentinel)
    {
        CRDLNode* const old = cur->Node;
        CRDLNode* const src = otherCur->Node;
        cur->Node = (src != nullptr) ? src->Clone() : nullptr;
        delete old;
        cur = cur->Next;
        otherCur = otherCur->Next;
    }

    // 2. Erase this list's surplus.
    while (cur != sentinel)
    {
        RdlListNode* const next = cur->Next;
        RdlListNode* const prev = cur->Prev;
        prev->Next = next;
        next->Prev = prev;
        if (cur->Node != nullptr)
        {
            delete cur->Node;
            cur->Node = nullptr;
        }
        free(cur);
        --m_Count;
        cur = next;
    }

    // 3. Clone other's remainder onto the tail (insert before the sentinel).
    while (otherCur != otherSentinel)
    {
        RdlListNode* const newEntry = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
        RdlListNode* tail = sentinel->Prev;
        if (tail == nullptr)
        {
            tail = newEntry; // degenerate-head fixup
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

// Measures the range of pen positions after each node. Depth is the largest ascent.
// Retail: 0x06329d30
void RenderDisplayList::GetDimensions(CTextRenderContext& ctx, float& outWidth,
                                        float& outHeight, float& outDepth)
{
    // nodeSize starts with Ascent holding the PosV that PushState saves. Only Ascent is
    // read.
    VisualSize nodeSize;
    nodeSize.Width = (int)ctx.GetCurrentAttributes().Packed;
    nodeSize.Height = 0; // never read
    nodeSize.Ascent = ctx.GetPosV();
    nodeSize.Descent = ctx.GetPosH();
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

        // A node whose GetVisualSize writes nothing (CRDLRefNode) leaves the previous Ascent in
        // place.
        node->GetVisualSize(ctx, nodeSize);
        node->Execute(ctx, false);

        // PosH stays on the x87 stack (an exact double); PosV is stored to a float. The raw pen
        // fields, no origin.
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

// Retail: 0x062a8920
void RenderDisplayList::Optimize()
{
    // Does nothing.
}

// The sum of every node's GetElementSize -- not the node count.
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

// Executes preceding nodes without drawing. An index past the end returns the final pen position.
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
