// The text input box base class: the text buffer, caret movement, insertion and deletion, and the
// focus and key handling that IMEInputBox builds on.
//
// Declared in src/include/IMEUI/IMEUI.h. CalcCaretPos is left to the derived class.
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
    // The margins in pixels and the capacity in characters of a new box.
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

// Both copy operations share the buffer pointer even though each destructor deletes it.
CInputBox::CInputBox(const CInputBox& other)
    : m_Caret(other.m_Caret)
{
    m_Bounding = other.m_Bounding;
    m_CaretPosX = other.m_CaretPosX;
    m_CaretPosY = other.m_CaretPosY;
    memcpy(m_Title, other.m_Title, sizeof(m_Title));
    m_MarginX = other.m_MarginX;
    m_MarginY = other.m_MarginY;
    m_HasFocus = other.m_HasFocus;
    m_BufferSize = other.m_BufferSize;
    m_Buffer = other.m_Buffer;
    m_CaretPos = other.m_CaretPos;
    m_InsertMode = other.m_InsertMode;
}

CInputBox::~CInputBox()
{
    delete[] m_Buffer;
}

CInputBox& CInputBox::operator=(const CInputBox& other)
{
    m_Caret = other.m_Caret;
    m_Bounding = other.m_Bounding;
    m_CaretPosX = other.m_CaretPosX;
    m_CaretPosY = other.m_CaretPosY;
    for (unsigned index = 0; index < sizeof(m_Title) / sizeof(m_Title[0]); ++index)
        m_Title[index] = other.m_Title[index];
    m_MarginX = other.m_MarginX;
    m_MarginY = other.m_MarginY;
    m_HasFocus = other.m_HasFocus;
    m_BufferSize = other.m_BufferSize;
    m_Buffer = other.m_Buffer;
    m_CaretPos = other.m_CaretPos;
    m_InsertMode = other.m_InsertMode;
    return *this;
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

bool CInputBox::CharFilter(unsigned short character) const
{
    WORD characterType = 0;
    GetStringTypeExW(LOCALE_USER_DEFAULT, CT_CTYPE1, reinterpret_cast<const wchar_t*>(&character), 1, &characterType);
    return (characterType & C1_CNTRL) == 0;
}

// Does nothing.
// Retail: 0x06711110
void CInputBox::UpdatedText(const unsigned short* text)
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
        if (headTail) m_CaretPos = (DWORD)wcslen(reinterpret_cast<wchar_t*>(m_Buffer));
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
const RECT* CInputBox::GetRect()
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
unsigned short* CInputBox::GetTitle()
{
    return m_Title;
}

// Retail: 0x06711a90
void CInputBox::SetTitle(unsigned short* title)
{
    // A title longer than m_Title (31 characters and the terminator) is cut to fit.
    lstrcpynW(reinterpret_cast<wchar_t*>(m_Title), reinterpret_cast<wchar_t*>(title),
              (int)(sizeof(m_Title) / sizeof(m_Title[0])));
}

void CInputBox::SetMargins(DWORD marginX, DWORD marginY)
{
    m_MarginX = marginX;
    m_MarginY = marginY;
}

// The size excludes the terminator. The caret is clamped to the old capacity.
void CInputBox::SetInputBufferSize(DWORD size)
{
    if (size == m_BufferSize) return;
    unsigned short* newBuffer = new unsigned short[size + 1];
    memset(newBuffer, 0, (size + 1) * sizeof(unsigned short));
    DWORD count = size < m_BufferSize ? size : m_BufferSize;
    if (count != 0)
    {
        wcsncpy(reinterpret_cast<wchar_t*>(newBuffer), reinterpret_cast<wchar_t*>(m_Buffer), count);
        newBuffer[count] = 0;
    }
    if (m_CaretPos > m_BufferSize) m_CaretPos = m_BufferSize;
    delete[] m_Buffer;
    m_Buffer = newBuffer;
    m_BufferSize = size;
}

// Retail: 0x06711af0
bool CInputBox::HandleWideChar(unsigned short character)
{
    bool accepted = CharFilter(character);
    if (accepted) AddChar(character);
    return accepted;
}

// A pending lead byte survives a change of input box.
bool CInputBox::HandleMultiByteChar(char character)
{
    wchar_t wideCharacter;
    if (s_DBCSLeadByte != 0)
    {
        char bytes[2] = { s_DBCSLeadByte, character };
        s_DBCSLeadByte = 0;
        MultiByteToWideChar(CP_ACP, 0, bytes, 2, &wideCharacter, 1);
        wchar_t* errorText;
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                           FORMAT_MESSAGE_IGNORE_INSERTS,
                       NULL, GetLastError(), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                       reinterpret_cast<wchar_t*>(&errorText), 0, NULL);
    }
    else
    {
        if (IsDBCSLeadByte(character))
        {
            s_DBCSLeadByte = character;
            return false;
        }
        MultiByteToWideChar(CP_ACP, 0, &character, 1, &wideCharacter, 1);
    }
    return HandleWideChar((unsigned short)wideCharacter);
}

// Overwrite mode truncates the text at the caret before adding the character.
void CInputBox::AddChar(unsigned short character)
{
    if (!m_InsertMode) DeleteChar();
    if (GetFreeInputBufferSize() == 0)
    {
        DeleteChar();
        if (GetFreeInputBufferSize() == 0)
        {
            IMEUI_FinalizeString(false);
            return;
        }
    }
    unsigned short* tail = m_Buffer + m_CaretPos;
    size_t length = wcslen(reinterpret_cast<wchar_t*>(tail));
    if (length != 0) memmove(tail + 1, tail, length * sizeof(unsigned short));
    *tail = character;
    ++m_CaretPos;
    RecalcCaretPos();
    UpdatedText(m_Buffer);
}

// Writing the terminator here discards the entire suffix.
bool CInputBox::DeleteChar()
{
    if ((int)m_CaretPos < 0)
    {
        m_CaretPos = 0;
        return false;
    }
    if (m_CaretPos >= m_BufferSize) m_CaretPos = m_BufferSize - 1;
    m_Buffer[m_CaretPos] = 0;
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

// Space is counted from the caret even when text follows it.
// Retail: 0x06711b20
int CInputBox::GetFreeInputBufferSize() const
{
    return (int)(m_BufferSize - m_CaretPos);
}
