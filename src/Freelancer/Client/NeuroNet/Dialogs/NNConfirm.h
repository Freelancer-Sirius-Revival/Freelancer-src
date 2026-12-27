// A question with the buttons Yes and No. The parent receives the answer as WIN_MSG_CONFIRM_ANSWER
// with a ConfirmAnswer as value.
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_Confirm.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

// The data of CNNConfirm::Create. Both pointers must be set.
struct NNConfirmPayload
{
    wchar_t const* Text;
    char const* Style;   // a text style, as in "ConfirmText"
};

class CNNConfirm : public CWinControl, public CEventHandler
{
public:
    CNNConfirm();
    ~CNNConfirm() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    enum ConfirmAnswer : unsigned
    {
        CONFIRM_ANSWER_NO = 0,
        CONFIRM_ANSWER_YES = 1
    };

private:
    Win3DModalScope m_ModalScope;
    CNNTextControl* m_Text;
    CWinControl* m_YesBox;
    CWinControl* m_NoBox;

private:
    // Sends the answer to the parent and deletes the dialog.
    void Answer(ConfirmAnswer answer);
};

// Returns null when a confirmation is already open. Without a style the text uses "ConfirmText".
CWin3D* NNConfirmOpen(CWin3D* parent, wchar_t const* text, char const* style);

// Asks whether to delete name. Without a style the text uses "ConfirmPlayerText".
void NNConfirmOpenFormatted(CWin3D* parent, wchar_t const* name, char const* style);
