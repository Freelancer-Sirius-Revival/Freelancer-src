// CTextWin, a window that shows one text: the base of the tool tip, the rollover and CUIStaticText.
//
// Retail: freelancer.exe, class TextWin.

#pragma once

#include "Common/ColorRGBA8.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Win3D.h"

#include <stddef.h>

class CTextWin : public CWin3D  // retail: TextWin
{
public:
    CTextWin();
    ~CTextWin() override;

    bool HitTest(Vector const* ray) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Destroy() override;
    void Draw() override;

    virtual void SetText(wchar_t const* newText);

    void InitTextDefaults();

    void SetFont(char const* fontName, float scale);

    void SetEnabled(bool value) { m_Enabled = value; }
    void SetHorizontalAlign(FontAlign value) { m_HorizontalAlign = value; }

protected:
    // Draws the box behind a text of m_Width x m_Height pixels whose corner is at the screen point.
    void DrawTextBackground(float screenX, float screenY) const;

    FontString m_Text;
    float m_TextScale = 0.0f;
    float m_Width = 0.0f;             // in world units
    float m_Height = 0.0f;
    ColorRGBA8 m_ColorIdle;
    ColorRGBA8 m_ColorPulse;          // under the mouse
    ColorRGBA8 m_BackgroundColor;
    ColorRGBA8 m_ColorInactive;

    // Only for the tool tip and the rollover.
    bool m_DrawBackground = false;
    bool m_Enabled = true;  // otherwise m_ColorInactive is used
    FontAlign m_HorizontalAlign = FONT_ALIGN_START;

private:
    CTextWin(CTextWin const&) = delete;
    CTextWin& operator=(CTextWin const&) = delete;
};

// World units at depth z to pixels.
void TextWinProjectExtent(float width, float height, float z, float* outWidth,
                          float* outHeight);

// World to pixels, {0, 0} for a point behind the camera.
void TextWinProjectPoint(Vector const* world, float* outX, float* outY);
