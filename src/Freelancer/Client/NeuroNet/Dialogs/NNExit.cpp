// The quit confirmation box: building it and handling its Yes / No answer. See NNExit.h.
//
// Retail: freelancer.exe, class NN_Exit.

#include "NNExit.h"

#include "Core/Globals.h"
#include "Interface/EventHandler.h"
#include "Common/Mouse.h"
#include "GameFlow/NavBar.h"
#include "NeuroNet/NNPause.h"
#include "NeuroNet/NNMainButton.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Server/Pub.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"
#include "Interface/Controls/WireControls.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <windows.h>

CWinfactory<CNNExit> g_NNExitFactory("NN_Exit");

// Constants local to this file.
namespace
{
    char const EXIT_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4window.cmp";
    char const EXIT_TEXT_FRAME_MESH[] = "Interface\\NeuroNet\\Options\\alt-f4textplain.3db";

    constexpr unsigned IDS_EXIT_GAME_QUESTION = 0x726;   // "EXIT GAME?" (resources.dll)
} // namespace

CNNExit::CNNExit()
    : m_ResultFn(nullptr)
    , m_ResultArg(nullptr)
    , m_Immediate(0)
{
    // Nothing else is written before Create.
}

// Retail: 0x00471790
CNNExit::~CNNExit()
{
    HUDPopInputFocus(this);
}

// Close the bar service and pause menu before taking input focus.
// Retail: 0x00471810
bool CNNExit::Create(CWin3D* newParent, void* data)
{
    // Close NN_MainButton's panel unless something holds it open.
    if (g_NNKeepPanelOpen == 0)
        NNMainButtonOnModalOpen();
    CNavBar::CloseBarService(true);

    CNNPause* const pause = static_cast<CNNPause*>(Win3DFindByName("NN_Pause"));
    if (pause != nullptr)
        pause->CloseNow();

    // The cursor lookup is stricmp, so the lower-case name matches.
    MouseSetCursor("arrow", false);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector framePosition = {0.0f, 0.0f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "ExitFrame", EXIT_FRAME_MESH, &framePosition, nullptr, &zero, &zero);

    Vector textFramePosition = {0.0f, 0.029999986f, -1.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_MESH_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER,
        "ExitTextFrame", EXIT_TEXT_FRAME_MESH, &textFramePosition, nullptr, &zero, &zero);

    Vector textPosition = {0.0f, 0.033999994f, -1.0f};
    m_ExitText = CreateTextControl("ExitText", "PageHeader", &textPosition, nullptr, 0.36f, 0.03f,
                                   1.5f, NO_TEXT, FONT_ALIGN_CENTER, NO_TOOL_TIP,
                                   TEXT_ANCHOR_CENTER);

    // Two buttons side by side. The row coordinate i * step - origin is rounded to float; the
    // box and the caption add their offsets to it as the X component.
    float const ROW_STEP = 0.2f;
    float const ROW_ORIGIN = 0.22999999f;     // one ulp below 0.23f
    float const BOX_OFFSET = 0.13f;
    float const CAPTION_OFFSET = 0.13000001f;
    for (int index = 0; index < EXIT_BUTTON_COUNT; ++index)
    {
        float const row = (float)index * ROW_STEP - ROW_ORIGIN;
        char name[0x100];

        sprintf(name, "ExitButtonBox%d", index);
        Vector boxPosition = {row + BOX_OFFSET, -0.075f, -1.0f};
        Vector boxExtents = {0.089f, 0.021f, 0.0f};
        m_ButtonBox[index] = CreateWireButtonControl(WIRE_FLAGS_NONE, name, "ui_select_item",
                                                     &boxPosition, &boxExtents, NO_TOOL_TIP,
                                                     NO_COMMAND, WIRE_EDGE_DEFAULT);

        sprintf(name, "ExitButtonText%d", index);
        Vector captionPosition = {row + CAPTION_OFFSET, -0.071f, -1.0f};
        m_ButtonText[index] = CreateTextControl(name, "ButtonText", &captionPosition, nullptr,
                                                0.27f, 0.03f, 1.5f, NO_TEXT, FONT_ALIGN_CENTER,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
    }

    m_ExitText->SetProperty(TEXT_PROP_SET_IDS, IDS_EXIT_GAME_QUESTION, 0);
    m_ButtonText[EXIT_BUTTON_YES]->SetProperty(TEXT_PROP_SET_IDS, IDS_SERVER_SELECT_YES, 0);
    m_ButtonText[EXIT_BUTTON_NO]->SetProperty(TEXT_PROP_SET_IDS, IDS_SERVER_SELECT_NO, 0);

    DrawLayer = NN_LAYER_DIALOG;
    DrawSubLayer = 6;
    m_CursorDrawFlag = NNModalPauseGame();
    HUDPushInputFocus(this);
    RegisterEvent(USER_YES);
    RegisterEvent(USER_NO);
    RegisterEvent(USER_CANCEL);
    RegisterEvent(USER_ENTER);

    return CWin3D::Create(newParent, data);
}

void CNNExit::Close(int result)
{
    NNModalResumeGame(m_CursorDrawFlag);
    if (m_ResultFn != nullptr)
        m_ResultFn(m_ResultArg, result);
    ReleaseMouse();
    CWin3D::DeleteTree(this);
}

// Retail: 0x00471e00
void CNNExit::Update()
{
    // No WinControl Update call. With m_Immediate set the dialog confirms at once:
    // the same sequence as the confirm button, DestroyWindow included.
    if (m_Immediate == 0)
        return;
    Close(0);
    DestroyWindow(g_ClientGlobals.Window);
}

// Force the cursor on so the user can answer the quit prompt.
// Retail: 0x00471b60
void CNNExit::Draw()
{
    if (GetClientMouseCursorDrawFlag() == 0)
        SetClientMouseCursorDrawFlag(1);
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x00471cb0
intptr_t CNNExit::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Nothing reaches WinControl's switch: every path returns 0 here.
    (void)param3;
    if (msg == WIN_NOTIFY_CLICK)
    {
        int index = 0;
        while (index < EXIT_BUTTON_COUNT)
        {
            if (param2 == reinterpret_cast<uintptr_t>(m_ButtonBox[index]))
                break;
            ++index;
        }
        if (index == EXIT_BUTTON_COUNT)
            return 0;
        // Yes confirms and closes the game window, No cancels.
        if (index == EXIT_BUTTON_YES)
        {
            Close(0);
            DestroyWindow(g_ClientGlobals.Window);
            return 0;
        }
        Close(1);
        return 0;
    }
    if (msg != WIN_PROP_PLACE_AT_OFFSET)
        return 0;

    Vector const& offset = *reinterpret_cast<Vector const*>(param2);
    SetOffset(offset.x, offset.y, offset.z);
    SetPosition(&Placement.translation);
    return 0;
}

// Confirming closes the dialog before destroying the game window.
// Retail: 0x00471b90
bool CNNExit::OnEvent(unsigned msgID)
{
    switch (msgID)
    {
    case USER_CANCEL:
    case USER_NO:
        Close(1);
        return true;
    case USER_ENTER:
    case USER_YES:
        Close(0);
        DestroyWindow(g_ClientGlobals.Window);
        return true;
    default:
        return false;
    }
}

// Retail: 0x00471e80
void NNExitPostShipLostMessage()
{
    FmtStr text;
    text.BeginMadLib(0x723);
    text.EndMadLib();
    StoryStarOnMissionMessage(&text, MISSION_MSG_SHIP_LOST);
}

// An immediate quit still creates the dialog. Its next update confirms the quit.
// Retail: 0x00471f30
void NNExitOpen(bool immediate)
{
    if (Win3DFindByClassName("NN_Exit") != nullptr)
        return;
    CWin3D* const created = WinFactoryCreate("NN_Exit", "NN_Exit", nullptr, nullptr);
    if (created == nullptr)
        return;
    CNNExit* const exit = static_cast<CNNExit*>(created);
    Vector const zero = {0.0f, 0.0f, 0.0f};
    exit->SetProperty(WIN_PROP_PLACE_AT_OFFSET, reinterpret_cast<uintptr_t>(&zero), 0);
    exit->SetImmediate(immediate ? 1 : 0);
    exit->CaptureMouse();
}
