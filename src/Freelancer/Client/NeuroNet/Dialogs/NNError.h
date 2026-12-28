// The error box: an explanation and an OK button. RunModalMessage also shows the title "Freelancer
// Encountered an Error".
//
// Retail: freelancer.exe, class NN_Error.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

class CNNError : public CWinControl, public CEventHandler
{
public:
    CNNError();
    ~CNNError() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool KeyEvent(unsigned key, unsigned char const* modifiers) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    CNNTextControl* GetText() const { return m_Text; }
    CNNTextControl* GetTitle() const { return m_Title; }

    // Shows the string ids and returns at once. Does nothing when an error box is open.
    static void Open(unsigned ids, CWin3D* parent);
    // The open error box, or null.
    static CWin3D* Find();
    // Shows the string ids and runs frames until the box is closed. updateServer: also update the
    // local server from this thread; otherwise client and server take turns.
    static void RunModal(unsigned ids, bool updateServer, CWin3D* parent);
    // The same with a text in place of a string id.
    static void RunModalText(wchar_t const* text, bool updateServer, CWin3D* parent);
    // For fatal errors: shows message with the title and waits until the box is closed. Always
    // true.
    static bool RunModalMessage(char const* message);

private:
    Win3DModalScope m_ModalScope;
    // Whether the cursor was drawn before the box opened.
    bool m_CursorDrawFlag = false;
    CNNTextControl* m_Text = nullptr;
    CWinControl* m_OkayButton = nullptr;
    CNNTextControl* m_Title = nullptr;

private:
    // Tells the parent, resumes the game and deletes the box.
    void Dismiss();
};
