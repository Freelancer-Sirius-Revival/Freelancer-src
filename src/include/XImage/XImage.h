// The tiled-image interface of ximage.dll: IBigImage2 (a large image drawn as textured tiles),
// IBigImageSource and the creation descriptor.
//
// Retail: ximage.dll.

#pragma once

#include "DACOM/DACOM.h"

#include <windows.h>
#include <cstddef>

// Tiled image interface and creation descriptor.

struct IRenderPipeline;

// The three operations BigImage uses.
struct IBigImageSource : IDAComponent
{
    // The meaning of param4 is not known; BigImage passes 0.
    virtual Genresult DACOM_API CopyPixels(unsigned long format, void* buffer,
                                           unsigned long pitch, int param4) = 0;
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0;
    virtual Genresult DACOM_API GetFormat(unsigned long* format) = 0;
};

// destXy gives left, bottom, right and top with a half-pixel offset. uvQuad holds four UV pairs.
// The image owns the texture handle. destXy is valid only during the call.
typedef void(__cdecl* BigImageDrawTileFn)(void* textureHandle, unsigned long packedColor,
                                         float* destXy, float* uvQuad);

// Creation descriptor size 0x2C — not the generic 0x14 DACOM descriptor.
// Size must be 0x2C; InterfaceName is "BigImage".
struct BigImageDesc : ComponentDesc
{
    IRenderPipeline* Pipeline;
    IBigImageSource* ImageSource; // optional external image provider
    unsigned long* SrcFormat;     // requested texture format
    unsigned long* DstFormat;     // input pixel format
    const void* Pixels;
    unsigned long Width;
    unsigned long Height;
    unsigned long Pitch;
    BigImageDrawTileFn DrawTile;
};

static_assert(offsetof(BigImageDesc, Pipeline) == 0x08, "BigImage pipeline field");
static_assert(offsetof(BigImageDesc, DrawTile) == 0x28, "BigImage callback field");
static_assert(sizeof(BigImageDesc) == 0x2C, "BigImage descriptor extent");

struct IBigImage2 : IDAComponent
{
    // Never called in the tree.
    virtual Genresult DACOM_API NoOp(void* param1, void* param2) = 0;

    // A null or empty source selects the whole image. Draw visits tiles by column.
    virtual Genresult DACOM_API Draw(const RECT* src, const RECT* dest) = 0;
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0;
    // Store the low byte of alpha times 255. The return value precedes the byte mask.
    virtual Genresult DACOM_API SetAlpha(float alpha) = 0;
    // Pack RGB with the high byte set to 0xff, so Draw's OR with alpha leaves it opaque.
    virtual Genresult DACOM_API SetColor(const float* rgb) = 0;              // three floats
    virtual unsigned long DACOM_API GetTileCount() = 0;
    // Return a borrowed texture handle and the bounds of the whole image.
    virtual Genresult DACOM_API GetTile(int index, void** outHandle, RECT* outRect) = 0;
    // Replace pixels in the existing tiles. Dimensions must match and pitch counts bytes per row.
    virtual Genresult DACOM_API SetFromBuffer(const void* pixels, unsigned long* format,
                                              unsigned long width, unsigned long height,
                                              unsigned long pitch) = 0; // -2 on bad parameters
    // Never called in the tree.
    virtual Genresult DACOM_API ReturnMinusSeven(void* param1) = 0;
};

typedef IBigImage2 CIBigImage;
