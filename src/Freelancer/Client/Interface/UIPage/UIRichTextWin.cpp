// CUIRichTextWin.
//
// Retail: freelancer.exe, class UIRichTextWin.

#include "UIRichTextWin.h"

#include "UIPageDesc.h"
#include "Interface/WinFactory.h"

CUIRichTextWin::CUIRichTextWin()
{
}

// Retail: 0x0059bf80
CUIRichTextWin::~CUIRichTextWin()
{
}

// Retail: 0x0059bfa0
bool CUIRichTextWin::Create(CWin3D* newParent, void* data)
{
    const bool created = CRichTextWin::Create(newParent, nullptr);
    if (created && data != nullptr)
    {
        const UIPayloadBounds* const bounds = static_cast<const UIPayloadBounds*>(data);
        m_NormWidth = bounds->Right;
        m_NormHeight = bounds->Bottom;
    }
    return created;
}

namespace
{
    CWinfactory<CUIRichTextWin> s_UIRichTextWinFactory("UIRichTextWin");
} // namespace
