// An invisible window that blocks input while WaitForServerResponse waits for a multiplayer server.
// It holds the key focus, the mouse and a pause of the client clock.
//
// Retail: freelancer.exe, class BlockingDialog.

#pragma once

#include "ModalDialog.h"

class CBlockingDialog : public CModalDialog  // retail: BlockingDialog
{
public:
    ~CBlockingDialog() override;

    bool Create(CWin3D* newParent, void* data) override;

    // The cursor stays hidden while the letterbox is visible.
    void ResumeAndDelete() override;

private:
    Win3DModalScope m_ModalScope;
    CClientTimingPause m_TimingPause;
};

// Does nothing when the dialog is already open.
void BlockingDialogOpen();
void BlockingDialogClose();
