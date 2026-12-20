// The "waiting for the server" notice that WaitForServerResponse raises while a multiplayer
// connect is pending (NNNetworkOperationOpen / NNNetworkOperationClose /
// NNNetworkOperationIsOpen).
//
// Retail: freelancer.exe, class NN_NetworkOperation.

#pragma once

#include "Interface/EventHandler.h"
#include "NNExit.h"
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
    // The result callback (resultArg, result) -- only ever called with 0.
    NNDialogResultFn m_ResultFn;
    void* m_ResultArg;
    // The software-cursor draw flag NNModalPauseGame returns.
    unsigned char m_CursorDrawFlag;
    CNNTextControl* m_WaitText;

    // The close of OnEvent, KeyEvent and NNNetworkOperationClose: resume, the callback with 0,
    // release the mouse, delete the window.
public:
    void Close();
};

// Unless one is registered, build an NN_NetworkOperation, centre it (SetProperty
// WIN_PROP_PLACE_AT_OFFSET with {0,0,0}), set its text to ids (TEXT_PROP_SET_IDS) and capture
// the mouse.
void NNNetworkOperationOpen(unsigned ids);
// Close the registered NN_NetworkOperation, if any: the same sequence as
// its own cancel path, callback included.
void NNNetworkOperationClose();
// True while an NN_NetworkOperation is registered.
bool NNNetworkOperationIsOpen();
