// The pause window, opened by USER_PAUSE.
//
// Retail: freelancer.exe, Client\nn\NN_Pause.cpp, class NN_Pause.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <vector>

class CWireButtonControl;

enum PauseAction
{
    PAUSE_ACTION_NONE = 0,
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
    ~CNNPause() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    void DoAction(PauseAction action);
    // Resumes the game and deletes this object.
    void ResumeAndDelete();

private:
    struct PauseButton
    {
        PauseAction Action = PAUSE_ACTION_NONE;
        CWireButtonControl* Box = nullptr;
        CWinControl* Text = nullptr;
    };

    bool m_CursorDrawFlag = false;  // the cursor flag before the window opened
    bool m_ClosePending = false;    // Update deletes the window
    CWinControl* m_Title = nullptr;
    std::vector<PauseButton> m_Buttons;
    PauseAction m_AskedAction = PAUSE_ACTION_NONE;  // the action that waits for an answer
};

// Does nothing while a NeuroNet screen is up, the server tick is held, the location changes or the
// window is open.
void NNPauseOpen();
