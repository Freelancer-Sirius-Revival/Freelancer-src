// The pause window, opened by USER_PAUSE.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CWireButtonControl;

enum PauseAction
{
    PAUSE_ACTION_NONE = 0,         // an unused button
    PAUSE_ACTION_RESUME = 1,
    PAUSE_ACTION_SAVE = 2,
    PAUSE_ACTION_LOAD = 3,
    PAUSE_ACTION_OPTIONS = 4,
    PAUSE_ACTION_MAIN_MENU = 5,    // asks for confirmation
    PAUSE_ACTION_SELECT_CHARACTER = 6,
    PAUSE_ACTION_LEAVE_SERVER = 7  // asks for confirmation
};

class CNNPause : public CWinControl, public CEventHandler
{
public:
    CNNPause();
    ~CNNPause() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    void DoAction(PauseAction action);
    // Resumes the game and deletes this object.
    void CloseNow();

private:
    // The cursor flag before the window opened.
    bool m_CursorDrawFlag;
    // Update deletes the window.
    bool m_ClosePending;
    CWinControl* m_Title;
    static int const MAX_BUTTONS = 5;
    CWireButtonControl* m_ButtonBox[MAX_BUTTONS];
    CWinControl* m_ButtonText[MAX_BUTTONS];
    PauseAction m_ButtonAction[MAX_BUTTONS];

private:
    // Returns the number of buttons.
    int ChooseButtonActions();
    // Resumes the game and deletes this object.
    void ResumeAndDelete();
};

// Does nothing while a NeuroNet screen is up, the server tick is held, the location changes or the
// window is open.
void NNPauseOpen();
