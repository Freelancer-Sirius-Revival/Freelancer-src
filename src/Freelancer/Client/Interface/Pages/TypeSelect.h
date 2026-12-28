// CTypeSelect: the buttons of the main menu, and CTextMsgButton, one of them.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, classes TypeSelect and TextMsgButton.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/Controls/TextWin.h"
#include "Interface/Win3D.h"

#include <stddef.h>
#include <windows.h>

enum MenuState : int;

// A text that sends WIN_MSG_COMMAND with its command to the parent when it is clicked.
class CTextMsgButton : public CTextWin  // retail: TextMsgButton
{
public:
    CTextMsgButton();
    ~CTextMsgButton() override;

    void MouseEnter(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    void Init(CWin3D* parent, wchar_t const* caption, float boxWidth, float boxHeight,
              int command);

private:
    int m_Command; // a MenuState, value of WIN_MSG_COMMAND
};

// New Game, Load Game, Multiplayer, Options and Exit.
class CTypeSelect : public CWin3D, public CEventHandler  // retail: TypeSelect
{
public:
    static constexpr unsigned BUTTON_COUNT = 5;

    CTypeSelect();
    ~CTypeSelect() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned command, unsigned extra) override;

    // USER_CANCEL asks whether to leave the game.
    bool OnEvent(unsigned msgID) override;

    MenuState NextState;              // MENU_STATE_NONE until the buttons have moved out
private:
    CTextMsgButton m_Buttons[BUTTON_COUNT];
    CWin3D* m_Statics[BUTTON_COUNT];     // pictures of the buttons
    CWin3D* m_Version;                   // version line, deleted by Destroy
    unsigned m_LastPollMs;              // timeGetTime of the last call of ProbeMultiplayerAvailable
    double m_AnimTime;
    MenuState m_PendingCommand;
    bool m_Animating;
    int m_HiddenFrames;                 // frames since the buttons have moved out

    // False when DirectPlay is not available.
    bool ProbeMultiplayerAvailable();
    // Creates the buttons and their pictures. A hidden entry keeps its place.
    void BuildColumn();
    // Creates the version line.
    void BuildVersion();
    // Places the button and its picture for m_AnimTime.
    void PlaceColumnButton(unsigned index);
    // The buttons move out, then NextState gets command. False when they are already moving out.
    bool StartLeaving(MenuState command);
};

CTypeSelect& GetTypeSelect();
