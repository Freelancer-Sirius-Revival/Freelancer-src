// The notice that the game waits for a multiplayer server. Escape closes it.
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#pragma once

#include "Interface/EventHandler.h"
#include "ModalDialog.h"

class CNNTextControl;

class CNNNetworkOperation : public CModalDialog, public CEventHandler
{
public:
    ~CNNNetworkOperation() override;

    bool Create(CWin3D* newParent, void* data) override;
    bool KeyEvent(unsigned key, const unsigned char* modifiers) override;

    bool OnEvent(unsigned msgID) override;

    CNNTextControl* GetWaitText() const { return m_WaitText; }

private:
    Win3DModalScope m_ModalScope;
    CClientTimingPause m_TimingPause;
    CNNTextControl* m_WaitText = nullptr;
};

// Shows the string ids. Does nothing when a notice is already open.
void NNNetworkOperationOpen(unsigned ids);
void NNNetworkOperationClose();
bool NNNetworkOperationIsOpen();
