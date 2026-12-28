// Collects 2D quads per material and texture and draws them.
//
// Retail: freelancer.exe, the screen-quad functions.

#include "ScreenQuadState.h"
#include "Decomp/BitCast.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Core/RenderMgr.h"
#include "Render/RenderPipeline.h"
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

TextureFrame const SCREEN_QUAD_DEFAULT_FRAME = {nullptr, 0.0f, 0.0f, 1.0f, 1.0f};

namespace
{
    const unsigned SCREEN_QUAD_FVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1;

    // The handle of the shared scratch index buffer.
    const intptr_t SCRATCH_INDEX_BUFFER = -1;

    const int AMBIENT_WHITE = -1;

    const float COLOUR_BYTE_SCALE = 255.0f;

    const unsigned OPAQUE_ALPHA = 0xff000000u;

    // In pixels.
    const float MIN_PIXEL_RADIUS = 1.0f;

    // The smallest sum of the three colour bytes that is not drawn.
    const unsigned MIN_FLARE_COLOR_SUM = 1;

    // The share of its depth that a flare is moved towards the camera.
    const float FLARE_DEPTH_BIAS = 0.001f;

    // In radians. An icon with this angle or a smaller one is drawn without rotation.
    const float ICON_MIN_ROTATION = 1.0e-5f;

    // In pixels.
    const float ICON_PIXEL_OFFSET = 0.5f;

    // The key that stands for the current list in ScreenQuadFlush.
    const unsigned long CURRENT_LIST_KEY = 0xffffffff;

    // Vertex of SCREEN_QUAD_FVF.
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

    // The quads of one texture. A rotated quad has four vertices.
    struct ScreenQuadBatch
    {
        std::vector<ScreenQuadRecord> Records;
        std::vector<ScreenQuadGPUVert> RotatedVerts;
        RpTextureHandle* TextureHandle = nullptr;
        ScreenQuadBlend BlendMode = SCREEN_QUAD_BLEND_OPAQUE;

        void Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm, IRPIndexBuffer* ib,
                   IRPDraw* draw);
    };

    struct ScreenQuadBatchContainer
    {
        std::list<ScreenQuadBatch> Live;    // in drawing order
        std::list<ScreenQuadBatch> Free;    // drawn batches, kept to use their buffers again
        ScreenQuadBatch* Current = nullptr; // the live batch that new quads go to
        TextureFrame MatKey = {};

        ScreenQuadBatch* BeginBatch(TextureFrame const* frame, ScreenQuadBlend blendMode, bool find);
    };

    // By material key.
    std::map<unsigned long, ScreenQuadBatchContainer> s_BatchMap;

    // The entry of s_MaterialListKey in s_BatchMap; null until it is needed.
    ScreenQuadBatchContainer* s_ActiveContainer = nullptr;

    unsigned long const DEFAULT_LIST_KEY = 0;
    unsigned long s_MaterialListKey = DEFAULT_LIST_KEY;


    // Compares the texture only; a batch that is found keeps its blend mode.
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

    // The rotated quads are drawn after the others.
    // Retail: 0x004042c0
    void ScreenQuadBatch::Flush(IRenderPipeline* pipe, IVertexBufferManager* vbm,
                                IRPIndexBuffer* ib, IRPDraw* draw)
    {
        pipe->SetTextureStageTexture(0, TextureHandle);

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

                std::copy(RotatedVerts.begin(), RotatedVerts.end(), dst);

                vbm->UnlockVertexMemory(&lock);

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

        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    }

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

    // Cuts the interval edge0..edge1 to low..high and moves its texture coordinates with it.
    // Retail: 0x00404670
    bool ClipInterval(float& edge0, float& edge1, float& texture0, float& texture1, float low,
                      float high, float span)
    {
        if (edge1 < low || edge0 >= high)
            return false;

        float const texturePerPixel = (texture1 - texture0) / span;
        if (edge0 < low)
        {
            texture0 += texturePerPixel * (low - edge0);
            edge0 = low;
        }
        if (edge1 > high)
        {
            texture1 += texturePerPixel * (high - edge1);
            edge1 = high;
        }
        return true;
    }
} // namespace

bool ClipQuadX(ScreenQuadRecord& quad, float left, float right, float span)
{
    return ClipInterval(quad.x0, quad.x1, quad.u0, quad.u1, left, right, span);
}

bool ClipQuadY(ScreenQuadRecord& quad, float top, float bottom, float span)
{
    return ClipInterval(quad.y0, quad.y1, quad.v0, quad.v1, top, bottom, span);
}

// Retail: 0x00402d30
void ScreenQuadSetMaterialKey(unsigned long key)
{
    if (s_MaterialListKey != key)
    {
        s_MaterialListKey = key;
        s_ActiveContainer = nullptr;
    }
}

// The active container was in the map.
// Retail: 0x00402d50
void ScreenQuadResetDrawBatchCache()
{
    s_BatchMap.clear();
    s_MaterialListKey = DEFAULT_LIST_KEY;
    s_ActiveContainer = nullptr;
}

namespace
{
    // Draws nothing for a radius of one pixel or less, or for black.
    void EnqueueFlareQuad(ScreenQuadBatchContainer const* c, int const* rect, float const* color,
                          float radiusX, float radiusY, float screenX, float screenY,
                          float depthA, float invDepth)
    {
        if (radiusX <= MIN_PIXEL_RADIUS)
            return;
        unsigned int const r = (unsigned int)(int)(color[0] * COLOUR_BYTE_SCALE);
        unsigned int const g = (unsigned int)(int)(color[1] * COLOUR_BYTE_SCALE);
        unsigned int const b = (unsigned int)(int)(color[2] * COLOUR_BYTE_SCALE);
        if (b + g + r <= MIN_FLARE_COLOR_SUM)
            return;
        unsigned int const packed =
            OPAQUE_ALPHA | ((r & 0xff) << 16) | ((g & 0xff) << 8) | (b & 0xff);

        ScreenQuadRecord rec;
        rec.x0 = screenX - radiusX;
        rec.y0 = screenY - radiusY;
        rec.x1 = screenX + radiusX;
        rec.y1 = screenY + radiusY;
        rec.z = depthA;
        rec.rhw = invDepth;
        rec.u0 = c->MatKey.U0;
        rec.v0 = c->MatKey.V0;
        rec.u1 = c->MatKey.U1;
        rec.v1 = c->MatKey.V1;
        rec.ColorBits = packed;
        if (!ClipQuadX(rec, (float)rect[0], (float)rect[2], radiusX + radiusX) ||
            !ClipQuadY(rec, (float)rect[1], (float)rect[3], radiusY + radiusY))
            return;
        c->Current->Records.push_back(rec);
    }

    // The right and bottom edges are outside.
    bool CornersInsideViewport(float const (&cornerX)[4], float const (&cornerY)[4],
                               int const* rect)
    {
        for (int index = 0; index < 4; ++index)
        {
            if (cornerX[index] < rect[0] || cornerX[index] >= rect[2] ||
                cornerY[index] < rect[1] || cornerY[index] >= rect[3])
                return false;
        }
        return true;
    }

    // Returns the first of the four new vertices.
    ScreenQuadGPUVert* AppendRotatedQuad(ScreenQuadBatch* batch)
    {
        size_t const count = batch->RotatedVerts.size();
        batch->RotatedVerts.resize(count + 4);
        return &batch->RotatedVerts[count];
    }

    // Unlit vertex colour times the clamped texture of stage 0.
    void SetScreenQuadStates(IRenderPipeline* pipe)
    {
        pipe->SetRenderState(D3DRS_LIGHTING, 0);
        pipe->SetRenderState(D3DRS_SPECULARENABLE, 0);
        pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
        pipe->SetRenderState(D3DRS_COLORVERTEX, 1);
        pipe->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1);
        pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        pipe->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        pipe->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        pipe->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        pipe->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        pipe->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        pipe->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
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

    void ResetScreenQuadStates(IRenderPipeline* pipe)
    {
        pipe->SetRenderState(D3DRS_COLORVERTEX, 0);
        pipe->SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP);
        pipe->SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP);
    }
} // namespace

// Retail: 0x004038f0
bool ScreenQuadEnqueueFlare(ICamera* cam, Vector const* position, ColorRGB const* bulbColor,
                            ColorRGB const* glowColor, float bulbSize, float glowSize)
{
    Transform const* const view = cam->GetViewTransform();
    Vector const camSpace = TransformPoint(*view, *position);

    // The flare is drawn a little in front of its position.
    float const depth = camSpace.z * (1.0f - FLARE_DEPTH_BIAS);
    if (depth >= cam->GetZNear())
        return false;

    // The size in pixels of one unit at this depth.
    float const invDepth = -1.0f / depth;
    float const pixelsPerUnitX = (float)cam->GetXScaleOverNear() * cam->GetZNear() * invDepth;
    float const pixelsPerUnitY = (float)cam->GetYScaleOverNear() * cam->GetZNear() * invDepth;
    float const bulbRadiusX = bulbSize * pixelsPerUnitX;
    float const bulbRadiusY = std::fabs(bulbSize * pixelsPerUnitY);
    float const glowRadiusX = glowSize * pixelsPerUnitX;
    float const glowRadiusY = std::fabs(glowSize * pixelsPerUnitY);
    if (bulbRadiusX < MIN_PIXEL_RADIUS && glowRadiusX < MIN_PIXEL_RADIUS)
        return false;

    int const* const rect = cam->GetViewport();
    float const screenX = (rect[0] + rect[2]) * 0.5f + camSpace.x * pixelsPerUnitX;
    float const screenY = (rect[1] + rect[3]) * 0.5f + camSpace.y * pixelsPerUnitY;
    float const depthA = 1.0f - cam->GetZNear() * invDepth;

    ScreenQuadBatchContainer const* const c = EnsureBatchContainer();

    EnqueueFlareQuad(c, rect, &bulbColor->r, bulbRadiusX, bulbRadiusY, screenX, screenY, depthA,
                     invDepth);
    EnqueueFlareQuad(c, rect, &glowColor->r, glowRadiusX, glowRadiusY, screenX, screenY, depthA,
                     invDepth);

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
    ScreenQuadBatchContainer const* const c = EnsureBatchContainer();
    int const* const rect = cam->GetViewport();
    TextureFrame const& frame = c->MatKey;
    float const depthA = 1.0f - cam->GetZNear() * invDepth;

    if (std::fabs(angle) <= ICON_MIN_ROTATION)
    {
        ScreenQuadRecord rec;
        rec.x0 = screenX - halfW + ICON_PIXEL_OFFSET;
        rec.y0 = screenY - halfH + ICON_PIXEL_OFFSET;
        rec.x1 = screenX + halfW + ICON_PIXEL_OFFSET;
        rec.y1 = screenY + halfH + ICON_PIXEL_OFFSET;
        rec.z = depthA;
        rec.rhw = invDepth;
        rec.u0 = frame.U0;
        rec.v0 = frame.V0;
        rec.u1 = frame.U1;
        rec.v1 = frame.V1;
        rec.ColorBits = argb;
        if (ClipQuadX(rec, (float)rect[0], (float)rect[2], halfW + halfW) &&
            ClipQuadY(rec, (float)rect[1], (float)rect[3], halfH + halfH))
        {
            c->Current->Records.push_back(rec);
        }
        return;
    }

    // Half the width and half the height of the icon, rotated by angle.
    float const cosine = std::cos(angle);
    float const sine = std::sin(angle);
    float const cosHalfW = cosine * halfW;
    float const sinHalfW = sine * halfW;
    float const cosHalfH = cosine * halfH;
    float const sinHalfH = sine * halfH;

    float const cornerX[4] = {screenX - cosHalfW - sinHalfH, screenX - cosHalfW + sinHalfH,
                              screenX + cosHalfW + sinHalfH, screenX + cosHalfW - sinHalfH};
    float const cornerY[4] = {screenY + sinHalfW - cosHalfH, screenY + sinHalfW + cosHalfH,
                              screenY - sinHalfW + cosHalfH, screenY - sinHalfW - cosHalfH};

    if (!CornersInsideViewport(cornerX, cornerY, rect))
        return;

    ScreenQuadGPUVert* const verts = AppendRotatedQuad(c->Current);
    float const vertU[4] = {frame.U0, frame.U0, frame.U1, frame.U1};
    float const vertV[4] = {frame.V0, frame.V1, frame.V1, frame.V0};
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

// Retail: 0x00403ea0
void ScreenQuadFlush(IRenderPipeline* pipe, unsigned long key)
{
    SavedRenderState const clipping(pipe, D3DRS_CLIPPING, FALSE);
    SavedRenderState const ambient(pipe, D3DRS_AMBIENT, AMBIENT_WHITE);
    SavedRenderState const culling(pipe, D3DRS_CULLMODE, D3DCULL_NONE);

    SetScreenQuadStates(pipe);

    if (key == CURRENT_LIST_KEY)
    {
        FlushContainer(EnsureBatchContainer());
    }
    else
    {
        std::map<unsigned long, ScreenQuadBatchContainer>::iterator const found = s_BatchMap.find(key);
        if (found != s_BatchMap.end())
            FlushContainer(&found->second);
    }

    ResetScreenQuadStates(pipe);

    if (s_MaterialListKey != DEFAULT_LIST_KEY)
    {
        s_MaterialListKey = DEFAULT_LIST_KEY;
        s_ActiveContainer = nullptr;
    }
}

// Retail: 0x00404720
void __cdecl ScreenQuadDrawBigImageTile(RpTextureHandle* textureHandle, unsigned long packedColor,
                                        float* destXy, float* uvQuad)
{
    Win3DPushProjection();
    Win3DSetOrtho2D();

    SavedRenderState const clipping(DALib::g_Pipeline, D3DRS_CLIPPING, FALSE);
    SavedRenderState const ambient(DALib::g_Pipeline, D3DRS_AMBIENT, AMBIENT_WHITE);
    SavedRenderState const culling(DALib::g_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);

    SetScreenQuadStates(DALib::g_Pipeline);

    int savedMagFilter = 0;
    int savedMinFilter = 0;
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MAGFILTER, &savedMagFilter);
    DALib::g_Pipeline->GetTextureStageState(0, D3DTSS_MINFILTER, &savedMinFilter);

    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);

    SavedRenderState const depthFunc(DALib::g_Pipeline, D3DRS_ZFUNC, D3DCMP_ALWAYS);
    SavedRenderState const depthWrite(DALib::g_Pipeline, D3DRS_ZWRITEENABLE, FALSE);

    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("image"));

    // The first corner is at the left bottom, the last at the right top.
    TextureFrame frame;
    frame.Handle = textureHandle;
    frame.U0 = uvQuad[0];
    frame.V0 = uvQuad[7];
    frame.U1 = uvQuad[6];
    frame.V1 = uvQuad[1];

    ScreenQuadBatch* const batch =
        EnsureBatchContainer()->BeginBatch(&frame, SCREEN_QUAD_BLEND_SRCALPHA_INVSRCALPHA, false);

    ScreenQuadRecord rec;
    rec.x0 = destXy[0];
    rec.y0 = destXy[1];
    rec.x1 = destXy[2];
    rec.y1 = destXy[3];
    rec.z = 1.0f;
    rec.rhw = 1.0f;
    rec.u0 = frame.U0;
    rec.v0 = frame.V0;
    rec.u1 = frame.U1;
    rec.v1 = frame.V1;
    rec.ColorBits = packedColor;

    float const right = (float)((int)g_RenderSurfaceWidth - 1);
    float const bottom = (float)((int)g_RenderSurfaceHeight - 1);
    if (ClipQuadX(rec, 0.0f, right, rec.x1 - rec.x0) && ClipQuadY(rec, 0.0f, bottom, rec.y1 - rec.y0))
    {
        batch->Records.push_back(rec);
        ScreenQuadFlush(DALib::g_Pipeline, CURRENT_LIST_KEY);
    }

    ResetScreenQuadStates(DALib::g_Pipeline);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MAGFILTER, savedMagFilter);
    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_MINFILTER, savedMinFilter);

    Win3DPopProjection();
}

// Retail: 0x00403350
bool ScreenQuadProjectObjectExtent(ICamera* cam, Vector const* position, float size,
                                   float* outScreenX, float* outScreenY,
                                   float* outHalfW, float* outHalfH,
                                   float* outInvDepth)
{
    Transform const* const view = cam->GetViewTransform();
    Vector const camSpace = TransformPoint(*view, *position);

    if (camSpace.z >= cam->GetZNear())
        return false;

    // The size in pixels of one unit at this depth.
    float const invDepth = -1.0f / camSpace.z;
    float const pixelsPerUnitX = (float)cam->GetXScaleOverNear() * cam->GetZNear() * invDepth;
    float const pixelsPerUnitY = (float)cam->GetYScaleOverNear() * cam->GetZNear() * invDepth;
    *outInvDepth = invDepth;
    *outHalfW = pixelsPerUnitX * size * 0.5f;
    *outHalfH = std::fabs(pixelsPerUnitY * size * 0.5f);
    if (*outHalfW < MIN_PIXEL_RADIUS)
        return false;

    int const* const rect = cam->GetViewport();
    *outScreenX = (rect[0] + rect[2]) * 0.5f + camSpace.x * pixelsPerUnitX;
    *outScreenY = (rect[1] + rect[3]) * 0.5f + camSpace.y * pixelsPerUnitY;
    return true;
}
