// CUIFastTable and CUIScrollTable.
//
// Retail: freelancer.exe, Client\Interface\UIFastTable.cpp.

#include "UIFastTable.h"

#include "Common/Fonts/FontString.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Mouse.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/RegKeyStack.h"
#include "UIScroll.h"
#include "UIPageDesc.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/WinFactory.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#include <algorithm>

namespace
{
    const ColorRGBA8 UI_FAST_TABLE_FRAME_RGBA = {0x00, 0xff, 0x00, 0xff};
    const ColorRGBA8 UI_FAST_TABLE_SELECTED_RGBA = {0xa0, 0x00, 0x00, 0xa0};
    const ColorRGBA8 UI_FAST_TABLE_HOVERED_RGBA = {0x80, 0x80, 0x80, 0x80};

    constexpr unsigned NO_HOVER_INDEX = 0xffffffffu;

    constexpr DWORD NO_SAVED_EDGES = (DWORD)(-1);

    void UIFastTableSetDrawStates()
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);
        DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
    }
} // namespace

CWinfactory<CUIFastTable> g_UIFastTableFactory("UIFastTable");

CWinfactory<CUIScrollTable> g_UIScrollTableFactory("UIScrollTable");

UIFastTableTip::UIFastTableTip()
{
    Info.Reset();
}

// Retail: 0x00590b40
UIFastTableTip::UIFastTableTip(const UIFastTableTip& other)
{
    Info.IDs = other.Info.IDs;
    Info.IDsAlt = other.Info.IDsAlt;
    Info.Caption.Assign(other.Info.Caption.Text, WIDE_LENGTH_TO_NUL);
    Info.Text = other.Info.Text;
    Info.AuxField = other.Info.AuxField;
    for (int axis = 0; axis < 3; ++axis)
    {
        Info.WorldPos[axis] = other.Info.WorldPos[axis];
        Info.HalfExtents[axis] = other.Info.HalfExtents[axis];
    }
    Info.Live = other.Info.Live;
}

// Retail: 0x0058c6e0
CUIFastTable::CUIFastTable()
    : m_Width(0.0f)
    , m_Height(0.0f)
    , m_Selected(false)
    , m_SelectedRow(0)
    , m_HoverColumn(NO_HOVER_INDEX)
    , m_HoverRow(NO_HOVER_INDEX)
    , m_Hovered(false)
    , m_HoveredRow(0)
    , m_FrameRGBA(UI_FAST_TABLE_FRAME_RGBA)
    , m_SelectedRGBA(UI_FAST_TABLE_SELECTED_RGBA)
    , m_HoveredRGBA(UI_FAST_TABLE_HOVERED_RGBA)
    , m_GrabDistance(0.004f)
    , m_ColumnsResizable(true)
    , m_RowsResizable(true)
    , m_DragArmed(false)
    , m_Dragging(false)
    , m_DragColumn(false)
    , m_DragEdge(0)
    , m_DragOffset(0.0f)
    , m_LayoutFlag(false)
    , m_DrawRowLines(true)
    , m_DrawColumnLines(true)
    , m_DrawBorder(true)
    , m_BorderTop(true)
    , m_BorderBottom(true)
    , m_BorderLeft(true)
    , m_BorderRight(true)
    , m_RowHighlights(true)
    , m_HeaderRows(0)
    , m_TipMode(TABLE_TIP_SINGLE)
    , m_CellMarginX(2)
    , m_CellMarginY(2)
{
    TransformSetIdentity(m_InverseTransform);
}

// Retail: 0x0058ca00
CUIFastTable::~CUIFastTable()
{
}

Vector CUIFastTable::RayToLocal(const Vector* ray) const
{
    const double scale = (double)Placement.translation.z / ray->z;
    const Vector scaled = {(float)(ray->x * scale), (float)(ray->y * scale),
                           (float)(ray->z * scale)};
    return TransformPoint(m_InverseTransform, scaled);
}

// Retail: 0x0058cb70
void CUIFastTable::SetDrawColumnLines(bool draw)
{
    m_DrawColumnLines = draw;
}

// Retail: 0x0058cb80
void CUIFastTable::SetBorders(bool left, bool right, bool top, bool bottom)
{
    m_BorderTop = top;
    m_BorderBottom = bottom;
    m_BorderLeft = left;
    m_BorderRight = right;
}

// Retail: 0x0058cbb0
void CUIFastTable::SetHeaderRows(unsigned rows)
{
    if (rows < m_RowEdges.size())
        m_HeaderRows = rows;
}

// Retail: 0x0058cbe0
void CUIFastTable::SetRowHighlights(bool quads)
{
    m_RowHighlights = quads;
}

// Retail: 0x0058cbf0
bool CUIFastTable::ClearCell(unsigned row, unsigned column)
{
    if (row >= m_RowEdges.size())
        return false;
    if (column >= m_ColEdges.size())
        return false;
    const unsigned index = (unsigned)m_ColEdges.size() * row + column;
    if (index >= m_Cells.size())
        return false;
    m_Cells[index].Source.Clear();
    MarkDirty(true, true);
    return true;
}

// Retail: 0x0058cd00
bool CUIFastTable::GetCell(unsigned row, unsigned column, UIFastTableCell** outCell)
{
    if (row >= m_RowEdges.size())
        return false;
    if (column >= m_ColEdges.size())
        return false;
    const unsigned index = (unsigned)m_ColEdges.size() * row + column;
    if (index >= m_Cells.size())
        return false;
    *outCell = &m_Cells[index];
    return true;
}

void CUIFastTable::SetCellText(unsigned row, unsigned column, unsigned short styleID,
                               TextJustify justify, const RenderDisplayList& content,
                               const CTextRenderContext::CTextImage* endImage)
{
    UIFastTableCell* cell = nullptr;
    if (!GetCell(row, column, &cell))
        return;
    cell->Source.Clear();
    cell->Source.Append(CStyleNode(styleID));
    cell->Source.Append(CJustifyNode(justify));
    cell->Source.Append(content);
    if (endImage != nullptr)
        cell->Source.Append(CImageNode(endImage));
    InvalidateCell(row, column);
}

void CUIFastTable::ClearRowsFrom(unsigned firstRow)
{
    for (unsigned row = firstRow; row < m_RowEdges.size(); ++row)
    {
        for (unsigned column = 0; column < m_ColEdges.size(); ++column)
            ClearCell(row, column);
        m_Rows[row].Payload.reset();
        m_Rows[row].Selectable = false;
        m_Rows[row].Hoverable = false;
    }
}

// Retail: 0x0058cdb0
void CUIFastTable::InvalidateCell(unsigned row, unsigned column)
{
    if (row >= m_RowEdges.size())
        return;
    if (column >= m_ColEdges.size())
        return;
    MarkDirty(true, true);
}

// Retail: 0x0058ce10
void CUIFastTable::SetCellSpanToEnd(unsigned row, unsigned column, bool span)
{
    if (row >= m_RowEdges.size())
        return;
    if (column >= m_ColEdges.size())
        return;
    const unsigned index = (unsigned)m_ColEdges.size() * row + column;
    if (index >= m_Cells.size())
        return;
    m_Cells[index].SpanToEnd = span;
}

// Retail: 0x0058ceb0
bool CUIFastTable::SetColumnEdge(unsigned index, float x)
{
    if (index == 0 || index >= m_ColEdges.size())
        return false;
    const float minGap = m_GrabDistance * 2.0f;
    const unsigned prev = index - 1;
    const float minX = m_ColEdges[prev] + minGap;
    const float next = index + 1 == m_ColEdges.size() ? m_Width : m_ColEdges[index + 1];
    const float maxX = next - minGap;
    if (x < minX)
        x = minX;
    else if (x > maxX)
        x = maxX;
    if (x == m_ColEdges[index])
        return true;

    m_ColEdges[index] = x;
    if (!m_RowEdges.empty())
        MarkDirty(true, true);
    return true;
}

// Retail: 0x0058cfb0
bool CUIFastTable::SetRowEdge(unsigned index, float y)
{
    if (index == 0 || index >= m_RowEdges.size())
        return false;
    const float minGap = m_GrabDistance * 2.0f;
    const unsigned prev = index - 1;
    const float maxY = m_RowEdges[prev] - minGap;
    // The last row ends at the bottom of the table (CB-222).
    const float next = index + 1 == m_RowEdges.size() ? -m_Height : m_RowEdges[index + 1];
    const float minY = next + minGap;
    if (y < minY)
        y = minY;
    else if (y > maxY)
        y = maxY;
    if (m_RowEdges[index] == y)
        return true;

    m_RowEdges[index] = y;
    if (!m_ColEdges.empty())
        MarkDirty(true, true);
    return true;
}

// Retail: 0x0058c370
bool UIFastTableEdges::SaveToRegistry(const RegKeyStack* stack) const
{
    const size_t colBytes = Cols.size() * sizeof(float);
    const size_t rowBytes = Rows.size() * sizeof(float);
    if (colBytes != 0)
    {
        RegSetValueExA(stack->Top(), "Columns", 0, REG_BINARY,
                       reinterpret_cast<const BYTE*>(Cols.data()), (DWORD)colBytes);
    }
    if (rowBytes == 0)
        return true;

    RegSetValueExA(stack->Top(), "Rows", 0, REG_BINARY,
                   reinterpret_cast<const BYTE*>(Rows.data()), (DWORD)rowBytes);
    return true;
}

namespace
{
    void LoadEdgeVector(const RegKeyStack* stack, const char* name, std::vector<float>& edges)
    {
        DWORD type = 0;
        DWORD size = 0;
        DWORD expected = NO_SAVED_EDGES;
        if (RegQueryValueExA(stack->Top(), name, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
            type == REG_BINARY)
            expected = size;

        std::vector<unsigned char> buffer((expected + sizeof(float) - 1) & ~(sizeof(float) - 1));
        size = expected;
        DWORD actual = NO_SAVED_EDGES;
        if (RegQueryValueExA(stack->Top(), name, nullptr, &type, buffer.data(), &size) ==
                ERROR_SUCCESS &&
            type == REG_BINARY)
            actual = size;
        if (actual != expected || expected == NO_SAVED_EDGES)
            return;

        const unsigned count = expected / sizeof(float);
        edges.clear();
        edges.resize(count, 0.0f);
        const float* const values = reinterpret_cast<const float*>(buffer.data());
        for (int index = 0; index < (int)count; ++index)
            edges[index] = values[index];
    }
} // namespace

// Retail: 0x0058c470
bool UIFastTableEdges::LoadFromRegistry(const RegKeyStack* stack)
{
    LoadEdgeVector(stack, "Columns", Cols);
    LoadEdgeVector(stack, "Rows", Rows);
    return true;
}

bool UIFastTableEdges::SaveToKey(const char* keyName) const
{
    RegKeyStack keys;
    if (keys.Create(g_FreelancerRegKey, KEY_READ | KEY_WRITE) == nullptr)
        return false;
    if (keys.Create(keyName, KEY_READ | KEY_WRITE) == nullptr)
        return false;
    return SaveToRegistry(&keys);
}

bool UIFastTableEdges::LoadFromKey(const char* keyName)
{
    RegKeyStack keys;
    if (keys.Open(g_FreelancerRegKey, KEY_READ) == nullptr)
        return false;
    if (keys.Open(keyName, KEY_READ) == nullptr)
        return false;
    return LoadFromRegistry(&keys);
}

// Retail: 0x0058d0b0
UIFastTableRow* CUIFastTable::GetRow(unsigned row)
{
    if (row >= m_RowEdges.size())
        return nullptr;
    return &m_Rows[row];
}

// Retail: 0x0058d0f0
void CUIFastTable::GetEdges(UIFastTableEdges* out)
{
    out->Cols = m_ColEdges;
    out->Rows = m_RowEdges;
}

// Retail: 0x0058d250
void CUIFastTable::SetEdges(const UIFastTableEdges* in)
{
    if (in->Cols.size() != m_ColEdges.size() || in->Rows.size() != m_RowEdges.size())
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
              "Table state does not match table.\n");
        return;
    }
    // A page file can define a table without columns.
    if (!m_ColEdges.empty() && in->Cols[0] != m_ColEdges[0])
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", __FILE__, __LINE__,
              "Table state does not match table.\n");
        return;
    }
    m_ColEdges = in->Cols;
    m_RowEdges = in->Rows;
    if (!m_RowEdges.empty() && !m_ColEdges.empty())
        MarkDirty(true, true);
}

void CUIFastTable::RestoreEdges(const char* keyName, const float* defaultColumns,
                                unsigned columnCount)
{
    UIFastTableEdges edges;
    if (!edges.LoadFromKey(keyName))
    {
        GetEdges(&edges);
        const size_t count = std::min<size_t>(edges.Cols.size(), columnCount);
        std::copy_n(defaultColumns, count, edges.Cols.begin());
    }
    SetEdges(&edges);
}

void CUIFastTable::StoreEdges(const char* keyName)
{
    UIFastTableEdges edges;
    GetEdges(&edges);
    edges.SaveToKey(keyName);
}

// Retail: 0x0058d4a0
void CUIFastTable::ClearSelection()
{
    m_Selected = false;
}

// Retail: 0x0058d4b0
bool CUIFastTable::SelectRow(unsigned row)
{
    if (row >= m_RowEdges.size())
        return false;
    const UIFastTableRow& state = m_Rows[row];
    if (!state.Selectable || !state.Hoverable)
        return false;
    const bool changed = !(m_Selected && m_SelectedRow == row);
    m_SelectedRow = row;
    m_Selected = true;
    if (m_Parent != nullptr && changed)
        m_Parent->ProcessMessage(WIN_MSG_SELECTION_CHANGED, (unsigned)reinterpret_cast<uintptr_t>(this), row);
    return true;
}

// Retail: 0x0058d540
bool CUIFastTable::GetSelectedRow(unsigned* outRow)
{
    if (!m_Selected)
        return false;
    *outRow = m_SelectedRow;
    return true;
}

// Retail: 0x0058d560
void CUIFastTable::SetFrameColor(const ColorRGBA8& colour)
{
    m_FrameRGBA = colour;
}

// Retail: 0x0058d570
void CUIFastTable::SetGrabDistance(float distance)
{
    if (m_GrabDistance >= 0.0f)
        m_GrabDistance = distance;
}

// Retail: 0x0058d590
void CUIFastTable::SetResizable(bool rows, bool columns)
{
    m_RowsResizable = rows;
    m_ColumnsResizable = columns;
}

// Retail: 0x0058d5b0
void CUIFastTable::SetCellMargins(int x, int y)
{
    m_CellMarginX = x;
    m_CellMarginY = y;
}

// Retail: 0x0058d5d0
void CUIFastTable::SetLayoutFlag(bool flag)
{
    m_LayoutFlag = flag;
}

// Each tool tip gets its own id, so that the tool tip changes when the mouse moves to another cell.
// Retail: 0x0058d5e0
void CUIFastTable::SetTipMode(UITableTipMode mode)
{
    if (mode == m_TipMode)
        return;
    m_TipMode = mode;
    m_Tips.clear();

    unsigned count = 0;
    bool resize = true;
    switch (m_TipMode)
    {
    case TABLE_TIP_COLUMN:
        count = (unsigned)m_ColEdges.size();
        break;
    case TABLE_TIP_ROW:
        count = (unsigned)m_RowEdges.size();
        break;
    case TABLE_TIP_CELL:
        count = (unsigned)m_Cells.size();
        break;
    default:
        resize = false;
        break;
    }
    if (resize)
    {
        const UIFastTableTip prototype;
        m_Tips.resize(count, prototype);
    }

    int key = (int)reinterpret_cast<intptr_t>(this) + 1;
    for (UIFastTableTip& tip : m_Tips)
    {
        tip.Info.IDs = key;
        ++key;
    }
}

// Retail: 0x0058d8f0
ToolTipHoverInfo* CUIFastTable::GetToolTipHoverInfo()
{
    if (m_TipMode == TABLE_TIP_SINGLE)
        return &m_HoverInfo;
    return nullptr;
}

// Retail: 0x0058d910
ToolTipHoverInfo* CUIFastTable::GetRowTip(unsigned row)
{
    if (m_TipMode != TABLE_TIP_ROW || row >= m_Tips.size())
        return nullptr;
    return &m_Tips[row].Info;
}

// Retail: 0x0058d960
ToolTipHoverInfo* CUIFastTable::GetCellTip(unsigned row, unsigned column)
{
    if (m_TipMode != TABLE_TIP_CELL)
        return nullptr;
    const unsigned index = (unsigned)m_ColEdges.size() * row + column;
    if (index >= m_Tips.size())
        return nullptr;
    return &m_Tips[index].Info;
}

// Retail: 0x0058d9d0
bool CUIFastTable::Relayout()
{
    const int colCount = (int)m_ColEdges.size();
    const int rowCount = (int)m_RowEdges.size();
    // The last element is the far edge.
    std::vector<int> pixRows((unsigned)(rowCount + 1));
    std::vector<int> pixCols((unsigned)(colCount + 1));

    float m[16];
    DALib::g_Pipeline->GetProjection(m);
    int viewX = 0;
    int viewY = 0;
    int viewW = 0;
    int viewH = 0;
    DALib::g_Pipeline->GetViewportRect(&viewX, &viewY, &viewW, &viewH);

    ProjectColumnEdges(m, viewX, viewW, pixCols);
    pixCols[(unsigned)colCount] = m_PixelWidth;
    pixCols[0] = 0;

    ProjectRowEdges(m, viewY, viewH, pixRows);
    pixRows[(unsigned)rowCount] = m_PixelHeight;
    pixRows[0] = 0;

    UIFastTableCell* const cellData = m_Cells.data();
    for (int row = 0; row < rowCount; ++row)
    {
        for (int column = 0; column < colCount; ++column)
        {
            UIFastTableCell& cell = cellData[row * colCount + column];

            tagRECT rect;
            rect.top = pixRows[(unsigned)row] + m_CellMarginY;
            rect.bottom = pixRows[(unsigned)(row + 1)] - m_CellMarginY;
            rect.left = pixCols[(unsigned)column] + m_CellMarginX;
            if (cell.SpanToEnd)
                rect.right = pixCols[(unsigned)colCount] - m_CellMarginX;
            else
                rect.right = pixCols[(unsigned)(column + 1)] - m_CellMarginX;
            LayoutCell(cell, rect);
        }
    }
    return true;
}

void CUIFastTable::ProjectColumnEdges(const float* projection, int viewX, int viewW,
                                      std::vector<int>& outPixels) const
{
    const int colCount = (int)m_ColEdges.size();

    for (int index = 0; index < colCount; ++index)
    {
        Vector local = {m_ColEdges[(unsigned)index], 0.0f, 0.0f};
        const Vector world = TransformPoint(Placement, local);
        const float w = (float)((double)projection[12] * world.x + projection[14] * world.z +
                                projection[13] * world.y + projection[15]);
        const double clipX = (double)projection[2] * world.z + projection[1] * world.y +
                             projection[0] * world.x + projection[3];
        if (w == 0.0f)
        {
            outPixels[(unsigned)index] =
                index > 0 ? outPixels[(unsigned)(index - 1)] : 0;
            continue;
        }
        const double ndc = clipX * (1.0 / w);
        double pixel = (1.0 - ndc) * viewW * 0.5 + viewX;
        if (index > 0)
            pixel -= outPixels[0];
        outPixels[(unsigned)index] = (int)pixel;
    }
}

void CUIFastTable::ProjectRowEdges(const float* projection, int viewY, int viewH,
                                   std::vector<int>& outPixels) const
{
    const int rowCount = (int)m_RowEdges.size();

    for (int index = 0; index < rowCount; ++index)
    {
        const Vector local = {0.0f, m_RowEdges[(unsigned)index], 0.0f};
        const Vector world = TransformPoint(Placement, local);
        const float w = (float)((double)projection[12] * world.x + projection[13] * world.y +
                                projection[14] * world.z + projection[15]);
        const double clipY = (double)projection[4] * world.x + projection[5] * world.y +
                             projection[6] * world.z + projection[7];
        if (w == 0.0f)
        {
            outPixels[(unsigned)index] =
                index > 0 ? outPixels[(unsigned)(index - 1)] : 0;
            continue;
        }
        const double ndc = clipY * (1.0 / w);
        double pixel = (ndc + 1.0) * viewH * 0.5 + viewY;
        if (index > 0)
            pixel -= outPixels[0];
        outPixels[(unsigned)index] = (int)pixel;
    }
}

void CUIFastTable::LayoutCell(UIFastTableCell& cell, const RECT& rect)
{
    cell.Laid.Clear();
    {
        CClipNode clip(rect);
        cell.Laid.Append(clip);
    }
    LayoutRichText(m_Trc, cell.Source, rect.right - rect.left, cell.Laid, rect.left,
                   rect.top, m_LayoutFlag, nullptr, true);
    {
        CRDLRefNode ref(cell.Laid);
        m_LayoutList.Append(ref);
    }
}

// Retail: 0x0058e000
bool CUIFastTable::Create(CWin3D* newParent, void* data)
{
    const bool result = CBaseRichTextWin::Create(newParent, nullptr);
    if (data != nullptr)
    {
        const UIPayloadTable* const table = static_cast<const UIPayloadTable*>(data);
        m_Width = table->Right;
        m_Height = table->Bottom;
        m_RowEdges.resize((unsigned)table->RowCount, 0.0f);
        m_ColEdges.resize((unsigned)table->ColumnCount, 0.0f);
        const UIFastTableCell cellPrototype;
        m_Cells.resize((unsigned)table->RowCount * (unsigned)table->ColumnCount, cellPrototype);
        const UIFastTableRow rowPrototype;
        m_Rows.resize((unsigned)table->RowCount, rowPrototype);
    }

    if (!m_ColEdges.empty() && !m_RowEdges.empty())
    {
        const float rowStep = m_Height / (float)m_RowEdges.size();
        const float columnStep = m_Width / (float)m_ColEdges.size();
        for (unsigned index = 0; index < m_RowEdges.size(); ++index)
            m_RowEdges[index] = -(index * rowStep);
        for (unsigned index = 0; index < m_ColEdges.size(); ++index)
            m_ColEdges[index] = index * columnStep;
    }
    SetNormSize(m_Width, m_Height);
    return result;
}

// Retail: 0x0058e470
void CUIFastTable::SetTransform(const Transform* newXform)
{
    SetOrientation(&newXform->rotation);
    SetPosition(&newXform->translation);
    InvertAffineTransform(Placement, m_InverseTransform);
    if (!m_RowEdges.empty() && !m_ColEdges.empty())
        MarkDirty(true, true);
}

// Retail: 0x0058e510
void CUIFastTable::SetPosition(const Vector* newPosition)
{
    CBaseRichTextWin::SetPosition(newPosition);
    InvertAffineTransform(Placement, m_InverseTransform);
    if (!m_RowEdges.empty() && !m_ColEdges.empty())
        MarkDirty(true, true);
}

// Near an edge the table prepares a drag instead of highlighting a row.
// Retail: 0x0058e5a0
void CUIFastTable::Update()
{
    CBaseRichTextWin::Update();

    if (Win3DGetCapture() == this && m_Dragging)
    {
        FollowDraggedEdge();
        return;
    }
    if (Win3DGetCapture() != nullptr)
        return;

    Vector ray;
    Win3DGetMouseRay(&ray);
    const Vector local = RayToLocal(&ray);
    m_HoverColumn = NO_HOVER_INDEX;
    m_HoverRow = NO_HOVER_INDEX;
    m_Hovered = false;
    m_DragArmed = false;
    m_Dragging = false;
    if (local.x < 0.0f)
        return;
    if (local.x >= m_Width)
        return;
    if (local.y > 0.0f)
        return;
    const float bottom = -m_Height;
    if (local.y <= bottom)
        return;

    const float* const colData = m_ColEdges.data();
    float colPrev = m_ColEdges.empty() ? 0.0f : colData[0];
    float colNext = 0.0f;
    const unsigned colCount = (unsigned)m_ColEdges.size();
    for (unsigned index = 0; index < colCount; ++index)
    {
        colNext = index + 1 < colCount ? colData[index + 1] : m_Width;
        if (local.x >= colPrev && local.x < colNext)
        {
            m_HoverColumn = index;
            break;
        }
        colPrev = colNext;
    }

    const float* const rowData = m_RowEdges.data();
    float rowPrev = m_RowEdges.empty() ? 0.0f : rowData[0];
    float rowNext = 0.0f;
    const unsigned rowCount = (unsigned)m_RowEdges.size();
    for (unsigned index = 0; index < rowCount; ++index)
    {
        rowNext = index + 1 < rowCount ? rowData[index + 1] : bottom;
        if (local.y <= rowPrev && local.y > rowNext)
        {
            m_HoverRow = index;
            break;
        }
        rowPrev = rowNext;
    }

    if (m_ToolTipEnabled)
        FeedHoverToolTip();

    if (m_ColumnsResizable && m_HoverRow >= m_HeaderRows && ArmColumnDrag(local.x, colPrev, colNext))
        return;
    if (m_RowsResizable && ArmRowDrag(local.y, rowPrev, rowNext))
        return;

    const unsigned row = m_HoverRow;
    if (row < m_RowEdges.size() && m_Rows[row].Hoverable)
    {
        m_HoveredRow = row;
        m_Hovered = true;
    }
    MouseSetCursor("Arrow", false);
}

void CUIFastTable::FollowDraggedEdge()
{
    Vector ray;
    Win3DGetMouseRay(&ray);
    const Vector local = RayToLocal(&ray);
    if (m_DragColumn)
    {
        SetColumnEdge(m_DragEdge, local.x + m_DragOffset);
        MouseSetCursor("Stretch", false);
    }
    else
    {
        SetRowEdge(m_DragEdge, local.y + m_DragOffset);
        MouseSetCursor("Arrow", false);
    }
}

void CUIFastTable::FeedHoverToolTip()
{
    const ToolTipHoverInfo* info = nullptr;
    unsigned index = 0;
    bool fromTips = true;
    switch (m_TipMode)
    {
    case TABLE_TIP_COLUMN:
        index = m_HoverColumn;
        break;
    case TABLE_TIP_ROW:
        index = m_HoverRow;
        break;
    case TABLE_TIP_CELL:
        index = m_HoverRow * (unsigned)m_ColEdges.size() + m_HoverColumn;
        break;
    default:
        info = GetToolTipHoverInfo();
        fromTips = false;
        break;
    }
    if (fromTips)
    {
        // The pointer can be in the table but in no row or column.
        if (index < m_Tips.size())
            info = &m_Tips[index].Info;
        else
            info = nullptr;
    }
    if (info != nullptr && info->IDsAlt != 0)
        NNToolTipFeedHover(info);
}

void CUIFastTable::ArmDrag(bool column, unsigned edge, float offset)
{
    MouseSetCursor("Stretch", false);
    m_DragArmed = true;
    m_DragColumn = column;
    m_DragEdge = edge;
    m_DragOffset = offset;
}

bool CUIFastTable::ArmColumnDrag(float x, float left, float right)
{
    const unsigned column = m_HoverColumn;
    if (column > 0 && x - left < m_GrabDistance)
    {
        ArmDrag(true, column, left - x);
        return true;
    }

    const unsigned count = (unsigned)m_ColEdges.size();
    if (column < count - 2)
    {
        const float distance = right - x;
        if (distance < m_GrabDistance)
        {
            ArmDrag(true, column + 1, distance);
            return true;
        }
    }
    return false;
}

bool CUIFastTable::ArmRowDrag(float y, float top, float bottom)
{
    const unsigned row = m_HoverRow;
    if (row > 0)
    {
        const float distance = top - y;
        if (distance < m_GrabDistance)
        {
            ArmDrag(false, row, distance);
            return true;
        }
    }

    const unsigned count = (unsigned)m_RowEdges.size();
    if (row < count - 2)
    {
        const float distance = y - bottom;
        if (distance < m_GrabDistance)
        {
            ArmDrag(false, row + 1, -distance);
            return true;
        }
    }
    return false;
}

void CUIFastTable::DrawRowQuad(const ColorRGBA8& colour, unsigned row) const
{
    // A page file can define a table without columns.
    if (m_ColEdges.empty())
        return;
    Win3DColor4Ubv(colour);
    Win3DBegin(WIN3D_QUADS);
    Win3DVertex3f(m_ColEdges[0], m_RowEdges[row], 0.0f);
    Win3DVertex3f(m_Width, m_RowEdges[row], 0.0f);
    if (row + 1 < m_RowEdges.size())
    {
        Win3DVertex3f(m_Width, m_RowEdges[row + 1], 0.0f);
        Win3DVertex3f(m_ColEdges[0], m_RowEdges[row + 1], 0.0f);
    }
    else
    {
        Win3DVertex3f(m_Width, -m_Height, 0.0f);
        Win3DVertex3f(m_ColEdges[0], -m_Height, 0.0f);
    }
    Win3DEnd();
}

// Retail: 0x0058eb30
void CUIFastTable::Draw()
{
    Win3DBindModelview(nullptr, &Placement);
    UIFastTableSetDrawStates();
    if (m_RowHighlights)
    {
        if (m_Selected)
            DrawRowQuad(m_SelectedRGBA, m_SelectedRow);
        if (m_Hovered)
            DrawRowQuad(m_HoveredRGBA, m_HoveredRow);
    }

    CBaseRichTextWin::Draw();

    Win3DBindModelview(nullptr, &Placement);
    UIFastTableSetDrawStates();
    Win3DColor4Ubv(m_FrameRGBA);
    if (m_DrawBorder)
        DrawBorder();
    DrawGridLines();

    if (!m_RowHighlights && m_Hovered)
        OutlineHoveredRows();
}

void CUIFastTable::DrawBorder() const
{
    Win3DBegin(WIN3D_LINES);
    if (m_BorderTop)
    {
        Win3DVertex3f(0.0f, 0.0f, 0.0f);
        Win3DVertex3f(m_Width, 0.0f, 0.0f);
    }
    if (m_BorderBottom)
    {
        Win3DVertex3f(0.0f, -m_Height, 0.0f);
        Win3DVertex3f(m_Width, -m_Height, 0.0f);
    }
    if (m_BorderLeft)
    {
        Win3DVertex3f(0.0f, 0.0f, 0.0f);
        Win3DVertex3f(0.0f, -m_Height, 0.0f);
    }
    if (m_BorderRight)
    {
        Win3DVertex3f(m_Width, 0.0f, 0.0f);
        Win3DVertex3f(m_Width, -m_Height, 0.0f);
    }
    Win3DEnd();
}

void CUIFastTable::DrawGridLines() const
{
    Win3DBegin(WIN3D_LINES);
    if (m_DrawRowLines)
    {
        for (unsigned index = 1; index < m_RowEdges.size(); ++index)
        {
            if (!m_Rows[index].RowLine)
                continue;
            Win3DVertex3f(0.0f, m_RowEdges[index], 0.0f);
            Win3DVertex3f(m_Width, m_RowEdges[index], 0.0f);
        }
    }
    if (m_DrawColumnLines)
    {
        float top = 0.0f;
        if (m_HeaderRows > 0)
            top = m_RowEdges[m_HeaderRows];
        for (unsigned index = 1; index < m_ColEdges.size(); ++index)
        {
            Win3DVertex3f(m_ColEdges[index], top, 0.0f);
            Win3DVertex3f(m_ColEdges[index], -m_Height, 0.0f);
        }
    }
    Win3DEnd();
}

void CUIFastTable::OutlineHoveredRows() const
{
    if (m_ColEdges.empty())
        return;

    unsigned first = m_HoveredRow;
    unsigned last = m_HoveredRow;
    const unsigned group = m_Rows[m_HoveredRow].GroupID;
    if (group != 0)
    {
        while (first > 0 && m_Rows[first - 1].GroupID == group)
            --first;
        while (last + 1 < m_RowEdges.size() && m_Rows[last + 1].GroupID == group)
            ++last;
    }
    ColorRGBA8 color = {0, 0, 0, 0};
    NNUIPulseBlendFrom(&color, g_NNPaletteAmber);
    Win3DColor4Ubv(color);
    Win3DBegin(WIN3D_LINE_LOOP);
    Win3DVertex3f(m_ColEdges[0], m_RowEdges[first], 0.0f);
    Win3DVertex3f(m_Width, m_RowEdges[first], 0.0f);
    if (last + 1 < m_RowEdges.size())
    {
        Win3DVertex3f(m_Width, m_RowEdges[last + 1], 0.0f);
        Win3DVertex3f(m_ColEdges[0], m_RowEdges[last + 1], 0.0f);
    }
    else
    {
        Win3DVertex3f(m_Width, -m_Height, 0.0f);
        Win3DVertex3f(m_ColEdges[0], -m_Height, 0.0f);
    }
    Win3DEnd();
}

// Retail: 0x0058f210
void CUIFastTable::MouseLeave(const Vector* /*ray*/)
{
    MouseSetCursor("Arrow", false);
}

// The parent gets WIN_MSG_SELECTION_CHANGED for a row that can be selected and WIN_MSG_PRESS with
// the cell for another one, such as the header.
// Retail: 0x0058f230
bool CUIFastTable::MouseEvent(const Win3DMouseEvent* event)
{
    if (event->Button != WIN3D_MOUSE_LEFT)
        return CWinControl::MouseEvent(event);

    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        if (!m_Hovered)
            return true;

        const unsigned row = m_HoveredRow;
        if (SelectRow(row) && m_Parent != nullptr)
        {
            m_Parent->ProcessMessage(WIN_MSG_DOUBLE_CLICK,
                                     (unsigned)reinterpret_cast<uintptr_t>(this), row);
        }
        return true;
    }

    if (event->Action == WIN3D_MOUSE_PRESS)
    {
        if (m_Hovered)
        {
            if (SelectRow(m_HoveredRow))
                return true;
        }
        else if (m_DragArmed)
        {
            CWin3D::PushCapture(this);
            m_Dragging = true;
            return true;
        }
        if (m_Parent != nullptr)
            m_Parent->ProcessMessage(WIN_MSG_PRESS, (unsigned)reinterpret_cast<uintptr_t>(this),
                                     (m_HoverRow << PRESS_ROW_SHIFT) | m_HoverColumn);
        return true;
    }

    if (Win3DGetCapture() == this && m_Dragging)
    {
        m_Dragging = false;
        CWin3D::RemoveCapture(this);
        return true;
    }
    return CWinControl::MouseEvent(event);
}

// Retail: 0x0058f3e0
bool CUIFastTable::HitTest(const Vector* ray)
{
    const Vector local = RayToLocal(ray);
    if (local.x < 0.0f)
        return false;
    if (local.x >= m_Width)
        return false;
    if (local.y > 0.0f)
        return false;
    if (local.y <= -m_Height)
        return false;
    return true;
}

CUIScrollTable::CUIScrollTable()
    : m_Callback(nullptr)
    , m_FixedRows(0)
    , m_CallbackContext(nullptr)
    , m_ScrollBar(nullptr)
{
}

// Retail: 0x0058f4d0
CUIScrollTable::~CUIScrollTable()
{
}

// Retail: 0x0058f7a0
bool CUIScrollTable::Create(CWin3D* newParent, void* data)
{
    if (!CUIFastTable::Create(newParent, data))
        return false;
    m_ScrollBar = CreateScrollBarV();
    SetItemCount((unsigned)m_RowEdges.size(), 0);
    m_ScrollBar->SetValue(0.0f);
    return true;
}

// Retail: 0x0058f640
void CUIScrollTable::SetItemCount(unsigned newItemCount, unsigned newFixedRows)
{
    m_FixedRows = newFixedRows;
    const unsigned visible = (unsigned)m_RowEdges.size() - newFixedRows;
    if (newItemCount <= visible)
    {
        m_ScrollBar->SetValue(0.0f);
        m_ScrollBar->HideAndDeactivate();
        MarkDirty(true, true);
        return;
    }
    m_ScrollBar->ShowAndActivate();
    m_ScrollBar->SetRange(0.0f, (float)(int)newItemCount);
    m_ScrollBar->SetPage((float)(
        (unsigned)m_RowEdges.size() - m_FixedRows));
    m_ScrollBar->SetStep(1.0f);
    MarkDirty(true, true);
}

// Retail: 0x0058f730
int CUIScrollTable::GetFirstItem() const
{
    return (int)m_ScrollBar->GetValue();
}

// Retail: 0x0058f740
void CUIScrollTable::SetCallback(UIScrollTableCallback newCallback, void* context)
{
    m_Callback = newCallback;
    m_CallbackContext = context;
    if (newCallback == nullptr)
        return;
    const int first = (int)m_ScrollBar->GetValue();
    newCallback(m_CallbackContext, first, (unsigned)m_RowEdges.size() - m_FixedRows);
}

// Retail: 0x0058f810
void CUIScrollTable::SetScrollBarGap(float gap)
{
    m_ScrollBarGap = gap;
    if (m_ScrollBar == nullptr)
        return;
    const Vector local = {gap + m_NormWidth, 0.0f, 0.0f};
    const Vector offset = RotateVector(Placement.rotation, local);
    m_ScrollBar->SetOffset(offset.x, offset.y, offset.z);
    m_ScrollBar->SetTransform(&Placement);
}

// Retail: 0x0058f8b0
bool CUIScrollTable::ProcessMessage(unsigned msg, unsigned scrollBar, unsigned extra)
{
    if (msg == WIN_MSG_SCROLL)
    {
        if (scrollBar == (unsigned)reinterpret_cast<uintptr_t>(m_ScrollBar))
        {
            if (m_Callback != nullptr)
            {
                const int first = (int)m_ScrollBar->GetValue();
                m_Callback(m_CallbackContext, first,
                         (unsigned)m_RowEdges.size() - m_FixedRows);
            }
            return true;
        }
    }
    return CBaseRichTextWin::ProcessMessage(msg, scrollBar, extra);
}
