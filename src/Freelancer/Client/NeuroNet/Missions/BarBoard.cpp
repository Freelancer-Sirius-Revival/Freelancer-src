// The common part of the two boards of a bar.
// Decomp-only: no retail counterpart.

#include "BarBoard.h"

#include "Common/MiscUtil.h"
#include "GameFlow/NavBar.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/Controls/WireControls.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"

#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Shading/Shading.h"

namespace
{
    constexpr StaticControlFlags FRAME_FLAGS =
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER;
    constexpr StaticControlFlags ICON_FLAGS =
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER;

    constexpr float ROW_HEIGHT = 0.0615f;
    constexpr float ROW_ICON_X = -0.125f;

    char const NO_VIDEO_MATERIAL[] = "%s(%d) : *** ERROR: Cannot find material %s of the video screen\n";
    char const VIDEO_MATERIAL_NAME[] = "MV_vidmaterial";
    char const VIDEO_SCREEN_MESH[] = "Interface\\NeuroNet\\MissionVendor\\MV_videoscreen.3db";
} // namespace

CBarBoard::~CBarBoard()
{
    m_VideoMaterial.Release();
    DALib::g_MaterialLib->DeleteGroup(m_MaterialGroup);
}

void CBarBoard::CreateBackground(char const* name)
{
    HalfExtents = {0.43f, 0.3f, 0.0f};
    m_HitOffset = {0.0f, 0.033f, -1.0f};
    m_BasePosition = {0.0f, -0.1f, -1.498f};
    Vector const zero = {0.0f, 0.0f, 0.0f};
    m_Background = CreateStaticControl(FRAME_FLAGS, name,
                                       "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
                                       &m_BasePosition, nullptr, &zero, &zero);
}

void CBarBoard::CreateCloseButton(char const* name, Vector const& offset, Vector const& half,
                                  int toolTip)
{
    Vector const position = m_BasePosition + offset;
    m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, name,
                                        "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                        "ui_select_item", nullptr, &position, nullptr, &half,
                                        toolTip, NO_TOOL_TIP, NO_COMMAND);
}

void CBarBoard::CreateFrames(char const* listName, char const* textName)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector const listPosition = m_BasePosition + Vector{-0.215f, 0.217f, 0.0f};
    CreateStaticControl(FRAME_FLAGS, listName,
                        "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineframe.3db", &listPosition,
                        nullptr, &zero, &zero);
    Vector const textPosition = m_BasePosition + Vector{-0.006f, -0.149f, 0.0f};
    CreateStaticControl(FRAME_FLAGS, textName,
                        "Interface\\NeuroNet\\NewsVendor\\NEWS_textframe.3db", &textPosition,
                        nullptr, &zero, &zero);
}

void CBarBoard::CreateVideoScreen(char const* frameName, char const* screenName, float y)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector const position = m_BasePosition + Vector{0.364f, y, 0.0f};
    CreateStaticControl(FRAME_FLAGS, frameName,
                        "Interface\\NeuroNet\\NewsVendor\\NEWS_videowindow.3db", &position, nullptr,
                        &zero, &zero);
    m_MaterialGroup = MiscUtilLoadMaterialLibrary(VIDEO_SCREEN_MESH);
    CreateStaticControl(FRAME_FLAGS, screenName, VIDEO_SCREEN_MESH, &position, nullptr, &zero,
                        &zero);
}

void CBarBoard::CreateList(char const* scrollName)
{
    Vector const position = m_BasePosition + Vector{0.09f, 0.397f, 0.0f};
    m_Scroll = CreateUIScroll(scrollName, &position, 0.019f, 0.317f, 0, 5, ROWS, WIN_VERTICAL);
}

void CBarBoard::CreateStory(char const* iconName, char const* textName)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector const iconPosition = {-0.535f, -0.111f, m_BasePosition.z};
    Vector const iconHalf = {0.03f, 0.03f, 0.0f};
    m_StoryIcon = CreateStaticControl(ICON_FLAGS, iconName, HEADLINE_ICON_MESH, &iconPosition,
                                      nullptr, &iconHalf, &zero);
    Vector const textPosition = m_BasePosition + Vector{-0.556f, -0.051f, 0.0f};
    m_StoryText = CreateRichTextWin(textName, 1.08f, 0.27f, &textPosition, RICH_TEXT_AUTO_SCROLLBAR);
}

Vector CBarBoard::GetRowPosition(int row) const
{
    Vector const top = m_BasePosition + Vector{-0.39f, 0.36f, 0.0f};
    return {top.x, top.y - (float)row * ROW_HEIGHT, top.z};
}

CNNStaticControl* CBarBoard::CreateRowIcon(char const* name, int row)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector const position = GetRowPosition(row) + Vector{ROW_ICON_X, 0.0f, 0.0f};
    return CreateStaticControl(ICON_FLAGS, name, HEADLINE_ICON_MESH, &position, nullptr, &zero,
                               &zero);
}

void CBarBoard::CreateRowFrames(ListRow& row, int index, char const* iconFrameName,
                                char const* boxName, float boxX, int toolTip)
{
    Vector const iconPosition = GetRowPosition(index) + Vector{ROW_ICON_X, 0.0f, 0.0f};
    Vector const iconHalf = {0.03f, 0.03f, 0.0f};
    row.IconFrame = CreateWireButtonControl(WIRE_FLAGS_NONE, iconFrameName, "ui_select_item",
                                            &iconPosition, &iconHalf, toolTip, NO_COMMAND,
                                            WIRE_EDGE_DEFAULT);
    Vector const boxPosition = GetRowPosition(index) + Vector{boxX, 0.0f, 0.0f};
    Vector const boxHalf = {0.245f, 0.031f, 0.0f};
    row.Box = CreateWireButtonControl(WIRE_FLAGS_NONE, boxName, nullptr, &boxPosition, &boxHalf,
                                      toolTip, NO_COMMAND, WIRE_EDGE_DEFAULT);
}

void CBarBoard::EnableRow(std::initializer_list<CWinControl*> controls, bool enable)
{
    for (CWinControl* const control : controls)
    {
        if (enable)
        {
            control->Enable();
            control->Show();
        }
        else
        {
            control->Disable();
            control->Hide();
        }
    }
}

// Retail: 0x0048d140
void CBarBoard::ShowPicture(char const* texture, char const* library)
{
    if (texture == nullptr)
    {
        m_VideoTexture.clear();
        m_VideoMaterial.Release();
        return;
    }
    if (m_VideoTexture == texture)
        return;

    m_VideoTexture = texture;
    m_VideoMaterial.Release();
    if (!m_VideoMaterial.Init(VIDEO_MATERIAL_NAME))
        g_Fdump(FDUMP_ERROR, NO_VIDEO_MATERIAL, __FILE__, __LINE__, VIDEO_MATERIAL_NAME);
    m_VideoMaterial.Swap(texture, library);
}

void CBarBoard::ShowStoryIcon(RowIcon const& icon)
{
    m_StoryIcon->SetMesh(icon.Mesh, nullptr);
    m_StoryIcon->SetToolTipIDs(icon.ToolTipIDs);
}

void CBarBoard::SetDrawLayers()
{
    for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        child->DrawLayer = NN_LAYER_PANEL;
    // The selected row is drawn over the one under the mouse.
    if (m_HoveredRow >= 0)
        GetRow(m_HoveredRow).SetDrawLayer(NN_LAYER_HOVERED_ROW);
    int const selectedRow = m_Selected - m_ScrollOffset;
    if (selectedRow >= 0 && selectedRow < ROWS)
        GetRow(selectedRow).SetDrawLayer(NN_LAYER_CLICKED_ROW);
    m_Background->DrawLayer = NN_LAYER_BACKGROUND;
    m_StoryText->DrawLayer = NN_LAYER_DETAIL_TEXT;
}

int CBarBoard::FindRow(CWinControl const* control)
{
    for (int row = 0; row < ROWS; ++row)
    {
        if (GetRow(row).HasFrame(control))
            return row;
    }
    return -1;
}

// Retail: 0x0048c460, 0x004a4d60
intptr_t CBarBoard::OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value)
{
    switch (event)
    {
    case WIN_NOTIFY_SCROLL_VALUE:
        if (sender == m_Scroll && (int)value != m_ScrollOffset)
        {
            m_ScrollOffset = (int)value;
            RefreshRows();
        }
        break;
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
        HighlightRowOf(sender, event == WIN_NOTIFY_HIGHLIGHT);
        break;
    case WIN_NOTIFY_CLICK:
        OnClick(sender);
        break;
    default:
        break;
    }
    return 0;
}

void CBarBoard::HighlightRowOf(CWinControl const* sender, bool highlighted)
{
    int const row = FindRow(sender);
    if (row < 0)
        return;
    if (highlighted)
        m_HoveredRow = row;
    else if (m_HoveredRow == row)
        m_HoveredRow = -1;
    GetRow(row).HighlightOther(sender, highlighted);
}

void CBarBoard::OnClick(CWinControl const* sender)
{
    if (sender == m_CloseButton)
    {
        CloseWindow();
        return;
    }

    int const row = FindRow(sender);
    if (row < 0)
        return;
    m_Selected = m_ScrollOffset + row;
    RefreshRows();
    ShowSelected();
    RevealSelected();
}

// Retail: 0x0048d540, 0x004a5f40
bool CBarBoard::OnEvent(unsigned msgID)
{
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    CloseWindow();
    return true;
}

void CBarBoard::CloseFromOutside()
{
    CWin3D::DeleteTree(this);
}

// Retail: 0x0048c720
void CBarBoard::CloseWindow()
{
    CNavBar::CloseBarService(false);
    CWin3D::DeleteTree(this);
}
