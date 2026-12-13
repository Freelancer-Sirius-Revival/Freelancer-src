// The scan notice and mission pop-up window: Create, update, draw and the button handling. See
// NNMissionMessage.h.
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
#include "Interface/Controls/TextScratch.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Server/Pub.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "NeuroNet/Chat/ChatInit.h"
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

// ---------------------------------------------------------------------------------------------
// The builders' state.

// Helpers local to this file.
namespace
{
    unsigned s_NNMissionMessageGood = 0;      // the scanned good (KIND_SCAN_NOTICE)
    unsigned s_NNMissionMessageScanner = 0;   // the scanning object's id
    // KIND_POP_UP: the POP_UP_BUTTON_* bits (yes, no, later, ok).
    unsigned s_NNMissionMessageButtons = 0;
    int s_NNMissionMessageKind = 0;           // KIND_SCAN_NOTICE or KIND_POP_UP, read by Create

    // KIND_POP_UP's title.
    FmtStr s_NNMissionMessageTitle;
    // The text.
    FmtStr s_NNMissionMessageText;

    int const KIND_SCAN_NOTICE = 4;
    int const KIND_POP_UP = 6;

    char const FRAME_MESH[] = "Interface\\NeuroNet\\Inventory\\CHAR_infowindow.cmp";
    char const CLOSE_MESH[] = "Interface\\NeuroNet\\Inventory\\x.3db";
    char const SELECT_SOUND[] = "ui_select_item";
    char const BUTTON_TEXT_STYLE[] = "ButtonText";

    // The time the scan notice stays up; a gone or hostile scanner sets its elapsed time to it.
    float s_ScanNoticeSeconds = 20.0f;
    // A pop-up dialog in space pauses the game; a pop-up locks the flight controls.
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
                           "A mission pop-up dialog takes the flight controls until a button "
                           "closes it."),
    };

    DecompExtended::Registration s_MissionMessageKeysRegistration(MISSION_MESSAGE_KEYS);
} // namespace

CWinfactory<CNNMissionMessage> g_NNMissionMessageFactory("NeuroNetMissionMessage");

// ---------------------------------------------------------------------------------------------
// The builders.

// The notice shows the count of the first matching stack. The drop button checks eligibility later.
// Retail: 0x0048a180
void NNMissionMessageShowScanNotice(unsigned scannerID, unsigned goodID)
{
    s_NNMissionMessageScanner = scannerID;
    s_NNMissionMessageGood = goodID;

    FmtStr notice;
    int count = 0;

    // A copy of the player's equipment list is searched and kept to the end of the function, as
    // in the original.
    std::list<EquipDesc> const cargo(GetPlayerEquipDescList().GetItems());
    for (std::list<EquipDesc>::const_iterator it = cargo.begin(); it != cargo.end(); ++it)
    {
        if (Arch2Good(it->ArchID) == goodID)
        {
            count = it->Count;
            break;
        }
    }

    // The good goes in by reference to s_NNMissionMessageGood itself.
    notice.BeginMadLib(0x51e);
    notice.AppendGood(s_NNMissionMessageGood);
    notice.AppendString(0x3ca);
    notice.AppendInt((unsigned)count);
    notice.AppendString(0x3cb);
    notice.EndMadLib();

    NNMissionMessageDestroy();

    s_NNMissionMessageText = notice;
    s_NNMissionMessageKind = KIND_SCAN_NOTICE;
    WinFactoryCreate("NeuroNetMissionMessage", "NeuroNetMissionMessage", nullptr, nullptr);
}

// Replace the current message and close any open main panel before showing the new dialog.
// Retail: 0x0048a380
void NNMissionMessagePopUp(FmtStr const* title, FmtStr const* text, unsigned buttons)
{
    s_NNMissionMessageTitle = *title;
    s_NNMissionMessageButtons = buttons;
    if (g_NNMainButton != nullptr)
        g_NNMainButton->ResetPanel();
    NNMissionMessageDestroy();
    s_NNMissionMessageText = *text;
    s_NNMissionMessageKind = KIND_POP_UP;
    WinFactoryCreate("NeuroNetMissionMessage", "NeuroNetMissionMessage", nullptr, nullptr);
}

// ---------------------------------------------------------------------------------------------
// CNNMissionMessage

CNNMissionMessage::CNNMissionMessage()
    : m_SavedCursorDrawFlag(0)
    , m_CloseButton(nullptr)
    , m_Title(nullptr)
    , m_Text(nullptr)
    , m_DropCargoButton(nullptr)
    , m_DropCargoText(nullptr)
    , m_CancelButton(nullptr)
    , m_CancelText(nullptr)
    , m_YesButton(nullptr)
    , m_NoButton(nullptr)
    , m_LaterButton(nullptr)
    , m_OkButton(nullptr)
    , m_Kind(0)
    , m_Elapsed(0.0f)
    , m_PausedGame(0)
{
    // Every member starts at zero. The original sets only m_Elapsed and m_PausedGame and leaves
    // the rest as allocated, though Create writes only the controls its kind uses and
    // SetProperty compares against all of them.
    g_NNMissionMessage = this;
}

// Retail: 0x0048a440
CNNMissionMessage::~CNNMissionMessage()
{
    g_NNMissionMessage = nullptr;
    if (m_PausedGame != 0)
    {
        m_PausedGame = 0;
        NNModalResumeGame(m_SavedCursorDrawFlag);
    }
}

// Only a mission pop-up can pause flight. Its destructor resumes a game paused here.
// Retail: 0x0048a4c0
bool CNNMissionMessage::Create(CWin3D* newParent, void* data)
{
    (void)newParent;

    m_Kind = s_NNMissionMessageKind;
    SetMesh(FRAME_MESH, 0);
    WinControlHalfExtentsFromMesh(&HalfExtents, &m_MeshHolder);

    // The pop-up needs the cursor. In space the game also pauses (undone by the dtor).
    if (m_Kind == KIND_POP_UP)
    {
        if (s_PopUpPausesInSpace && !IsPlayerDocked())
        {
            m_SavedCursorDrawFlag = NNModalPauseGame();
            m_PausedGame = 1;
        }
        if (s_PopUpLocksControls)
            g_NNScreenUp = true;
        SetClientMouseCursorDrawFlag(1);
        MouseSetCursor("Arrow", false);
    }

    DrawSubLayer = 6;
    DrawLayer = 1;

    // Every kind but the pop-up has the close box.
    Vector const closePosition = {0.401f, 0.237f, 0.0f};
    Vector const closeExtents = {0.018f, 0.018f, 0.0f};
    if (m_Kind != KIND_POP_UP)
    {
        m_CloseButton = CreateButtonControl(BUTTON_FLAGS_NONE, "MissionCloseButton", CLOSE_MESH,
                                            nullptr, SELECT_SOUND, nullptr, &closePosition, nullptr,
                                            &closeExtents, IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);
    }

    unsigned titleIDs = 0x412;
    if (m_Kind == 3 || m_Kind == 1)
        titleIDs = 0x4cf;
    if (m_Kind == KIND_SCAN_NOTICE)
        titleIDs = 0;
    Vector const titlePosition = {-0.417f, 0.258f, 0.0f};
    m_Title = CreateTextControl("MissionMessageTitle", "PageHeader", &titlePosition, nullptr,
                                0.837f, 0.06f, 1.5f, titleIDs, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                TEXT_ANCHOR_TOP_LEFT);

    // The answer buttons share one size; each caption sits below its button.
    Vector const answerExtents = {0.1f, 0.026f, 0.0f};
    float const captionHeight = 0.03f;
    float const captionFontScale = 1.9f;

    if (m_Kind == KIND_POP_UP)
    {
        // The server's title, upper-cased.
        s_NNMissionMessageTitle.Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
        CharUpperW(g_NNTextScratchB);
        m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);

        if ((s_NNMissionMessageButtons & POP_UP_BUTTON_YES) != 0)
        {
            Vector const yesPosition = {-0.23f, -0.209f, 0.0f};
            m_YesButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "MMYesButton", SELECT_SOUND, &yesPosition, &answerExtents,
                IDS_TIP_MISSION_OFFER_ACCEPT, NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const captionPosition = {-0.33f, -0.187f, 0.0f};
            CreateTextControl("MMYesText", BUTTON_TEXT_STYLE, &captionPosition, nullptr, 0.198f,
                              captionHeight, captionFontScale, IDS_YES, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                              TEXT_ANCHOR_TOP_LEFT);
        }
        if ((s_NNMissionMessageButtons & POP_UP_BUTTON_NO) != 0)
        {
            Vector const noPosition = {0.0f, -0.209f, 0.0f};
            m_NoButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "MMNoButton", SELECT_SOUND, &noPosition, &answerExtents,
                IDS_TIP_MISSION_OFFER_DECLINE, NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const captionPosition = {-0.098f, -0.187f, 0.0f};
            CreateTextControl("MMNoText", BUTTON_TEXT_STYLE, &captionPosition, nullptr, 0.198f,
                              captionHeight, captionFontScale, IDS_NO, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                              TEXT_ANCHOR_TOP_LEFT);
        }
        if ((s_NNMissionMessageButtons & POP_UP_BUTTON_LATER) != 0)
        {
            Vector const laterPosition = {0.23f, -0.209f, 0.0f};
            m_LaterButton = CreateWireButtonControl(
                WIRE_FLAGS_NONE, "MMLaterButton", SELECT_SOUND, &laterPosition, &answerExtents,
                IDS_TIP_MISSION_OFFER_POSTPONE, NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const captionPosition = {0.132f, -0.187f, 0.0f};
            CreateTextControl("MMLaterText", BUTTON_TEXT_STYLE, &captionPosition, nullptr, 0.198f,
                              captionHeight, captionFontScale, IDS_LATER, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                              TEXT_ANCHOR_TOP_LEFT);
        }
        // Ok comes with the close box after all.
        if ((s_NNMissionMessageButtons & POP_UP_BUTTON_CLOSE) != 0)
        {
            m_CloseButton = CreateButtonControl(
                BUTTON_FLAGS_NONE, "MissionCloseButton", CLOSE_MESH, nullptr, SELECT_SOUND, nullptr,
                &closePosition, nullptr, &closeExtents, IDS_TIP_CLOSE, NO_TOOL_TIP, NO_COMMAND);
            Vector const okPosition = {-0.012f, -0.209f, 0.0f};
            m_OkButton = CreateWireButtonControl(WIRE_FLAGS_NONE, "MMOkButton", SELECT_SOUND,
                                                 &okPosition, &answerExtents, NO_TOOL_TIP,
                                                 NO_COMMAND, WIRE_EDGE_DEFAULT);
            Vector const captionPosition = {-0.109f, -0.187f, 0.0f};
            CreateTextControl("MMOkText", BUTTON_TEXT_STYLE, &captionPosition, nullptr, 0.195f,
                              captionHeight, captionFontScale, IDS_OK, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                              TEXT_ANCHOR_TOP_LEFT);
        }
    }

    if (m_Kind == KIND_SCAN_NOTICE)
    {
        Vector const extents = {0.133f, 0.026f, 0.0f};
        Vector const dropPosition = {-0.184f, -0.209f, 0.0f};
        m_DropCargoButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "DropCargoButton", SELECT_SOUND, &dropPosition, &extents,
            IDS_TIP_DROP_THE_REQUESTED_CARGO, NO_COMMAND, WIRE_EDGE_DEFAULT);
        Vector const dropTextPosition = {-0.313f, -0.187f, 0.0f};
        m_DropCargoText = CreateTextControl(
            "DropCargoText", BUTTON_TEXT_STYLE, &dropTextPosition, nullptr, 0.26f, captionHeight,
            captionFontScale, IDS_DROP_CARGO, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        Vector const cancelPosition = {0.18f, -0.209f, 0.0f};
        m_CancelButton = CreateWireButtonControl(
            WIRE_FLAGS_NONE, "DCCancelButton", SELECT_SOUND, &cancelPosition, &extents,
            IDS_TIP_DONT_DROP_REQUESTED_CARGO, NO_COMMAND, WIRE_EDGE_DEFAULT);
        Vector const cancelTextPosition = {0.05f, -0.187f, 0.0f};
        m_CancelText = CreateTextControl("DCCancelText", BUTTON_TEXT_STYLE, &cancelTextPosition,
                                         nullptr, 0.26f, captionHeight, captionFontScale, IDS_CANCEL,
                                         FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);

        // A scanner that is still present and passes the CLASS_SIMPLE test gives its pilot
        // name as the title.
        CClientGameobj* const scanner = ClientObjDB_FindObject(s_NNMissionMessageScanner, 0);
        if (scanner != nullptr)
        {
            CBase const* const base = scanner;
            CObject const* const object = base->Cobject();
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
            {
                // The name's buffer is freed on every way out of the block.
                struct PilotName
                {
                    HUDWideText Name;
                    ~PilotName()
                    {
                        if (Name.Text != nullptr)
                            free(Name.Text);
                    }
                };
                PilotName pilot = {{nullptr, 0}};
                GetShipPilotNameWhole(object, &pilot.Name);
                if (pilot.Name.Text != nullptr && pilot.Name.Text[0] != 0)
                {
                    wcscpy(g_NNTextScratchB, pilot.Name.Text);
                    m_Title->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
                }
            }
        }
    }

    Vector const textOffset = {-0.39f, 0.276f,
                               -1.288f};
    m_Text = CreateRichTextWin("MissionMessageText", 0.77f, 0.37f, &textOffset,
                               RICH_TEXT_AUTO_SCROLLBAR);

    // The list takes a clone of the body style node.
    s_NNMissionMessageText.Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    RenderDisplayList body;
    {
        CStyleNode const style(TEXT_STYLE_BODY);
        RdlAppendClone(body, style);
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          body, false);

    m_Text->SetScrollOrigin(0, 0);
    m_Text->ClearContent();
    m_Text->AppendContent(body);

    SetOffset(0.0f, 0.076f, -1.288f);
    SetPosition(&Placement.translation);

    NNMainButtonOnModalOpen();
    CNavBar::CloseBarService(true);

    // CWin3D::Create with the window's own m_Parent, not the one Create was given (the factory
    // is always called with null, so it is a root window).
    return CWin3D::Create(m_Parent, data);
}

// An unpaused pop-up answers Later when displaced. Scan notices also expire on their own timer.
// Retail: 0x0048adf0
void CNNMissionMessage::Update()
{
    CWin3D::Update();

    // Unless this window paused the game, another NeuroNet panel or a base-service window takes
    // it down; a pop-up answers "later" (4) first.
    if (m_PausedGame == 0 &&
        (NNMainButtonHasActivePanel() || CNavBar::HasServiceWindow()))
    {
        if (m_Kind == KIND_POP_UP)
            g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_LATER);
        CWin3D::DeleteTree(this);
        return;
    }

    // The scan notice counts its s_ScanNoticeSeconds. A scanner that is gone, fails the class test, or
    // hostile (GetAttitudeClass == -1) sets the count to that time at once, so any running frame
    // time closes it.
    if (m_Kind != KIND_SCAN_NOTICE)
        return;
    IObjRW const* const player = GetPlayerObjRW();
    CClientGameobj* const scanner = ClientObjDB_FindObject(s_NNMissionMessageScanner, 0);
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

    // The sum is compared in double, before it is rounded to float, as in the original.
    double const sum = GetClientFrameTimeCapped() + (double)m_Elapsed;
    m_Elapsed = (float)sum;
    if (sum > (double)s_ScanNoticeSeconds)
        CWin3D::DeleteTree(this);
}

// Retail: 0x0048af10
void CNNMissionMessage::Draw()
{
    // Drawn only while the cursor is drawn.
    if (GetClientMouseCursorDrawFlag() != 0)
        CWinControl::Draw();
}

// Send the chosen pop-up reply or handle the scan request before deleting the window.
// Retail: 0x0048af30
intptr_t CNNMissionMessage::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // Nothing reaches CWinControl::SetProperty.
    (void)b;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;

    CWinControl* const clicked = reinterpret_cast<CWinControl*>(a);
    if (clicked == m_DropCargoButton)
    {
        // Jettison all of the player's first non-mission, unmounted item of the scanned good.
        unsigned const arch = Good2Arch(s_NNMissionMessageGood);
        if (arch != 0)
        {
            EquipDesc* const desc = FindPlayerNonMissionEquip(arch);
            IObjRW* const player = GetPlayerObjRW();
            if (desc != nullptr && !desc->Equipped && player != nullptr)
            {
                IObjAffect* const affect = player;
                affect->JettisonCargo(desc->ID, desc->Count, (int)GetPlayerConnectionID());
            }
        }
    }
    else if (clicked == m_CancelButton)
    {
        // Just close.
    }
    else if (clicked == m_YesButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_YES);
        g_NNScreenUp = false;
    }
    else if (clicked == m_NoButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_NO);
        g_NNScreenUp = false;
    }
    else if (clicked == m_LaterButton)
    {
        g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_LATER);
        g_NNScreenUp = false;
    }
    else if (clicked == m_CloseButton || clicked == m_OkButton)
    {
        // The kind is read from s_NNMissionMessageKind, not m_Kind. A pop-up answers "close"
        // (8); kinds 0 and 5 (no builder sets either) end the game loop.
        int const currentKind = s_NNMissionMessageKind;
        g_NNScreenUp = false;
        if (currentKind == KIND_POP_UP)
        {
            g_Server->PopUpDialog(GetPlayerConnectionID(), POP_UP_BUTTON_CLOSE);
            g_NNScreenUp = false;
        }
        else if (currentKind == 0 || currentKind == 5)
        {
            SetClientQuitRequested(true);
        }
    }
    else
    {
        return 0;
    }

    CWin3D::DeleteTree(this);
    return 1;
}
