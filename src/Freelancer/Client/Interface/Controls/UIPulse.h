// The NeuroNet UI pulse and palette: the pulsing colour that hovered and focused controls blend
// (an idle cyan to a pulse amber), its phase helpers, the reputation colours and the table of
// fixed UI colours.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/ColorRGBA8.h"

// The pulse is a phase in seconds and a direction flag. The phase wraps every 0.3 s and each
// wrap flips the direction. The blend runs between the idle cyan (87,C3,E0,FF), a mid grey
// (B9,B9,B9,FF) and the pulse amber (F5,EA,52,FF).

// Resets the pulse when a control gains hover or focus: direction false, phase 0.3 * 0.5 = 0.15 s.
void NNUIPulseReset();

// Advances the pulse phase by the frame delta.
void NNUIPulseAdvance(double deltaSeconds);

// Writes the blended colour into *outColour.
void NNUIPulseBlend(ColorRGBA8* outColour);

// The same pulse around a given colour: baseColour takes the idle colour's place and a grey
// made from the base/amber midpoint takes the mid grey's place.
void NNUIPulseBlendFrom(ColorRGBA8* outColour, ColorRGBA8 baseColour);

// The palette colour of a reputation attitude: at or below -0.6 red, at or below -0.2 white,
// at or above 0.6 green, otherwise white (two branches, both white).
void NNReputationColor(ColorRGBA8* outColour, float attitude);

// The idle palette colour, g_NNPaletteCyan.
ColorRGBA8 NNUIPulseIdleColor();

// The pulse phase over its period (phase / 0.3).
float NNUIPulsePhaseNorm();

// The pulse direction flag: false from the idle cyan to the amber, true back.
bool NNUIPulseDirection();

// HUD chrome defaults to 87,C3,E0,C0. The hud_colour setting overrides it.
extern ColorRGBA8 g_HUDChromeColorRGBA;

// NeuroNet palette defaults, R,G,B,A. The Interface settings can change cyan, amber and grey.
// The original seeds two more slots that nothing reads; they are not declared.
extern ColorRGBA8 g_NNPaletteCyan;      // 87,C3,E0,FF  idle
extern ColorRGBA8 g_NNPaletteGreen;     // 3B,BF,1D,FF  friendly attitude
extern ColorRGBA8 g_NNPaletteRed;       // BF,1D,1D,FF  hostile attitude
extern ColorRGBA8 g_NNPaletteAmber;     // F5,EA,52,FF  pulse
extern ColorRGBA8 g_NNPalettePurple;    // 88,00,C2,FF
extern ColorRGBA8 g_NNPaletteBlue;      // 48,48,E0,FF
extern ColorRGBA8 g_NNPaletteGrey;      // 80,80,80,FF
extern ColorRGBA8 g_NNPalettePaleGreen; // A8,FB,C5,FF
extern ColorRGBA8 g_NNPalettePink;      // FF,7E,FD,FF
extern ColorRGBA8 g_NNPaletteWhite;     // FF,FF,FF,FF  neutral attitude
extern ColorRGBA8 g_NNPaletteViolet;    // CE,5A,FF,FF
