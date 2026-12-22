// ximage.dll: IBigImage2, a large image drawn as textured tiles, its pixel source and its creation
// descriptor.
//
// Retail: ximage.dll.

#pragma once

#include "DACOM/DACOM.h"

#include <windows.h>
#include <cstddef>

struct IRenderPipeline;
struct RpTextureHandle;

// Where a BigImage can read its pixels from.
struct IBigImageSource : IDAComponent
{
    // The meaning of param4 is not known; BigImage passes 0.
    virtual Genresult DACOM_API CopyPixels(unsigned long format, void* buffer,
                                           unsigned long pitch, int param4) = 0;
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0;
    virtual Genresult DACOM_API GetFormat(unsigned long* format) = 0;
};

// Draws one tile. destXy is left, bottom, right and top, moved by half a pixel; uvQuad has four UV
// pairs. The image owns the texture. The arrays are valid only during the call.
typedef void(__cdecl* BigImageDrawTileFn)(RpTextureHandle* textureHandle, unsigned long packedColor,
                                         float* destXy, float* uvQuad);

// InterfaceName is "BigImage".
struct BigImageDesc : ComponentDesc
{
    IRenderPipeline* Pipeline;
    IBigImageSource* ImageSource; // where the pixels come from, or null
    unsigned long* SrcFormat;     // the texture format to use
    unsigned long* DstFormat;     // the format of Pixels
    const void* Pixels;
    unsigned long Width;
    unsigned long Height;
    unsigned long Pitch;
    BigImageDrawTileFn DrawTile;
};

struct IBigImage2 : IDAComponent
{
    // A null or empty src means the whole image. Returns the number of tile columns, or 0 when
    // there is nothing to draw.
    virtual Genresult DACOM_API Draw(const RECT* src, const RECT* dest) = 0;
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0;
    // Returns alpha * 255.
    virtual Genresult DACOM_API SetAlpha(float alpha) = 0;
    virtual Genresult DACOM_API SetColor(const float* rgb) = 0;              // three floats from 0 to 1
    virtual unsigned long DACOM_API GetTileCount() = 0;
    // The caller gets no reference to the texture. outRect is the size of the whole image.
    virtual Genresult DACOM_API GetTile(int index, RpTextureHandle** outHandle, RECT* outRect) = 0;
    // Replaces the pixels. The size must be that of the image; pitch is in bytes.
    virtual Genresult DACOM_API SetFromBuffer(const void* pixels, unsigned long* format,
                                              unsigned long width, unsigned long height,
                                              unsigned long pitch) = 0; // -2 on bad parameters
};

typedef IBigImage2 CIBigImage;
