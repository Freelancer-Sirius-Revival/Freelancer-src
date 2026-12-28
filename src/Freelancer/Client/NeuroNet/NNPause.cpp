// The pause window.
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
#include "NeuroNet/Dialogs/NNConfirm.h"
#include "Core/Player.h"
#include "Decomp/TextBuffer.h"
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

namespace
{
    CWinfactory<CNNPause> s_NNPauseFactory("NN_Pause");

    char const PAUSE_BLACK_PLANE_MESH[] = "Interface\\NeuroNet\\MISC_bigblackplane.3db";
    char const PAUSE_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\escapewindow2.cmp";

    // [Interface] pause_menu_in_space_multiplayer.
    bool s_PauseMenuInSpaceMultiplayer = true;

    const DecompExtended::Key PAUSE_KEYS[] = {
        DecompExtended::Bool("Interface", "pause_menu_in_space_multiplayer",
                           &s_PauseMenuInSpaceMultiplayer, true, DecompExtended::SIDE_CLIENT,
                           "Allow the multiplayer pause menu to open in space. Off, it opens "
                           "only on bases."),
    };

    DecompExtended::Registration s_PauseKeysRegistration(PAUSE_KEYS);

    // Without the Save button; the rows are farther apart.
    constexpr int SHORT_MENU_BUTTONS = 4;

    // False for an action without a button.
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

// Retail: 0x004a6b20
CNNPause::~CNNPause()
{
    HUDPopInputFocus(this);
}

namespace
{
    // From top to bottom.
    std::vector<PauseAction> ChooseButtonActions()
    {
        if (!SinglePlayer())
        {
            return {PAUSE_ACTION_RESUME, PAUSE_ACTION_SELECT_CHARACTER, PAUSE_ACTION_LEAVE_SERVER,
                    PAUSE_ACTION_OPTIONS, PAUSE_ACTION_MAIN_MENU};
        }
        bool const docked = GetClientLocationCurrentBase() != NO_BASE_ID;
        if (docked && g_GFScriptManager.CanSkipAll())
        {
            return {PAUSE_ACTION_RESUME, PAUSE_ACTION_SAVE, PAUSE_ACTION_LOAD, PAUSE_ACTION_OPTIONS,
                    PAUSE_ACTION_MAIN_MENU};
        }
        return {PAUSE_ACTION_RESUME, PAUSE_ACTION_LOAD, PAUSE_ACTION_OPTIONS,
                PAUSE_ACTION_MAIN_MENU};
    }
} // namespace

// Retail: 0x004a6ba0
bool CNNPause::Create(CWin3D* newParent, void* data)
{
    NNCloseOpenPanels();
    NNRolloverHideGlobal();
    MouseSetCursor("arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const planePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "Pause_BlackPlane", PAUSE_BLACK_PLANE_MESH, &planePosition, nullptr, &zero, &zero);

    Vector const framePosition = {0.0f, 0.009f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "PauseFrame", PAUSE_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    Vector const titlePosition = {0.0f, 0.22f, -1.0f};
    m_Title = CreateTextControl("PauseTitle", "PageHeader", &titlePosition, nullptr, 0.35f, 0.03f,
                                NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    std::vector<PauseAction> const actions = ChooseButtonActions();
    int const count = (int)actions.size();

    float rowOrigin = 0.149f;
    float rowStep = 0.0825f;
    if (count == SHORT_MENU_BUTTONS)
    {
        rowOrigin = 0.128375f;
        rowStep = 0.09625f;
    }

    for (int index = 0; index < count; ++index)
    {
        float const rowY = rowOrigin - (float)index * rowStep;
        PauseButton button;
        button.Action = actions[index];
        char name[0x100];

        FormatToBuffer(name, "PauseButtonBox%d", index);
        Vector const boxPosition = {0.0f, rowY, -1.0f};
        Vector const boxExtents = {0.175f, 0.028f, 0.0f};
        button.Box = CreateWireButtonControl(WIRE_FLAGS_NONE, name, nullptr, &boxPosition,
                                             &boxExtents, NO_TOOL_TIP, NO_COMMAND,
                                             WIRE_EDGE_DEFAULT);
        // The last box also flushes the line batches.
        if (index == count - 1)
            button.Box->FlushLines = true;

        FormatToBuffer(name, "PauseButtonText%d", index);
        float const textY = rowY + 0.005f;
        Vector const textPosition = {0.0f, textY, -1.0f};
        button.Text = CreateTextControl(name, "ButtonText", &textPosition, nullptr, 0.27f, 0.03f,
                                        NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                        TEXT_ANCHOR_CENTER);

        unsigned captionIDs = 0;
        unsigned toolTipIDs = 0;
        if (FindActionTexts(button.Action, captionIDs, toolTipIDs))
        {
            button.Text->SetTextIDs(captionIDs);
            button.Box->SetToolTipIDs(toolTipIDs);
        }
        m_Buttons.push_back(button);
    }

    m_Title->SetTextIDs(SinglePlayer() ? IDS_GAME_PAUSED : IDS_GAME_MENU);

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
    CWinControl::Update();
    if (!GetClientMouseCursorDrawFlag())
        SetClientMouseCursorDrawFlag(true);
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
bool CNNPause::ProcessMessage(unsigned msg, unsigned value, unsigned /*extra*/)
{
    if (msg == WIN_MSG_CONFIRM_ANSWER && value == CNNConfirm::CONFIRM_ANSWER_YES)
    {
        if (m_AskedAction == PAUSE_ACTION_LEAVE_SERVER)
            MenuNavSetIntroModeRequest(INTRO_MODE_SERVER_SELECT);
        HUDPostCommand(USER_EXIT_GAME, false);
        NNModalResumeGame(m_CursorDrawFlag);
        ReleaseMouse();
        m_ClosePending = true;
    }
    return false;
}

// Retail: 0x004a7130
intptr_t CNNPause::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                   uintptr_t /*value*/)
{
    if (event != WIN_NOTIFY_CLICK)
        return 0;
    for (PauseButton const& button : m_Buttons)
    {
        // The action can delete this window.
        if (sender == button.Box)
        {
            DoAction(button.Action);
            break;
        }
    }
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

// Retail: 0x004a7560
void CNNPause::ResumeAndDelete()
{
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x004a7210
void CNNPause::DoAction(PauseAction action)
{
    switch (action)
    {
    case PAUSE_ACTION_RESUME:
        ResumeAndDelete();
        return;
    case PAUSE_ACTION_SAVE:
    case PAUSE_ACTION_LOAD:
    {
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
        m_AskedAction = action;
        NNConfirmOpen(this, GetIDsText(IDS_QUIT_TO_MAIN_MENU).c_str(), nullptr);
        return;
    case PAUSE_ACTION_SELECT_CHARACTER:
        MenuNavSetIntroModeRequest(INTRO_MODE_CHARACTER_SELECT);
        HUDPostCommand(USER_EXIT_GAME, false);
        ResumeAndDelete();
        return;
    case PAUSE_ACTION_LEAVE_SERVER:
        m_AskedAction = action;
        NNConfirmOpen(this, GetIDsText(IDS_CONFIRM_LEAVE_SERVER).c_str(), nullptr);
        return;
    default:
        return;
    }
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
    if (GetClientMouseCursorDrawFlag())
    {
        if (!IsPlayerDocked() && GetPlayerObjRW() == nullptr)
            return;
    }
    if (!s_PauseMenuInSpaceMultiplayer && !SinglePlayer() && GetClientLocationCurrentBase() == NO_BASE_ID)
        return;
    if (Win3DFindByClassName("NN_Pause") != nullptr)
        return;
    CWin3D* const created = WinFactoryCreate("NN_Pause", "NN_Pause", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNPause* const pause = static_cast<CNNPause*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    pause->PlaceAtOffset(zero);
    pause->CaptureMouse();
}
