// Implementation of CImeUiFont: creating the GDI font from a LOGFONT, measuring text, and drawing
// through the owning input box.
//
// Retail: imeui.dll, class CImeUiFont.

#include "IMEUIFont.h"
#include <cstring>
#include <cwchar>

// Caret prefixes use an explicit count, not NUL termination.
// Retail: 0x067120f0
BOOL IMEUI_GetTextExtent(HDC dc, const wchar_t* text, int count, SIZE* size)
{
    return GetTextExtentPoint32W(dc, text, count, size);
}

CImeUiFont::CImeUiFont(IMEInputBox* owner)
    : m_DeviceContext(nullptr), m_Font(nullptr), m_Dirty(false), m_Color(0), m_X(0), m_Y(0),
      m_Owner(owner)
{
    memset(&m_LogFont, 0, sizeof(m_LogFont));
}

// DeleteObject is called for the DC too.
// Retail: 0x06712440
CImeUiFont::~CImeUiFont()
{
    if (m_DeviceContext != nullptr)
        SelectObject(m_DeviceContext, nullptr);
    if (m_Font != nullptr)
        DeleteObject(m_Font);
    if (m_DeviceContext != nullptr)
        DeleteObject(m_DeviceContext);
}

// The old DC goes to DeleteObject as well.
void CImeUiFont::UpdateFont()
{
    if (!m_Dirty)
        return;

    if (m_Font != nullptr)
        DeleteObject(m_Font);
    if (m_DeviceContext != nullptr)
        DeleteObject(m_DeviceContext);
    m_DeviceContext = CreateCompatibleDC(nullptr);
    m_Font = CreateFontIndirectA(&m_LogFont);
    SelectObject(m_DeviceContext, m_Font);
    m_Dirty = false;
}

void CImeUiFont::SetLogFont(const LOGFONTA* font)
{
    if (memcmp(&m_LogFont, font, sizeof(m_LogFont)) != 0)
    {
        m_LogFont = *font;
        m_Dirty = true;
    }
}

void CImeUiFont::SetHeight(int height)
{
    int const negativeHeight = -height;
    if (m_LogFont.lfHeight != negativeHeight)
    {
        m_LogFont.lfHeight = negativeHeight;
        m_Dirty = true;
    }
}

void CImeUiFont::SetColor(unsigned color)
{
    m_Color = color;
}

void CImeUiFont::SetPosition(int x, int y)
{
    m_X = x;
    m_Y = y;
}

void CImeUiFont::GetTextExtent(const wchar_t* text, int* width, int* height)
{
    *width = 0;
    *height = 0;
    if (text == nullptr || *text == 0)
        return;
    UpdateFont();
    if (m_DeviceContext == nullptr || m_Font == nullptr)
        return;

    SIZE size;
    if (IMEUI_GetTextExtent(m_DeviceContext, text, lstrlenW(text), &size))
    {
        *width = size.cx;
        *height = size.cy;
    }
}

void CImeUiFont::Draw(const wchar_t* text)
{
    UpdateFont();
    m_Owner->DrawString(m_X, m_Y, m_Color, text);
}

HFONT CImeUiFont::GetHFont()
{
    UpdateFont();
    return m_Font;
}

const LOGFONTA* CImeUiFont::GetLogFont() const
{
    return &m_LogFont;
}
