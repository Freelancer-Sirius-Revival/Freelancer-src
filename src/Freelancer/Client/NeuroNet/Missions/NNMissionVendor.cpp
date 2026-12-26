// The mission board of a bar.
//
// Retail: freelancer.exe, Client\nn\NN_MissionVendor.cpp, class NN_MissionVendor.

#include "NNMissionVendor.h"

#include "Core/Player.h"
#include "KnowledgeMap.h"
#include "Network/LoginMgr.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/MirrorPropertyBucket.h"
#include "Common/MiscUtil.h"
#include "Decomp/TextBuffer.h"
#include "Space/PlayerSpawn.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/TextPane.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "Common/BaseProperties.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Resources/StringIDs.h"

#include <wchar.h>

namespace
{
    CWinfactory<CNNMissionVendor> s_NNMissionVendorFactory("NN_MissionVendor");

    // Why the board is empty. Kept while the board is closed.
    MVEmptyReason s_NoMissionsReason = MV_EMPTY_REASON_NONE;

    const char VIDEO_TEXTURE_LIBRARY[] = "Interface\\NeuroNet\\MissionVendor\\MissionVendor.txm";

    constexpr int TEXT_BUFFER_CHARS = 0x400;

    void FormatReward(const MissionVendorProperties& offer, wchar_t* buffer)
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

    int CountOffers(const MirrorPropertyBucket<MissionVendorProperties>* bucket)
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
        if (GetPlayerShipArchetypeID() == NO_ARCHETYPE_ID)
            return IDS_FUNCTION_NEEDS_SHIP;
        switch (s_NoMissionsReason)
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
{
    m_StatusText.Reset();
}

// Retail: 0x0048b510
CNNMissionVendor::~CNNMissionVendor()
{
    m_StatusText.Destroy();
}

CBarBoard::RowIcon CNNMissionVendor::GetOfferIcon(const MissionVendorProperties& offer)
{
    // Indexed by MissionVendorProperties::MissionClass.
    static const RowIcon icons[] = {
        {HEADLINE_ICON_MESH, 0},
        {"Interface\\NeuroNet\\MissionVendor\\MV_missiondestroy.3db", IDS_MISSION_TYPE_KILL_SHIPS},
        {"Interface\\NeuroNet\\MissionVendor\\MV_missiondestroyinstall.3db",
         IDS_MISSION_TYPE_DESTROY_INSTALLATION},
        {"Interface\\NeuroNet\\MissionVendor\\MV_missionassassinate.3db",
         IDS_MISSION_TYPE_ASSASSINATE},
        {"Interface\\NeuroNet\\MissionVendor\\MV_missiondestroycontra.3db",
         IDS_MISSION_TYPE_DESTROY_CONTRABAND},
        {"Interface\\NeuroNet\\MissionVendor\\MV_missionbounty.3db",
         IDS_MISSION_TYPE_CAPTURE_PRISONER},
        {"Interface\\NeuroNet\\MissionVendor\\MV_missionretrieve.3db",
         IDS_MISSION_TYPE_TRACTOR_LOOT},
    };
    return offer.MissionClass < _countof(icons) ? icons[offer.MissionClass] : icons[0];
}

void CNNMissionVendor::RevealSelected()
{
    const MissionVendorProperties& offer = m_Offers[m_Selected];
    KnowledgeMapRevealFmtStr(&offer.Title);
    KnowledgeMapRevealFmtStr(&offer.Description);
    KnowledgeMapRevealFmtStr(&offer.Briefing);
}

void CNNMissionVendor::CreateAcceptButton()
{
    {
        const Vector position = m_BasePosition + Vector{0.237f, 0.105f, 0.0f};
        CreateTextControl("MissionVendorAcceptText", "ButtonText", &position, nullptr, 0.277f,
                          0.03f, IDS_ACCEPT_JOB, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                          TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector position = m_BasePosition + Vector{0.37f, 0.078f, 0.0f};
        const Vector half = {0.133f, 0.026f, 0.0f};
        m_AcceptButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "MissionVendorAcceptButton",
                                                 "ui_execute_transaction", &position, &half,
                                                 IDS_TIP_ACCEPT_JOB, NO_COMMAND, WIRE_EDGE_DEFAULT);
    }
}

void CNNMissionVendor::CreateRow(int row)
{
    MissionVendorRow& controls = m_Rows[row];
    const Vector rowPos = GetRowPosition(row);

    char name[NAME_CHARS];
    FormatToBuffer(name, "MissionVendorSummaryIcon%d", row);
    controls.Icon = CreateRowIcon(name, row);

    char boxName[NAME_CHARS];
    FormatToBuffer(name, "MissionVendorIconFrame%d", row);
    FormatToBuffer(boxName, "MissionVendorSummaryBox%d", row);
    CreateRowFrames(controls, row, name, boxName, 0.185f, IDS_TIP_SELECT_MISSION);

    FormatToBuffer(name, "MissionVendorSummaryDest%d", row);
    {
        const Vector position = rowPos + Vector{0.195f, 0.017f, 0.0f};
        controls.Title = CreateTextControl(name, "NewsMission", &position, nullptr, 0.49f,
                                           0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                           TEXT_ANCHOR_CENTER);
    }
    FormatToBuffer(name, "MissionVendorSummaryTitle%d", row);
    {
        const Vector position = rowPos + Vector{0.195f, -0.009f, 0.0f};
        controls.Description = CreateTextControl(name, "NewsMission", &position, nullptr, 0.49f,
                                                 0.03f, NO_TEXT, FONT_ALIGN_START, NO_TOOL_TIP,
                                                 TEXT_ANCHOR_CENTER);
    }
    FormatToBuffer(name, "MissionVendorSummaryReward%d", row);
    {
        const Vector position = rowPos + Vector{0.293f, 0.004f, 0.0f};
        controls.Reward = CreateTextControl(name, "NewsMission", &position, nullptr,
                                            0.27f, 0.03f, NO_TEXT, FONT_ALIGN_END,
                                            NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }
}

void CNNMissionVendor::CreateOfferDetails()
{
    CreateList("MissionVendorSummaryScroll");
    {
        const Vector position = m_BasePosition + Vector{-0.493f, 0.0085f, 0.0f};
        m_MissionReject = CreateTextControl("MissionVendorMissionReject", "Normal", &position,
                                            nullptr, 0.7f, 0.03f, IDS_MISSION_REJECTED,
                                            FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector position = m_BasePosition + Vector{-0.494f, 0.022f, 0.0f};
        m_MissionDest = CreateTextControl("MissionVendorMissionDest", "NewsMission", &position,
                                          nullptr, 0.7f, 0.03f, NO_TEXT, FONT_ALIGN_START,
                                          NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector position = m_BasePosition + Vector{-0.494f, -0.006f, 0.0f};
        m_MissionTitle = CreateTextControl("MissionVendorMissionTitle", "NewsMission", &position,
                                           nullptr, 0.7f, 0.03f, NO_TEXT, FONT_ALIGN_START,
                                           NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    {
        const Vector position = m_BasePosition + Vector{0.348f, 0.009f, 0.0f};
        m_MissionReward = CreateTextControl("MissionVendorMissionReward", "NewsMission", &position,
                                            nullptr, 0.2f, 0.03f, NO_TEXT, FONT_ALIGN_END,
                                            NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }
    CreateStory("MissionVendorIcon", "MissionVendorMissionFullText");
}

// Retail: 0x0048b6e0
bool CNNMissionVendor::Create(CWin3D* newParent, void* data)
{
    CreateBackground("MissionVendorBackground");
    CreateCloseButton("MissionVendorCloseButton", {0.584f, 0.455f, 0.0f}, {0.025f, 0.025f, 0.0f},
                      IDS_TIP_CLOSE_JOB_BOARD);
    {
        const Vector position = m_BasePosition + Vector{-0.6f, 0.486f, 0.0f};
        CreateTextControl("MissionVendorTitle", "PageHeader", &position, nullptr, 1.2f, 0.03f,
                          IDS_JOB_BOARD, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    }

    const MirrorPropertyBucket<MissionVendorProperties>* const bucket =
        GetClientLocationBaseMissionOffers(GetClientLocationCurrentBase());
    if (CountOffers(bucket) == 0)
    {
        m_NoMissions = true;
        const unsigned ids = NoMissionsIDs();
        const Vector position = {-0.54f, -0.01f, m_BasePosition.z};
        CreateTextControl("MissionVendorNoMissions", "SubHeader", &position, nullptr, 1.055f, 0.03f,
                          ids, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        PushCancelHandler(0);
        return CWin3D::Create(newParent, data);
    }

    CreateFrames("MissionVendorHeadlinesFrame", "MissionVendorStoryFrame");
    CreateVideoScreen("MissionVendorVideoFrame", "MissionVendorVideoScreen", 0.288f);
    CreateAcceptButton();
    for (int row = 0; row < ROWS; ++row)
        CreateRow(row);
    CreateOfferDetails();

    DrawLayer = NN_LAYER_PANEL;

    LoadOffers();
    RefreshRows();
    ShowSelected();
    RevealSelected();

    PushCancelHandler(0);
    return CWin3D::Create(newParent, data);
}

// A copy, so that the board does not change while it is open.
// Retail: 0x0048c770
void CNNMissionVendor::LoadOffers()
{
    const MirrorPropertyBucket<MissionVendorProperties>* const bucket =
        GetClientLocationBaseMissionOffers(GetClientLocationCurrentBase());
    m_Offers.clear();
    MetaNode<MissionVendorProperties>* node = nullptr;
    while (bucket->List.Traverse(node, true))
        m_Offers.push_back(*node->Data);

    m_ScrollOffset = 0;
    m_Selected = 0;
    m_Scroll->SetScrollRange(0, (int)m_Offers.size() - 1);
}

// Retail: 0x0048c8a0
void CNNMissionVendor::RefreshRows()
{
    for (int row = 0; row < ROWS; ++row)
    {
        const int index = m_ScrollOffset + row;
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

void CNNMissionVendor::ShowOffer(MissionVendorRow& row, const MissionVendorProperties& offer)
{
    EnableRow({row.Icon, row.IconFrame, row.Box, row.Title, row.Description, row.Reward}, true);

    const RowIcon icon = GetOfferIcon(offer);
    row.Icon->SetMesh(icon.Mesh, nullptr);
    row.IconFrame->SetToolTipIDs(icon.ToolTipIDs);
    row.Box->SetToolTipIDs(icon.ToolTipIDs);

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
    EnableRow({row.Icon, row.IconFrame, row.Box, row.Title, row.Description, row.Reward}, false);
    row.Icon->SetMesh(HEADLINE_ICON_MESH, nullptr);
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
        SetPaneText(m_StoryText, buffer);
        return;
    }

    const MissionVendorProperties& offer = m_Offers[m_Selected];
    offer.Title.Sprintf(buffer, TEXT_BUFFER_CHARS);
    m_MissionDest->SetText(buffer);
    offer.Description.Sprintf(buffer, TEXT_BUFFER_CHARS);
    m_MissionTitle->SetText(buffer);
    FormatReward(offer, buffer);
    m_MissionReward->SetText(buffer);
    m_MissionReject->SetTextIDs(NO_TEXT);
    offer.Briefing.Sprintf(buffer, TEXT_BUFFER_CHARS);
    SetPaneText(m_StoryText, buffer);
    ShowPicture(offer.GetIconTexture(), VIDEO_TEXTURE_LIBRARY);
    ShowStoryIcon(GetOfferIcon(offer));
}

// Retail: 0x0048d360
void CNNMissionVendor::Draw()
{
    if (!m_NoMissions)
    {
        SetDrawLayers();
        CWireStaticControl::JoinColumn(m_Rows, ROWS, &MissionVendorRow::IconFrame);
        CWireStaticControl::JoinColumn(m_Rows, ROWS, &MissionVendorRow::Box);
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

void CNNMissionVendor::OnClick(const CWinControl* sender)
{
    if (sender == m_AcceptButton)
    {
        // The board stays open until the server has answered.
        if (m_Selected < 0)
            return;
        const MissionVendorProperties& offer = m_Offers[m_Selected];
        g_Server->MissionResponse(offer.OfferID, (pub::Controller::MissionOfferKind)offer.OfferKind,
                                  true, GetPlayerConnectionID());
        return;
    }

    CBarBoard::OnClick(sender);
}

void CNNMissionVendor::OnNoMissions(MVEmptyReason reason)
{
    s_NoMissionsReason = reason;
}

// The board closes in the next Update, not from inside of the message handler.
// Retail: 0x0048d4a0
void CNNMissionVendor::OnAcceptResult(const MissionVendorAcceptanceInfo& result)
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
