// The sizes in bytes of the parts of a Direct3D vertex format (FVF).
//
// Retail: one copy per module.

#pragma once

#include <d3d9types.h>

// Each texture set has two bits, starting at bit 16.
constexpr unsigned long TEXCOORD_SIZE_FIRST_BIT = 16;
constexpr unsigned long TEXCOORD_SIZE_BITS = 2;
constexpr unsigned long TEXCOORD_SIZE_MASK = 0x3;
constexpr int FVF_SHIFT_COUNT_MASK = 0x1F;

// XYZB5 counts as XYZB4. The sizes for XYZB1 to XYZB3 are wrong; the game has no such formats.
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

inline unsigned long FvfColorSize(unsigned long fvf)
{
    unsigned long size = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        size += sizeof(D3DCOLOR);
    if ((fvf & D3DFVF_SPECULAR) != 0)
        size += sizeof(D3DCOLOR);
    return size;
}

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
        default:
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
