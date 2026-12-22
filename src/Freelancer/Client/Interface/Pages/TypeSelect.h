// CTypeSelect: the main-menu column of five buttons (New Game, Load Game, Multiplayer, Options,
// Exit), and CTextMsgButton, its caption button. CIntroFocus builds the column in
// MENU_STATE_MAIN_MENU.
//
// Retail: freelancer.exe, Client\Interface\Intro.cpp, classes TypeSelect and TextMsgButton.

#pragma once

// MenuNavState::Update polls CTypeSelect::NextState in MENU_STATE_MAIN_MENU; ProcessMessage
// starts the slide-out for MENU_STATE_LOAD_GAME, MENU_STATE_OPTIONS and MENU_STATE_NEW_GAME, and
// Update copies the command into NextState once the buttons are gone.

#include "Interface/EventHandler.h"
#include "Interface/Controls/TextWin.h"
#include "Interface/Win3D.h"

#include <stddef.h>
#include <windows.h>

enum MenuState : int; // MenuNavState.h

// The column's caption button: a CTextWin whose click sends the parent
// ProcessMessage(WIN_MSG_COMMAND, command, 0).
class CTextMsgButton : public CTextWin  // retail: TextMsgButton
{
public:
    CTextMsgButton();
    // The TextWin dtor, nothing more.
    ~CTextMsgButton() override;

    // The rollover sound while enabled (m_Enabled).
    void MouseEnter(Vector const* ray) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

    void Init(CWin3D* parent, wchar_t const* caption, float boxWidth, float boxHeight,
              int command);

private:
    int m_Command; // the ProcessMessage argument sent on a click
};

// The main-menu column of five buttons: New Game, Load Game, Multiplayer, Options and Exit.
// One static instance.
class CTypeSelect : public CWin3D, public CEventHandler  // retail: TypeSelect
{
public:
    // The buttons of the column, top to bottom.
    static constexpr unsigned BUTTON_COUNT = 5;
    // The slide time the column starts its slide-in from (SetAnimTime).
    static constexpr double SLIDE_IN_START = -2.0;

    CTypeSelect();
    ~CTypeSelect() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Update() override;
    // Win3D's sorted child draw
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned command, unsigned param3) override;

    // USER_CANCEL raises NN_Exit.
    bool OnEvent(unsigned msgID) override;

    typedef BOOL(WINAPI* IsNetworkAliveFn)(LPDWORD flags);

    CTextMsgButton const* GetButtons() const { return m_Buttons; }
    CTextMsgButton* GetButtons() { return m_Buttons; }
    void SetStatic(int index, CWin3D* value) { m_Statics[index] = value; }
    void SetVersion(CWin3D* value) { m_Version = value; }
    void SetAnimTime(double value) { m_AnimTime = value; }
    void SetPendingCommand(MenuState value) { m_PendingCommand = value; }
    void SetAnimating(bool value) { m_Animating = value; }

    MenuState NextState;              // polled by MenuNavState::Update in MENU_STATE_MAIN_MENU
private:
    CTextMsgButton m_Buttons[BUTTON_COUNT];
    CWin3D* m_Statics[BUTTON_COUNT];     // the "bImg" StaticControls
    CWin3D* m_Version;                   // the "Version" TextControl
    HMODULE m_SensApi;                  // sensapi.dll
    IsNetworkAliveFn m_IsNetworkAlive;
    unsigned m_PollIntervalMs;          // 1000 (Create)
    unsigned m_LastPollMs;              // timeGetTime of the last probe
    double m_AnimTime;
    MenuState m_PendingCommand;
    bool m_Animating;
    int m_Phase;                        // frames spent hidden after the slide-out

    // The "is the network there" probe of Create and Update.
    bool ProbeMultiplayerAvailable();
    // m_SensApi and m_IsNetworkAlive from sensapi.dll, both null when the system lacks them.
    void LoadNetworkAliveProbe();
    // Button index and its mesh at their slide position for the current m_AnimTime.
    void PlaceColumnButton(unsigned index);
};

CTypeSelect& GetTypeSelect();
