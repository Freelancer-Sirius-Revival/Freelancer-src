// The byte sizes of the parts of a Direct3D flexible vertex format (FVF) and the vertex stride
// they add up to.
//
// RP9 keeps its own as CDirectX9::FvfStride.
//
// Retail: one copy per module.

#pragma once

#include <d3d9types.h>

// The two-bit texture coordinate sizes start at bit 16. Shift counts wrap at 32.
constexpr unsigned long TEXCOORD_SIZE_FIRST_BIT = 16;
constexpr unsigned long TEXCOORD_SIZE_BITS = 2;
constexpr unsigned long TEXCOORD_SIZE_MASK = 0x3;
constexpr int FVF_SHIFT_COUNT_MASK = 0x1F;

// Seven floats for XYZB4 (and XYZB5), four for XYZRHW, three for XYZ, else 0. The XYZB1..XYZB3
// position types are not told apart.
inline unsigned long FvfPositionSize(unsigned long fvf)
{
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        return 7 * sizeof(float);
    if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        return 4 * sizeof(float);
    if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        return 3 * sizeof(float);
    return 0;
}

inline unsigned long FvfNormalSize(unsigned long fvf)
{
    return (fvf & D3DFVF_NORMAL) != 0 ? 3 * sizeof(float) : 0;
}

// Diffuse and specular, one D3DCOLOR each.
inline unsigned long FvfColorSize(unsigned long fvf)
{
    unsigned long size = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        size += sizeof(D3DCOLOR);
    if ((fvf & D3DFVF_SPECULAR) != 0)
        size += sizeof(D3DCOLOR);
    return size;
}

// The texture-coordinate sets (count in bits 8..11), each of the size its two-bit code at bit
// 16 + 2 * set gives: two, three, four or one float.
inline unsigned long FvfTexSize(unsigned long fvf)
{
    unsigned long size = 0;
    unsigned long remaining = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    unsigned long shift = TEXCOORD_SIZE_FIRST_BIT;
    while (remaining != 0)
    {
        switch ((fvf >> (shift & FVF_SHIFT_COUNT_MASK)) & TEXCOORD_SIZE_MASK)
        {
        case D3DFVF_TEXTUREFORMAT2:
            size += 2 * sizeof(float);
            break;
        case D3DFVF_TEXTUREFORMAT3:
            size += 3 * sizeof(float);
            break;
        case D3DFVF_TEXTUREFORMAT4:
            size += 4 * sizeof(float);
            break;
        default: // D3DFVF_TEXTUREFORMAT1
            size += sizeof(float);
            break;
        }
        shift += TEXCOORD_SIZE_BITS;
        remaining -= 1;
    }
    return size;
}

inline unsigned long FvfStride(unsigned long fvf)
{
    return FvfPositionSize(fvf) + FvfNormalSize(fvf) + FvfColorSize(fvf) + FvfTexSize(fvf);
}
