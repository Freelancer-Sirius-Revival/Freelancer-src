// The screen-quad batcher: collects 2D quads per material key and flushes them to the render
// pipeline in batches.
//
// A std::map holds one batch container per material-list key, each with free, live and current
// node lists (nodes are pooled); a flush recycles the live nodes of the one container it is
// asked for. The flush locks vertex memory through IVertexBufferManager (an FVF pool, never a
// vertex buffer created mid-scene) and the index buffer as a scratch lock. The clip rectangle
// and scales come from the camera; the 3D math engine is used lazily for TransformXform.
//
// Retail: freelancer.exe, the screen-quad functions.

#pragma once

#include "Shading/Shading.h"

struct IRenderPipeline;
struct CSpaceCamera;

// One axis-aligned screen quad: its corners, depth, UV rect and colour.
struct ScreenQuadRecord
{
    float x0;
    float y0;
    float x1;
    float y1;
    float z;   // 1 - scale * near; the HUD bars use 1.0
    float rhw;
    float u0;
    float v0;
    float u1;
    float v1;
    // Packed ARGB, kept as a raw dword. Not a float: in an x87 build a float passed by value is
    // loaded and stored through the FPU, which quiets a signalling NaN, and an opaque colour
    // with R in 0x80..0xBF is one, so its R would gain 0x40.
    unsigned ColorBits;
};

// Sets a pipeline render state for a scope: the constructor saves the old value and sets the
// new one, the destructor writes the saved value back.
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

// ScreenQuadClip1D's answers.
const int SCREEN_QUAD_CLIP_REJECTED = 0;
const int SCREEN_QUAD_CLIP_UNCHANGED = 1;
const int SCREEN_QUAD_CLIP_CLIPPED = -1;

// Interpolate the paired attribute as each edge is clipped. Return SCREEN_QUAD_CLIP_REJECTED
// for rejection, SCREEN_QUAD_CLIP_UNCHANGED for an unchanged interval or
// SCREEN_QUAD_CLIP_CLIPPED for a clipped interval.
int ScreenQuadClip1D(float* edge0, float* edge1, float* attr0, float* attr1, float lo, float hi,
                     float span);

// Sets the material-list key. On a change only the active container pointer is nulled; the
// previous key's container stays in the map with its queued nodes.
void ScreenQuadSetMaterialKey(unsigned long key);

// Clear the whole container map (every node destroyed) and restore the default key, nulling
// the active container pointer only when the key changes.
void ScreenQuadResetDrawBatchCache();

// The default texture frame {no texture, u0 0, v0 0, u1 1.0f, v1 1.0f}, never written: a new
// container's key and the frame the core bars and the IME background hand to
// ScreenQuadBeginBatchFrame.
extern TextureFrame const SCREEN_QUAD_DEFAULT_FRAME;

// Return 0 if the flare fails the near-plane test or both horizontal radii fall below
// one pixel. Otherwise try the bulb and glow in order, then return 1. Each quad needs
// a radius above one pixel and a converted RGB sum above one. Colours are RGB in 0..1.
struct ICamera;
struct ColorRGB;
class Vector;
unsigned char ScreenQuadEnqueueFlare(ICamera* cam, Vector const* position, ColorRGB const* bulbColor,
                                     ColorRGB const* glowColor, float bulbSize, float glowSize);

// Screen-quad batch blend mode.
enum ScreenQuadBlend : int
{
    SCREEN_QUAD_BLEND_OPAQUE = 0,
    SCREEN_QUAD_BLEND_ONE_ONE = 1,
    SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA = 2,
};

// The texture frame (as ITextureLibrary2::GetTextureFrame fills it) copied into the
// container's key; the current node kept when its texture matches, otherwise with find the
// first live node that matches, otherwise a new node appended to the live list with the
// texture, blend mode and empty buffers. The records go in through ScreenQuadAppendRecord.
void ScreenQuadBeginBatchFrame(TextureFrame const* frame, ScreenQuadBlend blendMode, bool find);

// The record append after ScreenQuadBeginBatchFrame: past the capacity a new block of
// count + 1 + 0x20 records, into the container's current node.
void ScreenQuadAppendRecord(ScreenQuadRecord const& record);

// One icon square of size (world units) around position through cam
// (ScreenQuadProjectObjectExtent), in the current node with the container's UV rect: with
// |angle| <= 1e-5 an axis-aligned record clipped to the viewport (ScreenQuadClip1D on both
// axes), otherwise four rotated vertices, dropped whole when any falls outside the viewport.
// argb is a D3DCOLOR. The sixth argument is never read.
void ScreenQuadEnqueueIcon(ICamera* cam, Vector const* position, unsigned long argb, float size,
                           float angle, int param6);

// position through the camera's view transform (TransformXform of the lazily acquired math
// engine); culled (0) unless it lies in front of the near plane. outInvDepth = -1 / z; the half
// extents are size * near * x-/y-scale-over-near * invDepth / 2 (the vertical one made
// positive), culled again when the horizontal one is below 1; the centre is the viewport's
// plus the scaled camera-space x / y.
unsigned char ScreenQuadProjectObjectExtent(ICamera* cam, Vector const* position, float size,
                                            float* outScreenX, float* outScreenY,
                                            float* outHalfW, float* outHalfH,
                                            float* outInvDepth);

// The "current list" key, -1. ScreenQuadFlush compares its key argument against it;
// ScreenQuadDrawBigImageTile and draws whose own key is -1 end up on the list of the current
// material key.
extern unsigned long g_ScreenQuadCurrentListKey;

// Render states forced for 2D screen quads (three saved-and-restored states, then fixed render
// and texture stage states), then the nodes of ONE container drawn and moved to its free list:
// the current container (created on demand) when key is g_ScreenQuadCurrentListKey, otherwise
// the map entry for key when there is one. Then the material key goes back to the default.
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key);

// 1, never written: ScreenQuadDrawBigImageTile forces point filtering when set.
extern unsigned char g_BigImageTilePointFilter;

// The BigImageDrawTileFn callback the exe hands to ximage's BigImage (BigImageDesc::DrawTile,
// XImage.h): projection pushed and made 2D, the 2D screen-quad render states (five
// saved-and-restored, stage 0 filters saved and forced to point while
// g_BigImageTilePointFilter is set), the tile queued on the "image" material list
// (SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA) with the frame {textureHandle, uvQuad[0], uvQuad[7],
// uvQuad[6], uvQuad[1]}, clipped to the surface, and when anything is left flushed at once
// through ScreenQuadFlush. Nothing is null-checked.
void __cdecl ScreenQuadDrawBigImageTile(RpTextureHandle* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad);
