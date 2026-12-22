// Collects 2D quads and draws them in batches. The quads are kept in one list per material key, and
// in the list in one batch per texture. ScreenQuadFlush draws one list.
//
// Retail: freelancer.exe, the screen-quad functions.

#pragma once

#include "Shading/Shading.h"

struct IRenderPipeline;
struct CSpaceCamera;

// Positions in pixels.
struct ScreenQuadRecord
{
    float x0;
    float y0;
    float x1;
    float y1;
    float z;
    float rhw;
    float u0;
    float v0;
    float u1;
    float v1;
    // Packed ARGB. Not a float, because loading some of these bit patterns as a float changes them.
    unsigned ColorBits;
};

// Sets a render state and restores the previous value at the end of the scope.
struct ScreenQuadRenderStateSaver
{
    IRenderPipeline* Pipe;
    int State;
    int Saved;

    ScreenQuadRenderStateSaver(IRenderPipeline* pipe, int state, int value);
    ~ScreenQuadRenderStateSaver();

    ScreenQuadRenderStateSaver(ScreenQuadRenderStateSaver const&) = delete;
    ScreenQuadRenderStateSaver& operator=(ScreenQuadRenderStateSaver const&) = delete;
};

// Results of ScreenQuadClip1D.
const int SCREEN_QUAD_CLIP_REJECTED = 0;
const int SCREEN_QUAD_CLIP_UNCHANGED = 1;
const int SCREEN_QUAD_CLIP_CLIPPED = -1;

// Clips the interval edge0..edge1 to lo..hi and moves the texture coordinates attr0 and attr1 with
// it. span is the length before clipping.
int ScreenQuadClip1D(float* edge0, float* edge1, float* attr0, float* attr1, float lo, float hi,
                     float span);

// Selects the list that new quads go to. The queued quads of the other lists stay.
void ScreenQuadSetMaterialKey(unsigned long key);

// Drops all queued quads.
void ScreenQuadResetDrawBatchCache();

// No texture and the UV rectangle 0, 0, 1, 1.
extern TextureFrame const SCREEN_QUAD_DEFAULT_FRAME;

// Queues the bulb and the glow of a flare, each only when its radius is above one pixel and its
// colour is not black. Returns false when the flare is behind the near plane or both radii are
// below one pixel. Colours are RGB in 0..1.
struct ICamera;
struct ColorRGB;
class Vector;
bool ScreenQuadEnqueueFlare(ICamera* cam, Vector const* position, ColorRGB const* bulbColor,
                            ColorRGB const* glowColor, float bulbSize, float glowSize);

enum ScreenQuadBlend : int
{
    SCREEN_QUAD_BLEND_OPAQUE = 0,
    SCREEN_QUAD_BLEND_ONE_ONE = 1,
    SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA = 2,
};

// Makes the batch of the frame's texture current for ScreenQuadAppendRecord. With find an earlier
// batch of that texture is used again and keeps its blend mode.
void ScreenQuadBeginBatchFrame(TextureFrame const* frame, ScreenQuadBlend blendMode, bool find);

void ScreenQuadAppendRecord(ScreenQuadRecord const& record);

// size in world units, angle in radians, argb a D3DCOLOR. An icon without rotation is clipped to
// the viewport; a rotated one is drawn only when it is completely inside.
void ScreenQuadEnqueueIcon(ICamera* cam, Vector const* position, unsigned long argb, float size,
                           float angle);

// The position and half size in pixels of a square of size world units that faces the camera.
// outInvDepth is 1 / distance. Returns false when it is behind the near plane or its half width is
// below one pixel.
bool ScreenQuadProjectObjectExtent(ICamera* cam, Vector const* position, float size,
                                   float* outScreenX, float* outScreenY,
                                   float* outHalfW, float* outHalfH,
                                   float* outInvDepth);

// The key that stands for the current list in ScreenQuadFlush.
extern unsigned long g_ScreenQuadCurrentListKey;

// Draws and empties the list of key, then selects the default list. Other lists stay queued.
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key);

// Draws the tiles without filtering.
extern bool g_BigImageTilePointFilter;

// Draws one tile of a BigImage (BigImageDesc::DrawTile, XImage.h) at once, clipped to the surface.
// destXy: left, top, right, bottom. uvQuad: u and v of four corners; the first is at
// the left bottom, the last at the right top.
void __cdecl ScreenQuadDrawBigImageTile(RpTextureHandle* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad);
