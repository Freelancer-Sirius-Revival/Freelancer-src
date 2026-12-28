// The question whether to quit the game, for Alt+F4 and the close button of the window.
//
// Retail: freelancer.exe, class NN_Exit.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>
class CNNExit : public CWinControl, public CEventHandler
{
public:
    CNNExit();
    ~CNNExit() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    void SetImmediate(bool value) { m_Immediate = value; }

    // Indices into m_ButtonBox and m_ButtonText.
    enum ExitButton
    {
        EXIT_BUTTON_YES = 0,
        EXIT_BUTTON_NO = 1,
        EXIT_BUTTON_COUNT = 2
    };

private:
    // Quit at the next Update without waiting for an answer.
    bool m_Immediate = false;
    // Whether the cursor was drawn before the dialog opened.
    bool m_CursorDrawFlag = false;
    CWinControl* m_ExitText = nullptr;
    CWinControl* m_ButtonBox[EXIT_BUTTON_COUNT] = {};
    CWinControl* m_ButtonText[EXIT_BUTTON_COUNT] = {};

private:
    // Resumes the game and deletes the dialog.
    void Close();
};

// Tells the player as a mission message that the ship is lost.
void NNExitPostShipLostMessage();

// Does nothing when the dialog is already open. immediate quits without a question.
void NNExitOpen(bool immediate);
