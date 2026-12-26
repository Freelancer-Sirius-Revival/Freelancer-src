// IMEInputBox: an input box that registers with IMEFocus, owns a CImeUiFont, and switches the IME
// on and off with its focus.
//
// Retail: imeui.dll, class IMEInputBox.

#include "IMEUI/IMEUI.h"
#include "IMEUIFont.h"
#include "IMEUICore.h"

IMEInputBox::IMEInputBox(const LOGFONTA* font)
    : CInputBox()
{
    m_Font = new CImeUiFont(this);
    IMEFocus* focus = IMEFocus::GetSingleton();
    if (focus)
    {
        UpdateAppearance();
        focus->RegisterInputBox(this);
    }
    if (font) SetFont(const_cast<LOGFONTA*>(font));
}

IMEInputBox::~IMEInputBox()
{
    IMEFocus* focus = IMEFocus::GetSingleton();
    if (focus) focus->RemoveInputBox(this);
    delete m_Font;
}

void IMEInputBox::OnSetFocus()
{
    IMEUI_SetState(true);
    CInputBox::OnSetFocus();
    UpdateAppearance();
}

// The composition must end before the window loses its input context.
void IMEInputBox::OnKillFocus()
{
    CInputBox::OnKillFocus();
    IMEUI_FinalizeString(true);
    IMEUI_SetState(false);
}

void IMEInputBox::Resize(const RECT* rect)
{
    CInputBox::Resize(rect);
    UpdateAppearance();
}

// Retail: 0x06711110
void IMEInputBox::IMEShowToolbar(bool show)
{
}

void IMEInputBox::ToggleInsertMode()
{
    CInputBox::ToggleInsertMode();
    IMEUI_SetInsertMode(IsInsertMode());
    GetCaret()->SetBlink(IsInsertMode());
}

// In pixels from the start of the text.
bool IMEInputBox::CalcCaretPos(POINT* position)
{
    if (!m_Font || !GetBuffer() || GetBuffer()[0] == 0) return false;
    m_Font->UpdateFont();
    SIZE extent = {position->x, position->y};
    const BOOL found = IMEUI_GetTextExtent(m_Font->GetHDC(), GetBuffer(),
                                           (int)GetCaretPos(), &extent);
    position->x = extent.cx;
    position->y = extent.cy;
    return found != 0;
}

void IMEInputBox::UpdateAppearance()
{
    if (HasFocus())
    {
        const IMEFocus* focus = IMEFocus::GetSingleton();
        if (focus) IMEUI_SetAppearance(focus->GetDefaultAppearance());
        IMEUI_SetFontAppearance(m_Font, 0, GetRect());
    }
}

HFONT IMEInputBox::GetHFont() const
{
    return m_Font ? m_Font->GetHFont() : NULL;
}

const LOGFONTA* IMEInputBox::GetFont() const
{
    return m_Font ? m_Font->GetLogFont() : NULL;
}

bool IMEInputBox::IsIMEOn() const
{
    return HasFocus() && IMEUI_GetState() == IME_STATE_ON;
}

void IMEInputBox::SetFont(const LOGFONTA* font)
{
    if (m_Font) m_Font->SetLogFont(font);
    UpdateAppearance();
    ResetCaret();
}
