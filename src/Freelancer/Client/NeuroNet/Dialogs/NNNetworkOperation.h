// The notice that the game waits for a multiplayer server. Escape closes it.
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

class CNNNetworkOperation : public CWinControl, public CEventHandler
{
public:
    CNNNetworkOperation();
    ~CNNNetworkOperation() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    intptr_t SetProperty(int msg, uintptr_t param2, uintptr_t param3) override;

    bool OnEvent(unsigned msgID) override;

    CNNTextControl* GetWaitText() const { return m_WaitText; }

private:
    // Whether the cursor was drawn before the notice opened.
    bool m_CursorDrawFlag;
    CNNTextControl* m_WaitText;

    // Resumes the game and deletes the notice.
public:
    void Close();
};

// Shows the string ids. Does nothing when a notice is already open.
void NNNetworkOperationOpen(unsigned ids);
void NNNetworkOperationClose();
bool NNNetworkOperationIsOpen();
