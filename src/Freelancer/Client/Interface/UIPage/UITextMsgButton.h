// CUITextMsgButton: the button in a page file (UITextMsgButton).
//
// Retail: freelancer.exe, class UITextMsgButton.

#pragma once

#include "Interface/Controls/RichDisplay.h"

#include <stddef.h>

class CUITextMsgButton : public CRichTextWin
{
public:
    CUITextMsgButton();
    ~CUITextMsgButton() override;

    void SetPosition(Vector const* newPosition) override;
    // The mesh is not turned.
    void SetOrientation(Matrix const* newOrientation) override;
    // data is a UIPayloadTextMsgButton*.
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    void MouseEnter(Vector const* ray) override;
    // A click sends WIN_MSG_COMMAND with m_MessageArg to the parent.
    bool MouseEvent(Win3DMouseEvent const* event) override;

    // Call it after a change of GetTextBodyList.
    void ApplyCaptionLayout();

    // A button that is not available is drawn grey and ignores the mouse.
    void SetAvailable(bool available)
    {
        AssignFlag(WIN3D_ACTIVE, available);
        m_Interactive = available;
    }

    void SetInteractive(bool value) { m_Interactive = value; }
    RenderDisplayList const& GetTextBodyList() const { return m_TextBodyList; }
    RenderDisplayList& GetTextBodyList() { return m_TextBodyList; }

private:
    bool m_Interactive;
    float m_LocalWidth;
    float m_LocalHeight;
    int m_MessageArg;
    RenderDisplayList m_CaptionBodyList;
    RenderDisplayList m_TextBodyList;
    TextRenderAttributes m_CaptionAttrs;

private:
    CUITextMsgButton(CUITextMsgButton const&) = delete;
    CUITextMsgButton& operator=(CUITextMsgButton const&) = delete;
};
