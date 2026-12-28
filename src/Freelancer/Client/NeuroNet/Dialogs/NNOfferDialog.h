// The box with an offer in a bar: a title, a text and either Accept and Decline or Close. The
// answer goes to a callback.
//
// Retail: freelancer.exe, class NN_OfferDialog.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "Common/FmtStr.h"

class CRichTextWin;

enum OfferAnswer : int
{
    OFFER_ANSWER_ACCEPT = 0,
    OFFER_ANSWER_DECLINE = 1   // Decline, a close button or Escape
};

typedef void(__cdecl* NNOfferDialogCallback)(void* context, OfferAnswer answer);

enum OfferDialogType : int
{
    OFFER_DIALOG_MISSION = 0,      // Accept / Decline
    OFFER_DIALOG_BRIBE = 1,        // Accept / Decline
    OFFER_DIALOG_RUMOR = 2,        // Close
    OFFER_DIALOG_INFO_OFFER = 3,   // the title "INFO" with Accept / Decline
    OFFER_DIALOG_INFO = 4,         // the title "INFO" with Close
};

class CNNOfferDialog : public CWinControl, public CEventHandler
{
public:
    CNNOfferDialog();
    ~CNNOfferDialog() override;

    bool Create(CWin3D* newParent, void* data) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    // singleButton: only Accept is shown, in the middle, and Escape does not answer. text is read
    // during the call only.
    void Open(OfferDialogType type, FmtStr const* text, bool singleButton,
              NNOfferDialogCallback callback, void* context);

private:
    NNOfferDialogCallback m_Callback = nullptr;
    void* m_Context = nullptr;
    bool m_SingleButton = false;
    CWinControl* m_AcceptButton = nullptr;
    CWinControl* m_AcceptText = nullptr;
    CWinControl* m_CornerCloseButton = nullptr;
    CWinControl* m_Title = nullptr;
    CRichTextWin* m_OfferText = nullptr;
    CWinControl* m_DeclineButton = nullptr;
    CWinControl* m_DeclineText = nullptr;
    CWinControl* m_CloseButton = nullptr;
    CWinControl* m_CloseText = nullptr;
};
