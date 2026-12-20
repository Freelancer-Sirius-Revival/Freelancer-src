// ColorRGBA8: a colour as four bytes, red, green, blue and alpha, in that order in memory.
//
// The NeuroNet palette, the UI pulse, the window controls and the Win3D tint calls hold colours
// this way. Loaded from memory as one 32-bit value the colour reads 0xAABBGGRR; PackRGBA and
// UnpackRGBA convert for the receivers that take that value. A D3DCOLOR (0xAARRGGBB) has red
// and blue the other way round.
//
// Exists only in the decomp.

#pragma once

struct ColorRGBA8
{
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
};

// The colour as the 32-bit value 0xAABBGGRR (red in the low byte).
inline unsigned long PackRGBA(ColorRGBA8 colour)
{
    return (unsigned long)colour.r | ((unsigned long)colour.g << 8) |
           ((unsigned long)colour.b << 16) | ((unsigned long)colour.a << 24);
}

// The colour of a 32-bit value 0xAABBGGRR (red in the low byte).
inline ColorRGBA8 UnpackRGBA(unsigned long value)
{
    return {(unsigned char)value, (unsigned char)(value >> 8), (unsigned char)(value >> 16),
            (unsigned char)(value >> 24)};
}
