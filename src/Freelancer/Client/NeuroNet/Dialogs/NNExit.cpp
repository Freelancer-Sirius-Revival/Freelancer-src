// The question whether to quit the game.
//
// Retail: freelancer.exe, class NN_Exit.

#include "NNExit.h"

#include "Core/Globals.h"
#include "Common/Mouse.h"
#include "Decomp/TextBuffer.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNPause.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Server/Pub.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/WireControls.h"
#include "Resources/StringIDs.h"

#include <windows.h>

namespace
{
    CWinfactory<CNNExit> s_NNExitFactory("NN_Exit");

    char const EXIT_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";
    char const EXIT_TEXT_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4textplain.3db";
} // namespace

// Retail: 0x00471790
CNNExit::~CNNExit()
{
    HUDPopInputFocus(this);
}

CWinControl* CNNExit::CreateAnswerButton(int index, float x, unsigned captionIDs)
{
    char name[0x100];
    FormatToBuffer(name, "ExitButtonBox%d", index);
    Vector const boxPosition = {x, -0.075f, -1.0f};
    Vector const boxExtents = {0.089f, 0.021f, 0.0f};
    CWinControl* const button =
        CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item", &boxPosition, &boxExtents,
                                NO_TOOL_TIP, NO_COMMAND, WIRE_EDGE_DEFAULT);

    FormatToBuffer(name, "ExitButtonText%d", index);
    Vector const captionPosition = {x, -0.071f, -1.0f};
    CreateTextControl(name, "ButtonText", &captionPosition, nullptr, 0.27f, 0.03f, captionIDs,
                      FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    return button;
}

// Retail: 0x00471810
bool CNNExit::Create(CWin3D* newParent, void* data)
{
    if (!g_NNKeepPanelOpen)
        NNMainButtonOnModalOpen();
    CNavBar::CloseBarService(true);

    CNNPause* const pause = static_cast<CNNPause*>(Win3DFindByName("NN_Pause"));
    if (pause != nullptr)
        pause->ResumeAndDelete();

    MouseSetCursor("arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    CreateFrame("ExitFrame", EXIT_FRAME_MESH, {0.0f, 0.0f, -1.0f});

    Vector textFramePosition = {0.0f, 0.03f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "ExitTextFrame", EXIT_TEXT_FRAME_MESH, &textFramePosition, nullptr, &zero, &zero);

    Vector textPosition = {0.0f, 0.034f, -1.0f};
    CreateTextControl("ExitText", "PageHeader", &textPosition, nullptr, 0.36f, 0.03f,
                      IDS_EXIT_GAME_QUESTION, FONT_ALIGN_CENTER, NO_TOOL_TIP, TEXT_ANCHOR_CENTER);

    m_YesButton = CreateAnswerButton(0, -0.1f, IDS_SERVER_SELECT_YES);
    m_NoButton = CreateAnswerButton(1, 0.1f, IDS_SERVER_SELECT_NO);

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 6;
    PauseGame();
    HUDPushInputFocus(this);
    RegisterEvent(USER_YES);
    RegisterEvent(USER_NO);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data);
}

void CNNExit::QuitGame()
{
    ResumeAndDelete();
    DestroyWindow(g_ClientGlobals.Window);
}

// Retail: 0x00471e00
void CNNExit::Update()
{
    if (m_Immediate)
        QuitGame();
}

// The player needs the cursor to answer, even where the game hides it.
// Retail: 0x00471b60
void CNNExit::Draw()
{
    SetClientMouseCursorDrawFlag(true);
    CModalDialog::Draw();
}

// Retail: 0x00471cb0
intptr_t CNNExit::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                  uintptr_t /*value*/)
{
    if (event != WIN_NOTIFY_CLICK)
        return 0;
    if (sender == m_YesButton)
        QuitGame();
    else if (sender == m_NoButton)
        ResumeAndDelete();
    return 0;
}

// Retail: 0x00471b90
bool CNNExit::OnEvent(unsigned msgID)
{
    switch (msgID)
    {
    case USER_CANCEL:
    case USER_NO:
        ResumeAndDelete();
        return true;
    case USER_ENTER:
    case USER_YES:
        QuitGame();
        return true;
    default:
        return false;
    }
}

// Retail: 0x00471e80
void NNExitPostShipLostMessage()
{
    FmtStr text;
    text.BeginMadLib(IDS_YOU_ARE_DEAD);
    StoryStarOnMissionMessage(&text, MISSION_MSG_SHIP_LOST);
}

// With immediate the dialog answers Yes itself in its next Update.
// Retail: 0x00471f30
void NNExitOpen(bool immediate)
{
    CNNExit* const exit = OpenDialog<CNNExit>("NN_Exit", nullptr, nullptr);
    if (exit != nullptr)
        exit->SetImmediate(immediate);
}
