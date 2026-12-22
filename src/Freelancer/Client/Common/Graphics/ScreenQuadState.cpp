// The 2D screen-quad batcher: records quads per material, flushes them through pooled vertex
// buffers, and draws the big-image tiles and text quads of the interface.
//
// The batching scheme and its state are described in ScreenQuadState.h.
//
// Retail: freelancer.exe, the screen-quad functions.

#include "ScreenQuadState.h"
#include "Decomp/BitCast.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"        // g_RenderSurfaceWidth / g_RenderSurfaceHeight
#include "Render/IRenderPipeline.h"
#include "Space/Cameras/SpaceCamera.h"
#include "OpenGL.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <list>
#include <map>
#include <utility>
#include <vector>
#include <windows.h>

// The default texture frame {no texture, u0 0, v0 0, u1 1, v1 1}, never written; see the
// header.
TextureFrame const SCREEN_QUAD_DEFAULT_FRAME = {nullptr, 0.0f, 0.0f, 1.0f, 1.0f};

// Types and helpers local to this file.
namespace
{
    const unsigned SCREEN_QUAD_FVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;

    // The index-buffer handle LockIB, UnlockIB and SelectIB take for the scratch buffer.
    const intptr_t SCRATCH_INDEX_BUFFER = -1;

    // The ambient colour the flushes set while they draw: white.
    const int AMBIENT_WHITE = -1;

    // The scale from a [0, 1] colour channel to a byte.
    const float COLOUR_BYTE_SCALE = 255.0f;

    // Alpha 0xff in a packed A8R8G8B8 colour.
    const unsigned OPAQUE_ALPHA = 0xff000000u;

    // The smallest on-screen radius, in pixels, that a flare quad or an icon is drawn at.
    const float MIN_PIXEL_RADIUS = 1.0f;

    // A flare quad is drawn only when its three colour bytes sum above this.
    const unsigned MIN_FLARE_COLOR_SUM = 1;

    // The fraction of its depth a flare is pulled towards the camera.
    const double FLARE_DEPTH_BIAS = 0.001;

    // The smallest icon angle, in radians, drawn rotated.
    const double ICON_MIN_ROTATION = 1.0e-5;

    // The offset an axis-aligned icon edge gets, in pixels.
    const double ICON_PIXEL_OFFSET = 0.5;

    // One SCREEN_QUAD_FVF vertex, as ScreenQuadBatch::Flush writes it.
    struct ScreenQuadGPUVert
    {
        float x;
        float y;
        float z;
        float Rhw;
        unsigned Color;
        unsigned Specular;
        float u;
        float v;
    };

    // The quads queued for one texture: the axis-aligned records and the rotated quads, four
    // vertices each.
    struct ScreenQuadBatch
    {
        std::vector<ScreenQuadRecord> Records;
        std::vector<ScreenQuadGPUVert> RotatedVerts;
        RpTextureHandle* TextureHandle = nullptr;
        ScreenQuadBlend BlendMode = SCREEN_QUAD_BLEND_OPAQUE;

        // Draw the records and the rotated vertices.
        void Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm, IRPIndexBuffer* ib,
                   IRPDraw* draw);
    };

    // The batches of one material-list key.
    struct ScreenQuadBatchContainer
    {
        std::list<ScreenQuadBatch> Live;    // in drawing order
        std::list<ScreenQuadBatch> Free;    // drawn ones, kept with their buffers for reuse
        ScreenQuadBatch* Current = nullptr; // the live batch new quads go to
        TextureFrame MatKey = {};

        // Take frame as the key and make a batch of its texture current (found among the live
        // batches when find is set, else a new one).
        ScreenQuadBatch* BeginBatch(TextureFrame const* frame, ScreenQuadBlend blendMode, bool find);
    };

    // The batch containers by material-list key.
    std::map<unsigned long, ScreenQuadBatchContainer> s_BatchMap;

    // The container of the current material key inside s_BatchMap, or null.
    ScreenQuadBatchContainer* s_ActiveContainer = nullptr;

    // The material-list key ScreenQuadSetMaterialKey sets; a change nulls s_ActiveContainer.
    unsigned long s_MaterialListKey = 0;
    // The default key ScreenQuadResetDrawBatchCache and the end of ScreenQuadFlush restore.
    unsigned long s_MaterialListKeyDefault = 0;

    // The lazily acquired 3DMathEngine.
    CI3DMathEngine* s_ScreenQuadMath = nullptr;


    CI3DMathEngine* AcquireScreenQuadMath()
    {
        return MathEngineCached(s_ScreenQuadMath);
    }

    // Match by texture alone. A batch that is found keeps its blend mode.
    // Retail: 0x004045d0
    ScreenQuadBatch* ScreenQuadBatchContainer::BeginBatch(TextureFrame const* frame,
                                                          ScreenQuadBlend blendMode, bool find)
    {
        MatKey = *frame;
        RpTextureHandle* const texture = MatKey.Handle;
        if (Current != nullptr && Current->TextureHandle != texture)
        {
            Current = nullptr;
            if (find)
            {
                for (ScreenQuadBatch& batch : Live)
                {
                    if (batch.TextureHandle == texture)
                    {
                        Current = &batch;
                        break;
                    }
                }
            }
        }
        if (Current != nullptr)
            return Current;

        // The oldest free batch, or a new one, at the end of the live ones.
        if (Free.empty())
            Live.emplace_back();
        else
            Live.splice(Live.end(), Free, Free.begin());
        Current = &Live.back();
        Current->TextureHandle = texture;
        Current->BlendMode = blendMode;
        Current->Records.clear();
        Current->RotatedVerts.clear();
        return Current;
    }

    // s_ActiveContainer, found or inserted. A new container starts with a batch of the default
    // frame.
    // Retail: 0x00402f40
    ScreenQuadBatchContainer* EnsureBatchContainer()
    {
        if (s_ActiveContainer != nullptr)
            return s_ActiveContainer;

        std::pair<std::map<unsigned long, ScreenQuadBatchContainer>::iterator, bool> const inserted =
            s_BatchMap.try_emplace(s_MaterialListKey);
        s_ActiveContainer = &inserted.first->second;
        if (inserted.second)
            s_ActiveContainer->BeginBatch(&SCREEN_QUAD_DEFAULT_FRAME, SCREEN_QUAD_BLEND_OPAQUE, false);
        return s_ActiveContainer;
    }

    // The container's UV rect. The container always exists when these are read
    // (EnsureBatchContainer never returns null).
    float BatchU0(ScreenQuadBatchContainer* c)
    {
        return c->MatKey.U0;
    }
    float BatchV0(ScreenQuadBatchContainer* c)
    {
        return c->MatKey.V0;
    }
    float BatchU1(ScreenQuadBatchContainer* c)
    {
        return c->MatKey.U1;
    }
    float BatchV1(ScreenQuadBatchContainer* c)
    {
        return c->MatKey.V1;
    }

    // One SCREEN_QUAD_FVF vertex of an axis-aligned record, as Flush writes it: z and rhw from
    // the record, the colour dword copied raw, specular 0.
    void WriteRecordVertex(ScreenQuadGPUVert* out, ScreenQuadRecord const& rec, float x, float y,
                           float u, float v)
    {
        out->x = x;
        out->y = y;
        out->z = rec.z;
        out->Rhw = rec.rhw;
        out->Color = rec.ColorBits;
        out->Specular = 0;
        out->u = u;
        out->v = v;
    }

    // Draw the axis-aligned records first and the rotated vertices last.
    // Retail: 0x004042c0
    void ScreenQuadBatch::Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm,
                                IRPIndexBuffer* ib, IRPDraw* draw)
    {
        pipe->SetTextureStageTexture(0, TextureHandle);

        // Any other blend mode leaves the blend factors alone.
        ScreenQuadBlend const mode = BlendMode;
        if (mode == SCREEN_QUAD_BLEND_ONE_ONE)
        {
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        }
        else if (mode == SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA)
        {
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        }
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, (mode != SCREEN_QUAD_BLEND_OPAQUE) ? 1 : 0);

        unsigned int const vertexCount =
            (unsigned int)(RotatedVerts.size() + Records.size() * 4);
        if (vertexCount != 0)
        {
            VertexMemoryLock lock;
            if (vbm->LockVertexMemory(SCREEN_QUAD_FVF, vertexCount, &lock) >= 0)
            {
                ScreenQuadGPUVert* dst =
                    static_cast<ScreenQuadGPUVert*>(lock.Vertices);
                for (ScreenQuadRecord const& rec : Records)
                {
                    WriteRecordVertex(dst + 0, rec, rec.x0, rec.y0, rec.u0, rec.v0);
                    WriteRecordVertex(dst + 1, rec, rec.x0, rec.y1, rec.u0, rec.v1);
                    WriteRecordVertex(dst + 2, rec, rec.x1, rec.y1, rec.u1, rec.v1);
                    WriteRecordVertex(dst + 3, rec, rec.x1, rec.y0, rec.u1, rec.v0);
                    dst += 4;
                }

                // The rotated vertices follow the records.
                std::copy(RotatedVerts.begin(), RotatedVerts.end(), dst);

                vbm->UnlockVertexMemory(&lock);

                // Six indices per quad from the index buffer's scratch.
                unsigned int const quadCount = vertexCount >> 2;
                unsigned int const indexCount = quadCount * 6;
                void* const scratchIB = reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER);
                unsigned int indexOffset = 0;
                void* indices = nullptr;
                if (ib->LockIB(scratchIB, &indexOffset, &indices, indexCount) >= 0)
                {
                    unsigned short* out = static_cast<unsigned short*>(indices);
                    unsigned int base = 0;
                    for (unsigned int quad = 0; quad < quadCount; ++quad)
                    {
                        out[0] = (unsigned short)base;
                        out[1] = (unsigned short)(base + 1);
                        out[2] = (unsigned short)(base + 2);
                        out[3] = (unsigned short)base;
                        out[4] = (unsigned short)(base + 2);
                        out[5] = (unsigned short)(base + 3);
                        out += 6;
                        base += 4;
                    }

                    ib->UnlockIB(scratchIB);
                    if (ib->SelectIB(scratchIB, (unsigned int)lock.Listing.BaseVertex, 0, 0) >= 0)
                        draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, vertexCount, indexOffset, indexCount);
                }
            }
        }

        // ALPHABLENDENABLE off on every path.
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    }

    // Draw every live batch with the DALib globals (not the caller's pipeline) and set it free.
    void FlushContainer(ScreenQuadBatchContainer* c)
    {
        for (ScreenQuadBatch& batch : c->Live)
        {
            if (!batch.Records.empty() || !batch.RotatedVerts.empty())
                batch.Flush(DALib::g_Pipeline, DALib::g_VertexBuffer, DALib::g_RPIndexBuffer, DALib::g_RPDraw);
        }
        c->Free.splice(c->Free.end(), c->Live);
        c->Current = nullptr;
    }

} // namespace

ScreenQuadRenderStateSaver::ScreenQuadRenderStateSaver(IRenderPipeline* pipe, int state,
                                                         int value)
    : Pipe(pipe), State(state), Saved(0)
{
    Pipe->GetRenderState((D3DRENDERSTATETYPE)State, &Saved);
    Pipe->SetRenderState((D3DRENDERSTATETYPE)State, value);
}

// Retail: 0x00405840
ScreenQuadRenderStateSaver::~ScreenQuadRenderStateSaver()
{
    Pipe->SetRenderState((D3DRENDERSTATETYPE)State, Saved);
}

// Return SCREEN_QUAD_CLIP_REJECTED for rejection, SCREEN_QUAD_CLIP_UNCHANGED for an unchanged
// span and SCREEN_QUAD_CLIP_CLIPPED after clipping either edge.
// Retail: 0x00404670
int ScreenQuadClip1D(float* edge0, float* edge1, float* attr0, float* attr1, float lo, float hi,
                     float span)
{
    // span is divided by as given, without a guard. NaN edges pass both rejection tests.
    if (*edge1 < lo)
        return SCREEN_QUAD_CLIP_REJECTED;
    if ((double)(*edge0) >= (double)hi)
        return SCREEN_QUAD_CLIP_REJECTED;
    int result = SCREEN_QUAD_CLIP_UNCHANGED;
    // The delta stays on the FPU.
    double const deltaLo = (double)lo - (double)(*edge0);
    if (deltaLo > 0.0)
    {
        result = SCREEN_QUAD_CLIP_CLIPPED;
        *edge0 = (float)(deltaLo + (double)(*edge0));
        *attr0 = (float)(
            ((double)(*attr1) - (double)(*attr0)) *
                (deltaLo / (double)span) +
            (double)(*attr0));
    }
    double const deltaHi = (double)hi - (double)(*edge1);
    if (!(deltaHi < 0.0))
        return result;
    // Uses the attr0 written above.
    *edge1 = (float)(deltaHi + (double)(*edge1));
    *attr1 = (float)(
        ((double)(*attr1) - (double)(*attr0)) *
            (deltaHi / (double)span) +
        (double)(*attr1));
    return SCREEN_QUAD_CLIP_CLIPPED;
}

// Retail: 0x00402d30
void ScreenQuadSetMaterialKey(unsigned long key)
{
    // The previous key's container keeps its queued batches in the map until a
    // flush names that key.
    if (s_MaterialListKey != key)
    {
        s_MaterialListKey = key;
        s_ActiveContainer = nullptr;
    }
}

// The active container lived in the cleared map, so it is forgotten whatever the key.
// Retail: 0x00402d50
void ScreenQuadResetDrawBatchCache()
{
    s_BatchMap.clear();
    s_MaterialListKey = s_MaterialListKeyDefault;
    s_ActiveContainer = nullptr;
}

// Helpers local to this file.
namespace
{
    // One of ScreenQuadEnqueueFlare's two quads (bulb, glow): nothing unless the horizontal radius is
    // above 1 (unordered skips) and the three colour bytes sum (unsigned) above 1. The colour
    // is 0xFFrrggbb from the components' low bytes.
    void EnqueueFlareQuad(ScreenQuadBatchContainer* c, int const* rect, float const* color,
                          float radiusX, float radiusY, float screenX, float screenY,
                          float depthA, float invDepth)
    {
        if (!(radiusX > MIN_PIXEL_RADIUS))
            return;
        unsigned int const r = (unsigned int)(
            (int)((double)color[0] * (double)COLOUR_BYTE_SCALE));
        unsigned int const g = (unsigned int)(
            (int)((double)color[1] * (double)COLOUR_BYTE_SCALE));
        unsigned int const b = (unsigned int)(
            (int)((double)color[2] * (double)COLOUR_BYTE_SCALE));
        if (b + g + r <= MIN_FLARE_COLOR_SUM)
            return;
        unsigned int const packed =
            OPAQUE_ALPHA | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff);

        float x0 = (float)((double)screenX - radiusX);
        float x1 = (float)((double)screenX + radiusX);
        float y0 = (float)((double)screenY - radiusY);
        float y1 = (float)((double)screenY + radiusY);
        float u0 = BatchU0(c);
        float v0 = BatchV0(c);
        float u1 = BatchU1(c);
        float v1 = BatchV1(c);
        if (ScreenQuadClip1D(&x0, &x1, &u0, &u1, (float)rect[0],
                             (float)rect[2], radiusX + radiusX) == SCREEN_QUAD_CLIP_REJECTED)
            return;
        if (ScreenQuadClip1D(&y0, &y1, &v0, &v1, (float)rect[1],
                             (float)rect[3], radiusY + radiusY) == SCREEN_QUAD_CLIP_REJECTED)
            return;

        ScreenQuadRecord rec;
        rec.x0 = x0;
        rec.y0 = y0;
        rec.x1 = x1;
        rec.y1 = y1;
        rec.z = depthA;
        rec.rhw = invDepth;
        rec.u0 = u0;
        rec.v0 = v0;
        rec.u1 = u1;
        rec.v1 = v1;
        rec.ColorBits = packed;
        c->Current->Records.push_back(rec);
    }

    // Whether every corner lies in [left, right) x [top, bottom) of the viewport; unordered values
    // pass.
    bool CornersInsideViewport(float const (&cornerX)[4], float const (&cornerY)[4],
                               int const* rect)
    {
        float const left = (float)rect[0];
        for (int index = 0; index < 4; ++index)
        {
            if (cornerX[index] < left)
                return false;
            if ((double)rect[2] <= (double)cornerX[index])
                return false;
            if ((double)rect[1] > (double)cornerY[index])
                return false;
            if ((double)rect[3] <= (double)cornerY[index])
                return false;
        }
        return true;
    }

    // Append four vertices to the rotated quads of a batch and return the first.
    ScreenQuadGPUVert* AppendRotatedQuad(ScreenQuadBatch* batch)
    {
        size_t const count = batch->RotatedVerts.size();
        batch->RotatedVerts.resize(count + 4);
        return &batch->RotatedVerts[count];
    }

    // The states every screen quad is drawn with: unlit vertex colour times the clamped texture
    // of stage 0.
    void SetScreenQuadStates(IRenderPipeline* pipe)
    {
        pipe->SetRenderState(D3DRS_LIGHTING, 0);
        pipe->SetRenderState(D3DRS_SPECULARENABLE, 0);
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
        pipe->SetRenderState(D3DRS_COLORVERTEX, 1);
        pipe->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
        pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        // The stage 0 table.
        pipe->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        pipe->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        pipe->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        pipe->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        pipe->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        pipe->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        // The stage 1 table.
        pipe->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        pipe->SetTextureStageState(1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        pipe->SetTextureStageState(1, D3DTSS_COLORARG2, D3DTA_CURRENT);
        pipe->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
        pipe->SetTextureStageState(1, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        pipe->SetTextureStageState(1, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
        pipe->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    }

    // The vertex colour source and the address modes back to their defaults.
    void ResetScreenQuadStates(IRenderPipeline* pipe)
    {
        pipe->SetRenderState(D3DRS_COLORVERTEX, 0);
        pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
        pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    }
} // namespace

// Success means the flare passed both culls, even if neither quad reaches the batch.
// Retail: 0x004038f0
bool ScreenQuadEnqueueFlare(ICamera* cam, Vector const* position, ColorRGB const* bulbColor,
                            ColorRGB const* glowColor, float bulbSize, float glowSize)
{
    // Draw the axis-aligned records first and the rotated vertices last.
    Transform const* const view = cam->GetViewTransform();
    CI3DMathEngine* const math = AcquireScreenQuadMath();
    Vector camSpace;
    math->TransformXform(camSpace, *view, *position);

    // Depth z - z * FLARE_DEPTH_BIAS, stored as a float; only in front of the near plane
    // (unordered continues).
    float const depth = (float)((double)camSpace.z -
                                           (double)camSpace.z * FLARE_DEPTH_BIAS);
    if ((double)depth - (double)cam->GetZNear() >= 0.0)
        return false;

    // Each screen scale goes through a float temporary.
    float const invDepth = (float)(-1.0 / (double)depth);
    float const xScaleOverNear = (float)cam->GetXScaleOverNear();
    float const scaleX =
        (float)((double)cam->GetZNear() * xScaleOverNear);
    float const yScaleOverNear = (float)cam->GetYScaleOverNear();
    float const scaleY =
        (float)((double)cam->GetZNear() * yScaleOverNear);

    // Horizontal radii keep their sign, vertical ones are made positive.
    double const perDepthX = (double)scaleX * (double)invDepth;
    double const perDepthY = (double)scaleY * (double)invDepth;
    double const bulbRadiusXOnFpu = (double)bulbSize * perDepthX;
    float const bulbRadiusX = (float)bulbRadiusXOnFpu;
    float const bulbRadiusY =
        (float)std::fabs((double)bulbSize * perDepthY);
    float const glowRadiusX = (float)(perDepthX * (double)glowSize);
    float const glowRadiusY =
        (float)std::fabs(perDepthY * (double)glowSize);

    // Culled when both horizontal radii are below MIN_PIXEL_RADIUS (unordered continues). The
    // bulb one is compared unrounded.
    if (bulbRadiusXOnFpu < MIN_PIXEL_RADIUS && (double)glowRadiusX < MIN_PIXEL_RADIUS)
        return false;

    int const* const rect = cam->GetViewport();
    double const halfSpanX = (double)(rect[2] - rect[0]) * (double)0.5f;
    float const screenX = (float)(
        (halfSpanX + (double)camSpace.x * scaleX * invDepth) +
        (double)rect[0]);
    double const halfSpanY = (double)(rect[3] - rect[1]) * (double)0.5f;
    float const screenY = (float)(
        (halfSpanY + (double)camSpace.y * scaleY * invDepth) +
        (double)rect[1]);

    float const depthA = (float)(
        1.0 - (double)cam->GetZNear() * (double)invDepth);

    // EnsureBatchContainer, once for both quads.
    ScreenQuadBatchContainer* const c = EnsureBatchContainer();

    EnqueueFlareQuad(c, rect, &bulbColor->r, bulbRadiusX, bulbRadiusY, screenX, screenY, depthA,
                     invDepth);
    EnqueueFlareQuad(c, rect, &glowColor->r, glowRadiusX, glowRadiusY, screenX, screenY, depthA,
                     invDepth);

    // True on every path past the near and size culls.
    return true;
}

// Retail: 0x00402e30
void ScreenQuadBeginBatchFrame(TextureFrame const* frame, ScreenQuadBlend blendMode, bool find)
{
    EnsureBatchContainer()->BeginBatch(frame, blendMode, find);
}

void ScreenQuadAppendRecord(ScreenQuadRecord const& record)
{
    EnsureBatchContainer()->Current->Records.push_back(record);
}

// Clip axis-aligned icons to the viewport. Rotated icons require all four corners inside.
// Retail: 0x004034a0
void ScreenQuadEnqueueIcon(ICamera* cam, Vector const* position, unsigned long argb, float size,
                           float angle)
{
    float screenX = 0.0f;
    float screenY = 0.0f;
    float halfW = 0.0f;
    float halfH = 0.0f;
    float invDepth = 0.0f;
    if (!ScreenQuadProjectObjectExtent(cam, position, size, &screenX, &screenY, &halfW, &halfH,
                                       &invDepth))
        return;
    ScreenQuadBatchContainer* const c = EnsureBatchContainer();
    int const* const rect = cam->GetViewport();
    float const u0 = BatchU0(c);
    float const v0 = BatchV0(c);
    float const u1 = BatchU1(c);
    float const v1 = BatchV1(c);

    // |angle| above ICON_MIN_ROTATION rotates; NaN does not.
    if (!(std::fabs((double)angle) > ICON_MIN_ROTATION))
    {
        // Each edge + ICON_PIXEL_OFFSET.
        float x0 = static_cast<float>((double)screenX - halfW + ICON_PIXEL_OFFSET);
        float x1 = static_cast<float>((double)screenX + halfW + ICON_PIXEL_OFFSET);
        float y0 = static_cast<float>((double)screenY - halfH + ICON_PIXEL_OFFSET);
        float y1 = static_cast<float>((double)screenY + halfH + ICON_PIXEL_OFFSET);
        float clipU0 = u0;
        float clipV0 = v0;
        float clipU1 = u1;
        float clipV1 = v1;

        if (ScreenQuadClip1D(&x0, &x1, &clipU0, &clipU1, (float)rect[0],
                             (float)rect[2], halfW + halfW) == SCREEN_QUAD_CLIP_REJECTED)
            return;
        if (ScreenQuadClip1D(&y0, &y1, &clipV0, &clipV1, (float)rect[1],
                             (float)rect[3], halfH + halfH) == SCREEN_QUAD_CLIP_REJECTED)
            return;

        float const depthA = static_cast<float>(1.0 - (double)cam->GetZNear() * (double)invDepth);
        ScreenQuadRecord rec;
        rec.x0 = x0;
        rec.y0 = y0;
        rec.x1 = x1;
        rec.y1 = y1;
        rec.z = depthA;
        rec.rhw = invDepth;
        rec.u0 = clipU0;
        rec.v0 = clipV0;
        rec.u1 = clipU1;
        rec.v1 = clipV1;
        rec.ColorBits = argb;
        c->Current->Records.push_back(rec);
        return;
    }

    double const cosValue = std::cos((double)angle);
    double const sinValue = std::sin((double)angle);
    float const cosHalfW = static_cast<float>(cosValue * halfW);
    float const sinHalfW = static_cast<float>((double)halfW * sinValue);
    float const cosHalfH = static_cast<float>(cosValue * halfH);
    float const sinHalfH = static_cast<float>(sinValue * halfH);
    float const depthA = static_cast<float>(1.0 - (double)cam->GetZNear() * (double)invDepth);

    // The corners.
    double const x = (double)screenX;
    double const y = (double)screenY;
    double const xMinusCos = x - cosHalfW;
    double const yMinusSin = y - sinHalfW;
    float cornerX[4];
    float cornerY[4];
    cornerX[0] = static_cast<float>(xMinusCos - sinHalfH);
    cornerY[0] = static_cast<float>(((double)sinHalfW + y) - cosHalfH);
    cornerX[1] = static_cast<float>(xMinusCos + sinHalfH);
    cornerY[1] = static_cast<float>(((double)cosHalfH + sinHalfW) + y);
    cornerX[2] = static_cast<float>(((double)sinHalfH + cosHalfW) + x);
    cornerY[2] = static_cast<float>((double)cosHalfH + yMinusSin);
    cornerX[3] = static_cast<float>(((double)cosHalfW + x) - sinHalfH);
    cornerY[3] = static_cast<float>(yMinusSin - cosHalfH);

    if (!CornersInsideViewport(cornerX, cornerY, rect))
        return;

    ScreenQuadGPUVert* const verts = AppendRotatedQuad(c->Current);
    float const vertU[4] = {u0, u0, u1, u1};
    float const vertV[4] = {v0, v1, v1, v0};
    for (int index = 0; index < 4; ++index)
    {
        ScreenQuadGPUVert& vert = verts[index];
        vert.x = cornerX[index];
        vert.y = cornerY[index];
        vert.z = depthA;
        vert.Rhw = invDepth;
        vert.Color = (unsigned)argb;
        vert.Specular = 0;
        vert.u = vertU[index];
        vert.v = vertV[index];
    }
}

// Starts at -1; never written again.
unsigned long g_ScreenQuadCurrentListKey = 0xffffffff;

// Drain one material list and switch back to the default key, leaving other lists queued.
// Retail: 0x00403ea0
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key)
{
    // Three savers on the caller's pipeline, restored in reverse order at the end.
    ScreenQuadRenderStateSaver const clipping(pipe, D3DRS_CLIPPING, FALSE);
    ScreenQuadRenderStateSaver const ambient(pipe, D3DRS_AMBIENT, AMBIENT_WHITE);
    ScreenQuadRenderStateSaver const culling(pipe, D3DRS_CULLMODE, D3DCULL_NONE);

    SetScreenQuadStates(pipe);

    if (key == g_ScreenQuadCurrentListKey)
    {
        FlushContainer(EnsureBatchContainer());
    }
    else
    {
        // No entry -> nothing drawn.
        std::map<unsigned long, ScreenQuadBatchContainer>::iterator const found = s_BatchMap.find(key);
        if (found != s_BatchMap.end())
            FlushContainer(&found->second);
    }

    ResetScreenQuadStates(pipe);

    // s_ActiveContainer is nulled only on a change.
    if (s_MaterialListKey != s_MaterialListKeyDefault)
    {
        s_MaterialListKey = s_MaterialListKeyDefault;
        s_ActiveContainer = nullptr;
    }
}

// Starts true, never written; sole reader ScreenQuadDrawBigImageTile. Set: the big-image tiles
// are drawn with stage 0 MAGFILTER / MINFILTER forced to point.
bool g_BigImageTilePointFilter = true;

// Flush each visible tile immediately and restore the saved filters even after clipping.
// Retail: 0x00404720
void __cdecl ScreenQuadDrawBigImageTile(RpTextureHandle* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad)
{
    Win3DPushProjection();
    Win3DSetOrtho2D();

    ScreenQuadRenderStateSaver const clipping(DALib::g_Pipeline, D3DRS_CLIPPING, FALSE);
    ScreenQuadRenderStateSaver const ambient(DALib::g_Pipeline, D3DRS_AMBIENT, AMBIENT_WHITE);
    ScreenQuadRenderStateSaver const culling(DALib::g_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);

    SetScreenQuadStates(DALib::g_Pipeline);

    int savedMagFilter = 0;
    int savedMinFilter = 0;
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MAGFILTER, &savedMagFilter);
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MINFILTER, &savedMinFilter);

    if (g_BigImageTilePointFilter)
    {
        DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
        DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
    }

    ScreenQuadRenderStateSaver const depthFunc(DALib::g_Pipeline, D3DRS_ZFUNC, D3DCMP_ALWAYS);
    ScreenQuadRenderStateSaver const depthWrite(DALib::g_Pipeline, D3DRS_ZWRITEENABLE, FALSE);

    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("image"));

    // The UV quad's corners 0, 7, 6, 1 give (u0, v0, u1, v1), copied bit for bit.
    TextureFrame frame;
    frame.Handle = textureHandle;
    BitCopy(frame.U0, uvQuad[0]);
    BitCopy(frame.V0, uvQuad[7]);
    BitCopy(frame.U1, uvQuad[6]);
    BitCopy(frame.V1, uvQuad[1]);

    ScreenQuadBatch* const batch =
        EnsureBatchContainer()->BeginBatch(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, false);

    float x0 = destXy[0];
    float y0 = destXy[1];
    float x1 = destXy[2];
    float y1 = destXy[3];
    float u0;
    float v0;
    float u1;
    float v1;
    BitCopy(u0, frame.U0);
    BitCopy(v0, frame.V0);
    BitCopy(u1, frame.U1);
    BitCopy(v1, frame.V1);

    // Clipped to the surface; the spans are stored as floats.
    float const spanX = (float)((double)x1 - (double)x0);
    float const hiX = (float)(int)(g_RenderSurfaceWidth - 1);
    if (ScreenQuadClip1D(&x0, &x1, &u0, &u1, 0.0f, hiX, spanX) != SCREEN_QUAD_CLIP_REJECTED)
    {
        float const spanY = (float)((double)y1 - (double)y0);
        float const hiY = (float)(int)(g_RenderSurfaceHeight - 1);
        if (ScreenQuadClip1D(&y0, &y1, &v0, &v1, 0.0f, hiY, spanY) != SCREEN_QUAD_CLIP_REJECTED)
        {
            ScreenQuadRecord rec;
            rec.x0 = x0;
            rec.y0 = y0;
            rec.x1 = x1;
            rec.y1 = y1;
            rec.z = 1.0f;
            rec.rhw = 1.0f;
            rec.u0 = u0;
            rec.v0 = v0;
            rec.u1 = u1;
            rec.v1 = v1;
            rec.ColorBits = packedColor;
            batch->Records.push_back(rec);

            ScreenQuadFlush(DALib::g_Pipeline, g_ScreenQuadCurrentListKey);
        }
    }

    ResetScreenQuadStates(DALib::g_Pipeline);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, savedMagFilter);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, savedMinFilter);

    // The savers then restore in reverse order.
    Win3DPopProjection();
}

// A subpixel half-width rejects the icon after writing the extents but before its centre.
// Retail: 0x00403350
bool ScreenQuadProjectObjectExtent(ICamera* cam, Vector const* position, float size,
                                   float* outScreenX, float* outScreenY,
                                   float* outHalfW, float* outHalfH,
                                   float* outInvDepth)
{
    Transform const* const view = cam->GetViewTransform();
    CI3DMathEngine* const math = AcquireScreenQuadMath();
    Vector camSpace;
    math->TransformXform(camSpace, *view, *position);

    // Only in front of the near plane (unordered continues).
    if ((double)camSpace.z - (double)cam->GetZNear() >= 0.0)
        return false;

    // Each value stored as a float.
    float const invDepth = (float)(-1.0 / (double)camSpace.z);
    *outInvDepth = invDepth;
    float const xScaleOverNear = (float)cam->GetXScaleOverNear();
    float const scaleX = (float)((double)cam->GetZNear() * xScaleOverNear);
    float const yScaleOverNear = (float)cam->GetYScaleOverNear();
    float const scaleY = (float)((double)cam->GetZNear() * yScaleOverNear);

    // Culled when the horizontal extent (unrounded) is below MIN_PIXEL_RADIUS.
    double const halfW = (double)scaleX * (double)invDepth *
                         (double)size * (double)0.5f;
    *outHalfW = (float)halfW;
    *outHalfH = (float)std::fabs((double)scaleY *
                                             (double)invDepth *
                                             (double)size *
                                             (double)0.5f);
    if (halfW < MIN_PIXEL_RADIUS)
        return false;

    // The operand order differs between x and y.
    int const* const rect = cam->GetViewport();
    double const halfSpanY = (double)(rect[3] - rect[1]) * (double)0.5f;
    double const halfSpanX = (double)(rect[2] - rect[0]) * (double)0.5f;
    *outScreenX = (float)(
        (halfSpanX + (double)camSpace.x * scaleX * invDepth) +
        (double)rect[0]);
    *outScreenY = (float)(
        ((double)camSpace.y * scaleY * invDepth + (double)rect[1]) +
        halfSpanY);
    return true;
}
