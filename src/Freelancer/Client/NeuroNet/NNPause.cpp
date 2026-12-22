// The pause window: building its buttons, the per-frame update, key handling and DoAction. See
// NNPause.h.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#include "NNPause.h"

#include "Core/FrameTimer.h"
#include "GameFlow/Thorn/Script.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/Controls/WireControls.h"
#include "Interface/Pages/MenuNavState.h"
#include "NNLoadSave.h"
#include "GameFlow/LocationController.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/Dialogs/NNConfirm.h"
#include "Core/Player.h"
#include "NNModal.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Space/PlayerBehavior.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <windows.h>

CWinfactory<CNNPause> g_NNPauseFactory("NN_Pause");

// Constants and helpers local to this file.
namespace
{
    char const PAUSE_BLACK_PLANE_MESH[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";
    char const PAUSE_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\escapewindow2.cmp";

    // The pause menu (F1) opens in space in multiplayer.
    bool s_PauseMenuInSpaceMultiplayer = true;

    const DecompExtended::Key PAUSE_KEYS[] = {
        DecompExtended::Bool("Interface", "pause_menu_in_space_multiplayer",
                           &s_PauseMenuInSpaceMultiplayer, true, DecompExtended::SIDE_CLIENT,
                           "Allow the multiplayer pause menu to open in space. Disable "
                           "to limit it to bases. Single player is unaffected."),
    };

    DecompExtended::Registration s_PauseKeysRegistration(PAUSE_KEYS);

    // The button count of the single player menu outside a base (no Save); its rows are spaced
    // wider.
    constexpr int SHORT_MENU_BUTTONS = 4;

    // The caption and the tool tip of an action's row. False for an action without a row.
    bool FindActionTexts(PauseAction action, unsigned& outCaptionIDs, unsigned& outToolTipIDs)
    {
        switch (action)
        {
        case PAUSE_ACTION_RESUME:
            outCaptionIDs = IDS_PAUSE_RESUME_GAME;
            outToolTipIDs = IDS_TIP_PAUSE_RESUME;
            return true;
        case PAUSE_ACTION_SAVE:
            outCaptionIDs = IDS_PAUSE_SAVE_GAME;
            outToolTipIDs = IDS_TIP_PAUSE_SAVE;
            return true;
        case PAUSE_ACTION_LOAD:
            outCaptionIDs = IDS_PAUSE_LOAD_GAME;
            outToolTipIDs = IDS_TIP_PAUSE_LOAD;
            return true;
        case PAUSE_ACTION_OPTIONS:
            outCaptionIDs = IDS_PAUSE_OPTIONS;
            outToolTipIDs = IDS_TIP_PAUSE_OPTIONS;
            return true;
        case PAUSE_ACTION_MAIN_MENU:
            outCaptionIDs = IDS_PAUSE_QUIT_TO_MAIN_MENU;
            outToolTipIDs = IDS_TIP_PAUSE_MAIN_MENU;
            return true;
        case PAUSE_ACTION_SELECT_CHARACTER:
            outCaptionIDs = IDS_PAUSE_SELECT_NEW_CHARACTER;
            outToolTipIDs = IDS_TIP_PAUSE_SELECT_CHARACTER;
            return true;
        case PAUSE_ACTION_LEAVE_SERVER:
            outCaptionIDs = IDS_PAUSE_SELECT_NEW_SERVER;
            outToolTipIDs = IDS_TIP_PAUSE_SELECT_SERVER;
            return true;
        default:
            return false;
        }
    }
} // namespace

CNNPause::CNNPause()
    : m_CursorDrawFlag(false)
    , m_ClosePending(false)
    , m_Title(nullptr)
{
    for (int index = 0; index < MAX_BUTTONS; ++index)
    {
        m_ButtonBox[index] = nullptr;
        m_ButtonText[index] = nullptr;
        m_ButtonAction[index] = PAUSE_ACTION_NONE;
    }
}

// Retail: 0x004a6b20
CNNPause::~CNNPause()
{
    HUDPopInputFocus(this);
}

int CNNPause::ChooseButtonActions()
{
    int count = 0;
    if (SinglePlayer())
    {
        // CanSkipAll is asked whether docked or not.
        bool const docked = GetClientLocationCurrentBase() != 0;
        bool const canSkip = g_GFScriptManager.CanSkipAll();
        if (canSkip && docked)
        {
            m_ButtonAction[1] = PAUSE_ACTION_SAVE;
            m_ButtonAction[2] = PAUSE_ACTION_LOAD;
            m_ButtonAction[3] = PAUSE_ACTION_OPTIONS;
            m_ButtonAction[4] = PAUSE_ACTION_MAIN_MENU;
            count = MAX_BUTTONS;
        }
        else
        {
            m_ButtonAction[1] = PAUSE_ACTION_LOAD;
            m_ButtonAction[2] = PAUSE_ACTION_OPTIONS;
            m_ButtonAction[3] = PAUSE_ACTION_MAIN_MENU;
            count = SHORT_MENU_BUTTONS;
        }
    }
    else
    {
        m_ButtonAction[1] = PAUSE_ACTION_SELECT_CHARACTER;
        m_ButtonAction[2] = PAUSE_ACTION_LEAVE_SERVER;
        m_ButtonAction[3] = PAUSE_ACTION_OPTIONS;
        m_ButtonAction[4] = PAUSE_ACTION_MAIN_MENU;
        count = MAX_BUTTONS;
    }
    m_ButtonAction[0] = PAUSE_ACTION_RESUME;
    return count;
}

// Choose the menu rows for the current game mode before taking input focus.
// Retail: 0x004a6ba0
bool CNNPause::Create(CWin3D* newParent, void* data)
{
    // No g_NNKeepPanelOpen test before closing the main button's panel here, unlike NN_Exit.
    NNMainButtonOnModalOpen();
    CNavBar::CloseBarService(true);
    NNRolloverHideGlobal();
    MouseSetCursor("arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const planePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "Pause_BlackPlane", PAUSE_BLACK_PLANE_MESH, &planePosition, nullptr, &zero, &zero);

    Vector const framePosition = {0.0f, 0.009000003f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "PauseFrame", PAUSE_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    // {-2^-26, 0.22, -1}, 0.35 x 0.03, 2.7.
    Vector const titlePosition = {-0.000000014901161f, 0.22000001f, -1.0f};
    m_Title = CreateTextControl("PauseTitle", "PageHeader", &titlePosition, nullptr, 0.35f, 0.03f,
                                2.7f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    int const count = ChooseButtonActions();

    // Row origin / step: 0.149 / 0.0825, or 0.128375 / 0.09625 for four rows.
    float rowOrigin = 0.149f;
    float rowStep = 0.0825f;
    if (count == SHORT_MENU_BUTTONS)
    {
        rowOrigin = 0.12837501f;
        rowStep = 0.096250005f;
    }

    // Y = origin - i * step, kept in the x87 registers and stored once as float.
    for (int index = 0; index < count; ++index)
    {
        float const rowY = (float)((double)rowOrigin -
                                              (double)index *
                                                  (double)rowStep);
        char name[0x100];

        sprintf(name, "PauseButtonBox%d", index);
        Vector const boxPosition = {0.0f, rowY, -1.0f};
        Vector const boxExtents = {0.175f, 0.028f, 0.0f};
        m_ButtonBox[index] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, nullptr, &boxPosition,
                                                     &boxExtents, NO_TOOL_TIP, NO_COMMAND,
                                                     WIRE_EDGE_DEFAULT);
        // The last box flushes the line batchers after its Draw.
        if (index == count - 1)
        {
            CWireButtonControl* const wire = m_ButtonBox[index];
            wire->SetFlushFlags(WIRE2_FLUSH_BATCHERS);
        }

        // The caption sits 0.005 above its box.
        sprintf(name, "PauseButtonText%d", index);
        float const textY = (float)((double)rowY +
                                               (double)0.005f);
        Vector const textPosition = {0.000000010244548f, textY, -1.0f};
        m_ButtonText[index] = CreateTextControl(name, "ButtonText", &textPosition, nullptr, 0.27f,
                                                0.03f, 1.5f, NO_TEXT, FONT_ALIGN_CENTER,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    for (int index = count; index < MAX_BUTTONS; ++index)
    {
        m_ButtonBox[index] = nullptr;
        m_ButtonText[index] = nullptr;
        m_ButtonAction[index] = PAUSE_ACTION_NONE;
    }

    if (SinglePlayer())
        m_Title->SetProperty(TEXT_PROP_SET_IDS, IDS_GAME_PAUSED, 0);
    else
        m_Title->SetProperty(TEXT_PROP_SET_IDS, IDS_GAME_MENU, 0);

    // Each row's caption and tooltip by its action.
    for (int index = 0; index < count; ++index)
    {
        unsigned captionIDs = 0;
        unsigned toolTipIDs = 0;
        if (!FindActionTexts(m_ButtonAction[index], captionIDs, toolTipIDs))
            continue;
        m_ButtonText[index]->SetProperty(TEXT_PROP_SET_IDS, captionIDs, 0);
        m_ButtonBox[index]->SetProperty(WIN_PROP_TOOL_TIP, toolTipIDs, 0);
    }

    DrawLayer = NN_LAYER_PANEL;
    DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    HUDPushInputFocus(this);
    RegisterEvent(USER_ENTER);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_PAUSE);

    return CWin3D::Create(newParent, data);
}

// Retail: 0x004a70d0
void CNNPause::Update()
{
    // The software cursor is forced on, then a pending close deletes the window.
    CWinControl::Update();
    if (GetClientMouseCursorDrawFlag() == 0)
        SetClientMouseCursorDrawFlag(1);
    if (!m_ClosePending)
        return;
    CWin3D::DeleteTree(this);
}

// Retail: 0x00488960
void CNNPause::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x004a70a0
bool CNNPause::ProcessMessage(unsigned msg, unsigned param2, unsigned param3)
{
    // The confirm dialog's answer goes on to SetProperty.
    if (msg == WIN_MSG_CONFIRM_ANSWER)
        SetProperty(WIN_MSG_CONFIRM_ANSWER, param2, param3);
    return false;
}

// A confirmed exit releases the mouse immediately but leaves deletion to Update.
// Retail: 0x004a7130
intptr_t CNNPause::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Nothing reaches CWinControl's SetProperty: every path returns 0 here.
    (void)param3;
    if (msg == WIN_NOTIFY_CLICK)
    {
        int index = 0;
        while (index < MAX_BUTTONS)
        {
            if (param2 == reinterpret_cast<uintptr_t>(m_ButtonBox[index]))
                break;
            ++index;
        }
        if (index == MAX_BUTTONS)
            return 0;
        DoAction(m_ButtonAction[index]);
        return 0;
    }
    if (msg == WIN_PROP_PLACE_AT_OFFSET)
    {
        Vector const& offset = *reinterpret_cast<Vector const*>(param2);
        SetOffset(offset.x, offset.y, offset.z);
        SetPosition(&Placement.translation);
        return 0;
    }
    if (msg != WIN_MSG_CONFIRM_ANSWER || param2 != CNNConfirm::CONFIRM_ANSWER_YES)
        return 0;

    // The confirm dialog said yes: USER_EXIT_GAME; the window goes at the next Update.
    HUDPostCommand(USER_EXIT_GAME, false);
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    m_ClosePending = true;
    return 0;
}

// Retail: 0x004a7070
bool CNNPause::OnEvent(unsigned msgID)
{
    if (msgID == USER_CANCEL || msgID == USER_ENTER || msgID == USER_PAUSE)
    {
        DoAction(PAUSE_ACTION_RESUME);
        return true;
    }
    return false;
}

void CNNPause::ResumeAndDelete()
{
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Save, Load and Options replace this window. A confirmation keeps it open for the reply.
// Retail: 0x004a7210
void CNNPause::DoAction(PauseAction action)
{
    wchar_t text[0x400];
    switch (action)
    {
    case PAUSE_ACTION_NONE:
    case PAUSE_ACTION_RESUME:
        ResumeAndDelete();
        return;
    case PAUSE_ACTION_SAVE:
    case PAUSE_ACTION_LOAD:
    {
        // Save / load. The window is deleted before the load/save one opens.
        SetClientServerTickPause(true);
        ResumeAndDelete();
        OpenNNLoadSave(action == PAUSE_ACTION_SAVE ? NN_LOAD_SAVE_MODE_SAVE : NN_LOAD_SAVE_MODE_LOAD);
        SetClientServerTickPause(false);
        return;
    }
    case PAUSE_ACTION_OPTIONS:
    {
        SetClientServerTickPause(true);
        ResumeAndDelete();
        CWin3D* const preferences = WinFactoryCreate("NN_Preferences", "NN_Preferences", nullptr,
                                                    nullptr);
        if (preferences != nullptr)
            static_cast<CWinControl*>(preferences)->CaptureMouse();
        SetClientServerTickPause(false);
        return;
    }
    case PAUSE_ACTION_MAIN_MENU:
        // "Quit?"; the answer comes back through ProcessMessage (WIN_MSG_CONFIRM_ANSWER).
        GetIDsStringWWithRawFallback(IDS_QUIT_TO_MAIN_MENU, text,
                                     (int)(sizeof(text) / sizeof(text[0])));
        NNConfirmOpen(this, text, nullptr);
        return;
    case PAUSE_ACTION_SELECT_CHARACTER:
        MenuNavSetIntroModeRequest(INTRO_MODE_CHARACTER_SELECT);
        HUDPostCommand(USER_EXIT_GAME, false);
        ResumeAndDelete();
        return;
    case PAUSE_ACTION_LEAVE_SERVER:
        MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
        GetIDsStringWWithRawFallback(IDS_CONFIRM_LEAVE_SERVER, text,
                                     (int)(sizeof(text) / sizeof(text[0])));
        NNConfirmOpen(this, text, nullptr);
        return;
    default:
        return;
    }
}

// Retail: 0x004a7560
void CNNPause::CloseNow()
{
    ResumeAndDelete();
}

// Retail: 0x004a75c0
void NNPauseOpen()
{
    if (g_NNScreenUp)
        return;
    if (IsClientServerTickPaused())
        return;
    if (IsClientLocationInTransition())
        return;
    if (GetClientMouseCursorDrawFlag() != 0)
    {
        if (!IsPlayerDocked() && GetPlayerObjRW() == nullptr)
            return;
    }
    if (!s_PauseMenuInSpaceMultiplayer && !SinglePlayer() && GetClientLocationCurrentBase() == 0)
        return;
    if (Win3DFindByClassName("NN_Pause") != nullptr)
        return;
    CWin3D* const created = WinFactoryCreate("NN_Pause", "NN_Pause", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNPause* const pause = static_cast<CNNPause*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    pause->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    pause->CaptureMouse();
}
