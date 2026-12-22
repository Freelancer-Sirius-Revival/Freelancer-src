// The in-game pause window raised by USER_PAUSE through NNPauseOpen: a title and up to five
// buttons whose actions DoAction runs.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CWireButtonControl;

// CNNPause::m_ButtonAction values (see DoAction).
enum PauseAction
{
    PAUSE_ACTION_NONE = 0,         // an unused button slot
    PAUSE_ACTION_RESUME = 1,
    PAUSE_ACTION_SAVE = 2,
    PAUSE_ACTION_LOAD = 3,
    PAUSE_ACTION_OPTIONS = 4,     // opens NN_Preferences
    PAUSE_ACTION_MAIN_MENU = 5,    // asks for confirmation
    PAUSE_ACTION_SELECT_CHARACTER = 6,    // posts USER_EXIT_GAME
    PAUSE_ACTION_LEAVE_SERVER = 7  // asks for confirmation before returning to server selection
};

class CNNPause : public CWinControl, public CEventHandler
{
public:
    CNNPause();
    ~CNNPause() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned param2, unsigned param3) override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    // USER_CANCEL, USER_ENTER and USER_PAUSE resume the game.
    bool OnEvent(unsigned msgID) override;

    // Carry out a button's action.
    void DoAction(PauseAction action);
    // Close at once: resume, release the mouse, delete the window.
    void CloseNow();

private:
    // The software-cursor draw flag saved when the window opened.
    bool m_CursorDrawFlag;
    // Update deletes the window (set when the confirm dialog answered yes).
    bool m_ClosePending;
    CWinControl* m_Title;
    static int const MAX_BUTTONS = 5;
    CWireButtonControl* m_ButtonBox[MAX_BUTTONS];
    CWinControl* m_ButtonText[MAX_BUTTONS];
    // The action of each button; unused rows are PAUSE_ACTION_NONE.
    PauseAction m_ButtonAction[MAX_BUTTONS];

private:
    // Fills the first rows of m_ButtonAction, PAUSE_ACTION_RESUME first, and returns their count.
    int ChooseButtonActions();
    // The tail every closing path shares: resume, release the mouse, delete the window.
    void ResumeAndDelete();
};

// Opens the pause window unless a NeuroNet screen is up, the server tick is held, the location
// is in transition or the software cursor is shown in space with no player object; one live
// NN_Pause at most.
void NNPauseOpen();
