// The question whether to quit the game, for Alt+F4 and the close button of the window.
//
// Retail: freelancer.exe, class NN_Exit.

#pragma once

#include "Interface/EventHandler.h"
#include "ModalDialog.h"

class CNNExit : public CModalDialog, public CEventHandler
{
public:
    ~CNNExit() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    void SetImmediate(bool value) { m_Immediate = value; }

private:
    // Quit at the next Update without waiting for an answer.
    bool m_Immediate = false;
    CWinControl* m_YesButton = nullptr;
    CWinControl* m_NoButton = nullptr;

private:
    CWinControl* CreateAnswerButton(int index, float x, unsigned captionIDs);
    // Closes the dialog and the window of the game.
    void QuitGame();
};

// Tells the player as a mission message that the ship is lost.
void NNExitPostShipLostMessage();

// Does nothing when the dialog is already open. immediate quits without a question.
void NNExitOpen(bool immediate);
