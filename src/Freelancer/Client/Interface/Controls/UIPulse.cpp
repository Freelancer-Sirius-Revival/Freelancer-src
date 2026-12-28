// The pulsing colour and the palette of the NeuroNet.
//
// Retail: freelancer.exe.

#include "UIPulse.h"
#include "Common/DecompExtended.h"

ColorRGBA8 g_HUDChromeColorRGBA = {0x87, 0xC3, 0xE0, 0xC0};

ColorRGBA8 g_NNPaletteCyan = {0x87, 0xC3, 0xE0, 0xFF};
ColorRGBA8 const NN_PALETTE_GREEN = {0x3B, 0xBF, 0x1D, 0xFF};
ColorRGBA8 const NN_PALETTE_RED = {0xBF, 0x1D, 0x1D, 0xFF};
ColorRGBA8 g_NNPaletteAmber = {0xF5, 0xEA, 0x52, 0xFF};
ColorRGBA8 const NN_PALETTE_PURPLE = {0x88, 0x00, 0xC2, 0xFF};
ColorRGBA8 const NN_PALETTE_BLUE = {0x48, 0x48, 0xE0, 0xFF};
ColorRGBA8 g_NNPaletteGrey = {0x80, 0x80, 0x80, 0xFF};
ColorRGBA8 const NN_PALETTE_PALE_GREEN = {0xA8, 0xFB, 0xC5, 0xFF};
ColorRGBA8 const NN_PALETTE_PINK = {0xFF, 0x7E, 0xFD, 0xFF};
ColorRGBA8 const NN_PALETTE_WHITE = {0xFF, 0xFF, 0xFF, 0xFF};
ColorRGBA8 const NN_PALETTE_VIOLET = {0xCE, 0x5A, 0xFF, 0xFF};

namespace
{
    const DecompExtended::Key PALETTE_KEYS[] = {
        DecompExtended::Colour("Interface", "hud_colour", &g_HUDChromeColorRGBA,
                             DecompExtended::Rgba(135, 195, 224, 192), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of HUD frames, of steering arrows and of borders around "
                             "tooltips and rollover texts. It also tints the target view."),
        DecompExtended::Colour("Interface", "main_colour", &g_NNPaletteCyan,
                             DecompExtended::Rgba(135, 195, 224, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Main colour of the interface: idle buttons and texts. Buttons "
                             "under the mouse change between this colour and highlight_colour."),
        DecompExtended::Colour("Interface", "highlight_colour", &g_NNPaletteAmber,
                             DecompExtended::Rgba(245, 234, 82, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Highlight colour of the interface: selected entries and "
                             "highlighted texts. Buttons under the mouse change between "
                             "main_colour and this colour."),
        DecompExtended::Colour("Interface", "disabled_colour", &g_NNPaletteGrey,
                             DecompExtended::Rgba(128, 128, 128, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of inactive parts of the interface, such as frames, locked "
                             "options and manoeuvre buttons. Other inactive 3D buttons and some "
                             "texts are always grey."),
    };

    DecompExtended::Registration s_PaletteKeysRegistration(PALETTE_KEYS);

    float const PULSE_PERIOD_SECONDS = 0.3f;

    // Each completed period reverses the direction.
    float s_PulsePhase = 0.0f;
    bool s_PulseDir = false;
    ColorRGBA8 const PULSE_MID = {0xB9, 0xB9, 0xB9, 0xFF};

    unsigned char BlendByte(unsigned char from, unsigned char to, float t)
    {
        return (unsigned char)(to + (int)((from - to) * t));
    }

    ColorRGBA8 BlendColor(ColorRGBA8 from, ColorRGBA8 to, float t)
    {
        return {BlendByte(from.r, to.r, t), BlendByte(from.g, to.g, t), BlendByte(from.b, to.b, t),
                BlendByte(from.a, to.a, t)};
    }

    // From base over mid to amber, or back when the direction is reversed.
    ColorRGBA8 PulseColor(ColorRGBA8 base, ColorRGBA8 mid)
    {
        float const norm = s_PulsePhase / PULSE_PERIOD_SECONDS;
        ColorRGBA8 const start = s_PulseDir ? g_NNPaletteAmber : base;
        ColorRGBA8 const end = s_PulseDir ? base : g_NNPaletteAmber;
        if (norm < 0.5f)
            return BlendColor(mid, start, norm + norm);
        return BlendColor(end, mid, (norm - 0.5f) + (norm - 0.5f));
    }

    // Half way from the base colour to amber, for one channel.
    int MidpointByte(unsigned char baseByte, unsigned char hotByte)
    {
        return (unsigned char)(baseByte + (hotByte - baseByte) / 2);
    }
} // namespace

// Retail: 0x0059d580
void NNUIPulseReset()
{
    s_PulseDir = false;
    s_PulsePhase = PULSE_PERIOD_SECONDS * 0.5f;
}

void NNUIPulseAdvance(double deltaSeconds)
{
    s_PulsePhase += (float)deltaSeconds;
    while (s_PulsePhase > PULSE_PERIOD_SECONDS)
    {
        s_PulsePhase -= PULSE_PERIOD_SECONDS;
        s_PulseDir = !s_PulseDir;
    }
}

ColorRGBA8 NNUIPulseIdleColor()
{
    return g_NNPaletteCyan;
}

// Retail: 0x0059d570
float NNUIPulsePhaseNorm()
{
    return s_PulsePhase / PULSE_PERIOD_SECONDS;
}

// Retail: 0x0059d560
bool NNUIPulseDirection()
{
    return s_PulseDir;
}

// Retail: 0x00561da0
void NNUIPulseBlend(ColorRGBA8* outColour)
{
    *outColour = PulseColor(g_NNPaletteCyan, PULSE_MID);
}

// The middle of the pulse is a grey of the same brightness as the mean of both colours.
// Retail: 0x00561f20
void NNUIPulseBlendFrom(ColorRGBA8* outColour, ColorRGBA8 baseColour)
{
    int const midSum = MidpointByte(baseColour.r, g_NNPaletteAmber.r) +
                       MidpointByte(baseColour.g, g_NNPaletteAmber.g) +
                       MidpointByte(baseColour.b, g_NNPaletteAmber.b);
    unsigned char const grey = (unsigned char)(midSum / 3);
    ColorRGBA8 const dim = {grey, grey, grey, 0xFF};
    *outColour = PulseColor(baseColour, dim);
}

// Retail: 0x0045a650
void NNReputationColor(ColorRGBA8* outColour, float attitude)
{
    if (attitude <= -0.6f)
    {
        *outColour = NN_PALETTE_RED;
        return;
    }
    if (attitude >= 0.6f)
    {
        *outColour = NN_PALETTE_GREEN;
        return;
    }
    *outColour = NN_PALETTE_WHITE;
}
