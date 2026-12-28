// The common part of the dialogs in the middle of the screen.
// Decomp-only: no retail counterpart.

#include "ModalDialog.h"

#include "Core/FrameTimer.h"
#include "Interface/Win3DRenderables.h"
#include "NeuroNet/NNModal.h"

// Retail: 0x00488960
void CModalDialog::Draw()
{
    Win3DFlushBeforeOverlayDraw();
    CWinControl::Draw();
}

void CModalDialog::PauseGame()
{
    m_CursorDrawFlag = NNModalPauseGame();
}

void CModalDialog::ResumeGame()
{
    NNModalResumeGame(m_CursorDrawFlag);
    ReleaseMouse();
}

// Retail: 0x004a7560
void CModalDialog::ResumeAndDelete()
{
    ResumeGame();
    CWin3D::DeleteTree(this);
}

void CModalDialog::CreateFrame(char const* name, char const* mesh, Vector const& position)
{
    Vector const zero = {0.0f, 0.0f, 0.0f};
    CreateStaticControl(
        STATIC_FLAG_NO_WIRE_RENDER | STATIC_FLAG_NO_COLORING | STATIC_FLAG_NO_CLEAR_RENDER, name,
        mesh, &position, nullptr, &zero, &zero);
}

CClientTimingPause::CClientTimingPause()
{
    PushClientTimingPause();
}

CClientTimingPause::~CClientTimingPause()
{
    PopClientTimingPause();
}
