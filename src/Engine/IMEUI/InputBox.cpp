// CInputBox, the base of the input boxes: the text buffer, the caret, inserting and deleting, and
// the handling of keys and focus.
//
// Retail: imeui.dll, class CInputBox.

#include "IMEUI/IMEUI.h"
#include "IMEUICore.h"
#include <winnls.h>
#include <cwchar>

// Variables local to this file.
namespace
{
    char s_DBCSLeadByte = 0;
} // namespace

// Constants local to this file.
namespace
{
    constexpr DWORD DEFAULT_MARGIN = 1;
    constexpr DWORD DEFAULT_INPUT_BUFFER_SIZE = 32;
} // namespace

CInputBox::CInputBox()
    : m_Caret(NULL)
{
    memset(&m_Bounding, 0, sizeof(m_Bounding));
    m_CaretPosX = 0;
    m_CaretPosY = 0;
    m_Title[0] = 0;
    m_MarginX = 0;
    m_MarginY = 0;
    m_HasFocus = false;
    m_BufferSize = 0;
    m_Buffer = NULL;
    m_CaretPos = 0;
    m_InsertMode = true;
    SetMargins(DEFAULT_MARGIN, DEFAULT_MARGIN);
    SetInputBufferSize(DEFAULT_INPUT_BUFFER_SIZE);
}

CInputBox::~CInputBox()
{
    delete[] m_Buffer;
}

void CInputBox::OnSetFocus()
{
    m_HasFocus = true;
    ResetCaret();
    m_Caret.Show(true);
}

void CInputBox::OnKillFocus()
{
    m_HasFocus = false;
    m_Caret.Show(false);
}

void CInputBox::Resize(const RECT* rect)
{
    m_Bounding = *rect;
    RecalcCaretPos();
}

bool CInputBox::HandleKey(UINT key)
{
    switch (key)
    {
    case VK_BACK: return MoveCaret(false, false) ? DeleteChar() : false;
    case VK_DELETE: return DeleteChar();
    case VK_LEFT: return MoveCaret(false, false);
    case VK_RIGHT: return MoveCaret(true, false);
    case VK_HOME: return MoveCaret(false, true);
    case VK_END: return MoveCaret(true, true);
    case VK_INSERT: ToggleInsertMode(); return false;
    default: return false;
    }
}

bool CInputBox::CharFilter(wchar_t character) const
{
    WORD characterType = 0;
    GetStringTypeExW(LOCALE_USER_DEFAULT, CT_CTYPE1, &character, 1, &characterType);
    return (characterType & C1_CNTRL) == 0;
}

// Retail: 0x06711110
void CInputBox::UpdatedText(const wchar_t* text)
{
}

void CInputBox::ToggleInsertMode()
{
    m_InsertMode = !m_InsertMode;
}

bool CInputBox::MoveCaret(bool right, bool headTail)
{
    DWORD previous = m_CaretPos;
    if (right)
    {
        if (headTail) m_CaretPos = (DWORD)wcslen(m_Buffer);
        else if (m_CaretPos < m_BufferSize && m_Buffer[m_CaretPos] != 0) ++m_CaretPos;
    }
    else if (headTail) m_CaretPos = 0;
    else
    {
        --m_CaretPos;
        if ((int)m_CaretPos < 0) m_CaretPos = 0;
    }
    bool changed = m_CaretPos != previous;
    if (changed) RecalcCaretPos();
    return changed;
}

void CInputBox::RecalcCaretPos()
{
    POINT position;
    if (CalcCaretPos(&position)) m_CaretPosX = position.x;
    if (m_HasFocus)
    {
        m_Caret.SetPos(m_Bounding.left + m_CaretPosX + m_MarginX,
                      m_Bounding.top + m_CaretPosY + m_MarginY);
    }
}

// Retail: 0x06711ac0
Caret* CInputBox::GetCaret()
{
    return &m_Caret;
}

// Retail: 0x06711ab0
const RECT* CInputBox::GetRect() const
{
    return &m_Bounding;
}

// Retail: 0x06711ad0
DWORD CInputBox::GetMarginX() const
{
    return m_MarginX;
}

// Retail: 0x06711ae0
DWORD CInputBox::GetMarginY() const
{
    return m_MarginY;
}

// Retail: 0x06711a80
wchar_t* CInputBox::GetTitle()
{
    return m_Title;
}

// Retail: 0x06711a90
void CInputBox::SetTitle(const wchar_t* title)
{
    lstrcpynW(m_Title, title, (int)(sizeof(m_Title) / sizeof(m_Title[0])));
}

void CInputBox::SetMargins(DWORD marginX, DWORD marginY)
{
    m_MarginX = marginX;
    m_MarginY = marginY;
}

// size does not count the terminator. The text is cut to it.
void CInputBox::SetInputBufferSize(DWORD size)
{
    if (size == m_BufferSize) return;
    wchar_t* newBuffer = new wchar_t[size + 1];
    memset(newBuffer, 0, (size + 1) * sizeof(wchar_t));
    DWORD count = size < m_BufferSize ? size : m_BufferSize;
    if (count != 0)
    {
        wcsncpy(newBuffer, m_Buffer, count);
        newBuffer[count] = 0;
    }
    const DWORD length = (DWORD)wcslen(newBuffer);
    if (m_CaretPos > length) m_CaretPos = length;
    delete[] m_Buffer;
    m_Buffer = newBuffer;
    m_BufferSize = size;
}

// Retail: 0x06711af0
bool CInputBox::HandleWideChar(wchar_t character)
{
    bool accepted = CharFilter(character);
    if (accepted) AddChar(character);
    return accepted;
}

// A lead byte waits for its second byte even when another box gets the focus.
bool CInputBox::HandleMultiByteChar(char character)
{
    wchar_t wideCharacter;
    if (s_DBCSLeadByte != 0)
    {
        char bytes[2] = { s_DBCSLeadByte, character };
        s_DBCSLeadByte = 0;
        if (MultiByteToWideChar(CP_ACP, 0, bytes, 2, &wideCharacter, 1) == 0)
            return false;
    }
    else
    {
        if (IsDBCSLeadByte(character))
        {
            s_DBCSLeadByte = character;
            return false;
        }
        if (MultiByteToWideChar(CP_ACP, 0, &character, 1, &wideCharacter, 1) == 0)
            return false;
    }
    return HandleWideChar(wideCharacter);
}

// In overwrite mode and in a full text the character replaces the one at the caret, or the last one
// when the caret is at the end of a full text.
void CInputBox::AddChar(wchar_t character)
{
    if (m_BufferSize == 0)
    {
        IMEUI_FinalizeString(false);
        return;
    }
    const bool full = wcslen(m_Buffer) >= m_BufferSize;
    if (m_CaretPos >= m_BufferSize) m_CaretPos = m_BufferSize - 1;
    if (full || !m_InsertMode) DeleteChar();

    wchar_t* const caret = m_Buffer + m_CaretPos;
    memmove(caret + 1, caret, (wcslen(caret) + 1) * sizeof(wchar_t));
    *caret = character;
    ++m_CaretPos;
    RecalcCaretPos();
    UpdatedText(m_Buffer);
}

// Deletes the character at the caret. False at the end of the text.
bool CInputBox::DeleteChar()
{
    wchar_t* const caret = m_Buffer + m_CaretPos;
    if (*caret == 0) return false;
    memmove(caret, caret + 1, (wcslen(caret + 1) + 1) * sizeof(wchar_t));
    RecalcCaretPos();
    UpdatedText(m_Buffer);
    return true;
}

void CInputBox::ResetCaret()
{
    RecalcCaretPos();
}

// Retail: 0x06711b40
bool CInputBox::MoveCaretLeft(bool headTail)
{
    return MoveCaret(false, headTail);
}

// Retail: 0x06711b30
bool CInputBox::MoveCaretRight(bool headTail)
{
    return MoveCaret(true, headTail);
}

// Retail: 0x06711b50
bool CInputBox::MoveCaretHead()
{
    return MoveCaret(false, true);
}

// Retail: 0x06711b60
bool CInputBox::MoveCaretTail()
{
    return MoveCaret(true, true);
}

// Retail: 0x06711b20
int CInputBox::GetFreeInputBufferSize() const
{
    return (int)(m_BufferSize - m_CaretPos);
}
