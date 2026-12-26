// CUIFastTable: a table with text in its cells, drawn as one text surface. The mouse can move the
// edges of rows and columns and select a row. CUIScrollTable adds a scroll bar.
//
// Retail: freelancer.exe, Client\Interface\UIFastTable.cpp.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/ToolTipHoverInfo.h"

#include "X86Math/X86Math.h"

#include <memory>
#include <vector>

class CUIScroll;

// The base of the row payloads: what the owner of a table keeps for each row.
//
// Retail: freelancer.exe, class UIFastTable::RefCounter
struct UIFastTableRowData
{
    virtual ~UIFastTableRowData() = default;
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
    UIFastTableRow(const UIFastTableRow& other)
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
    std::shared_ptr<UIFastTableRowData> Payload;
};

struct RegKeyStack;

// Row edges go down from 0, column edges to the right from 0.
//
// retail: FTableEdges
struct UIFastTableEdges
{
    // Values "Columns" and "Rows" of the top key. An empty vector is not stored.
    bool SaveToRegistry(const RegKeyStack* stack) const;
    // A value that is missing or not REG_BINARY leaves its vector unchanged. Always returns true.
    bool LoadFromRegistry(const RegKeyStack* stack);
    // keyName is a key under the registry key of the game. False when it cannot be opened.
    bool SaveToKey(const char* keyName) const;
    bool LoadFromKey(const char* keyName);

    std::vector<float> Rows;
    std::vector<float> Cols;
};

struct UIFastTableTip
{
    UIFastTableTip();

    UIFastTableTip(const UIFastTableTip& other);

    ToolTipHoverInfo Info;

private:
    UIFastTableTip& operator=(const UIFastTableTip&) = delete;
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

    bool HitTest(const Vector* ray) override;
    void SetPosition(const Vector* newPosition) override;
    void SetTransform(const Transform* newXform) override;
    // data is a UIPayloadTable*.
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseLeave(const Vector* ray) override;
    bool MouseEvent(const Win3DMouseEvent* event) override;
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
                     const RenderDisplayList& content,
                     const CTextRenderContext::CTextImage* endImage = nullptr);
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
    void SetEdges(const UIFastTableEdges* in);
    // The edges that StoreEdges has written to the registry. Without them the columns get
    // defaultColumns, an array of columnCount edges.
    void RestoreEdges(const char* keyName, const float* defaultColumns, unsigned columnCount);
    void StoreEdges(const char* keyName);
    void ClearSelection();
    bool SelectRow(unsigned row);
    bool GetSelectedRow(unsigned* outRow);
    void SetFrameColor(const ColorRGBA8& colour);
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

    const std::vector<float>& GetRowEdges() const { return m_RowEdges; }
    const std::vector<float>& GetColEdges() const { return m_ColEdges; }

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
    Vector RayToLocal(const Vector* ray) const;
    void DrawRowQuad(const ColorRGBA8& colour, unsigned row) const;
    // The corners of the area from firstRow to lastRow.
    void DrawRowCorners(unsigned firstRow, unsigned lastRow) const;

private:
    // Pixel positions of the edges, all but the first relative to the first.
    void ProjectColumnEdges(const float* projection, int viewX, int viewW,
                            std::vector<int>& outPixels) const;
    void ProjectRowEdges(const float* projection, int viewY, int viewH,
                         std::vector<int>& outPixels) const;
    void LayoutCell(UIFastTableCell& cell, const RECT& rect);

    void FollowDraggedEdge();
    void FeedHoverToolTip();
    // Prepares a drag when the mouse is near an edge of the hovered column or row. True then.
    bool ArmColumnDrag(float x, float left, float right);
    bool ArmRowDrag(float y, float top, float bottom);
    void ArmDrag(bool column, unsigned edge, float offset);

    void DrawBorder() const;
    void DrawGridLines() const;
    void OutlineHoveredRows() const;

    CUIFastTable(const CUIFastTable&) = delete;
    CUIFastTable& operator=(const CUIFastTable&) = delete;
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
    int GetFirstItem() const;
    void SetCallback(UIScrollTableCallback callback, void* context);
    // Space between the table and the scroll bar.
    void SetScrollBarGap(float gap);

private:
    UIScrollTableCallback m_Callback;
    unsigned m_FixedRows;
    void* m_CallbackContext;
    CUIScroll* m_ScrollBar;

private:
    CUIScrollTable(const CUIScrollTable&) = delete;
    CUIScrollTable& operator=(const CUIScrollTable&) = delete;
};
