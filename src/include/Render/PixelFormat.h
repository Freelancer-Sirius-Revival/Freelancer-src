// The pixel formats of the engine, their D3DFORMAT codes and their channels.
//
// Retail: the RenderPipeline utility library's RPUL\Pixel.cpp, compiled into each module.

#pragma once

#include "SDK/D3D8Min.h"

#include <cstdlib>

enum TextureFormatIndex
{
    TEXTURE_FORMAT_UNKNOWN = 0,
    TEXTURE_FORMAT_P8 = 1,
    TEXTURE_FORMAT_R8G8B8 = 2,
    TEXTURE_FORMAT_R5G6B5 = 3,
    TEXTURE_FORMAT_X1R5G5B5 = 4,
    TEXTURE_FORMAT_A4R4G4B4 = 5,
    TEXTURE_FORMAT_A1R5G5B5 = 6,
    TEXTURE_FORMAT_A8R8G8B8 = 7,
    TEXTURE_FORMAT_X8R8G8B8 = 8,
    TEXTURE_FORMAT_DXT1 = 10,
    TEXTURE_FORMAT_DXT2 = 11,
    TEXTURE_FORMAT_DXT3 = 12,
    TEXTURE_FORMAT_DXT4 = 13,
    TEXTURE_FORMAT_DXT5 = 14,
};

struct PixelFormatChannel
{
    unsigned long Bits;
    unsigned long Mask;
    unsigned long Shift;
    unsigned long Loss;
};

struct PixelFormatDesc
{
    unsigned long ID;
    unsigned long Bpp;
    PixelFormatChannel Red;
    PixelFormatChannel Green;
    PixelFormatChannel Blue;
    PixelFormatChannel Alpha;
    unsigned long AlphaPresent;
};

// Indexed by TextureFormatIndex.
inline unsigned long g_PixelFormatD3D[] = {
    D3DFMT_UNKNOWN, D3DFMT_P8, D3DFMT_R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5,
    D3DFMT_A4R4G4B4, D3DFMT_A1R5G5B5, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_UNKNOWN,
    D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5,
    MAKEFOURCC('D', 'A', 'O', 'P'), MAKEFOURCC('D', 'A', 'O', 'T'),
    MAKEFOURCC('D', 'A', 'A', 'A'), MAKEFOURCC('D', 'A', 'A', 'L'),
    MAKEFOURCC('D', 'A', 'A', '1'), MAKEFOURCC('D', 'A', 'A', '4'),
    MAKEFOURCC('D', 'A', 'A', '8')};

inline PixelFormatDesc g_PixelFormatDescs[15] = {
    {TEXTURE_FORMAT_UNKNOWN, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
    {TEXTURE_FORMAT_P8, 8, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
    {TEXTURE_FORMAT_R8G8B8, 0x18, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0}, {0, 0, 0, 0}, 0},
    {TEXTURE_FORMAT_R5G6B5, 0x10, {5, 0xf800, 0xb, 3}, {6, 0x7e0, 5, 2}, {5, 0x1f, 0, 3}, {0, 0, 0, 0}, 0},
    {TEXTURE_FORMAT_X1R5G5B5, 0x10, {5, 0x7c00, 0xa, 3}, {5, 0x3e0, 5, 3}, {5, 0x1f, 0, 3}, {0, 0, 0, 0}, 0},
    {TEXTURE_FORMAT_A4R4G4B4, 0x10, {4, 0xf00, 8, 4}, {4, 0xf0, 4, 4}, {4, 0xf, 0, 4}, {4, 0xf000, 0xc, 4}, 1},
    {TEXTURE_FORMAT_A1R5G5B5, 0x10, {5, 0x7c00, 0xa, 3}, {5, 0x3e0, 5, 3}, {5, 0x1f, 0, 3}, {1, 0x8000, 0xf, 7}, 1},
    {TEXTURE_FORMAT_A8R8G8B8, 0x20, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0},
     {8, 0xff000000, 0x18, 0}, 1},
    {TEXTURE_FORMAT_X8R8G8B8, 0x20, {8, 0xff0000, 0x10, 0}, {8, 0xff00, 8, 0}, {8, 0xff, 0, 0}, {0, 0, 0, 0}, 0},
    {9, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 0},
    {TEXTURE_FORMAT_DXT1, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {1, 0, 0, 0}, 1},
    {TEXTURE_FORMAT_DXT2, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
    {TEXTURE_FORMAT_DXT3, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
    {TEXTURE_FORMAT_DXT4, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1},
    {TEXTURE_FORMAT_DXT5, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, 1}};

inline unsigned long* PixelFormatGetD3DFormats()
{
    return g_PixelFormatD3D;
}

// 0 when there is none.
inline int PixelFormatFromD3D(unsigned long d3dFormat)
{
    const unsigned long* const formats = PixelFormatGetD3DFormats();
    for (int index = 0; index < (int)_countof(g_PixelFormatD3D); ++index)
    {
        if (formats[index] == d3dFormat)
            return index;
    }
    return TEXTURE_FORMAT_UNKNOWN;
}

// An id above the last descriptor gives the first one. id must not be negative.
inline PixelFormatDesc* PixelFormatGetDesc(int id)
{
    if (id > TEXTURE_FORMAT_DXT5)
        return &g_PixelFormatDescs[TEXTURE_FORMAT_UNKNOWN];
    return &g_PixelFormatDescs[id];
}

// Searches the uncompressed formats. *outID receives 0 when none matches. The blue width is
// compared with the red one; they are the same in every format.
inline bool PixelFormatFind(unsigned long* outID, unsigned long bpp, unsigned long redBits,
                            unsigned long greenBits, unsigned long blueBits, unsigned long alphaBits)
{
    const PixelFormatDesc* desc = PixelFormatGetDesc(TEXTURE_FORMAT_UNKNOWN);
    for (int index = 0; index <= TEXTURE_FORMAT_X8R8G8B8; ++index, ++desc)
    {
        if (desc->Bpp != bpp)
            continue;
        const unsigned long hasAlpha = (unsigned char)desc->AlphaPresent;
        if ((alphaBits != 0 ? 1u : 0u) != hasAlpha)
            continue;
        if (desc->Red.Bits != redBits)
            continue;
        if (desc->Green.Bits != greenBits)
            continue;
        if (desc->Red.Bits != blueBits)
            continue;
        if (desc->Alpha.Bits != alphaBits)
            continue;
        *outID = desc->ID;
        return true;
    }
    *outID = (unsigned long)PixelFormatFromD3D(D3DFMT_UNKNOWN);
    return false;
}
