// The mission board of a bar.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor.

#include "NNMissionVendor.h"

#include "Core/Player.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/IDsRdl.h"
#include "KnowledgeMap.h"
#include "Network/LoginMgr.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/MirrorPropertyBucket.h"
#include "GameFlow/NavBar.h"
#include "Common/MiscUtil.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/TextPane.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "Common/BaseProperties.h"
#include "DALib/DALib.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "Shading/Shading.h"
#include "Resources/StringIDs.h"

#include <new>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

CWinfactory<CNNMissionVendor> g_NNMissionVendorFactory("NN_MissionVendor");

MVEmptyReason g_MissionVendorNoMissionsReason = MV_EMPTY_REASON_NONE;

namespace
{
    char const NO_MATERIAL_IN_VENDOR[] = "%s(%d) : *** ERROR: Cannot find material %s in vendor\n";
    char const VIDEO_MATERIAL_NAME[] = "MV_vidmaterial";
    char const VIDEO_TEXTURE_LIBRARY[] = "Interface\\NeuroNet\\MissionVendor\\MissionVendor.txm";
    char const VIDEO_SCREEN_MESH[] = "Interface\\NeuroNet\\MissionVendor\\MV_videoscreen.3db";
    char const HEADLINE_ICON_MESH[] = "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineicon.3db";

    // Indexed by MissionVendorProperties::MissionClass, as are the meshes. Class 0 has no tool tip.
    int const MISSION_VENDOR_ICON_IDS[MISSION_VENDOR_ICON_COUNT] = {
        0, IDS_MISSION_TYPE_KILL_SHIPS, IDS_MISSION_TYPE_DESTROY_INSTALLATION,
        IDS_MISSION_TYPE_ASSASSINATE, IDS_MISSION_TYPE_DESTROY_CONTRABAND,
        IDS_MISSION_TYPE_CAPTURE_PRISONER, IDS_MISSION_TYPE_TRACTOR_LOOT};

    char const* const MISSION_ICON_MESHES[MISSION_VENDOR_ICON_COUNT] = {
        HEADLINE_ICON_MESH,
        "Interface\\NeuroNet\\MissionVendor\\MV_missiondestroy.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missiondestroyinstall.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missionassassinate.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missiondestroycontra.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missionbounty.3db",
        "Interface\\NeuroNet\\MissionVendor\\MV_missionretrieve.3db",
    };

    constexpr int TEXT_BUFFER_CHARS = 0x400;

    uintptr_t PointerArg(void const* pointer)
    {
        return reinterpret_cast<uintptr_t>(pointer);
    }

    void FormatReward(MissionVendorProperties const& offer, wchar_t* buffer)
    {
        FmtStr reward;
        if (offer.Reward != 0)
        {
            reward.BeginMadLib(IDS_REWARD_AMOUNT);
            reward.AppendInt(offer.Reward);
        }
        else
        {
            reward.BeginMadLib(IDS_REWARD_TBD);
        }
        reward.Sprintf(buffer, TEXT_BUFFER_CHARS);
    }

    int CountOffers(MirrorPropertyBucket<MissionVendorProperties>* bucket)
    {
        int count = 0;
        MetaNode<MissionVendorProperties>* node = nullptr;
        while (bucket->List.Traverse(node, true))
            ++count;
        return count;
    }

    // 0 when there is no text for the reason.
    unsigned NoMissionsIDs()
    {
        if (GetPlayerShipArchetypeID() == 0)
            return IDS_FUNCTION_NEEDS_SHIP;
        switch (g_MissionVendorNoMissionsReason)
        {
        case MV_EMPTY_REASON_NONE: return IDS_NO_MISSIONS_COME_BACK_LATER;
        case MV_EMPTY_REASON_REPUTATION: return IDS_NO_MISSIONS_REPUTATION;
        case MV_EMPTY_REASON_LEVEL: return IDS_NO_MISSIONS_LEVEL;
        case MV_EMPTY_REASON_TOO_MANY_PLAYERS: return IDS_NO_MISSIONS_TOO_MANY_PLAYERS;
        case MV_EMPTY_REASON_CREATE_FAILED: return IDS_NO_MISSIONS_COME_BACK_LATER;
        default: return 0;
        }
    }
} // namespace

// Retail: 0x0048b2e0
CNNMissionVendor::CNNMissionVendor()
    : m_CloseRequested(false)
    , m_ScrollOffset(0)
    , m_Selected(0)
{
    m_StatusText.Reset();
    m_VideoTexture.clear();
    m_VideoMaterial.Reset();
    m_Clicked = 0;
    m_NoMissions = false;
    m_HoveredRow = -1;
}

// Retail: 0x0048b510
CNNMissionVendor::~CNNMissionVendor()
{
    m_StatusText.Destroy();
    ResetVideo();
    DALib::g_MaterialLib->DeleteGroup(m_MaterialGroup);
}

int CNNMissionVendor::FindRow(CWinControl const* control) const
{
    for (int row = 0; row < MISSION_VENDOR_ROWS; ++row)
    {
        if (m_Rows[row].HasFrame(control))
            return row;
    }
    return -1;
}

void CNNMissionVendor::SetSelectedDrawLayer(unsigned layer)
{
    int const row = m_Selected - m_ScrollOffset;
    if (row >= 0 && row < MISSION_VENDOR_ROWS)
        m_Rows[row].SetDrawLayer(layer);
}

void CNNMissionVendor::ResetVideo()
{
    m_VideoTexture.clear();
    m_VideoMaterial.Release();
    m_VideoMaterial.Reset();
}

// A place named in one of the three texts becomes known.
void CNNMissionVendor::RevealSelectedOffer()
{
    MissionVendorProperties const& offer = m_Offers[m_Selected];
    KnowledgeMapRevealFmtStr(&offer.Title);
    KnowledgeMapRevealFmtStr(&offer.Description);
    KnowledgeMapRevealFmtStr(&offer.Briefing);
}

// Retail: 0x0048b6e0
bool CNNMissionVendor::Create(CWin3D* newParent, void* data)
{
    HalfExtents = {0.43f, 0.3f, 0.0f};
    m_HitOffset = {0.0f, 0.033f, -1.0f};
    m_BasePosition = {0.0f, -0.1f, -1.498f};
    float const x = m_BasePosition.x;
    float const y = m_BasePosition.y;
    float const z = m_BasePosition.z;
    Vector const zero = {0.0f, 0.0f, 0.0f};

    {
        Vector const position = {x, y, z};
        m_Background = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "MissionVendorBackground", "Interface\\NeuroNet\\NewsVendor\\NEWS_background.cmp",
            &position, nullptr, &zero, &zero);
    }
    {
        Vector const position = {x + 0.584f, y + 0.455f, z};
        Vector const half = {0.025f, 0.025f, 0.0f};
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "MissionVendorCloseButton",
                                            "Interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                            "ui_select_item", nullptr, &position, nullptr, &half,
                                            IDS_TIP_CLOSE_JOB_BOARD, NO_TOOL_TIP, NO_COMMAND);
    }
    {
        Vector const position = {x - 0.6f, y + 0.486f, z};
        CreateTextControl("MissionVendorTitle", "PageHeader", &position, nullptr, 1.2f,
                          0.03f, 2.0f, IDS_JOB_BOARD, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                          TEXT_ANCHOR_TOP_LEFT);
    }

    MirrorPropertyBucket<MissionVendorProperties>* const bucket =
        GetClientLocationBaseMissionOffers(GetClientLocationCurrentBase());
    if (CountOffers(bucket) == 0)
    {
        m_NoMissions = true;
        unsigned const ids = NoMissionsIDs();
        Vector const position = {-0.54f, -0.01f, m_BasePosition.z};
        CreateTextControl("MissionVendorNoMissions", "SubHeader", &position, nullptr, 1.055f, 0.03f,
                          2.0f, ids, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        PushCancelHandler(0);
        return CWin3D::Create(newParent, data);
    }

    {
        Vector const position = {x - 0.215f, y + 0.217f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "MissionVendorHeadlinesFrame",
            "Interface\\NeuroNet\\NewsVendor\\NEWS_headlineframe.3db", &position, nullptr, &zero,
            &zero);
    }
    {
        Vector const position = {x - 0.006f, y - 0.149f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "MissionVendorStoryFrame", "Interface\\NeuroNet\\NewsVendor\\NEWS_textframe.3db",
            &position, nullptr, &zero, &zero);
    }
    {
        Vector const position = {x + 0.364f, y + 0.288f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "MissionVendorVideoFrame", "Interface\\NeuroNet\\NewsVendor\\NEWS_videowindow.3db",
            &position, nullptr, &zero, &zero);
    }
    m_MaterialGroup = MiscUtilLoadMaterialLibrary(VIDEO_SCREEN_MESH);
    {
        Vector const position = {x + 0.364f, y + 0.288f, z};
        CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
            "MissionVendorVideoScreen", VIDEO_SCREEN_MESH, &position, nullptr, &zero, &zero);
    }
    {
        Vector const position = {x + 0.237f, y + 0.105f, z};
        CreateTextControl("MissionVendorAcceptText", "ButtonText", &position, nullptr, 0.277f,
                          0.03f, 2.0f, IDS_ACCEPT_JOB, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                          TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {x + 0.37f, y + 0.078f, z};
        Vector const half = {0.133f, 0.026f, 0.0f};
        m_AcceptButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "MissionVendorAcceptButton",
                                                 "ui_execute_transaction", &position, &half,
                                                 IDS_TIP_ACCEPT_JOB, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }

    Vector const top = {x - 0.39f, y + 0.36f, z};
    char name[0x100];
    for (int row = 0; row < MISSION_VENDOR_ROWS; ++row)
    {
        MissionVendorRow& controls = m_Rows[row];
        Vector const rowPos = {top.x, top.y - (float)row * 0.0615f, top.z};

        sprintf(name, "MissionVendorSummaryIcon%d", row);
        {
            Vector const position = rowPos + Vector{-0.125f, 0.0f, 0.0f};
            controls.Icon = CreateStaticControl(
                STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, name, HEADLINE_ICON_MESH,
                &position, nullptr, &zero, &zero);
        }
        sprintf(name, "MissionVendorIconFrame%d", row);
        {
            Vector const position = rowPos + Vector{-0.125f, 0.0f, 0.0f};
            Vector const half = {0.03f, 0.03f, 0.0f};
            controls.IconFrame = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                        &position, &half, IDS_TIP_SELECT_MISSION,
                                                        NO_COMMAND, WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "MissionVendorSummaryBox%d", row);
        {
            Vector const position = rowPos + Vector{0.185f, 0.0f, 0.0f};
            Vector const half = {0.245f, 0.031f, 0.0f};
            controls.Box = CreateWireButtonControl(WIRE_FLAGS_NONE, name, nullptr, &position,
                                                          &half, IDS_TIP_SELECT_MISSION, NO_COMMAND,
                                                          WIRE_EDGE_DEFAULT);
        }
        sprintf(name, "MissionVendorSummaryDest%d", row);
        {
            Vector const position = rowPos + Vector{0.195f, 0.017f, 0.0f};
            controls.Title = CreateTextControl(name, "NewsMission", &position, nullptr, 0.49f,
                                                    0.03f, 1.5f, NO_TEXT, FONT_ALIGN_START,
                                                    NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
        sprintf(name, "MissionVendorSummaryTitle%d", row);
        {
            Vector const position = rowPos + Vector{0.195f, -0.009f, 0.0f};
            controls.Description = CreateTextControl(name, "NewsMission", &position, nullptr, 0.49f,
                                                     0.03f, 1.5f, NO_TEXT, FONT_ALIGN_START,
                                                     NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
        sprintf(name, "MissionVendorSummaryReward%d", row);
        {
            Vector const position = rowPos + Vector{0.293f, 0.004f, 0.0f};
            controls.Reward = CreateTextControl(name, "NewsMission", &position, nullptr,
                                                      0.27f, 0.03f, 1.5f, NO_TEXT, FONT_ALIGN_END,
                                                      NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        }
    }

    {
        Vector const position = {x + 0.09f, y + 0.397f, z};
        m_SummaryScroll = CreateUIScroll("MissionVendorSummaryScroll", &position, 0.019f, 0.317f, 0,
                                         5, MISSION_VENDOR_ROWS, WIN_VERTICAL);
    }
    {
        Vector const position = {x - 0.493f, y + 0.0085f, z};
        m_MissionReject = CreateTextControl("MissionVendorMissionReject", "Normal", &position,
                                            nullptr, 0.7f, 0.03f, 1.8f, IDS_MISSION_REJECTED,
                                            FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {x - 0.494f, y + 0.022f, z};
        m_MissionDest = CreateTextControl("MissionVendorMissionDest", "NewsMission", &position,
                                          nullptr, 0.7f, 0.03f, 1.5f, NO_TEXT, FONT_ALIGN_START,
                                          NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {x - 0.494f, y - 0.006f, z};
        m_MissionTitle = CreateTextControl("MissionVendorMissionTitle", "NewsMission", &position,
                                           nullptr, 0.7f, 0.03f, 1.5f, NO_TEXT, FONT_ALIGN_START,
                                           NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {x + 0.348f, y + 0.009f, z};
        m_MissionReward = CreateTextControl("MissionVendorMissionReward", "NewsMission", &position,
                                            nullptr, 0.2f, 0.03f, 1.5f, NO_TEXT, FONT_ALIGN_END,
                                            NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        Vector const position = {x - 0.556f, y - 0.051f, z};
        m_FullText = CreateRichTextWin("MissionVendorMissionFullText", 1.08f, 0.27f, &position,
                                       RICH_TEXT_AUTO_SCROLLBAR);
    }
    {
        Vector const position = {-0.535f, -0.111f, m_BasePosition.z};
        Vector const half = {0.03f, 0.03f, 0.0f};
        m_MissionIcon = CreateStaticControl(
            STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_CLEAR_RENDER, "MissionVendorIcon",
            HEADLINE_ICON_MESH, &position, nullptr, &half, &zero);
    }

    DrawLayer = NN_LAYER_PANEL;

    LoadOffers();
    RefreshRows();
    ShowSelected();
    RevealSelectedOffer();

    PushCancelHandler(0);
    return CWin3D::Create(newParent, data);
}

// A copy, so that the board does not change while it is open.
// Retail: 0x0048c770
void CNNMissionVendor::LoadOffers()
{
    MirrorPropertyBucket<MissionVendorProperties>* const bucket =
        GetClientLocationBaseMissionOffers(GetClientLocationCurrentBase());
    m_Offers.clear();
    MetaNode<MissionVendorProperties>* node = nullptr;
    while (bucket->List.Traverse(node, true))
        m_Offers.push_back(*node->Data);

    m_ScrollOffset = 0;
    m_Selected = 0;
    m_SummaryScroll->SetScrollRange(0, (int)m_Offers.size() - 1);
}

// Retail: 0x0048c8a0
void CNNMissionVendor::RefreshRows()
{
    for (int row = 0; row < MISSION_VENDOR_ROWS; ++row)
    {
        int const index = m_ScrollOffset + row;
        if (index < (int)m_Offers.size())
        {
            ShowOffer(m_Rows[row], m_Offers[index]);
            m_Rows[row].SetLit(index == m_Selected);
        }
        else
        {
            ClearRow(m_Rows[row]);
        }
    }
}

void CNNMissionVendor::ShowOffer(MissionVendorRow& row, MissionVendorProperties const& offer)
{
    for (CWinControl* const control :
         {row.Icon, row.IconFrame, row.Box, row.Title, row.Description, row.Reward})
    {
        control->Enable();
        control->Show();
    }

    char const* path = MISSION_ICON_MESHES[0];
    int ids = 0;
    if (offer.MissionClass < (unsigned)MISSION_VENDOR_ICON_COUNT)
    {
        path = MISSION_ICON_MESHES[offer.MissionClass];
        ids = MISSION_VENDOR_ICON_IDS[offer.MissionClass];
    }
    row.Icon->SetMesh(path, nullptr);
    row.IconFrame->SetToolTipIDs(ids);
    row.Box->SetToolTipIDs(ids);

    wchar_t buffer[TEXT_BUFFER_CHARS];
    offer.Title.Sprintf(buffer, TEXT_BUFFER_CHARS);
    row.Title->SetText(buffer);
    offer.Description.Sprintf(buffer, TEXT_BUFFER_CHARS);
    row.Description->SetText(buffer);
    FormatReward(offer, buffer);
    row.Reward->SetText(buffer);
}

void CNNMissionVendor::ClearRow(MissionVendorRow& row)
{
    for (CWinControl* const control :
         {row.Icon, row.IconFrame, row.Box, row.Title, row.Description, row.Reward})
    {
        control->Disable();
        control->Hide();
    }
    row.Icon->SetMesh(MISSION_ICON_MESHES[0], nullptr);
    for (CWinControl* const text : {row.Box, row.Title, row.Description, row.Reward})
        text->SetTextIDs(NO_TEXT);
}

// After a rejected offer the picture stays and the reason takes the place of the text.
// Retail: 0x0048cce0
void CNNMissionVendor::ShowSelected()
{
    wchar_t buffer[TEXT_BUFFER_CHARS];
    if (m_Selected == -1)
    {
        m_MissionReject->SetTextIDs(IDS_MISSION_REJECTED);
        m_MissionDest->SetTextIDs(NO_TEXT);
        m_MissionTitle->SetTextIDs(NO_TEXT);
        m_MissionReward->SetTextIDs(NO_TEXT);
        m_StatusText.Sprintf(buffer, TEXT_BUFFER_CHARS);
        SetPaneText(m_FullText, buffer);
        return;
    }

    MissionVendorProperties const& offer = m_Offers[m_Selected];
    offer.Title.Sprintf(buffer, TEXT_BUFFER_CHARS);
    m_MissionDest->SetText(buffer);
    offer.Description.Sprintf(buffer, TEXT_BUFFER_CHARS);
    m_MissionTitle->SetText(buffer);
    FormatReward(offer, buffer);
    m_MissionReward->SetText(buffer);
    m_MissionReject->SetTextIDs(NO_TEXT);
    offer.Briefing.Sprintf(buffer, TEXT_BUFFER_CHARS);
    SetPaneText(m_FullText, buffer);
    UpdateVideo();
}

// Retail: 0x0048d140
void CNNMissionVendor::UpdateVideo()
{
    if (m_Selected < 0)
    {
        m_MissionIcon->Hide();
        return;
    }

    MissionVendorProperties const& offer = m_Offers[m_Selected];
    char const* const texture = offer.GetIconTexture();
    ResetVideo();
    m_VideoTexture.assign(texture, strlen(texture));

    if (!m_VideoMaterial.Init(VIDEO_MATERIAL_NAME))
        g_Fdump(FDUMP_ERROR, NO_MATERIAL_IN_VENDOR, __FILE__, __LINE__, VIDEO_MATERIAL_NAME);
    m_VideoMaterial.Swap(m_VideoTexture.c_str(), VIDEO_TEXTURE_LIBRARY);

    char const* path = MISSION_ICON_MESHES[0];
    int ids = 0;
    if (offer.MissionClass < (unsigned)MISSION_VENDOR_ICON_COUNT)
    {
        path = MISSION_ICON_MESHES[offer.MissionClass];
        ids = MISSION_VENDOR_ICON_IDS[offer.MissionClass];
    }
    m_MissionIcon->SetMesh(path, nullptr);
    m_MissionIcon->SetToolTipIDs(ids);
    m_MissionIcon->Show();
}

// Retail: 0x0048d360
void CNNMissionVendor::Draw()
{
    if (!m_NoMissions)
    {
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
            child->DrawLayer = NN_LAYER_PANEL;
        // A row that is clicked is drawn over the one under the cursor.
        if (m_HoveredRow >= 0)
            m_Rows[m_HoveredRow].SetDrawLayer(NN_LAYER_HOVERED_ROW);
        if (m_Clicked >= 0)
            SetSelectedDrawLayer(NN_LAYER_CLICKED_ROW);

        CWinControl* iconFrames[MISSION_VENDOR_ROWS];
        CWinControl* boxes[MISSION_VENDOR_ROWS];
        for (int row = 0; row < MISSION_VENDOR_ROWS; ++row)
        {
            iconFrames[row] = m_Rows[row].IconFrame;
            boxes[row] = m_Rows[row].Box;
        }
        CWireStaticControl::JoinColumn(iconFrames, MISSION_VENDOR_ROWS);
        CWireStaticControl::JoinColumn(boxes, MISSION_VENDOR_ROWS);
        m_Background->DrawLayer = NN_LAYER_BACKGROUND;
        m_FullText->DrawLayer = NN_LAYER_DETAIL_TEXT;
    }
    CWinControl::Draw();
}

// Retail: 0x0048d440
void CNNMissionVendor::Update()
{
    CWin3D::Update();
    if (m_CloseRequested)
        CloseWindow();
}

// The board stays open until the server has answered.
// Retail: 0x0048c460
intptr_t CNNMissionVendor::SetProperty(int msg, uintptr_t control, uintptr_t scrollValue)
{
    CWinControl const* const sender = reinterpret_cast<CWinControl const*>(control);
    switch (msg)
    {
    case WIN_PROP_CLOSE_FROM_OUTSIDE:
    {
        CWin3D::DeleteTree(this);
        return 0;
    }
    case WIN_NOTIFY_SCROLL_VALUE:
    {
        if (control == PointerArg(m_SummaryScroll) && (int)scrollValue != m_ScrollOffset)
        {
            m_ScrollOffset = (int)scrollValue;
            RefreshRows();
        }
        return 0;
    }
    case WIN_NOTIFY_HIGHLIGHT:
    case WIN_NOTIFY_UNHIGHLIGHT:
    {
        int const row = FindRow(sender);
        if (row < 0)
            return 0;
        bool const on = msg == WIN_NOTIFY_HIGHLIGHT;
        if (on)
            m_HoveredRow = row;
        else if (m_HoveredRow == row)
            m_HoveredRow = -1;
        m_Rows[row].HighlightOther(sender, on);
        return 0;
    }
    case WIN_NOTIFY_CLICK:
    {
        if (control == PointerArg(m_CloseButton))
        {
            CloseWindow();
            return 0;
        }
        if (control == PointerArg(m_AcceptButton))
        {
            if (m_Selected < 0)
                return 0;
            MissionVendorProperties const& offer = m_Offers[m_Selected];
            g_Server->MissionResponse(offer.OfferID, (pub::Controller::MissionOfferKind)offer.OfferKind,
                                      true, GetPlayerConnectionID());
            return 0;
        }

        // A click on another control selects the row above the first visible one.
        m_Clicked = FindRow(sender);
        m_Selected = m_ScrollOffset + m_Clicked;
        RefreshRows();
        ShowSelected();
        if (m_Selected != -1)
            RevealSelectedOffer();
        return 0;
    }
    default:
        return 0;
    }
}

// Retail: 0x0048d540
bool CNNMissionVendor::OnEvent(unsigned msgID)
{
    if (msgID != USER_STACKABLE_CANCEL)
        return false;
    CloseWindow();
    return true;
}

// Retail: 0x0048c720
void CNNMissionVendor::CloseWindow()
{
    CNavBar::CloseBarService(false);
    CWin3D::DeleteTree(this);
}

// The board closes in the next Update, not from inside of the message handler.
// Retail: 0x0048d4a0
void CNNMissionVendor::OnAcceptResult(MissionVendorAcceptanceInfo const& result)
{
    CNNMissionVendor* const window =
        static_cast<CNNMissionVendor*>(Win3DFindByClassName("NN_MissionVendor"));
    if (window == nullptr)
        return;

    if (result.Accepted)
    {
        window->m_CloseRequested = true;
        return;
    }

    window->m_Selected = -1;
    window->m_StatusText.Destroy();
    window->m_StatusText = result.Reason;
    window->RefreshRows();
    window->ShowSelected();
}
