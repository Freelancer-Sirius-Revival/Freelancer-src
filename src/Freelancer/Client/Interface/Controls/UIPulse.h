// The pulsing colour of controls under the mouse, the palette of the NeuroNet and the colours of
// the reputation.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/ColorRGBA8.h"

// The colour goes from the idle colour to amber in 0.3 s and back in 0.3 s.

// Starts in the middle between the two colours, going to amber.
void NNUIPulseReset();

// Once per frame.
void NNUIPulseAdvance(double deltaSeconds);

void NNUIPulseBlend(ColorRGBA8* outColour);

// The same with baseColour as the idle colour.
void NNUIPulseBlendFrom(ColorRGBA8* outColour, ColorRGBA8 baseColour);

// Red up to -0.6, green from 0.6, white between.
void NNReputationColor(ColorRGBA8* outColour, float attitude);

ColorRGBA8 NNUIPulseIdleColor();

// 0..1 within the current direction.
float NNUIPulsePhaseNorm();

// True on the way back to the idle colour.
bool NNUIPulseDirection();

// Can be set with hud_colour.
extern ColorRGBA8 g_HUDChromeColorRGBA;

// The [Interface] settings can change cyan, amber and grey.
extern ColorRGBA8 g_NNPaletteCyan;              // idle
extern ColorRGBA8 const NN_PALETTE_GREEN;       // friendly
extern ColorRGBA8 const NN_PALETTE_RED;         // hostile
extern ColorRGBA8 g_NNPaletteAmber;             // pulse
extern ColorRGBA8 const NN_PALETTE_PURPLE;
extern ColorRGBA8 const NN_PALETTE_BLUE;
extern ColorRGBA8 g_NNPaletteGrey;              // inactive
extern ColorRGBA8 const NN_PALETTE_PALE_GREEN;
extern ColorRGBA8 const NN_PALETTE_PINK;
extern ColorRGBA8 const NN_PALETTE_WHITE;       // neutral
extern ColorRGBA8 const NN_PALETTE_VIOLET;
