// A question box that waits for the answer: an edit field for a password, Yes and No, or two
// choices with captions of the caller.
//
// Retail: freelancer.exe, class NN_Prompt.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "Common/RenderDisplayList.h"

#include <stddef.h>
#include <string>

class RenderDisplayList;
class CRichTextEditWin;
class CRichTextWin;
class CRichTextWireButtonControl;

enum PromptMode : int
{
    PROMPT_MODE_TEXT_ENTRY = 0, // an edit field for a password and OK
    PROMPT_MODE_YES_NO = 1,     // "YES" / "NO"
    PROMPT_MODE_CHOICE = 2,     // two buttons with the caller's captions
};

enum PromptAnswer : int
{
    PROMPT_ANSWER_CANCEL = 0,        // No, Escape or the X button
    PROMPT_ANSWER_YES = 1,           // OK / Yes, or Enter
    PROMPT_ANSWER_FIRST_CHOICE = 2,  // the left button of a choice
    PROMPT_ANSWER_SECOND_CHOICE = 3, // the right button of a choice
};

// The data of CNNPrompt::Create.
struct NNPromptPayload
{
    int YesToolTipIDs; // 0 for the default
    int NoToolTipIDs;
    PromptMode Mode;
};

class CNNPrompt : public CWinControl, public CEventHandler
{
public:
    CNNPrompt();
    ~CNNPrompt() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    bool OnEvent(unsigned msgID) override;

    enum PromptButton : int
    {
        PROMPT_BUTTON_YES = 0,
        PROMPT_BUTTON_NO = 1
    };

    // Keeps the old text when the string ids cannot be loaded.
    void SetPromptIDs(unsigned ids, unsigned short styleID);
    void SetPromptRdl(RenderDisplayList const* text, unsigned short styleID);
    // Replaces the caption of a button; the button must exist in the form of the prompt.
    void SetButtonRdl(PromptButton which, RenderDisplayList const* caption);

    CRichTextEditWin* GetPromptEdit() const { return m_PromptEdit; }
    void SetEditText(std::wstring* value) { m_EditText = value; }
    void SetResult(PromptAnswer* value) { m_Result = value; }

    // The edit field starts with *text and is copied back to it, also after Cancel. True for OK or
    // Enter; false for Cancel or when the program ends.
    static bool RunTextEntry(unsigned ids, std::wstring* text, bool updateServer,
                             int okToolTipIDs);

    // True only for Yes or Enter.
    static bool RunYesNo(unsigned ids, unsigned short styleID, bool updateServer,
                         int yesToolTipIDs, int noToolTipIDs);

    // *outChoice becomes 0 for the left button and 1 for the right one. False for Cancel or when
    // the program ends. Enter returns true and leaves *outChoice unchanged.
    static bool RunChoice(RenderDisplayList const* text, unsigned short styleID,
                          RenderDisplayList const* yesCaption, RenderDisplayList const* noCaption,
                          int* outChoice, bool updateServer);

private:
    Win3DModalScope m_ModalScope;
    PromptAnswer* m_Result;
    std::wstring* m_EditText;
    PromptMode m_Mode;
    CRichTextWin* m_PromptText;
    CRichTextEditWin* m_PromptEdit;
    CWinControl* m_PromptExit;
    CRichTextWireButtonControl* m_PromptNo;
    CRichTextWireButtonControl* m_PromptYes;

private:
    // Copies the edit field to the string of the caller.
    void CopyEditText();
    // Stores the answer and the text for the caller and deletes this object.
    void Finish(PromptAnswer answer);
};
