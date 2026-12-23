// CUIFastTable: a table with text in its cells, drawn as one text surface. The mouse can move the
// edges of rows and columns and select a row. CUIScrollTable adds a scroll bar.
//
// Retail: freelancer.exe, Client\Interface\UIFastTable.cpp.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"

#include "X86Math/X86Math.h"

#include <vector>

class CUIScroll;

// The base of the row payloads. Starts with one reference.
//
// Retail: freelancer.exe, class UIFastTable::RefCounter
class CUIFastTableRefCounter
{
public:
    CUIFastTableRefCounter()
        : m_RefCount(1)
    {
    }

    virtual ~CUIFastTableRefCounter();

    void AddRef()
    {
        ++m_RefCount;
    }

    // Deletes the object with the last reference and returns the number that is left.
    unsigned Release();

private:
    unsigned m_RefCount;

    CUIFastTableRefCounter(CUIFastTableRefCounter const&) = delete;
    CUIFastTableRefCounter& operator=(CUIFastTableRefCounter const&) = delete;
};

// A counted pointer to a payload.
class UIFastTableRefPtr
{
public:
    UIFastTableRefPtr()
        : Object(nullptr)
    {
    }

    UIFastTableRefPtr(UIFastTableRefPtr const& other);

    ~UIFastTableRefPtr();

    // The old object is released first: assigning a pointer to itself deletes the object when this
    // was its last reference.
    UIFastTableRefPtr& operator=(UIFastTableRefPtr const& other);

    // Adds a reference, unless raw is already held. Returns raw.
    CUIFastTableRefCounter* Assign(CUIFastTableRefCounter* raw);

    void Reset();

    CUIFastTableRefCounter* Object;
};

struct UIFastTableCell
{
    UIFastTableCell()
        : SpanToEnd(false)
    {
    }

    RenderDisplayList Source;   // the text of the cell
    RenderDisplayList Laid;     // the text placed in the cell, made by Relayout
    bool SpanToEnd;   // the text can go on to the right edge of the table
};

struct UIFastTableRow
{
    UIFastTableRow()
        : Hoverable(true)
        , Selectable(true)
        , RowLine(true)
        , GroupID(0)
    {
    }

    // GroupID is not copied: a row that a resize adds or moves to other memory gets group 0.
    UIFastTableRow(UIFastTableRow const& other)
        : Hoverable(other.Hoverable)
        , Selectable(other.Selectable)
        , RowLine(other.RowLine)
        , GroupID(0)
        , Payload(other.Payload)
    {
    }

    bool Hoverable;
    bool Selectable; // needs Hoverable too
    bool RowLine;    // line above the row
    unsigned GroupID;          // adjacent rows of one group are outlined together, 0 = none
    UIFastTableRefPtr Payload;
};

struct RegKeyStack;

// Row edges go down from 0, column edges to the right from 0.
//
// retail: FTableEdges
struct UIFastTableEdges
{
    // Values "Columns" and "Rows" of the top key. An empty vector is not stored.
    bool SaveToRegistry(RegKeyStack* stack) const;
    // A value that is missing or not REG_BINARY leaves its vector unchanged. Always returns true.
    bool LoadFromRegistry(RegKeyStack* stack);
    // keyName is a key under the registry key of the game. False when it cannot be opened.
    bool SaveToKey(char const* keyName) const;
    bool LoadFromKey(char const* keyName);

    std::vector<float> Rows;
    std::vector<float> Cols;
};

struct UIFastTableTip
{
    UIFastTableTip();

    UIFastTableTip(UIFastTableTip const& other);

    ToolTipHoverInfo Info;

private:
    UIFastTableTip& operator=(UIFastTableTip const&) = delete;
};

// CUIFastTable::m_TipMode: what has a tool tip of its own.
enum UITableTipMode
{
    TABLE_TIP_SINGLE = 0,   // the table
    TABLE_TIP_COLUMN = 1,
    TABLE_TIP_ROW = 2,
    TABLE_TIP_CELL = 3
};

// Relayout puts the text of all cells into m_LayoutList. The cell of (row, column) has the index
// columns * row + column.
class CUIFastTable : public CBaseRichTextWin
{
public:
    // extra of WIN_MSG_PRESS: row << PRESS_ROW_SHIFT | column.
    static constexpr unsigned PRESS_ROW_SHIFT = 16;
    static constexpr unsigned PRESS_COLUMN_MASK = 0xffff;
    static constexpr unsigned PRESS_ROW_MASK = 0xffff0000;

    CUIFastTable();
    ~CUIFastTable() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    // data is a UIPayloadTable*.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseLeave(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool Relayout() override;
    // Null when the rows, columns or cells have their own tool tips.
    ToolTipHoverInfo* GetToolTipHoverInfo() override;

    void SetDrawColumnLines(bool draw);
    void SetBorders(bool left, bool right, bool top, bool bottom);
    // The lines between the columns start below the header, and only rows below it change the
    // column widths. rows must be less than the number of rows.
    void SetHeaderRows(unsigned rows);
    void SetRowHighlights(bool quads);
    bool ClearCell(unsigned row, unsigned column);
    bool GetCell(unsigned row, unsigned column, UIFastTableCell** outCell);
    // Replaces the text of a cell by content in a style and an alignment, followed by endImage.
    void SetCellText(unsigned row, unsigned column, unsigned short styleID, TextJustify justify,
                     RenderDisplayList const& content,
                     CTextRenderContext::CTextImage* endImage = nullptr);
    // Removes texts and payloads. The mouse cannot select the rows any more.
    void ClearRowsFrom(unsigned firstRow);
    // Call it after a change of the cell's text.
    void InvalidateCell(unsigned row, unsigned column);
    void SetCellSpanToEnd(unsigned row, unsigned column, bool span);
    // x stays between the neighbouring edges. False for edge 0 and an unknown edge.
    bool SetColumnEdge(unsigned index, float x);
    // As SetColumnEdge.
    bool SetRowEdge(unsigned index, float y);
    // Null for an unknown row.
    UIFastTableRow* GetRow(unsigned row);
    void GetEdges(UIFastTableEdges* out);
    // Has no effect when the numbers of rows or columns or the first column edge differ.
    void SetEdges(UIFastTableEdges const* in);
    // The edges that StoreEdges has written to the registry. Without them the columns get
    // defaultColumns, an array of columnCount edges.
    void RestoreEdges(char const* keyName, float const* defaultColumns, unsigned columnCount);
    void StoreEdges(char const* keyName);
    void ClearSelection();
    bool SelectRow(unsigned row);
    bool GetSelectedRow(unsigned* outRow);
    void SetFrameColor(ColorRGBA8 const& colour);
    // Has no effect when the current distance is negative.
    void SetGrabDistance(float distance);
    void SetResizable(bool rows, bool columns);
    void SetCellMargins(int x, int y);
    void SetLayoutFlag(bool flag);
    // Deletes all tool tips.
    void SetTipMode(UITableTipMode mode);
    // Null in the other modes.
    ToolTipHoverInfo* GetRowTip(unsigned row);
    // Null in the other modes.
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
    // The point of the table's plane under the ray, in the table's coordinates.
    Vector RayToLocal(Vector const* ray) const;
    void DrawRowQuad(ColorRGBA8 const& colour, unsigned row) const;

private:
    // Pixel positions of the edges, all but the first relative to the first.
    void ProjectColumnEdges(float const* projection, int viewX, int viewW,
                            std::vector<int>& outPixels) const;
    void ProjectRowEdges(float const* projection, int viewY, int viewH,
                         std::vector<int>& outPixels) const;
    void LayoutCell(UIFastTableCell& cell, RECT const& rect);

    void FollowDraggedEdge();
    void FeedHoverToolTip();
    // Prepares a drag when the mouse is near an edge of the hovered column or row. True then.
    bool ArmColumnDrag(float x, float left, float right);
    bool ArmRowDrag(float y, float top, float bottom);
    void ArmDrag(bool column, unsigned edge, float offset);

    void DrawBorder() const;
    void DrawGridLines() const;
    void OutlineHoveredRows() const;

    CUIFastTable(CUIFastTable const&) = delete;
    CUIFastTable& operator=(CUIFastTable const&) = delete;
};

// firstItem is the item for the first row below the fixed ones. Called when the scroll bar moves,
// and once by SetCallback.
typedef void (*UIScrollTableCallback)(void* context, int firstItem, unsigned visibleRows);

class CUIScrollTable : public CUIFastTable
{
public:
    CUIScrollTable();
    ~CUIScrollTable() override;

    bool Create(CWin3D* newParent, void* data) override;
    bool ProcessMessage(unsigned msg, unsigned scrollBar, unsigned extra) override;

    // The first fixedRows rows do not scroll. The scroll bar is hidden when all items fit.
    void SetItemCount(unsigned itemCount, unsigned fixedRows);
    int GetFirstItem();
    void SetCallback(UIScrollTableCallback callback, void* context);
    // Space between the table and the scroll bar.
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
