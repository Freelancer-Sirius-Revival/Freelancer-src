// The window of the cargo scan notice and of the pop-ups of a mission.
//
// Retail: freelancer.exe, Client\nn\NN_Messaging.cpp, class NeuroNetMissionMessage.

#include "NNMissionMessage.h"

#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Core/MainCommandHandler.h"
#include "Common/MiscUtil.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNModal.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Server/Pub.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "NeuroNet/CaptionButton.h"
#include "NeuroNet/TextPane.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/NNTextControl.h"

#include "Common/Object.h"
#include "Common/GoodList.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"
#include "Server/IServer.h"
#include "Resources/StringIDs.h"

#include <list>
#include <stdint.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

// What the next window shows.

namespace
{
    TradeGoodID s_NNMissionMessageGood = NO_GOOD_ID;
    WorldObjectID s_NNMissionMessageScanner = NO_OBJECT_ID;
    // POP_UP_BUTTON_* bits
    unsigned s_NNMissionMessageButtons = 0;
    MissionMessageKind s_NNMissionMessageKind = MISSION_MESSAGE_NONE;

    FmtStr s_NNMissionMessageTitle;
    FmtStr s_NNMissionMessageText;

    char const FRAME_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";
    char const SELECT_SOUND[] = "ui_select_item";

    // How long the scan notice stays.
    float s_ScanNoticeSeconds = 20.0f;
    bool s_PopUpPausesInSpace = true;
    bool s_PopUpLocksControls = true;

    const DecompExtended::Key MISSION_MESSAGE_KEYS[] = {
        DecompExtended::Float("CargoScan", "drop_cargo_notice_time", &s_ScanNoticeSeconds, 20.0f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Time the notice of a cargo scan (drop the cargo) stays on screen; "
                            "it closes at once when the scanner is gone or hostile.")
            .AtLeast(0.0),
        DecompExtended::Bool("PopUpDialog", "pause_in_space", &s_PopUpPausesInSpace, true,
                           DecompExtended::SIDE_CLIENT,
                           "A mission pop-up dialog in space pauses the game until it closes."),
        DecompExtended::Bool("PopUpDialog", "lock_controls", &s_PopUpLocksControls, true,
                           DecompExtended::SIDE_CLIENT,
                           "A mission pop-up dialog blocks the flight controls until a button "
                           "closes it."),
    };

    DecompExtended::Registration s_MissionMessageKeysRegistration(MISSION_MESSAGE_KEYS);

    CWinfactory<CNNMissionMessage> s_NNMissionMessageFactory("NeuroNetMissionMessage");

    // The open window, or null.
    CNNMissionMessage* s_NNMissionMessage = nullptr;
} // namespace

// Retail: 0x0048a130
void NNMissionMessageDestroy()
{
    // The destructor of the window clears the pointer.
    CNNMissionMessage* const window = s_NNMissionMessage;
    if (window == nullptr)
        return;
    g_NNScreenUp = false;
    CWin3D::DeleteTree(window);
}

// The number in the notice is that of the first stack of the good.
// Retail: 0x0048a180
void NNMissionMessageShowScanNotice(WorldObjectID scannerID, TradeGoodID goodID)
{
    s_NNMissionMessageScanner = scannerID;
    s_NNMissionMessageGood = goodID;

    FmtStr notice;
    int count = 0;

    std::list<EquipDesc> const cargo(GetPlayerEquipDescList().GetItems());
    for (EquipDesc const& item : cargo)
    {
        if (Arch2Good(item.ArchID) == goodID)
        {
            count = item.Count;
            break;
        }
    }

    notice.BeginMadLib(IDS_SCAN_DEMAND);
    notice.AppendGood(s_NNMissionMessageGood);
    notice.AppendString(IDS_OPEN_PARENTHESIS);
    notice.AppendInt((unsigned)count);
    notice.AppendString(IDS_CLOSE_PARENTHESIS);

    NNMissionMessageDestroy();

    s_NNMissionMessageText = notice;
    s_NNMissionMessageKind = MISSION_MESSAGE_SCAN_NOTICE;
    WinFactoryCreate("NeuroNetMissionMessage", "NeuroNetMissionMessage", nullptr, nullptr);
}

// Retail: 0x0048a380
void NNMissionMessagePopUp(FmtStr const* title, FmtStr const* text, unsigned buttons)
{
    s_NNMissionMessageTitle = *title;
    s_NNMissionMessageButtons = buttons;
    if (g_NNMainButton != nullptr)
        g_NNMainButton->ResetPanel();
    NNMissionMessageDestroy();
    s_NNMissionMessageText = *text;
    s_NNMissionMessageKind = MISSION_MESSAGE_POP_UP;
    WinFactoryCreate("NeuroNetMissionMessage", "NeuroNetMissionMessage", nullptr, nullptr);
}

CNNMissionMessage::CNNMissionMessage()
{
    s_NNMissionMessage = this;
}

// Retail: 0x0048a440
CNNMissionMessage::~CNNMissionMessage()
{
    s_NNMissionMessage = nullptr;
    if (m_PausedGame)
    {
        m_PausedGame = false;
        NNModalResumeGame(m_SavedCursorDrawFlag);
    }
}

// The title is the name of the pilot who scans.
void CNNMissionMessage::ShowScannerName()
{
    CClientGameobj const* const scanner = ClientObjDB_FindObject(s_NNMissionMessageScanner, ANY_GAMEOBJ_KIND);
    if (scanner == nullptr)
        return;
    CBase const* const base = scanner;
    CObject const* const object = base->Cobject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;

    std::wstring const pilot = GetShipPilotNameWhole(object);
    if (!pilot.empty())
        m_Title->SetText(pilot.c_str());
}

void CNNMissionMessage::CreateCloseButton()
{
    Vector const position = {0.401f, 0.237f, 0.0f};
    Vector const extents = {0.018f, 0.018f, 0.0f};
    m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "MissionCloseButton", CLOSE_MESH,
                                        nullptr, SELECT_SOUND, nullptr, &position, nullptr,
                                        &extents, IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);
}

// s_NNMissionMessageButtons selects the answers.
void CNNMissionMessage::CreateAnswerButtons()
{
    if ((s_NNMissionMessageButtons & POP_UP_BUTTON_YES) != 0)
    {
        m_YesButton = CreateCaptionButton(
            this, {"MMYesButton", "MMYesText", {-0.23f, -0.209f, 0.0f}, 0.1f,
                   {-0.33f, -0.187f, 0.0f}, 0.198f, IDS_YES, IDS_TIP_MISSION_OFFER_ACCEPT}).Button;
    }
    if ((s_NNMissionMessageButtons & POP_UP_BUTTON_NO) != 0)
    {
        m_NoButton = CreateCaptionButton(
            this, {"MMNoButton", "MMNoText", {0.0f, -0.209f, 0.0f}, 0.1f,
                   {-0.098f, -0.187f, 0.0f}, 0.198f, IDS_NO, IDS_TIP_MISSION_OFFER_DECLINE}).Button;
    }
    if ((s_NNMissionMessageButtons & POP_UP_BUTTON_LATER) != 0)
    {
        m_LaterButton = CreateCaptionButton(
            this, {"MMLaterButton", "MMLaterText", {0.23f, -0.209f, 0.0f}, 0.1f,
                   {0.132f, -0.187f, 0.0f}, 0.198f, IDS_LATER,
                   IDS_TIP_MISSION_OFFER_POSTPONE}).Button;
    }
    if ((s_NNMissionMessageButtons & POP_UP_BUTTON_CLOSE) != 0)
    {
        CreateCloseButton();
        m_OkButton = CreateCaptionButton(
            this, {"MMOkButton", "MMOkText", {-0.012f, -0.209f, 0.0f}, 0.1f,
                   {-0.109f, -0.187f, 0.0f}, 0.195f, IDS_OK, NO_TOOL_TIP}).Button;
    }
}

void CNNMissionMessage::CreateScanNoticeButtons()
{
    m_DropCargoButton = CreateCaptionButton(
        this, {"DropCargoButton", "DropCargoText", {-0.184f, -0.209f, 0.0f}, 0.133f,
               {-0.313f, -0.187f, 0.0f}, 0.26f, IDS_DROP_CARGO,
               IDS_TIP_DROP_THE_REQUESTED_CARGO}).Button;
    m_CancelButton = CreateCaptionButton(
        this, {"DCCancelButton", "DCCancelText", {0.18f, -0.209f, 0.0f}, 0.133f,
               {0.05f, -0.187f, 0.0f}, 0.26f, IDS_CANCEL, IDS_TIP_DONT_DROP_REQUESTED_CARGO}).Button;
}

// Retail: 0x0048a4c0
bool CNNMissionMessage::Create(CWin3D*, void* data)
{
    m_Kind = s_NNMissionMessageKind;
    SetMesh(FRAME_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    if (m_Kind == MISSION_MESSAGE_POP_UP)
    {
        if (s_PopUpPausesInSpace && !IsPlayerDocked())
        {
            m_SavedCursorDrawFlag = NNModalPauseGame();
            m_PausedGame = true;
        }
        if (s_PopUpLocksControls)
            g_NNScreenUp = true;
        SetClientMouseCursorDrawFlag(true);
        MouseSetCursor("Arrow", false);
    }

    DrawSubLayer = 6;
    DrawLayer = 1;

    if (m_Kind != MISSION_MESSAGE_POP_UP)
        CreateCloseButton();

    unsigned titleIDs = IDS_MISSION_RESULT_FAILURE;
    if (m_Kind == MISSION_MESSAGE_SCAN_NOTICE)
        titleIDs = 0;
    Vector const titlePosition = {-0.417f, 0.258f, 0.0f};
    m_Title = CreateTextControl("MissionMessageTitle", "PageHeader", &titlePosition, nullptr,
                                0.837f, 0.06f, titleIDs, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                TEXT_ANCHOR_TOP_LEFT);

    if (m_Kind == MISSION_MESSAGE_POP_UP)
    {
        std::wstring title = FmtStrText(s_NNMissionMessageTitle);
        CharUpperW(title.data());
        m_Title->SetText(title.c_str());

        CreateAnswerButtons();
    }

    if (m_Kind == MISSION_MESSAGE_SCAN_NOTICE)
    {
        CreateScanNoticeButtons();
        ShowScannerName();
    }

    Vector const textOffset = {-0.39f, 0.276f, -1.288f};
    m_Text = CreateRichTextWin("MissionMessageText", 0.77f, 0.37f, &textOffset,
                               RICH_TEXT_AUTO_SCROLLBAR);

    SetPaneText(m_Text, FmtStrText(s_NNMissionMessageText).c_str());

    SetOffset(0.0f, 0.076f, -1.288f);
    SetPosition(&Placement.translation);

    NNCloseOpenPanels();

    return CWin3D::Create(m_Parent, data);
}

// Retail: 0x0048adf0
void CNNMissionMessage::Update()
{
    CWin3D::Update();

    // Another panel replaces the window; for a pop-up that counts as Later. A window that paused
    // the game stays.
    if (!m_PausedGame &&
        (NNMainButtonHasActivePanel() || CNavBar::HasServiceWindow()))
    {
        if (m_Kind == MISSION_MESSAGE_POP_UP)
            g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_LATER);
        CWin3D::DeleteTree(this);
        return;
    }

    // The notice closes after s_ScanNoticeSeconds, or at once when the scanner is gone or hostile.
    if (m_Kind != MISSION_MESSAGE_SCAN_NOTICE)
        return;
    IObjRW const* const player = GetPlayerObjRW();
    CClientGameobj const* const scanner = ClientObjDB_FindObject(s_NNMissionMessageScanner, ANY_GAMEOBJ_KIND);
    bool scannerOk = false;
    if (scanner != nullptr && player != nullptr)
    {
        CBase const* const base = scanner;
        CObject const* const object = base->Cobject();
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE) &&
            GetAttitudeClass(player, scanner) != ATTITUDE_HOSTILE)
        {
            scannerOk = true;
        }
    }
    if (!scannerOk)
        m_Elapsed = s_ScanNoticeSeconds;

    m_Elapsed += (float)GetClientFrameTimeCapped();
    if (m_Elapsed > s_ScanNoticeSeconds)
        CWin3D::DeleteTree(this);
}

// Retail: 0x0048af10
void CNNMissionMessage::Draw()
{
    if (GetClientMouseCursorDrawFlag())
        CWinControl::Draw();
}

// Retail: 0x0048af30
intptr_t CNNMissionMessage::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                            uintptr_t /*value*/)
{
    if (event != WIN_NOTIFY_CLICK)
        return 0;

    if (sender == m_DropCargoButton)
    {
        // Drops the whole stack. Equipment that is mounted or belongs to a mission stays.
        GameArchetypeID const arch = Good2Arch(s_NNMissionMessageGood);
        if (arch != NO_ARCHETYPE_ID)
        {
            EquipDesc const* const desc = FindPlayerNonMissionEquip(arch);
            IObjRW* const player = GetPlayerObjRW();
            if (desc != nullptr && !desc->Equipped && player != nullptr)
            {
                IObjAffect* const affect = player;
                affect->JettisonCargo(desc->ID, desc->Count, GetPlayerConnectionID());
            }
        }
    }
    else if (sender == m_CancelButton)
    {
    }
    else if (sender == m_YesButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_YES);
        g_NNScreenUp = false;
    }
    else if (sender == m_NoButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_NO);
        g_NNScreenUp = false;
    }
    else if (sender == m_LaterButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_LATER);
        g_NNScreenUp = false;
    }
    else if (sender == m_CloseButton || sender == m_OkButton)
    {
        g_NNScreenUp = false;
        if (s_NNMissionMessageKind == MISSION_MESSAGE_POP_UP)
            g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_CLOSE);
    }
    else
    {
        return 0;
    }

    CWin3D::DeleteTree(this);
    return 1;
}
