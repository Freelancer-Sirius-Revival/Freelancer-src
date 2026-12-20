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

    void SetEnabled(unsigned char value) { m_Enabled = value; }
    void SetHorizontalAlign(unsigned value) { m_HorizontalAlign = value; }

protected:
    FontString m_Text;
    float m_TextScale;
    float m_Width;                    // the text box, in world units at this depth
    float m_Height;
    // The original has four floats here that Draw sets to {0, 0, width, -height}; nothing
    // reads them.
    ColorRGBA8 m_ColorIdle;
    ColorRGBA8 m_ColorPulse;          // pulse base, g_NNPaletteAmber
    // The original has a colour here that the constructor zeroes and the tool tip's ApplyHover()
    // sets; nothing reads it.
    ColorRGBA8 m_BackgroundColor;     // the box the rollover / tool tip Draw fills
    ColorRGBA8 m_ColorInactive;

    // The original has a byte here that InitTextDefaults() and the rollover's Create() zero and
    // the tool tip's ApplyHover() sets to 1; nothing reads it.
    // Rollover / tool tip Draw: the filled, outlined box.
    unsigned char m_DrawBackground;
    // The original has a byte here that InitTextDefaults() sets to 1; nothing reads it.
    // The original has a byte here that InitTextDefaults() zeroes and the main menu buttons set
    // to 1; nothing reads it.
    // The original has two bytes here that the main menu buttons set to 1; nothing reads them.
    unsigned char m_Enabled;         // Draw: idle / pulse colour, else m_ColorInactive
    unsigned m_HorizontalAlign;       // FontAlign of the FontString draw origin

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
