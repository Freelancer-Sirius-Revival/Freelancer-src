// CUITextEdit.
//
// Retail: freelancer.exe, class UITextEdit.

#include "UITextEdit.h"

#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUITextEdit::CUITextEdit()
{
}

// Retail: 0x0059cf50
CUITextEdit::~CUITextEdit()
{
}

// Retail: 0x0059a410
bool CUITextEdit::Create(CWin3D* newParent, void* data)
{
    const bool result = CRichTextWin::Create(newParent, nullptr);
    ClearText();
    SetText(L"TextEdit", nullptr);

    if (data != nullptr)
    {
        const UIPayloadText* const payload = static_cast<const UIPayloadText*>(data);
        m_NormWidth = payload->Right;
        m_NormHeight = payload->Bottom;
        ClearText();
        SetText(payload->CaptionUTF16, nullptr);
    }

    SetEditable(false);
    return result;
}

namespace
{
    CWinfactory<CUITextEdit> s_UITextEditFactory(CUITextEdit::FACTORY_NAME);
} // namespace
