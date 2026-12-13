// The NeuroNet UI pulse and palette: the pulsing colour that hovered and focused controls blend
// (an idle cyan to a pulse amber), its phase helpers, the reputation colours and the table of
// fixed UI colours.
//
// Retail: freelancer.exe.

#pragma once

// The pulse is a phase in seconds and a direction flag. The phase wraps every 0.3 s and each
// wrap flips the direction. The blend runs between the idle cyan (bytes 87,C3,E0,FF), a mid
// grey (0xFFB9B9B9) and the pulse amber (bytes F5,EA,52,FF).

// Resets the pulse when a control gains hover or focus: direction 0, phase 0.3 * 0.5 = 0.15 s.
void NNUIPulseReset();

// Advances the pulse phase by the frame delta, which the original passes as a double;
// Win3DUpdateAll is the only caller.
void NNUIPulseAdvance(double deltaSeconds);

// Writes the blended ARGB into *outARGB.
void NNUIPulseBlendARGB(unsigned long* outARGB);

// The same pulse around a caller colour: baseARGB takes the idle colour's place and a grey
// made from the base/amber midpoint takes the mid grey's place. Callers include the scroll
// arrows, list drawing and the HUD.
void NNUIPulseBlendFromARGB(unsigned long* outARGB, unsigned long baseARGB);

// The palette colour of a reputation attitude: at or below -0.6 red, at or below -0.2 white,
// at or above 0.6 green, otherwise white (two branches, both white). Callers include the nav
// map's zone shading.
void NNReputationColorARGB(unsigned long* outARGB, float attitude);

// The idle palette colour, g_NNPaletteCyan.
unsigned long NNUIPulseIdleARGB();

// The pulse phase over its period (phase / 0.3).
float NNUIPulsePhaseNorm();

// The pulse direction flag.
unsigned char NNUIPulseDirection();

// HUD chrome defaults to RGBA bytes 87,C3,E0,C0. The hud_colour setting overrides it.
extern unsigned char g_HUDChromeColorRGBA[4];

// NeuroNet palette defaults. The Interface settings can change cyan, amber and grey. Memory
// bytes are R,G,B,A, so the little-endian value is 0xAABBGGRR, which is how most readers load
// them. The original seeds two more slots that nothing reads; they are not declared.
extern unsigned long g_NNPaletteCyan;      // 87,C3,E0,FF  idle
extern unsigned long g_NNPaletteGreen;     // 3B,BF,1D,FF  friendly attitude
extern unsigned long g_NNPaletteRed;       // BF,1D,1D,FF  hostile attitude
extern unsigned long g_NNPaletteAmber;     // F5,EA,52,FF  pulse
extern unsigned long g_NNPalettePurple;    // 88,00,C2,FF
extern unsigned long g_NNPaletteBlue;      // 48,48,E0,FF
extern unsigned long g_NNPaletteGrey;      // 80,80,80,FF
extern unsigned long g_NNPalettePaleGreen; // A8,FB,C5,FF
extern unsigned long g_NNPalettePink;      // FF,7E,FD,FF
extern unsigned long g_NNPaletteWhite;     // FF,FF,FF,FF  neutral attitude
extern unsigned long g_NNPaletteViolet;    // CE,5A,FF,FF
