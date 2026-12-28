// A colour as four bytes in memory. Read as one 32-bit value it is 0xAABBGGRR, while a D3DCOLOR is
// 0xAARRGGBB.
//
// Decomp-only: no retail counterpart.

#pragma once

struct ColorRGBA8
{
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
};

// 0xAABBGGRR
inline unsigned long PackRGBA(ColorRGBA8 colour)
{
    return (unsigned long)colour.r | ((unsigned long)colour.g << 8) |
           ((unsigned long)colour.b << 16) | ((unsigned long)colour.a << 24);
}

// value is 0xAABBGGRR.
inline ColorRGBA8 UnpackRGBA(unsigned long value)
{
    return {(unsigned char)value, (unsigned char)(value >> 8), (unsigned char)(value >> 16),
            (unsigned char)(value >> 24)};
}
