// The asteroid-field billboards: the rock sprites a field draws beyond its real asteroid cubes,
// and the immediate-mode vertex batch they go through.
//
// The classes are declared in AsteroidBillboardBatch.h.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "AsteroidBillboardBatch.h"

#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "Common/Graphics/ShapeDB.h"

#include "DALib/DALib.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Render/IRenderPipeline.h"
#include "Render/FvfSize.h"

#include <algorithm>
#include <math.h>
#include <string.h>
#include "Common/ColorRGB.h"
#include "CliAsteroidInternal.h"

// Helpers local to this file.
namespace
{
    // The length of the side offset added to forward, and the wrap term of the light weight.
    float const LIGHT_SIDE_OFFSET = 1.0f;
    float const LIGHT_WRAP = 0.5f;
    // 1/255: a D3DRS_AMBIENT byte to a colour component.
    constexpr float BYTE_TO_UNIT = 0.003921568859368563f;
    // 1/32768: rand()'s range scaled to [0, 1).
    constexpr float RAND_SCALE = 1.0f / 32768.0f;
    // The half angle of the rock sphere's view cone, 35 degrees in radians.
    constexpr float ROCK_CONE_HALF_ANGLE = 0.6108652353286743f;
    // A rock whose alpha is below this is not drawn.
    constexpr float ROCK_MIN_ALPHA = 0.02f;
    // A rock stays where it is up to this much past the squared sphere radius.
    constexpr float ROCK_KEEP_MARGIN_SQ = 10.0f;
    // D3DRS_ALPHAREF of the opaque rock pass.
    constexpr int BILLBOARD_ALPHA_REF_OPAQUE = 0x80;
    // fade_dist_percent when the section sets none.
    constexpr float DEFAULT_FADE_DIST_PERCENT = 0.3f;
    // The quality scales at detail 0, rising to 1 at detail 1: the rock count's and the
    // start distance's.
    constexpr float COUNT_SCALE_AT_ZERO_DETAIL = 0.25f;
    constexpr float START_DIST_SCALE_AT_ZERO_DETAIL = 0.75f;

    // {state, value} tables, zero-terminated (BillboardApplyRenderStates and
    // ApplyTextureStageStates).
    // Texture stage 0.
    unsigned const STAGE0_STATES[] = {D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                      D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                      D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE,
                                      0, 0};
    // Texture stage 1.
    unsigned const STAGE1_STATES[] = {D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                      D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                      D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT,
                                      0, 0};
    unsigned const RENDER_STATES_MATERIAL[] = {D3DRS_COLORVERTEX, 1, D3DRS_DIFFUSEMATERIALSOURCE,
                                              D3DMCS_COLOR1, 0, 0};
    unsigned const RENDER_STATES_OPAQUE[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                            D3DRS_ALPHABLENDENABLE, 0, 0, 0};
    unsigned const RENDER_STATES_BLEND[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                           D3DRS_ALPHABLENDENABLE, 1, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA,
                                           D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0, 0};
    unsigned const RENDER_STATES_MATERIAL_OFF[] = {D3DRS_COLORVERTEX, 0, 0, 0};
    unsigned const RENDER_STATES_RESTORE[] = {D3DRS_LIGHTING, 1, D3DRS_SPECULARENABLE, 0,
                                             D3DRS_ALPHABLENDENABLE, 0, 0, 0};

    // The SetTextureStageState walk AsteroidBillboardBlock::Draw runs (stage 0 and stage 1).
    void ApplyTextureStageStates(IRenderPipeline* pipeline, int stage, unsigned const* table)
    {
        unsigned const* entry = table;
        while (entry[0] != 0)
        {
            pipeline->SetTextureStageState(stage, (int)entry[0],
                                           (int)entry[1]);
            entry += 2;
        }
    }

    // The weight of a light on a direction: 0 up to -LIGHT_WRAP, rising to 1 when it shines
    // along it.
    float LightWeight(float dot)
    {
        return dot < -LIGHT_WRAP ? 0.0f : (dot + LIGHT_WRAP) / (LIGHT_WRAP + 1.0f);
    }

    // UpdateBillboardAxes: the camera looks along the up axis when the square of the sine of the
    // angle between them is below this.
    constexpr float MIN_SIDE_AXIS_SQ = 1e-8f;

    // The light one directional light adds to a colour that faces dir (any length).
    ColorRGB LightFrom(Vector const& dir, Vector const& lightDir, ColorRGB const& lightAmbient,
                       ColorRGB const& lightColor)
    {
        return lightAmbient + lightColor * LightWeight(Dot(Normalize(dir), lightDir));
    }

    // The "closing vertex" of both Draw passes: with BILLBOARD_FLAG_CLOSE_LOOP, the saved
    // first vertex written once more.
    void BatchCloseLoop(AsteroidBillboardBatch& batch)
    {
        if ((batch.Flags & BILLBOARD_FLAG_CLOSE_LOOP) == 0)
            return;
        float* const pos = reinterpret_cast<float*>(batch.PosCursor.Ptr);
        pos[0] = batch.Saved[0].Pos.x;
        pos[1] = batch.Saved[0].Pos.y;
        pos[2] = batch.Saved[0].Pos.z;
        batch.PosCursor.Advance(0);
        *reinterpret_cast<unsigned*>(batch.ColorCursor.Ptr) = batch.Saved[0].Color;
        batch.ColorCursor.Advance(0);
        float* const uv = reinterpret_cast<float*>(batch.UVCursor.Ptr);
        uv[0] = batch.Saved[0].u;
        uv[1] = batch.Saved[0].v;
        batch.UVCursor.Advance(0);
        ++batch.Count;
    }

    // Set the batch up for triangles: flag bits 1 and 2 cleared, bit 0 set from bit 1,
    // the triangle-list primitive.
    void BatchBeginTriangles(AsteroidBillboardBatch& batch)
    {
        unsigned char flags = (unsigned char)(batch.Flags & ~(BILLBOARD_FLAG_CLOSE_LOOP | BILLBOARD_FLAG_QUADS));
        unsigned char const bit0 = (unsigned char)(((flags >> 1) ^ flags) & 1);
        flags = (unsigned char)(flags ^ bit0);
        batch.Prim = D3DPT_TRIANGLELIST;
        batch.Flags = flags;
    }

    // Empty the batch and lock room for vertexTotal vertices; false when there is nothing to draw or
    // the lock fails.
    bool BatchBegin(AsteroidBillboardBatch& batch, int vertexTotal)
    {
        batch.Reset();
        if (vertexTotal == 0)
            return false;
        BatchBeginTriangles(batch);
        if (batch.VBMgr->LockVertexMemory(batch.Fvf, (unsigned int)vertexTotal, &batch.Lock) != 0)
            return false;
        batch.BindCursors(static_cast<unsigned char*>(batch.Lock.Vertices),
                          (unsigned)batch.Lock.Listing.Fvf);
        return true;
    }

    // The batch draw of both Draw passes: unlock, then with vertices written the closing
    // vertex and DrawPrimitiveVB.
    void BatchFlush(AsteroidBillboardBatch& batch)
    {
        batch.VBMgr->UnlockVertexMemory(&batch.Lock);
        if (batch.Count == 0)
            return;
        BatchCloseLoop(batch);
        batch.Pipeline->DrawPrimitiveVB(batch.Prim, batch.Lock.Listing.VertexBuffer,
                                        (unsigned int)batch.Lock.Listing.BaseVertex,
                                        (unsigned int)batch.Count, nullptr);
    }

} // namespace

// ------------------------------------------------------------------ BillboardVertexCursor

BillboardVertexCursor::BillboardVertexCursor(int stride)
    : Ptr(nullptr)
    , Stride(stride)
{
}

// Retail: 0x00552b10
void BillboardVertexCursor::Advance(int /*param1*/)
{
    Ptr += Stride;
}

// ------------------------------------------------------------------ AsteroidBillboardBatch

AsteroidBillboardBatch g_AsteroidBillboardBatch(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);

// Retail: 0x0054daf0
AsteroidBillboardBatch::AsteroidBillboardBatch(unsigned fvf)
    : Prim(D3DPT_FORCE_DWORD)
    , Count(0)
    , Fvf(fvf)
    , Pipeline(nullptr)
    , VBMgr(nullptr)
    , Flags(0)
    , QuadCounter(0)
    , u(0.0f)
    , v(0.0f)
    , Color(0xffffffff)
    , PosCursor(0xc)
    , ColorCursor(4)
    , UVCursor(8)
{
    // Lock and Saved start zeroed.
    memset(&Lock, 0, sizeof(Lock));
    memset(Saved, 0, sizeof(Saved));
}

// Retail: 0x0054db70
AsteroidBillboardBatch::~AsteroidBillboardBatch()
{
    if (Pipeline != nullptr)
    {
        Pipeline->Release();
        Pipeline = nullptr;
    }
    if (VBMgr != nullptr)
    {
        VBMgr->Release();
        VBMgr = nullptr;
    }
}

// Retail: 0x0054f960
void AsteroidBillboardBatch::SetInterfaces(IRenderPipeline* pipeline,
                                            IVertexBufferManager* vbMgr)
{
    if (Pipeline != nullptr)
    {
        Pipeline->Release();
        Pipeline = nullptr;
    }
    if (VBMgr != nullptr)
    {
        VBMgr->Release();
        VBMgr = nullptr;
    }
    if (pipeline != nullptr)
    {
        Pipeline = pipeline;
        pipeline->AddRef();
    }
    if (vbMgr != nullptr)
    {
        VBMgr = vbMgr;
        vbMgr->AddRef();
    }
}

// Retail: 0x0054f9c0
void AsteroidBillboardBatch::Reset()
{
    Count = 0;
    QuadCounter = 0;
    Flags = (unsigned char)(Flags & ~(BILLBOARD_FLAG_SAVE_FIRST | BILLBOARD_FLAG_CLOSE_LOOP | BILLBOARD_FLAG_QUADS));
    Color = 0xffffffff;
    v = 0.0f;
    u = 0.0f;
    Prim = D3DPT_FORCE_DWORD;
}

// Retail: 0x0054f830
void AsteroidBillboardBatch::BindCursors(unsigned char* base, unsigned fvf)
{
    // The lock supplies the distance between vertices. The input format locates
    // the colour and texture coordinates within a vertex.
    int const vertexStride = (int)FvfStride(Lock.Listing.Fvf);
    unsigned const colorOffset = FvfPositionSize(fvf) + FvfNormalSize(fvf);

    PosCursor.Ptr = base;
    PosCursor.Stride = vertexStride;
    ColorCursor.Ptr = base + colorOffset;
    ColorCursor.Stride = vertexStride;
    UVCursor.Ptr = base + colorOffset + FvfColorSize(fvf);
    UVCursor.Stride = vertexStride;
}

// Retail: 0x0054fd30
void AsteroidBillboardBatch::Vertex(float x, float y, float z)
{
    ++Count;
    float* const pos = reinterpret_cast<float*>(PosCursor.Ptr);
    pos[0] = x;
    pos[1] = y;
    pos[2] = z;
    PosCursor.Ptr += PosCursor.Stride;
    *reinterpret_cast<unsigned*>(ColorCursor.Ptr) = Color;
    ColorCursor.Ptr += ColorCursor.Stride;
    float* const uv = reinterpret_cast<float*>(UVCursor.Ptr);
    uv[0] = u;
    uv[1] = v;
    UVCursor.Ptr += UVCursor.Stride;

    // Bit 0: keep this vertex as the loop's first.
    if ((Flags & BILLBOARD_FLAG_SAVE_FIRST) != 0)
    {
        Flags = (unsigned char)(Flags & ~BILLBOARD_FLAG_SAVE_FIRST);
        Saved[0].Color = Color;
        Saved[0].u = u;
        Saved[0].v = v;
        Saved[0].Pos.x = x;
        Saved[0].Pos.y = y;
        Saved[0].Pos.z = z;
    }

    // Bit 2: quads. Vertices 0 and 2 of each four are saved; after the fourth
    // both are written again, turning the quad into two triangles.
    if ((Flags & BILLBOARD_FLAG_QUADS) == 0)
        return;
    if ((QuadCounter & 1) == 0)
    {
        BillboardSavedVertex& slot = Saved[QuadCounter >> 1];
        slot.Color = Color;
        slot.u = u;
        slot.v = v;
        slot.Pos.x = x;
        slot.Pos.y = y;
        slot.Pos.z = z;
    }
    ++QuadCounter;
    if (QuadCounter < 4)
        return;
    QuadCounter = 0;
    for (int index = 0; index < 2; ++index)
    {
        float* const outPos = reinterpret_cast<float*>(PosCursor.Ptr);
        outPos[0] = Saved[index].Pos.x;
        outPos[1] = Saved[index].Pos.y;
        outPos[2] = Saved[index].Pos.z;
        PosCursor.Ptr += PosCursor.Stride;
        *reinterpret_cast<unsigned*>(ColorCursor.Ptr) = Saved[index].Color;
        ColorCursor.Ptr += ColorCursor.Stride;
        float* const outUV = reinterpret_cast<float*>(UVCursor.Ptr);
        outUV[0] = Saved[index].u;
        outUV[1] = Saved[index].v;
        UVCursor.Ptr += UVCursor.Stride;
    }
    Count += 2;
}

// ------------------------------------------------------------------ free functions

// Retail: 0x0054f800
void BillboardApplyRenderStates(IRenderPipeline* pipeline, unsigned const* table)
{
    unsigned const* entry = table;
    while (entry[0] != 0)
    {
        pipeline->SetRenderState((D3DRENDERSTATETYPE)entry[0], (int)entry[1]);
        entry += 2;
    }
}

// Sample directional lights once for the centre and four corner colours shared by all rocks.
// Retail: 0x0054e130
AsteroidBillboardColors AsteroidBillboardBlock::ComputeLighting(Vector const& pos, Vector const& forward,
                                                                Vector const& right) const
{
    CEngineLight* slots[NEARBY_LIGHT_SLOTS];
    int const lightCount =
        SpaceCollectNearbyLights(slots, NEARBY_LIGHT_SLOTS, &pos.x, NEARBY_LIGHT_RADIUS, false);

    unsigned char ambientBytes[3];
    EngineLightGetAmbientRGBBytes(ambientBytes);
    ColorRGB const systemAmbient = {(float)ambientBytes[0], (float)ambientBytes[1],
                                    (float)ambientBytes[2]};
    ColorRGB const ambient =
        systemAmbient * (m_AmbientIntensity * BYTE_TO_UNIT) * m_TintedAmbient * m_ColorShift;
    AsteroidBillboardColors colors = {ambient, {ambient, ambient, ambient, ambient}};

    // The direction and colour locals start at zero. A light that CEngineLight::Sample rejects
    // (not enabled) leaves the previous light's values -- or zeros for the first one -- in them.
    Vector lightDir = {0.0f, 0.0f, 0.0f};
    ColorRGB lightColor = {0.0f, 0.0f, 0.0f};
    int lit = 0;
    for (int slotIndex = 0; slotIndex < lightCount; ++slotIndex)
    {
        if (lit >= m_MaxLights)
            break;
        CEngineLight* const light = slots[slotIndex];
        // Only directional lights.
        if (light->GetType() != LIGHT_DIRECTIONAL)
            continue;

        ColorRGB lightAmbient = {0.0f, 0.0f, 0.0f};
        light->Sample(&pos.x, &lightDir.x, &lightAmbient.r, &lightColor.r);
        lightColor = lightColor * m_TintedDiffuse;

        Vector const side = right * LIGHT_SIDE_OFFSET;
        Vector const top = m_Up * LIGHT_SIDE_OFFSET;
        colors.Corner[0] += LightFrom(forward + side, lightDir, lightAmbient, lightColor);
        colors.Corner[1] += LightFrom(forward - side, lightDir, lightAmbient, lightColor);
        colors.Corner[2] += LightFrom(forward + top, lightDir, lightAmbient, lightColor);
        colors.Corner[3] += LightFrom(forward - top, lightDir, lightAmbient, lightColor);
        colors.Center += LightFrom(forward, lightDir, lightAmbient, lightColor);

        ++lit;
    }

    for (ColorRGB& corner : colors.Corner)
        corner = CapAtOne(corner);
    colors.Center = CapAtOne(colors.Center);
    return colors;
}

// Emit a triangle with the corner colour at both ends of the base and the centre colour at the apex.
// Retail: 0x0054f9f0
void AsteroidBillboardBlock::EmitRock(AsteroidBillboardRock const& rock, Vector const& right,
                                       ColorRGB const& cornerColor, ColorRGB const& centerColor)
{
    AsteroidBillboardBatch& batch = g_AsteroidBillboardBatch;

    batch.Color = PackD3DColor(cornerColor, rock.Alpha);

    // The base UV pair from FlipU + 2 * FlipV.
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    int const corner = (int)rock.FlipU + (int)rock.FlipV * 2;
    if (corner == 0)
    {
        v0 = 0.0f;
        u1 = 1.0f;
        u0 = 0.0f;
        v1 = 0.0f;
    }
    else if (corner == 1)
    {
        u0 = 1.0f;
        v0 = 0.0f;
        u1 = 1.0f;
        v1 = 1.0f;
    }
    else
    {
        // Anything other than 0..2 shares corner 0's u0 / v1 tail.
        u1 = 0.0f;
        v0 = 1.0f;
        if (corner == 2)
        {
            u0 = 1.0f;
            v1 = 1.0f;
        }
        else
        {
            u0 = 0.0f;
            v1 = 0.0f;
        }
    }

    float const size = rock.HalfSize * 2.0f;
    Vector const halfBase = (rock.SwapAxes ? right : m_Up) * size;
    Vector const toApex = (rock.SwapAxes ? m_Up : right) * (rock.NegateApex ? -size : size);
    Vector const baseLow = rock.Pos - halfBase;
    Vector const baseHigh = rock.Pos + halfBase;
    Vector const apex = rock.Pos + toApex;

    batch.u = u0;
    batch.v = v0;
    batch.Vertex(baseLow.x, baseLow.y, baseLow.z);
    batch.u = u1;
    batch.v = v1;
    batch.Vertex(baseHigh.x, baseHigh.y, baseHigh.z);

    // The apex in the centre colour.
    batch.Color = PackD3DColor(centerColor, rock.Alpha);
    batch.u = 0.5f;
    batch.v = 0.5f;
    batch.Vertex(apex.x, apex.y, apex.z);
}

// Place and fade rocks during the opaque pass. Draw translucent rocks from their saved state.
// Retail: 0x0054e900
void AsteroidBillboardBlock::Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl,
                                   Exclusion::ExcludeObjectType excludeType)
{
    ICamera* const cam = AsCamera(camera);

    Vector const camPos = *cam->GetPosition();
    Matrix const& orientation = *cam->GetOrientation();
    Vector const forward = -GetMatrixColumn(orientation, 2);

    // The centre of the rock sphere.
    Vector const farCenter = camPos + forward * m_SphereAhead;

    Vector const right = UpdateBillboardAxes(m_Up, orientation);

    // The five colours: lit, or the plain tinted diffuse.
    AsteroidBillboardColors const colors =
        GetGameOption(GAME_OPT_LIGHTING) != 0
            ? ComputeLighting(camPos, forward, right)
            : AsteroidBillboardColors{m_TintedDiffuse, {m_TintedDiffuse, m_TintedDiffuse,
                                                        m_TintedDiffuse, m_TintedDiffuse}};

    // No shape: nothing drawn and no state touched.
    if (m_Shape == nullptr)
        return;

    // The camera's Cut flag re-scatters every rock.
    bool const scatterAll = camera->Cut;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetModelview(cam->GetViewTransform());
    // CULLMODE none, ALPHAREF saved and set to BILLBOARD_ALPHA_REF_OPAQUE.
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    int oldAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &oldAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, BILLBOARD_ALPHA_REF_OPAQUE);
    // The shape's frame-0 texture on stage 0, TEXCOORDINDEX 0.
    pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    ApplyTextureStageStates(pipe, 0, STAGE0_STATES);
    ApplyTextureStageStates(pipe, 1, STAGE1_STATES);
    BillboardApplyRenderStates(pipe, RENDER_STATES_MATERIAL);
    BillboardApplyRenderStates(pipe, RENDER_STATES_OPAQUE);

    // Three vertices per rock.
    AsteroidBillboardBatch& batch = g_AsteroidBillboardBatch;
    batch.SetInterfaces(DALib::g_Pipeline, DALib::g_VertexBuffer);

    int deferred = 0;
    if (BatchBegin(batch, (int)m_Rocks.size() * 3))
    {
        // Place, fade and draw the opaque rocks.
        for (AsteroidBillboardRock& rock : m_Rocks)
        {
            float distSq = 0.0f;

            if (!PlaceRock(&rock, farCenter, scatterAll, excl, excludeType, distSq))
                continue;

            if (!rock.Visible)
                continue;

            if (!FadeRock(&rock, camPos, forward, distSq))
                continue;
            // Translucent rocks wait for the blended pass.
            if (rock.Alpha < 1.0f)
            {
                ++deferred;
                continue;
            }

            // The corner colour uses rock 0's FlipU and this rock's FlipV.
            int const index =
                (int)m_Rocks[0].FlipU + (int)rock.FlipV * 2;
            EmitRock(rock, right, colors.Corner[index], colors.Center);
        }

        BatchFlush(batch);

        // The blended pass.
        if (deferred > 0)
        {
            pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
            pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);
            BillboardApplyRenderStates(pipe, RENDER_STATES_BLEND);
            if (BatchBegin(batch, deferred * 3))
            {
                int drawn = 0;
                for (AsteroidBillboardRock& rock : m_Rocks)
                {
                    if (!rock.Visible)
                        continue;
                    if (!(rock.Alpha < 1.0f))
                        continue;
                    if (!(rock.Alpha > ROCK_MIN_ALPHA))
                        continue;
                    ++drawn;
                    if (drawn > deferred)
                    {
                        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
                              __FILE__, __LINE__,
                              "asteroid billboard render count mistake");
                        continue;
                    }
                    int const index = (int)m_Rocks[0].FlipU +
                                      (int)rock.FlipV * 2;
                    EmitRock(rock, right, colors.Corner[index], colors.Center);
                }

                BatchFlush(batch);
            }
        }
    }

    batch.SetInterfaces(nullptr, nullptr);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    pipe->SetRenderState(D3DRS_ALPHAREF, oldAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    BillboardApplyRenderStates(pipe, RENDER_STATES_MATERIAL_OFF);
    BillboardApplyRenderStates(pipe, RENDER_STATES_RESTORE);
}

Vector UpdateBillboardAxes(Vector& up, Matrix const& cameraOrientation)
{
    Vector const back = GetMatrixColumn(cameraOrientation, 2);
    Vector right = Cross(up, back);
    if (Dot(right, right) < MIN_SIDE_AXIS_SQ)
        right = GetMatrixColumn(cameraOrientation, 0);
    right = Normalize(right);
    up = Cross(back, right);
    return right;
}

// A camera cut scatters the whole field. Otherwise replace only rocks outside the sphere.
// A false result skips this rock for the frame.
bool AsteroidBillboardBlock::PlaceRock(AsteroidBillboardRock* rock, Vector const& farCenter, bool scatterAll,
                                       Exclusion::CAsteroidExclusionZoneMgr* excl,
                                       Exclusion::ExcludeObjectType excludeType, float& distSq)
{
    Vector const& rockPos = rock->Pos;
    if (scatterAll)
    {
        // Anywhere inside the sphere.
        rock->Pos = farCenter + RandomInsideSphere(m_SphereRadius);

        // Outside the zone (immersion exactly 0) -> hidden.
        if (m_ZoneRef != nullptr && m_ZoneRef->GetImmersion(rockPos) == 0.0f)
        {
            rock->Visible = false;
            return false;
        }
        rock->Visible = true;
        if (excl != nullptr)
        {
            float exclusionDepth = EXCLUSION_DIST_NONE;
            if (excl->IsExcluded(rockPos,
                                  excludeType,
                                  &exclusionDepth))
            {
                rock->Visible = false;
                return false;
            }
            if (exclusionDepth > 0.0f)
            {
                if (rock->Phase > exclusionDepth)
                    rock->Visible = false;
            }
            else
            {
                if (rock->Phase > m_DensityScale)
                    rock->Visible = false;
            }
        }

        Vector const fromCenter = rock->Pos - farCenter;
        distSq = Dot(fromCenter, fromCenter);
    }
    else
    {
        Vector const fromCenter = rock->Pos - farCenter;
        distSq = Dot(fromCenter, fromCenter);
        if (distSq > m_SphereRadius * m_SphereRadius + ROCK_KEEP_MARGIN_SQ)
        {
            // Respawned on the sphere's surface, invisible (alpha 0) for this frame.
            rock->Visible = true;
            rock->Pos = farCenter + RandomOnUnitSphere() * m_SphereRadius;
            rock->Alpha = 0.0f;

            if (m_ZoneRef != nullptr && m_ZoneRef->GetImmersion(rockPos) == 0.0f)
            {
                rock->Visible = false;
                return false;
            }
            // Without an exclusion manager nothing more this frame.
            if (excl == nullptr)
                return false;
            float exclusionDepth = EXCLUSION_DIST_NONE;
            if (excl->IsExcluded(rockPos,
                                  excludeType,
                                  &exclusionDepth))
            {
                rock->Visible = false;
                return false;
            }
            if (exclusionDepth > 0.0f)
            {
                if (rock->Phase > exclusionDepth)
                    rock->Visible = false;
            }
            else
            {
                if (rock->Phase > m_DensityScale)
                    rock->Visible = false;
            }
            return false;
        }
    }
    return true;
}

// Reject faint rocks before applying the near fade, which can still reduce alpha to zero.
bool AsteroidBillboardBlock::FadeRock(AsteroidBillboardRock* rock, Vector const& camPos, Vector const& forward,
                                      float distSq)
{
    float const depth = Dot(rock->Pos - camPos, forward);

    // The width of the shell the rock fades out in. Beyond the sphere's centre it grows with depth.
    float band = m_SphereFadeWidth;
    if (depth > m_SphereAhead)
    {
        float const t = std::min<float>(1.0f, (depth - m_SphereAhead) / m_SphereRadius);
        band = ((1.0f - m_FadeDistPercent) * t * 0.5f + m_FadeDistPercent) * m_SphereRadius;
    }
    rock->Alpha =
        std::min<float>(1.0f, (m_SphereRadius * m_SphereRadius - distSq) / (band * band));

    if (rock->Alpha < ROCK_MIN_ALPHA)
        return false;
    // The near fade planes (SetFadePlanes's m_NearFadeEnd / m_NearFadeStart).
    if (depth < m_NearFadeEnd)
    {
        if (depth < m_NearFadeStart)
            rock->Alpha = 0.0f;
        else
            rock->Alpha *= (depth - m_NearFadeStart) / (m_NearFadeEnd - m_NearFadeStart);
    }
    return true;
}

// Helpers local to this file.
namespace
{
    // rand() returns 0..0x7fff, scaled by 1/32768. true only when strictly above 0.5.
    bool BillboardRandomBool()
    {
        return (float)rand() * RAND_SCALE > 0.5f;
    }
    constexpr float BILLBOARD_MARGIN_SCALE = 1.25f;
} // namespace

// The two quality scalars, then EnsureRocks, which rebuilds the rock
// array at the new m_CountScale / m_StartDistScale. Called from the [AsteroidBillboards] header (before
// ParseINI, m_Parsed still false, so the rebuild only frees) and from the detail slider
// (CliAsteroid::ApplyDetail).
// Retail: 0x00550000
void AsteroidBillboardBlock::SetQuality(float detail)
{
    m_CountScale = (1.0f - detail) * COUNT_SCALE_AT_ZERO_DETAIL + detail;
    float const detailSq = detail * detail;
    m_StartDistScale = (1.0f - detailSq) * START_DIST_SCALE_AT_ZERO_DETAIL + detailSq;
    EnsureRocks();
}

// m_NearFadeEnd = max(a, b), m_NearFadeStart = min(a, b).
// Retail: 0x0054feb0
void AsteroidBillboardBlock::SetFadePlanes(float a, float b)
{
    if (a < b)
    {
        m_NearFadeStart = a;
        m_NearFadeEnd = b;
    }
    else
    {
        m_NearFadeEnd = a;
        m_NearFadeStart = b;
    }
}

// Called with the field's m_DiffuseColor and m_AmbientColor.
// Retail: 0x0054fee0
void AsteroidBillboardBlock::ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient)
{
    m_TintedDiffuse = CapAtOne(m_ColorShift * *diffuse);
    m_TintedAmbient = CapAtOne(*ambient);
}

// [AsteroidBillboards] values into the block; `shape` is found in the field's ShapeDB passed
// as the second argument.
// Retail: 0x0054dbe0
void AsteroidBillboardBlock::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    m_FadeDistPercent = DEFAULT_FADE_DIST_PERCENT;
    m_Parsed = true;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("shape"))
        {
            char const* name = reader.GetValueString();
            TexShape const* shape = shapes->Find(name);
            this->m_Shape = shape;
        }
        else if (reader.IsValue("count"))
        {
            m_Count = FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("size"))
        {
            float a = reader.GetValueFloat(0);
            float b = reader.GetValueFloat(1);
            if (b < a)
            {
                float t = a;
                a = b;
                b = t;
            }
            m_SizeMin = a;
            m_SizeMax = b;
        }
        else if (reader.IsValue("start_dist"))
        {
            m_StartDist = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("fade_dist_percent"))
        {
            float v = reader.GetValueFloat(0);
            if (v > 1.0f)
                v = 1.0f;
            else if (v < 0.0f)
                v = 0.0f;
            m_FadeDistPercent = v;
        }
        else if (reader.IsValue("ambient_intensity"))
        {
            m_AmbientIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color_shift"))
        {
            m_ColorShift = ReadColor(reader);
        }
    } while (reader.ReadValue());
}

// Rebuild the rock array at the current detail level and check the shape texture.
// Retail: 0x0054de10
void AsteroidBillboardBlock::EnsureRocks()
{
    m_Rocks.clear();

    if (!m_Parsed)
        return;

    int const rockCount = (int)((double)m_Count * m_CountScale);
    if (rockCount <= 0)
    {
        // The rest of the block is set up all the same.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Billboard rock count is not > 0  If we have no rocks to draw, this instance "
              "should not exist");
    }

    for (int index = 0; index < rockCount; ++index)
    {
        AsteroidBillboardRock rock;
        rock.Pos = {0.0f, 0.0f, 0.0f};
        rock.HalfSize =
            ((float)rand() * RAND_SCALE * (m_SizeMax - m_SizeMin) + m_SizeMin) * 0.5f;
        rock.Alpha = 1.0f;
        rock.Visible = true;
        // Four rand() draws, in field order.
        rock.FlipU = BillboardRandomBool();
        rock.FlipV = BillboardRandomBool();
        rock.SwapAxes = BillboardRandomBool();
        rock.NegateApex = BillboardRandomBool();
        rock.Phase = (float)index / (float)rockCount;
        m_Rocks.push_back(rock);
    }

    // Only for start_dist > 0 (NaN skips).
    if (m_StartDist > 0.0f)
    {
        float const startDist = m_StartDistScale * m_StartDist;
        float const t = tanf(ROCK_CONE_HALF_ANGLE);
        m_SphereRadius = startDist * t / (1.0f - t);
        m_SphereAhead = m_SphereRadius + startDist;
        m_SphereFadeWidth = m_SphereRadius * m_FadeDistPercent;
    }

    // A shape whose frame-0 handle IsTexture rejects (non-zero) is dropped.
    if (m_Shape != nullptr)
    {
        RpTextureHandle* const handle = m_Shape->GetGPUHandle(0);
        if (DALib::g_Pipeline->IsTexture(handle) != 0)
            m_Shape = nullptr;
    }
}

// Zone-proximity gate for the billboard draw. The block is never tested.
// Retail: 0x0054e040
bool AsteroidBillboardBlock::NearCamera(Vector const& camPos)
{
    Universe::IZone* zone = m_ZoneRef;
    if (zone == nullptr)
        return true;

    float const margin = (m_SphereAhead + m_SphereRadius) * BILLBOARD_MARGIN_SCALE;

    Vector const fromZone = camPos - zone->GetPos();
    float const dist = Length(fromZone);
    if (dist > zone->GetRadius() + margin)
        return false;
    return dist - zone->GetRadiusAlong(Normalize(fromZone)) <= margin;
}
