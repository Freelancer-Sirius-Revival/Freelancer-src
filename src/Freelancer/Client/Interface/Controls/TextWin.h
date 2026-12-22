// CTextWin: a CWin3D that draws one FontString at its position. Base of CNNRolloverControl,
// CNNToolTipControl, CTextMsgButton and CUIStaticText.
//
// Retail: freelancer.exe, class TextWin.

#pragma once

// The constructor zeroes the colours; the rest is left for Create's InitTextDefaults.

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

    // The text defaults Create installs.
    void InitTextDefaults();

    // A new font is handed to every child and resets the
    // layout generation; m_TextScale = scale on both paths.
    void SetFont(char const* fontName, float scale);

    void SetEnabled(bool value) { m_Enabled = value; }
    void SetHorizontalAlign(FontAlign value) { m_HorizontalAlign = value; }

protected:
    // The box behind a text of m_Width by m_Height pixels whose corner is at the screen point:
    // filled with m_BackgroundColor, outlined in the HUD chrome colour.
    void DrawTextBackground(float screenX, float screenY) const;

    FontString m_Text;
    float m_TextScale;
    float m_Width;                    // the text box, in world units at this depth
    float m_Height;
    ColorRGBA8 m_ColorIdle;
    ColorRGBA8 m_ColorPulse;          // pulse base, g_NNPaletteAmber
    ColorRGBA8 m_BackgroundColor;     // the box the rollover / tool tip Draw fills
    ColorRGBA8 m_ColorInactive;

    // Rollover / tool tip Draw: the filled, outlined box.
    bool m_DrawBackground;
    bool m_Enabled;         // Draw: idle / pulse colour, else m_ColorInactive
    FontAlign m_HorizontalAlign;      // of the FontString draw origin

private:
    CTextWin(CTextWin const&) = delete;
    CTextWin& operator=(CTextWin const&) = delete;
};

// Converts a width/height at depth z in world units to screen units through the Win3D camera.
void TextWinProjectExtent(float width, float height, float z, float* outWidth,
                          float* outHeight);

// Converts a world point to its screen position through the Win3D camera; {0, 0} when it is
// behind the near plane.
void TextWinProjectPoint(Vector const* world, float* outX, float* outY);
