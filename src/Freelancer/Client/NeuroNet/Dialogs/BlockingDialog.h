// An invisible window that blocks input while WaitForServerResponse waits for a multiplayer server.
// It holds the key focus, the mouse and a pause of the client clock.
//
// Retail: freelancer.exe, class BlockingDialog.

#pragma once

#include "Interface/WinControl.h"

#include <stddef.h>

class CBlockingDialog : public CWinControl  // retail: BlockingDialog
{
public:
    CBlockingDialog();
    ~CBlockingDialog() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;

    // Whether the cursor was drawn before the dialog opened.
    bool CursorDrawFlag;

private:
    Win3DModalScope m_ModalScope;
};

// Does nothing when the dialog is already open.
void BlockingDialogOpen();
void BlockingDialogClose();
