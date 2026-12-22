// CUITable: a table with an optional text window per cell. The mouse can move the edges of rows and
// columns and select a row. The pages of the game use CUIFastTable.
//
// Retail: freelancer.exe, class UITable.

#pragma once

#include "UIFastTable.h"
#include "Common/ColorRGBA8.h"
#include "Interface/Win3D.h"

#include <windows.h>

#include <vector>

class CBaseRichTextWin;

struct UITableRow
{
    UITableRow(bool hoverable, bool selectable)
        : Hoverable(hoverable)
        , Selectable(selectable)
    {
    }

    bool Hoverable;
    bool Selectable; // needs Hoverable too
};

// The cell of (row, column) has the index columns * row + column. Row edges go down from 0, column
// edges to the right from 0.
class CUITable : public CWin3D
{
public:
    CUITable();
    ~CUITable() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // x stays between the neighbouring edges. False for edge 0 and an unknown edge.
    bool SetColumnEdge(unsigned index, float x);
    // As SetColumnEdge.
    bool SetRowEdge(unsigned index, float y);
    // Places the cells of the given rows and columns. A count of 0 means all to the end.
    void Layout(unsigned rowStart, unsigned rowCount, unsigned colStart, unsigned colCount);

private:
    float m_Width;
    float m_Height;
    std::vector<CBaseRichTextWin*> m_Cells;
    std::vector<float> m_RowEdges;
    std::vector<float> m_ColumnEdges;
    std::vector<UITableRow> m_Rows;
    bool m_Selected;
    unsigned m_SelectedRow;
    bool m_Hovered;
    unsigned m_HoveredRow;
    ColorRGBA8 m_FrameRGBA;
    ColorRGBA8 m_SelectedRGBA;
    ColorRGBA8 m_HoveredRGBA;
    float m_GrabDistance;
    bool m_ColumnsResizable;
    bool m_RowsResizable;
    Transform m_InverseTransform;           // inverse of Placement
    HCURSOR m_RowResizeCursor;
    HCURSOR m_ColumnResizeCursor;
    HCURSOR m_DefaultCursor;                // the cursor when the table was constructed
    bool m_DragArmed;
    bool m_Dragging;
    bool m_DragColumn;
    unsigned m_DragEdge;
    float m_DragOffset;

private:
    // The point of the table's plane under the ray, in the table's coordinates.
    Vector RayToLocal(Vector const* ray) const;
    void DrawRowQuad(ColorRGBA8 const& colour, unsigned row) const;

    CUITable(CUITable const&) = delete;
    CUITable& operator=(CUITable const&) = delete;
};
