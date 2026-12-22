// Draws the IME symbol: a circle whose rim colours turn, and the sign of the language.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include <cmath>

// Variables local to this file.
namespace
{
    double s_ToolbarLastTick = 0.0;
    unsigned s_ToolbarPhase = 0;
} // namespace

// Constants local to this file.
namespace
{
    // The centre and fifteen vertices on the rim.
    constexpr unsigned SYMBOL_VERTEX_COUNT = 16;
    // In pixels, to the input box or the screen edge.
    constexpr double SYMBOL_MARGIN = 4.0;
    // The rim colours move on by one vertex in this time.
    constexpr double SYMBOL_PHASE_MILLISECONDS = 250.0;
    constexpr unsigned SYMBOL_PHASE_COUNT = 14;
    constexpr unsigned COLOR_RGB_WHITE = 0xffffff;
    // Parts of the symbol height; a Korean sign is a little smaller.
    constexpr float SYMBOL_GLYPH_HEIGHT_RATIO = 0.625f;
    constexpr float KOREAN_GLYPH_SCALE = 0.800000011920928955078125f;
} // namespace

void IMEUI_RenderToolbar(const IMEUIAPPEARANCE& appearance, const RECT& bounding,
                        int screenWidth, int screenHeight, const IMEState& state,
                        const DWORD& language, const wchar_t* const& symbol)
{
    // Decomp: nothing is drawn while no IME is active. Freelancer 1.1 draws a grey circle beside
    // every text field with the focus.
    if (state == IME_STATE_OFF)
    {
        s_ToolbarPhase = 0;
        return;
    }

    const float diameter = (float)appearance.SymbolHeight;
    const double radius = (double)diameter * 0.5;
    IMEToolbarVertex vertices[SYMBOL_VERTEX_COUNT] = {};
    const double width = (unsigned)screenWidth;
    const double height = (unsigned)screenHeight;
    switch (appearance.SymbolPosition)
    {
    case IME_SYMBOL_BESIDE_INPUT:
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
    const int x = (int)vertices[0].x - ((unsigned)textWidth >> 1);
    const int y = (int)vertices[0].y - ((unsigned)textHeight >> 1);
    appearance.SymbolFont->SetPosition(x, y);
    appearance.SymbolFont->Draw(text);
}
