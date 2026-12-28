// CImeUiFont, the GDI font that measures the text of an input box and draws it through the box.
//
// Retail: imeui.dll, class CImeUiFont.

#pragma once
#include "IMEUI/IMEUI.h"

BOOL IMEUI_GetTextExtent(HDC dc, const wchar_t* text, int count, SIZE* size);

class CImeUiFont : public CImeUiFont_Base
{
public:
    CImeUiFont(IMEInputBox* owner = nullptr);
    ~CImeUiFont();
    void SetHeight(int height) override;
    void SetColor(unsigned color) override;
    void SetPosition(int x, int y) override;
    void GetTextExtent(const wchar_t* text, int* width, int* height) override;
    void Draw(const wchar_t* text) override;
    void SetLogFont(const LOGFONTA* font);
    void UpdateFont();
    HFONT GetHFont();
    const LOGFONTA* GetLogFont() const;
    HDC GetHDC() const { return m_DeviceContext; }

private:
    void DeleteDeviceFont();

    HDC m_DeviceContext;
    HFONT m_Font;
    LOGFONTA m_LogFont;
    bool m_Dirty;
    unsigned m_Color;
    int m_X;
    int m_Y;
    IMEInputBox* m_Owner;
};
