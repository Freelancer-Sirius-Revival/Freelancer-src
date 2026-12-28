// The common part of the dialogs in the middle of the screen: they are drawn over everything else,
// and most of them hold the game while they are open.
// Decomp-only: no retail counterpart.

#pragma once

#include "Interface/Win3D.h"
#include "Interface/WinControl.h"
#include "Interface/WinFactory.h"

class CModalDialog : public CWinControl
{
public:
    void Draw() override;

    // Lets the game go on and deletes this object.
    virtual void ResumeAndDelete();

protected:
    // Pauses the game and shows the cursor, in Create.
    void PauseGame();
    // Restores the cursor flag and releases the mouse.
    void ResumeGame();

    // A mesh without a function: the frame of the dialog or a plane behind it.
    void CreateFrame(char const* name, char const* mesh, Vector const& position);

    bool m_CursorDrawFlag = false;  // the cursor flag before the dialog opened
};

// The client clock stands while this object exists.
class CClientTimingPause
{
public:
    CClientTimingPause();
    ~CClientTimingPause();

    CClientTimingPause(CClientTimingPause const&) = delete;
    CClientTimingPause& operator=(CClientTimingPause const&) = delete;
};

// Creates a dialog in the middle of the screen and gives it the mouse. Null when one of this class
// is open already. The control gets the name of its class.
template <class Dialog>
Dialog* OpenDialog(char const* className, CWin3D* parent, void* data)
{
    if (Win3DFindByClassName(className) != nullptr)
        return nullptr;
    Dialog* const dialog =
        static_cast<Dialog*>(WinFactoryCreate(className, className, parent, data));
    if (dialog == nullptr)
        return nullptr;
    dialog->PlaceAtOffset({0.0f, 0.0f, 0.0f});
    dialog->CaptureMouse();
    return dialog;
}
