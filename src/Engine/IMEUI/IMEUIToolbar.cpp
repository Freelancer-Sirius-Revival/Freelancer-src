// Draws the active IME symbol: a circle built from sixteen screen-space vertices and the symbol
// glyph, placed according to the appearance's symbol position.
//
// IMEUI_RenderToolbar is called by IMEUI_Render in IMEUICore.cpp.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include <cmath>

// Variables local to this file.
namespace
{
    double s_ToolbarLastTick = 0.0; // written only by IMEUI_RenderToolbar
    unsigned s_ToolbarPhase = 0;
} // namespace

// Constants local to this file.
namespace
{
    // The fan of the symbol: its centre and fifteen rim vertices.
    constexpr unsigned SYMBOL_VERTEX_COUNT = 16;
    // The gap between the symbol and the input box or screen edge, in pixels.
    constexpr double SYMBOL_MARGIN = 4.0;
    // The rim colours turn by one vertex every 250 ms, through fourteen phases.
    constexpr double SYMBOL_PHASE_MILLISECONDS = 250.0;
    constexpr unsigned SYMBOL_PHASE_COUNT = 14;
    // White, the colour of the fan's centre.
    constexpr unsigned COLOR_RGB_WHITE = 0xffffff;
    // The glyph height as a part of the symbol height, and the further scale of a Korean glyph.
    constexpr float SYMBOL_GLYPH_HEIGHT_RATIO = 0.625f;
    constexpr float KOREAN_GLYPH_SCALE = 0.800000011920928955078125f;
} // namespace

// Alphanumeric mode keeps the fan turning but draws the Latin A.
void IMEUI_RenderToolbar(const IMEUIAPPEARANCE& appearance, const RECT& bounding,
                        int screenWidth, int screenHeight, const IMEState& state,
                        const DWORD& language, const wchar_t* const& symbol)
{
    // Nothing is drawn without an IME (the original draws a grey circle beside focused text
    // fields). The phase reset makes the next active symbol start as before.
    if (state == IME_STATE_OFF)
    {
        s_ToolbarPhase = 0;
        return;
    }

    const float diameter = (float)appearance.SymbolHeight;
    const double radius = (double)diameter * 0.5;
    IMEToolbarVertex vertices[SYMBOL_VERTEX_COUNT] = {};
    // The screen dimensions are converted as unsigned.
    const double width = (unsigned)screenWidth;
    const double height = (unsigned)screenHeight;
    switch (appearance.SymbolPosition)
    {
    case IME_SYMBOL_BESIDE_INPUT:
        // Right side on greater/equal; less or unordered takes the left.
        if (width >= (double)diameter + bounding.right + SYMBOL_MARGIN)
            vertices[0].x = (float)(((double)bounding.right - radius) + diameter + SYMBOL_MARGIN);
        else
            vertices[0].x = (float)((double)diameter * -0.5 + bounding.left - SYMBOL_MARGIN);
        vertices[0].y = (float)((double)bounding.bottom - (appearance.SymbolHeight >> 1));
        break;
    case IME_SYMBOL_TOP_LEFT:
        vertices[0].x = (float)(radius + SYMBOL_MARGIN);
        vertices[0].y = (float)(radius + SYMBOL_MARGIN);
        break;
    case IME_SYMBOL_TOP_RIGHT:
        vertices[0].x = (float)(width - (radius + SYMBOL_MARGIN));
        vertices[0].y = (float)(radius + SYMBOL_MARGIN);
        break;
    case IME_SYMBOL_BOTTOM_RIGHT:
        vertices[0].x = (float)(width - (radius + SYMBOL_MARGIN));
        vertices[0].y = (float)(height - (radius + SYMBOL_MARGIN));
        break;
    case IME_SYMBOL_BOTTOM_LEFT:
        vertices[0].x = (float)(radius + SYMBOL_MARGIN);
        vertices[0].y = (float)(height - (radius + SYMBOL_MARGIN));
        break;
    }
    vertices[0].Rhw = 1.0f;

    // <= or unordered skips; greater advances exactly once, without catch-up.
    if ((double)GetTickCount() - s_ToolbarLastTick > SYMBOL_PHASE_MILLISECONDS)
    {
        ++s_ToolbarPhase;
        s_ToolbarLastTick = (double)GetTickCount();
        if (s_ToolbarPhase > SYMBOL_PHASE_COUNT - 1) s_ToolbarPhase = 0;
    }

    const float angleStep = 0.4487989246845245361328125f; // 2*pi/SYMBOL_PHASE_COUNT
    unsigned step = s_ToolbarPhase;
    for (unsigned index = 1; index < SYMBOL_VERTEX_COUNT; ++index, ++step)
    {
        const double angle = (double)step * angleStep;
        // Radius and angle stay double; each final coordinate is rounded to float once.
        vertices[index].x = (float)(radius * std::cos(angle) + vertices[0].x);
        vertices[index].y = (float)(radius * std::sin(angle) + vertices[0].y);
        vertices[index].Rhw = 1.0f;
    }
    const unsigned alpha = (unsigned)appearance.SymbolAlpha << 24;
    vertices[0].Color = alpha + COLOR_RGB_WHITE;
    const unsigned rainbow[SYMBOL_VERTEX_COUNT - 1] = {
        0xff0000, 0xff3000, 0xff6000, 0xff9000, 0xffc000,
        0xffff00, 0xc0ff00, 0x90ff00, 0x60ff00, 0x30c0ff,
        0x00a0ff, 0x3090ff, 0x6060ff, 0x9030ff, 0xc000ff
    };
    for (unsigned index = 1; index < SYMBOL_VERTEX_COUNT; ++index)
    {
        const unsigned color = appearance.SymbolOnColor == 0 ? rainbow[index - 1] : appearance.SymbolOnColor;
        vertices[index].Color = alpha + color;
    }
    g_DrawFan(vertices, SYMBOL_VERTEX_COUNT);

    // SymbolHeight is read again after the callback; the Korean test uses the primary language
    // id.
    double fontHeight = (double)appearance.SymbolHeight * SYMBOL_GLYPH_HEIGHT_RATIO;
    if (PRIMARYLANGID(language) == LANG_KOREAN) fontHeight *= KOREAN_GLYPH_SCALE;
    CImeUiFont_Base* font = appearance.SymbolFont;
    if (!font) return;
    fontHeight *= 1.33333337306976318359375f;
    font->SetHeight((int)fontHeight); // truncates
    appearance.SymbolFont->SetColor(((unsigned)appearance.SymbolAlpha << 24) | appearance.SymbolBackgroundColor);
    const wchar_t* text = state == IME_STATE_ON ? symbol : L"A";
    int textWidth;
    int textHeight;
    appearance.SymbolFont->GetTextExtent(text, &textWidth, &textHeight);
    // The extents are halved as unsigned; each center coordinate is truncated to int before the
    // half extent is subtracted.
    const int x = (int)vertices[0].x - ((unsigned)textWidth >> 1);
    const int y = (int)vertices[0].y - ((unsigned)textHeight >> 1);
    appearance.SymbolFont->SetPosition(x, y);
    appearance.SymbolFont->Draw(text);
}
