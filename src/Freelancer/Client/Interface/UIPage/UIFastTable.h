// CUIFastTable and CUIScrollTable: a grid laid out on one rich-text surface, with draggable row
// and column edges, selectable and hoverable rows, and keyed tool tips; the scroll variant adds
// a scroll bar.
//
// Retail: freelancer.exe, Client\Interface\UIFastTable.cpp.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"

#include "X86Math/X86Math.h"

#include <vector>

class CUIScroll;

// A reference count with a virtual destructor, the base of the objects rows hold through
// UIFastTableRefPtr.
// Retail: freelancer.exe, class UIFastTable::RefCounter
class CUIFastTableRefCounter
{
public:
    CUIFastTableRefCounter()
        : m_RefCount(1)
    {
    }

    virtual ~CUIFastTableRefCounter();

    // Called on every pointer copy.
    void AddRef()
    {
        ++m_RefCount;
    }

    // If the count is non-zero decrement it; if it is then zero, set it
    // back to 1, delete this and return 0, else return the count.
    unsigned Release();

private:
    unsigned m_RefCount;

    CUIFastTableRefCounter(CUIFastTableRefCounter const&) = delete;
    CUIFastTableRefCounter& operator=(CUIFastTableRefCounter const&) = delete;
};

// The one-pointer handle rows keep to a CUIFastTableRefCounter.
class UIFastTableRefPtr
{
public:
    UIFastTableRefPtr()
        : Object(nullptr)
    {
    }

    // Copy the pointer and AddRef it.
    UIFastTableRefPtr(UIFastTableRefPtr const& other);

    // Reset().
    ~UIFastTableRefPtr();

    // Release the held object first (pointer = 0), then take other's pointer and AddRef it. No
    // self-assignment test: assigning a pointer to itself while it holds the last reference
    // deletes the object first.
    UIFastTableRefPtr& operator=(UIFastTableRefPtr const& other);

    // Nothing when raw is already held; otherwise the held object
    // released, raw taken and AddRef'd when not null. Returns the held pointer.
    CUIFastTableRefCounter* Assign(CUIFastTableRefCounter* raw);

    // Held object -> Release(), pointer = 0.
    void Reset();

    CUIFastTableRefCounter* Object;
};

// One element of CUIFastTable::m_Cells (rows * columns, index columns * row + column), with the
// implicit copy, assignment and destruction.
struct UIFastTableCell
{
    // Create's prototype cell.
    UIFastTableCell()
        : SpanToEnd(false)
    {
    }

    RenderDisplayList Source;   // what the owner puts in the cell (GetCell / ClearCell)
    RenderDisplayList Laid;     // Relayout's output: a CClipNode, then the laid text
    bool SpanToEnd;   // SetCellSpanToEnd; Relayout clips to the last column edge
};

// One element of CUIFastTable::m_Rows, one per row.
struct UIFastTableRow
{
    // Create's prototype row.
    UIFastTableRow()
        : Hoverable(true)
        , Selectable(true)
        , RowLine(true)
        , GroupID(0)
    {
    }

    // The three flags and the handle are copied; GroupID is set to 0. So every row a resize
    // adds, and every row a reallocation moves, starts with GroupID 0.
    UIFastTableRow(UIFastTableRow const& other)
        : Hoverable(other.Hoverable)
        , Selectable(other.Selectable)
        , RowLine(other.RowLine)
        , GroupID(0)
        , Payload(other.Payload)
    {
    }

    bool Hoverable;  // Update hovers only rows with this set
    bool Selectable; // selection needs this and Hoverable
    bool RowLine;    // Draw's row separator above this row (with m_DrawRowLines)
    unsigned GroupID;          // Draw outlines the hovered row's run of equal ids
    UIFastTableRefPtr Payload;
};

struct RegKeyStack;

// What GetEdges fills and SetEdges reads: the row and the column edges.
// retail: FTableEdges
struct UIFastTableEdges
{
    // The column edges as REG_BINARY "Columns" and the row edges as
    // "Rows" under stack's top key (either skipped when its vector is empty). Always true.
    bool SaveToRegistry(RegKeyStack* stack) const;
    // Read both values back when the second query returns the size the
    // first one reported (a failed query counts as size -1 both times); each vector is emptied,
    // resized to size / 4 and filled; size -1 leaves that vector unchanged (the original resizes
    // it to 0x3fffffff floats). Always true.
    bool LoadFromRegistry(RegKeyStack* stack);
    // Both under the key keyName of the game's registry key (HKEY_CURRENT_USER); false when it
    // cannot be created or opened.
    bool SaveToKey(char const* keyName) const;
    bool LoadFromKey(char const* keyName);

    std::vector<float> Rows;
    std::vector<float> Cols;
};

// One element of CUIFastTable::m_Tips: a ToolTipHoverInfo with the copy and teardown the vector
// instantiation gives it.
struct UIFastTableTip
{
    // SetTipMode's prototype: ToolTipHoverInfo::Reset.
    UIFastTableTip();

    // The copy has its own caption.
    UIFastTableTip(UIFastTableTip const& other);

    ToolTipHoverInfo Info;

private:
    // UIFastTable only ever erases the whole vector and grows it from empty (SetTipMode), so
    // elements never shift and need no assignment.
    UIFastTableTip& operator=(UIFastTableTip const&) = delete;
};

// CUIFastTable::m_TipMode (SetTipMode): what one tooltip record belongs to.
enum UITableTipMode
{
    TABLE_TIP_SINGLE = 0,   // the one m_HoverInfo of the control
    TABLE_TIP_COLUMN = 1,   // one record per column
    TABLE_TIP_ROW = 2,      // one per row
    TABLE_TIP_CELL = 3      // one per cell
};

// One rich-text surface laid out as a grid: every cell keeps a source RenderDisplayList, and
// Relayout lays each cell's list into the cell's pixel rectangle and chains all of them into
// m_LayoutList. CUITable is the older sibling built from one CBaseRichTextWin per cell.
class CUIFastTable : public CBaseRichTextWin
{
public:
    // The cell of a WIN_MSG_PRESS to the parent: (row << PRESS_ROW_SHIFT) | column.
    static constexpr unsigned PRESS_ROW_SHIFT = 16;
    static constexpr unsigned PRESS_COLUMN_MASK = 0xffff;
    static constexpr unsigned PRESS_ROW_MASK = 0xffff0000;

    CUIFastTable();
    ~CUIFastTable() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    // data points to a UIPayloadTable with the dimensions and row and column counts.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool Relayout() override;
    // &m_HoverInfo in TABLE_TIP_SINGLE mode, else null.
    ToolTipHoverInfo* GetToolTipHoverInfo() override;

    void SetDrawColumnLines(bool draw);
    // m_BorderLeft, m_BorderRight, m_BorderTop and m_BorderBottom.
    void SetBorders(bool left, bool right, bool top, bool bottom);
    // m_HeaderRows = rows when rows < row count.
    void SetHeaderRows(unsigned rows);
    void SetRowHighlights(bool quads);
    // Empty the cell's source list and dirty the layout.
    bool ClearCell(unsigned row, unsigned column);
    bool GetCell(unsigned row, unsigned column, UIFastTableCell** outCell);
    // Dirty the layout when (row, column) is inside the grid.
    void InvalidateCell(unsigned row, unsigned column);
    // The cell's SpanToEnd.
    void SetCellSpanToEnd(unsigned row, unsigned column, bool span);
    // Move column edge index (1..count-1) to x, clamped between its
    // neighbours; false for edge 0 or an index out of range.
    bool SetColumnEdge(unsigned index, float x);
    // The same for row edge index and y.
    bool SetRowEdge(unsigned index, float y);
    // &m_Rows[row], or null out of range.
    UIFastTableRow* GetRow(unsigned row);
    void GetEdges(UIFastTableEdges* out);
    // FDUMP notice and no change when the shape or the first column
    // edge differs.
    void SetEdges(UIFastTableEdges const* in);
    void ClearSelection();
    bool SelectRow(unsigned row);
    bool GetSelectedRow(unsigned* outRow);
    void SetFrameColor(ColorRGBA8 const& colour);
    // Only while the current distance is not negative.
    void SetGrabDistance(float distance);
    // m_RowsResizable = rows, m_ColumnsResizable = columns.
    void SetResizable(bool rows, bool columns);
    void SetCellMargins(int x, int y);
    void SetLayoutFlag(bool flag);
    // A UITableTipMode: TABLE_TIP_SINGLE (the base record), TABLE_TIP_COLUMN, TABLE_TIP_ROW or
    // TABLE_TIP_CELL.
    void SetTipMode(UITableTipMode mode);
    // TABLE_TIP_ROW only.
    ToolTipHoverInfo* GetRowTip(unsigned row);
    // TABLE_TIP_CELL only.
    ToolTipHoverInfo* GetCellTip(unsigned row, unsigned column);

    std::vector<float> const& GetRowEdges() const { return m_RowEdges; }
    std::vector<float> const& GetColEdges() const { return m_ColEdges; }

private:
    float m_Width;
    float m_Height;
    std::vector<UIFastTableCell> m_Cells;

protected:
    std::vector<float> m_RowEdges;

private:
    std::vector<float> m_ColEdges;
    std::vector<UIFastTableRow> m_Rows;
    bool m_Selected;
    unsigned m_SelectedRow;
    unsigned m_HoverColumn;
    unsigned m_HoverRow;
    bool m_Hovered;
    unsigned m_HoveredRow;
    ColorRGBA8 m_FrameRGBA;
    ColorRGBA8 m_SelectedRGBA;
    ColorRGBA8 m_HoveredRGBA;
    float m_GrabDistance;
    bool m_ColumnsResizable;
    bool m_RowsResizable;
    Transform m_InverseTransform;
    bool m_DragArmed;
    bool m_Dragging;
    bool m_DragColumn;
    unsigned m_DragEdge;
    float m_DragOffset;
    bool m_LayoutFlag;
    bool m_DrawRowLines;
    bool m_DrawColumnLines;
    bool m_DrawBorder;
    bool m_BorderTop;
    bool m_BorderBottom;
    bool m_BorderLeft;
    bool m_BorderRight;
    bool m_RowHighlights;
    unsigned m_HeaderRows;
    UITableTipMode m_TipMode;
    std::vector<UIFastTableTip> m_Tips;
    int m_CellMarginX;
    int m_CellMarginY;

protected:
    // The mouse ray scaled onto the table's z plane, then into table space through
    // m_InverseTransform.
    Vector RayToLocal(Vector const* ray) const;
    // Draw's row highlight quad.
    void DrawRowQuad(ColorRGBA8 const& colour, unsigned row) const;

private:
    // The pixel position of every column (row) edge from the projection matrix and the
    // viewport: the first in the viewport, the others relative to it.
    void ProjectColumnEdges(float const* projection, int viewX, int viewW,
                            std::vector<int>& outPixels) const;
    void ProjectRowEdges(float const* projection, int viewY, int viewH,
                         std::vector<int>& outPixels) const;
    // Lay one cell's text into its pixel rectangle.
    void LayoutCell(UIFastTableCell& cell, RECT const& rect);

    // While an edge is dragged, it follows the mouse with the grab offset kept.
    void FollowDraggedEdge();
    // The tooltip of the hovered column, row or cell; none when nothing is hovered.
    void FeedHoverToolTip();
    // With the mouse within m_GrabDistance of an edge of the hovered column (row), that edge is
    // ready to be dragged; true then.
    bool ArmColumnDrag(float x, float left, float right);
    bool ArmRowDrag(float y, float top, float bottom);
    void ArmDrag(bool column, unsigned edge, float offset);

    void DrawBorder() const;
    void DrawGridLines() const;
    // The hovered row, together with the neighbouring rows of the same non-zero group, outlined
    // in the pulsing amber.
    void OutlineHoveredRows() const;

    CUIFastTable(CUIFastTable const&) = delete;
    CUIFastTable& operator=(CUIFastTable const&) = delete;
};

// CUIScrollTable's m_Callback: called with the context, the scrollbar value truncated to int and
// the visible row count (rows - fixed rows) whenever the scrollbar moves and once when it is
// installed.
typedef void (*UIScrollTableCallback)(void* context, int firstItem, unsigned visibleRows);

class CUIScrollTable : public CUIFastTable
{
public:
    CUIScrollTable();
    // Nothing of its own.
    ~CUIScrollTable() override;

    bool Create(CWin3D* newParent, void* data) override;
    bool ProcessMessage(unsigned msg, unsigned scrollBar, unsigned param3) override;

    // The scrollbar's range for itemCount items with fixedRows rows
    // not scrolled; hidden (value 0) when everything fits.
    void SetItemCount(unsigned itemCount, unsigned fixedRows);
    // The scrollbar value truncated to int.
    int GetFirstItem();
    // Install the callback and call it once when it is not null.
    void SetCallback(UIScrollTableCallback callback, void* context);
    // m_ScrollBarGap = gap, then re-place the scrollbar beside the table.
    void SetScrollBarGap(float gap);

private:
    UIScrollTableCallback m_Callback;
    unsigned m_FixedRows;
    void* m_CallbackContext;
    CUIScroll* m_ScrollBar;

private:
    CUIScrollTable(CUIScrollTable const&) = delete;
    CUIScrollTable& operator=(CUIScrollTable const&) = delete;
};
