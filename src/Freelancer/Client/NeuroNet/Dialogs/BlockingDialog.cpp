// The window that blocks input during WaitForServerResponse.
//
// Retail: freelancer.exe, class BlockingDialog.

#include "BlockingDialog.h"

#include "Core/FrameTimer.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/WinFactory.h"

namespace
{
    CWinfactory<CBlockingDialog> s_BlockingDialogFactory("BlockingDialog");
} // namespace

CBlockingDialog::CBlockingDialog()
    : CursorDrawFlag(true)
{
    PushClientTimingPause();
    ++g_ModalCaptureCount;
}

// Retail: 0x00474420
CBlockingDialog::~CBlockingDialog()
{
    --g_ModalCaptureCount;
    Win3DSetKeyFocus(nullptr);
    PopClientTimingPause();
}

// The previous state of the cursor is restored by BlockingDialogClose.
// Retail: 0x00474490
bool CBlockingDialog::Create(CWin3D* newParent, void* data)
{
    MouseSetCursor("Arrow", false);

    DrawLayer = NN_LAYER_PANEL;
    DrawSubLayer = 6;
    CursorDrawFlag = NNModalPauseGame();
    Win3DSetKeyFocus(this);
    HalfExtents = {2.0f, 2.0f, 0.0f};

    return CWin3D::Create(newParent, data);
}

// Retail: 0x00488960
void CBlockingDialog::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

// Retail: 0x00474520
void BlockingDialogOpen()
{
    if (Win3DFindByClassName("BlockingDialog") != nullptr)
        return;
    CWin3D* const created =
        WinFactoryCreate("BlockingDialog", "BlockingDialog", nullptr, nullptr);
    if (created == nullptr)
        return;
    CBlockingDialog* const dialog = static_cast<CBlockingDialog*>(created);
    dialog->CaptureMouse();
}

// The cursor stays hidden while the letterbox is visible.
// Retail: 0x00474590
void BlockingDialogClose()
{
    CWin3D* const found = Win3DFindByClassName("BlockingDialog");
    if (found == nullptr)
        return;
    CBlockingDialog* const dialog = static_cast<CBlockingDialog*>(found);
    if (IsLetterboxVisible())
        dialog->CursorDrawFlag = false;
    NNModalResumeGame(dialog->CursorDrawFlag);
    dialog->ReleaseMouse();
    CWin3D::DeleteTree(dialog);
}
