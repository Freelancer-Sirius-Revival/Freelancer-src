// The window that blocks input during WaitForServerResponse.
//
// Retail: freelancer.exe, class BlockingDialog.

#include "BlockingDialog.h"

#include "Common/Mouse.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

namespace
{
    CWinfactory<CBlockingDialog> s_BlockingDialogFactory("BlockingDialog");
} // namespace

// Retail: 0x00474420
CBlockingDialog::~CBlockingDialog()
{
    Win3DSetKeyFocus(nullptr);
}

// Retail: 0x00474490
bool CBlockingDialog::Create(CWin3D* newParent, void* data)
{
    MouseSetCursor("Arrow", false);

    DrawLayer = NN_LAYER_PANEL;
    DrawSubLayer = 6;
    PauseGame();
    Win3DSetKeyFocus(this);
    HalfExtents = {2.0f, 2.0f, 0.0f};

    return CWin3D::Create(newParent, data);
}

void CBlockingDialog::ResumeAndDelete()
{
    if (IsLetterboxVisible())
        m_CursorDrawFlag = false;
    CModalDialog::ResumeAndDelete();
}

// Retail: 0x00474520
void BlockingDialogOpen()
{
    OpenDialog<CBlockingDialog>("BlockingDialog", nullptr, nullptr);
}

// Retail: 0x00474590
void BlockingDialogClose()
{
    CWin3D* const found = Win3DFindByClassName("BlockingDialog");
    if (found != nullptr)
        static_cast<CBlockingDialog*>(found)->ResumeAndDelete();
}
