// Definitions of the NeuroNet UI palette and the pulse helpers. See UIPulse.h.
//
// Retail: freelancer.exe.

#include "UIPulse.h"
#include "Common/DecompExtended.h"

ColorRGBA8 g_HUDChromeColorRGBA = {0x87, 0xC3, 0xE0, 0xC0};

ColorRGBA8 g_NNPaletteCyan = {0x87, 0xC3, 0xE0, 0xFF};
ColorRGBA8 g_NNPaletteGreen = {0x3B, 0xBF, 0x1D, 0xFF};
ColorRGBA8 g_NNPaletteRed = {0xBF, 0x1D, 0x1D, 0xFF};
ColorRGBA8 g_NNPaletteAmber = {0xF5, 0xEA, 0x52, 0xFF};
ColorRGBA8 g_NNPalettePurple = {0x88, 0x00, 0xC2, 0xFF};
ColorRGBA8 g_NNPaletteBlue = {0x48, 0x48, 0xE0, 0xFF};
ColorRGBA8 g_NNPaletteGrey = {0x80, 0x80, 0x80, 0xFF};
ColorRGBA8 g_NNPalettePaleGreen = {0xA8, 0xFB, 0xC5, 0xFF};
ColorRGBA8 g_NNPalettePink = {0xFF, 0x7E, 0xFD, 0xFF};
ColorRGBA8 g_NNPaletteWhite = {0xFF, 0xFF, 0xFF, 0xFF};
ColorRGBA8 g_NNPaletteViolet = {0xCE, 0x5A, 0xFF, 0xFF};

// Helpers local to this file.
namespace
{
    const DecompExtended::Key PALETTE_KEYS[] = {
        DecompExtended::Colour("Interface", "hud_colour", &g_HUDChromeColorRGBA,
                             DecompExtended::Rgba(135, 195, 224, 192), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of the HUD frames, the steering arrows, the target view "
                             "tint and the tooltip and rollover borders."),
        DecompExtended::Colour("Interface", "main_colour", &g_NNPaletteCyan,
                             DecompExtended::Rgba(135, 195, 224, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Main colour of the NeuroNet interface: idle buttons and texts, and "
                             "one end of the hover pulse."),
        DecompExtended::Colour("Interface", "highlight_colour", &g_NNPaletteAmber,
                             DecompExtended::Rgba(245, 234, 82, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Highlight colour of the NeuroNet interface: selected entries, "
                             "highlighted texts and the other end of the hover pulse."),
        DecompExtended::Colour("Interface", "disabled_colour", &g_NNPaletteGrey,
                             DecompExtended::Rgba(128, 128, 128, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of inactive buttons and texts of the NeuroNet interface."),
    };

    DecompExtended::Registration s_PaletteKeysRegistration(PALETTE_KEYS);

    float const PULSE_PERIOD_SECONDS = 0.3f;

    // Each completed period reverses the direction.
    float s_PulsePhase = 0.0f;
    unsigned char s_PulseDir = 0;
    // Zero until the first NNUIPulseBlend() call stores B9,B9,B9,FF.
    bool s_PulseMidInited = false;
    ColorRGBA8 s_PulseMid = {0, 0, 0, 0};

    // At t = 0 the second colour wins. Truncate the signed delta before adding it.
    unsigned char BlendByte(unsigned char from, unsigned char to, float t)
    {
        // The x87 product is exact; double keeps it exact too.
        int const diff = (int)from - (int)to;
        int const delta = (int)((double)diff * (double)t);
        return (unsigned char)(to + delta);
    }

    ColorRGBA8 BlendColor(ColorRGBA8 from, ColorRGBA8 to, float t)
    {
        return {BlendByte(from.r, to.r, t), BlendByte(from.g, to.g, t), BlendByte(from.b, to.b, t),
                BlendByte(from.a, to.a, t)};
    }

    // The grey's level of one channel: the channel moved half way towards the amber's.
    int MidpointByte(unsigned char baseByte, unsigned char hotByte)
    {
        int const half = (int)((double)((int)hotByte - (int)baseByte) * -0.5);
        return (unsigned char)((int)baseByte - half);
    }
} // namespace

// Start the forward pulse halfway through its cycle when hover or focus changes.
// Retail: 0x0059d580
void NNUIPulseReset()
{
    s_PulseDir = 0;
    s_PulsePhase = (float)((double)PULSE_PERIOD_SECONDS * (double)0.5f);
}

void NNUIPulseAdvance(double deltaSeconds)
{
    // The start of the per-frame window update. The sum is compared against 0.3f before it is
    // rounded; the wrap loop keeps the unrounded value, flips the direction once per wrap and
    // stores once at the end. "<= or unordered" leaves the loop.
    double phase = (double)s_PulsePhase + deltaSeconds;
    s_PulsePhase = (float)phase;
    if (!(phase > (double)PULSE_PERIOD_SECONDS))
        return;
    unsigned char dir = s_PulseDir;
    do
    {
        phase -= (double)PULSE_PERIOD_SECONDS;
        dir = (dir == 0) ? 1 : 0;
    } while (phase > (double)PULSE_PERIOD_SECONDS);
    s_PulsePhase = (float)phase;
    s_PulseDir = dir;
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
unsigned char NNUIPulseDirection()
{
    return s_PulseDir;
}

// Blend between the idle and highlight colours through a fixed opaque grey midpoint.
// Retail: 0x00561da0
void NNUIPulseBlend(ColorRGBA8* outColour)
{
    if (!s_PulseMidInited)
    {
        // The local static's atexit registration is not ported.
        s_PulseMidInited = true;
        s_PulseMid = {0xB9, 0xB9, 0xB9, 0xFF};
    }

    float const norm = s_PulsePhase / PULSE_PERIOD_SECONDS;
    ColorRGBA8 from = {0, 0, 0, 0};
    ColorRGBA8 to = {0, 0, 0, 0};
    float t = 0.0f;

    if (s_PulseDir == 0)
    {
        if (norm < 0.5f)
        {
            from = s_PulseMid;
            to = g_NNPaletteCyan;
            t = norm + norm;
        }
        else
        {
            from = g_NNPaletteAmber;
            to = s_PulseMid;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }
    else
    {
        if (norm < 0.5f)
        {
            from = s_PulseMid;
            to = g_NNPaletteAmber;
            t = norm + norm;
        }
        else
        {
            from = g_NNPaletteCyan;
            to = s_PulseMid;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }

    *outColour = BlendColor(from, to, t);
}

// Derive the grey midpoint from the caller colour and the highlight colour, forcing its alpha to
// 255.
// Retail: 0x00561f20
void NNUIPulseBlendFrom(ColorRGBA8* outColour, ColorRGBA8 baseColour)
{
    float const norm = s_PulsePhase / PULSE_PERIOD_SECONDS;
    unsigned char const dir = s_PulseDir;

    // Per channel, byte arithmetic with a double -0.5; dim is the grey of their mean at full
    // alpha.
    int const midSum = MidpointByte(baseColour.r, g_NNPaletteAmber.r) +
                       MidpointByte(baseColour.g, g_NNPaletteAmber.g) +
                       MidpointByte(baseColour.b, g_NNPaletteAmber.b);
    unsigned char const grey = (unsigned char)(midSum / 3);
    ColorRGBA8 const dim = {grey, grey, grey, 0xFF};

    ColorRGBA8 from = {0, 0, 0, 0};
    ColorRGBA8 to = {0, 0, 0, 0};
    float t = 0.0f;
    if (dir == 0)
    {
        if (norm < 0.5f)
        {
            from = dim;
            to = baseColour;
            t = norm + norm;
        }
        else
        {
            from = g_NNPaletteAmber;
            to = dim;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }
    else
    {
        if (norm < 0.5f)
        {
            from = dim;
            to = g_NNPaletteAmber;
            t = norm + norm;
        }
        else
        {
            from = baseColour;
            to = dim;
            t = (norm - 0.5f) + (norm - 0.5f);
        }
    }

    *outColour = BlendColor(from, to, t);
}

// Use red and green at the hostile and friendly thresholds. Both neutral ranges use white.
// Retail: 0x0045a650
void NNReputationColor(ColorRGBA8* outColour, float attitude)
{
    // An unordered (NaN) attitude ends up white.
    if (attitude <= -0.6f)
    {
        *outColour = g_NNPaletteRed;
        return;
    }
    if (attitude <= -0.2f)
    {
        *outColour = g_NNPaletteWhite;
        return;
    }
    if (attitude >= 0.6f)
    {
        *outColour = g_NNPaletteGreen;
        return;
    }
    // Both ways white.
    if (attitude >= 0.2f)
    {
        *outColour = g_NNPaletteWhite;
        return;
    }
    *outColour = g_NNPaletteWhite;
}
