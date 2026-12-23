// The clouds and the lightning of a nebula. The planetary ring (TexturePanels.cpp) uses the clouds
// too.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "NebulaEffect.h"
#include "NebulaEffectInternal.h"
#include "Common/ColorRGB.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Render/PixelFormat.h"
#include "Space/Cameras/SpaceCamera.h"
#include "StarSys.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Render/FvfSize.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"
#include "X86Math/X86Math.h"
#include "AsteroidBillboardBatch.h" // BillboardVertexCursor
#include "AsteroidBillboardBlock.h" // UpdateBillboardAxes
#include "Space/Effects/EffectVertexBatch.h"
#include "Core/PerfOptions.h"
#include "Render/RenderPipeline.h"
#include "Resources/StringIDs.h"
#include "Common/DecompExtended.h"

#include <math.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace
{
    // At detail 0 a layer keeps this share of its puffs and of their radius.
    constexpr float CLOUDS_MIN_DETAIL_COUNT_SCALE = 0.5f;
    constexpr float CLOUDS_MIN_DETAIL_RADIUS_SCALE = 0.707f;

    // The size of a puff is random: 0.8 to 1.2 of puff_radius.
    constexpr float PUFF_SIZE_MIN = 0.8f;
    constexpr float PUFF_SIZE_SPAN = 0.4f;

    // The timer of a puff without lightning.
    constexpr float PUFF_LIGHTNING_OFF = -1.0f;

    // The time to the next lightning is random: 0.8 to 1.5 gaps.
    constexpr float LIGHTNING_REARM_BASE = -0.8f;
    constexpr float LIGHTNING_REARM_SPAN = 0.7f;
    // The distance of the light from the puff, in metres.
    constexpr float LIGHTNING_DIR_LENGTH = 5.0f;

    // A puff farther from the centre than this factor of the cloud radius disappears.
    constexpr float CLOUDS_CULL_SLACK = 1.02f;
    // A new puff deeper in an exclusion zone stays hidden.
    constexpr float CLOUDS_EXCLUSION_DEPTH = 0.9f;

    // 35 degrees.
    constexpr float CLOUDS_NEAR_FADE_HALF_ANGLE = 0.6108652551968893f;

    // Puffs deeper than this share of the distance to the centre fade out toward the edge of the
    // sphere, from this share of the radius on.
    constexpr float CLOUDS_FAR_FADE_DEPTH_SHARE = 0.8f;
    constexpr float CLOUDS_EDGE_FADE_RADIUS_SHARE = 0.7f;
    constexpr float CLOUDS_MIN_ALPHA = 0.02f;
    constexpr int CLOUDS_ALPHA_REF = 5;
    constexpr int VERTICES_PER_PUFF = 6;

    // The picture of a lightning segment is this much longer than half the segment.
    constexpr float LIGHTNING_QUAD_SCALE = 1.15f;
    // An older segment is not drawn.
    constexpr int LIGHTNING_SEGMENT_MAX_AGE = 3;

    // [Fixes] nebula_cloud_dest_blend. Clouds without an alpha channel then set both blend factors.
    // Without the fix the destination factor of the draw before stays.
    bool s_FixNebulaCloudDestBlend = false;

    const DecompExtended::Key NEBULA_CLOUD_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "nebula_cloud_dest_blend", &s_FixNebulaCloudDestBlend, false,
                             DecompExtended::SIDE_CLIENT,
                             "Nebula clouds whose puff texture has no alpha channel blend as "
                             "source plus destination times the inverse source colour. Off, as "
                             "in the original, they keep the destination factor of the previous "
                             "draw."),
    };

    DecompExtended::Registration s_NebulaCloudFixKeysRegistration(NEBULA_CLOUD_FIX_KEYS);

    // Negative: the seconds until the next flash.
    float RandomLightningWait(float gap)
    {
        return (LIGHTNING_REARM_BASE - RandomFraction() * LIGHTNING_REARM_SPAN) * gap;
    }
} // namespace

// Retail: 0x00550180
NebulaClouds::NebulaClouds() = default;

// Retail: 0x00552530
void NebulaClouds::SetDetail(float detail)
{
    float const missing = 1.0f - detail;
    m_DetailCountScale = CLOUDS_MIN_DETAIL_COUNT_SCALE * missing + detail;
    float const ease = 1.0f - missing * missing;
    m_DetailRadiusScale = (1.0f - ease) * CLOUDS_MIN_DETAIL_RADIUS_SCALE + ease;
}

// weights: the share of every shape.
// Retail: 0x00550040
void NebulaCloudPuff::Fill(Vector const& sample, float scale, ColorRGB const& colorA,
                           ColorRGB const& colorB, float const* weights, int weightCount)
{
    Position = sample;

    Size = (RandomFraction() * PUFF_SIZE_SPAN + PUFF_SIZE_MIN) * scale;

    float const tint = RandomFraction();
    Color = colorA * (1.0f - tint) + colorB * tint;

    int const rIndex = rand();
    ShapeIndex = (rIndex * weightCount) / RAND_RANGE;

    float const pick = RandomFraction();
    float running = 0.0f;
    for (int i = 0; i < weightCount; ++i)
    {
        running += weights[i];
        if (pick < running)
        {
            ShapeIndex = i;
            break;
        }
    }

    ViewDepth = 0.0f;
    LightningTimer = PUFF_LIGHTNING_OFF;
}

// New puffs, once the section is read.
// Retail: 0x00550b60
void NebulaClouds::RebuildBits()
{
    if (!m_Loaded)
        return;

    int const count = (int)((double)m_PuffCountINI * m_DetailCountScale + 0.5);
    m_Puffs.assign((size_t)(count > 0 ? count : 0), NebulaCloudPuff());

    for (NebulaCloudPuff& puff : m_Puffs)
    {
        Vector const sample = RandomInsideSphere(m_CloudRadius);
        float const scale = m_PuffRadius * m_DetailRadiusScale;
        puff.Fill(sample, scale,
                   m_PuffColorA,
                   m_PuffColorB,
                   m_PuffWeights, m_PuffShapeCount);

        puff.Velocity = RandomInsideSphere(m_PuffDrift);

        puff.LightningTimer = m_LightningDuration > 0.0f ? RandomLightningWait(m_LightningGap)
                                                         : PUFF_LIGHTNING_OFF;
        puff.Active = true;
    }
}

// Retail: 0x005524a0
void NebulaClouds::ApplyDetail(float detail)
{
    SetDetail(detail);
    RebuildBits();
}

// The farthest puff first.
void NebulaClouds::SortPuffsByDepth()
{
    bool swapped = true;
    while (swapped)
    {
        swapped = false;
        for (size_t j = 1; j < m_Puffs.size(); ++j)
        {
            if (m_Puffs[j - 1].ViewDepth < m_Puffs[j].ViewDepth)
            {
                std::swap(m_Puffs[j - 1], m_Puffs[j]);
                swapped = true;
            }
        }
    }
}

// A new place on the edge of the cloud sphere. False when the place is not allowed; the puff then
// stays inactive.
bool NebulaClouds::RespawnPuff(NebulaCloudPuff* puff, float visibility,
                               Exclusion::CNebulaExclusionZoneMgr* exclusionMgr)
{
    puff->Position = m_Centre + RandomOnUnitSphere() * m_CloudRadius;
    puff->Velocity = RandomInsideSphere(m_PuffDrift);

    // A place outside the nebula is allowed while the camera is far enough inside.
    if (visibility < m_AcceptVisibility &&
        (m_Owner == nullptr || m_Owner->GetImmersion(puff->Position) <= 0.0))
        return false;

    puff->Active = true;
    puff->Hidden = false;
    if (exclusionMgr != nullptr)
    {
        Exclusion::NebulaExclusionZone* hitZone;
        float depth = -1.0f;
        if (exclusionMgr->IsInExclusionZone(puff->Position, &hitZone, &depth, true) &&
            depth > CLOUDS_EXCLUSION_DEPTH)
            puff->Hidden = true;
    }
    return true;
}

// A puff flashes while its timer is between 0 and the duration of the lightning.
void NebulaClouds::UpdatePuffLightning(NebulaCloudPuff* puff, ICamera* camera, float dt)
{
    float const oldTimer = puff->LightningTimer;
    puff->LightningTimer += dt;
    if (oldTimer >= 0.0f)
    {
        if (puff->LightningTimer > m_LightningDuration)
            puff->LightningTimer = RandomLightningWait(m_LightningGap);
    }
    else if (puff->LightningTimer >= 0.0f)
    {
        // The lightning starts. The light comes from a random direction square to the view.
        puff->LightningAnchor = puff->Position;
        Matrix const look = LookMatrix(puff->LightningAnchor - *camera->GetPosition());
        float const angle = RandomFraction() * TWO_PI_FLOAT;
        Vector const inPlane = {cosf(angle), sinf(angle), 0.0f};
        puff->LightningDir = RotateVector(look, inPlane) * LIGHTNING_DIR_LENGTH;

        // Keeps the sequence of random numbers.
        rand();
    }

    if (puff->LightningTimer >= 0.0f)
        puff->LightningFlash = RandomFraction() * RandomFraction();
}

// visibility: 0 to 1, how far the camera is inside. exclusionMgr may be null.
// Retail: 0x00550d40
void NebulaClouds::Update(ICamera* camera, float dt, float visibility,
                          Exclusion::CNebulaExclusionZoneMgr* exclusionMgr)
{
    if (!m_Loaded)
        return;

    int const puffCount = (int)m_Puffs.size();
    int budget = (int)(visibility / m_BudgetVisibility * (float)puffCount);
    m_PuffBudget = budget;
    if (budget < 0)
        m_PuffBudget = 0;
    else if (budget > puffCount)
        m_PuffBudget = puffCount;

    if (visibility > m_FullVisibility)
        m_Fade = 1.0f;
    else if (visibility <= 0.0f)
        m_Fade = 0.0f;
    else
        m_Fade = visibility / m_FullVisibility;

    m_CentreAhead = m_NearFadeReach + m_CloudRadius;
    m_Centre = TransformPoint(camera->GetTransform(), {0.0f, 0.0f, -m_CentreAhead});
    float const cullDistSq = m_CloudRadius * m_CloudRadius * CLOUDS_CULL_SLACK;

    int active = 0;
    for (NebulaCloudPuff& puff : m_Puffs)
    {
        if (m_Fade <= 0.0f)
        {
            puff.Active = false;
            puff.Hidden = true;
        }
        if (!puff.Active)
            continue;
        Vector const fromCentre = puff.Position - m_Centre;
        if (Dot(fromCentre, fromCentre) > cullDistSq)
        {
            puff.Active = false;
            puff.Hidden = true;
        }
        else
            ++active;
    }

    SortPuffsByDepth();

    for (NebulaCloudPuff& puff : m_Puffs)
    {
        // A few puffs appear in every frame until the layer is full.
        if (!puff.Active && active < m_PuffBudget && RespawnPuff(&puff, visibility, exclusionMgr))
            ++active;

        if (!puff.Active || puff.Hidden)
            continue;

        if (m_LightningDuration > 0.0f)
            UpdatePuffLightning(&puff, camera, dt);

        puff.Position += puff.Velocity * dt;
    }

    m_ActiveCount = active;
}

// All puffs get a new place around the centre.
// Retail: 0x005513b0
void NebulaClouds::RegenExcluded(void* exclusionCtx)
{
    Exclusion::CNebulaExclusionZoneMgr* const exclMgr =
        static_cast<Exclusion::CNebulaExclusionZoneMgr*>(exclusionCtx);
    for (int i = 0; i < (int)m_Puffs.size(); ++i)
    {
        NebulaCloudPuff* const puff = &m_Puffs[i];
        if (i >= m_PuffBudget)
        {
            puff->Active = false;
            puff->Hidden = true;
            continue;
        }

        puff->Position = m_Centre + RandomInsideSphere(m_CloudRadius);
        puff->Velocity = RandomInsideSphere(m_PuffDrift);

        Universe::IZoneImmersion const* const zone = m_Owner;
        if (zone == nullptr ||
            !(zone->GetImmersion(puff->Position) > 0.0))
        {
            puff->Active = false;
            puff->Hidden = true;
            continue;
        }

        puff->Active = true;
        puff->Hidden = false;
        if (exclMgr == nullptr)
            continue;

        Exclusion::NebulaExclusionZone* hitZone = nullptr;
        float hitDist = -1.0f;
        if (exclMgr->IsInExclusionZone(puff->Position, &hitZone,
                                          &hitDist, true) &&
            hitDist > CLOUDS_EXCLUSION_DEPTH)
        {
            puff->Hidden = true;
        }
    }
}

// How far ahead of the camera the near fade reaches.
void NebulaClouds::ComputeNearFadeReach()
{
    m_NearFadeReach = 0.0f;
    if (m_NearFadeStart <= 0.0f)
        return;

    float const slope = tanf(CLOUDS_NEAR_FADE_HALF_ANGLE);
    float ahead = m_CloudRadius * 0.8f / slope - m_NearFadeStart;
    float const halfWidth = (slope * m_NearFadeStart + m_PuffRadius * 1.2f) * 1.25f;
    if (halfWidth <= m_CloudRadius)
    {
        // The puffs do not go beyond the edge of the cloud sphere.
        ahead = std::min<float>(
            ahead, sqrtf((m_CloudRadius - halfWidth) * (m_CloudRadius + halfWidth)));
    }
    m_NearFadeReach = std::max<float>(ahead + m_NearFadeStart - m_CloudRadius, 0.0f);
}

// shapes: the shapes of the nebula.
// Retail: 0x00550240
void NebulaClouds::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    if (m_Loaded)
    {
        m_Puffs.clear();
        m_PuffCountINI = 0;
        m_Loaded = false;
    }

    // puff_colora, puff_colorb and puff_shape have no default.
    m_DisableLightningFlash = false;
    m_Up = Normalize({1.0f, 1.0f, 0.0f});
    m_LightningIntensity = 1.0f;
    m_PuffRadius = 50.0f;
    m_PuffMaxAlpha = 0.75f;
    m_LightningDuration = 0.0f;
    m_PuffDrift = 0.0f;
    m_MaxDistance = 1500.0f;
    m_PuffShapeCount = 0;
    for (int i = 0; i < NEBULA_SHAPE_CAPACITY; ++i)
        m_PuffWeights[i] = 1.0f;
    m_NearFadeStart = 50.0f;
    m_NearFadeEnd = 100.0f;
    m_FullVisibility = 0.1f;
    m_BudgetVisibility = 0.3f;
    m_AcceptVisibility = 0.3f;

    int colorCount = 0;
    while (reader.ReadValue())
    {
        if (reader.IsValue("puff_count"))
        {
            m_PuffCountINI = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_radius"))
        {
            m_PuffRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_colora") || reader.IsValue("puff_colorb"))
        {
            // Both keys fill the next of the two colours, in the order of the file. With only one,
            // both colours are the same.
            if (colorCount < 2)
            {
                ColorRGB const color = ReadColor255(reader);
                if (colorCount == 0)
                    m_PuffColorA = color;
                m_PuffColorB = color;
                ++colorCount;
            }
        }
        else if (reader.IsValue("puff_shape"))
        {
            // At most eight. A shape that was not found is not drawn.
            if (m_PuffShapeCount < NEBULA_SHAPE_CAPACITY)
            {
                char const* const name = reader.GetValueString();
                TexShape* const shape = shapes->Find(name);
                if (shape == nullptr)
                {
                    char const* const file = reader.GetFileName();
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: Texture Shape (%s) not found for [Clouds] in "
                          "file (%s)",
                          __FILE__, __LINE__, reader.GetValueString(), file);
                }
                m_PuffShapes[m_PuffShapeCount] = shape;
                ++m_PuffShapeCount;
            }
        }
        else if (reader.IsValue("puff_weights"))
        {
            for (int i = 0; i < m_PuffShapeCount; ++i)
                m_PuffWeights[i] = reader.GetValueFloat(i);
        }
        else if (reader.IsValue("puff_opacity"))
        {
            // Has no effect.
        }
        else if (reader.IsValue("puff_max_alpha"))
        {
            m_PuffMaxAlpha = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_drift"))
        {
            m_PuffDrift = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_color"))
        {
            m_LightningColor = ReadColor255(reader);
        }
        else if (reader.IsValue("lightning_gap"))
        {
            m_LightningGap = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_duration"))
        {
            m_LightningDuration = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_intensity"))
        {
            m_LightningIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_distance"))
        {
            m_MaxDistance = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("near_fade_distance"))
        {
            // The nearer distance must come first.
            m_NearFadeStart = reader.GetValueFloat(0);
            m_NearFadeEnd = reader.GetValueFloat(1);
            if (m_NearFadeEnd < m_NearFadeStart)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                      __FILE__, __LINE__, "near_fade_distances are flipped");
                float const farValue = m_NearFadeEnd;
                m_NearFadeEnd = m_NearFadeStart;
                m_NearFadeStart = farValue;
            }
        }
        else if (reader.IsValue("disable_lightning_flash"))
        {
            m_DisableLightningFlash = (int)reader.GetValueFloat(0) != 0;
        }
        // No effect: lightning_shape, lightning_size, no_cloud_blend, zwrite_clouds,
        // disable_clouds, disable_wisps, disable_lightning_bolts, disable_batcher.
    }

    if (m_PuffShapeCount == 0)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Clouds] has no puff_shape; its clouds are not drawn\n",
                __FILE__, __LINE__,
                reader.GetFileName());
    }

    m_Loaded = true;
    NormalizeWeights(m_PuffWeights, m_PuffShapeCount);

    m_PuffBudget = m_PuffCountINI;
    m_CloudRadius = m_MaxDistance * 0.5f + m_PuffRadius;
    RebuildBits();

    ComputeNearFadeReach();
}

namespace
{
    // Pairs of a state and a value up to a state of 0.
    unsigned long const RS_CLOUDS_DRAW[] = {D3DRS_COLORVERTEX, TRUE,
                                           D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1, 0};
    unsigned long const RS_CLOUDS_RESTORE[] = {D3DRS_COLORVERTEX, FALSE, 0};
    unsigned long const TSS_CLOUDS0[] = {D3DTSS_COLOROP, D3DTOP_MODULATE,
                                         D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                         D3DTSS_COLORARG2, D3DTA_DIFFUSE,
                                         D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                         D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                         D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    unsigned long const TSS_CLOUDS1[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                         D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                         D3DTSS_COLORARG2, D3DTA_CURRENT,
                                         D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                         D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                         D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    bool LockPuffVertices(int vertTotal, VertexMemoryLock& desc, BillboardVertexCursor& posCursor,
                          BillboardVertexCursor& diffCursor, BillboardVertexCursor& uvCursor)
    {
        if (DALib::g_VertexBuffer->LockVertexMemory(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, (unsigned int)vertTotal,
                                                   &desc) != GR_OK)
            return false;
        unsigned const fvf = (unsigned)desc.Listing.Fvf;
        unsigned char* const base = static_cast<unsigned char*>(desc.Vertices);
        int const stride = (int)FvfStride(fvf);
        unsigned const colorOffset = FvfPositionSize(fvf) + FvfNormalSize(fvf);
        posCursor.Ptr = base;
        posCursor.Stride = stride;
        diffCursor.Ptr = base + colorOffset;
        diffCursor.Stride = stride;
        uvCursor.Ptr = base + colorOffset + FvfColorSize(fvf);
        uvCursor.Stride = stride;
        return true;
    }
} // namespace

// All puffs use the texture of the first shape. The depths stored here sort the puffs in the next
// update.
// Retail: 0x00551500
void NebulaClouds::DrawClouds(CSpaceCamera* camera, void* exclusionCtx)
{
    // The view jumped.
    if (camera->Cut)
        RegenExcluded(exclusionCtx);

    if (!m_Loaded)
        return;
    if (m_ActiveCount == 0)
        return;
    if (m_PuffShapes[0] == nullptr)
        return;

    Transform const camXform = camera->GetTransform();
    UpdateBillboardAxes(m_Up, camXform.rotation);

    int const vertTotal = (int)m_Puffs.size() * VERTICES_PER_PUFF;
    int vertCount = 0;

    BillboardVertexCursor posCursor((int)sizeof(Vector));
    BillboardVertexCursor diffCursor((int)sizeof(unsigned));
    BillboardVertexCursor uvCursor((int)(2 * sizeof(float)));
    bool locked = false;

    TexShape* const shape0 = m_PuffShapes[0];
    bool const alphaFlag = ShapeHasAlpha(*shape0);

    IRenderPipeline* const pipe = DALib::g_Pipeline;

    for (unsigned long const* pair = RS_CLOUDS_DRAW; pair[0] != 0; pair += 2)
        pipe->SetRenderState((D3DRENDERSTATETYPE)pair[0], (int)pair[1]);

    int savedLighting = 0;
    pipe->GetRenderState(D3DRS_LIGHTING, &savedLighting);
    pipe->SetRenderState(D3DRS_LIGHTING, FALSE);
    int savedCullMode = 0;
    pipe->GetRenderState(D3DRS_CULLMODE, &savedCullMode);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    pipe->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);

    {
        Transform ident;
        TransformSetIdentity(ident);
        Win3DBindModelview(nullptr, &ident);
    }

    // Without [Fixes] nebula_cloud_dest_blend the destination factor is not set.
    if (alphaFlag)
    {
        pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    }
    else
    {
        pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        if (s_FixNebulaCloudDestBlend)
            pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCCOLOR);
        else
            pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_INVSRCCOLOR);
    }

    pipe->SetTextureStageTexture(0, shape0->GetGPUHandle(0));

    for (unsigned long const* pair = TSS_CLOUDS0; pair[0] != 0; pair += 2)
        pipe->SetTextureStageState(0, (int)pair[0], (int)pair[1]);
    for (unsigned long const* pair = TSS_CLOUDS1; pair[0] != 0; pair += 2)
        pipe->SetTextureStageState(1, (int)pair[0], (int)pair[1]);

    int savedAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, CLOUDS_ALPHA_REF);

    // The puffs turn with the camera around the view axis.
    Vector const viewUp = InverseRotateVector(camXform.rotation, m_Up);
    Vector const up = Normalize({viewUp.x, viewUp.y, 0.0f});
    Vector const right = {up.y, -up.x, 0.0f};

    float const farFadeDepth = m_CentreAhead * CLOUDS_FAR_FADE_DEPTH_SHARE;
    float const edgeRadius = m_CloudRadius * CLOUDS_EDGE_FADE_RADIUS_SHARE;
    float const radiusSq = m_CloudRadius * m_CloudRadius;
    float const edgeRadiusSq = edgeRadius * edgeRadius;
    Vector const viewCentre = {0.0f, 0.0f, -m_CentreAhead};

    VertexMemoryLock desc = {};
    for (NebulaCloudPuff& puff : m_Puffs)
    {
        float alpha = m_PuffMaxAlpha * m_Fade;
        if (!puff.Active || puff.Hidden)
            continue;

        Vector const centre = InverseTransformPoint(camXform, puff.Position);
        float const depth = -centre.z;
        puff.ViewDepth = depth;

        if (depth <= m_NearFadeStart)
            continue;
        if (depth > farFadeDepth)
        {
            Vector const fromCentre = centre - viewCentre;
            float const distSq = Dot(fromCentre, fromCentre);
            if (distSq > radiusSq)
                continue;
            if (distSq > edgeRadiusSq)
                alpha *= (radiusSq - distSq) / (radiusSq - edgeRadiusSq);
        }
        if (depth < m_NearFadeEnd)
            alpha *= (depth - m_NearFadeStart) / (m_NearFadeEnd - m_NearFadeStart);
        if (alpha < CLOUDS_MIN_ALPHA)
            continue;

        unsigned const diffuse = PuffDiffuse(puff, alpha, alphaFlag);

        // One lock for all puffs.
        if (!locked)
        {
            locked = LockPuffVertices(vertTotal, desc, posCursor, diffCursor, uvCursor);
            if (!locked)
                break;
        }

        TexShape const* const shape = m_PuffShapes[puff.ShapeIndex];
        if (shape == nullptr)
            continue;

        Vector const halfUp = up * puff.Size;
        Vector const halfRight = right * puff.Size;
        Vector const c0 = centre - halfRight - halfUp;
        Vector const c1 = centre + halfRight - halfUp;
        Vector const c2 = centre + halfRight + halfUp;
        Vector const c3 = centre - halfRight + halfUp;

        Vector const pos[VERTICES_PER_PUFF] = {c0, c1, c2, c2, c3, c0};
        float const us[VERTICES_PER_PUFF] = {shape->u0, shape->u1, shape->u1, shape->u1, shape->u0, shape->u0};
        float const vs[VERTICES_PER_PUFF] = {shape->v0, shape->v0, shape->v1, shape->v1, shape->v1, shape->v0};
        for (int vert = 0; vert < VERTICES_PER_PUFF; ++vert)
        {
            *reinterpret_cast<Vector*>(posCursor.Ptr) = pos[vert];
            *reinterpret_cast<unsigned*>(diffCursor.Ptr) = diffuse;
            float* const outUV = reinterpret_cast<float*>(uvCursor.Ptr);
            outUV[0] = us[vert];
            outUV[1] = vs[vert];
            posCursor.Ptr += posCursor.Stride;
            diffCursor.Ptr += diffCursor.Stride;
            uvCursor.Ptr += uvCursor.Stride;
        }

        vertCount += VERTICES_PER_PUFF;
    }

    if (locked)
    {
        DALib::g_VertexBuffer->UnlockVertexMemory(&desc);
        pipe->DrawPrimitiveVB(D3DPT_TRIANGLELIST, desc.Listing.VertexBuffer, (unsigned int)desc.Listing.BaseVertex,
                              (unsigned int)vertCount, nullptr);
    }

    pipe->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
    pipe->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    pipe->SetRenderState(D3DRS_LIGHTING, savedLighting);
    pipe->SetRenderState(D3DRS_CULLMODE, savedCullMode);
    for (unsigned long const* pair = RS_CLOUDS_RESTORE; pair[0] != 0; pair += 2)
        pipe->SetRenderState((D3DRENDERSTATETYPE)pair[0], (int)pair[1]);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
}

// Without an alpha channel the colour fades.
unsigned NebulaClouds::PuffDiffuse(NebulaCloudPuff const& puff, float alpha, bool hasAlpha) const
{
    ColorRGB color = puff.Color;
    if (!m_DisableLightningFlash && m_LightningIntensity > 0.0f && puff.LightningTimer >= 0.0f)
        color = CapAtOne(color + m_LightningColor * (puff.LightningFlash * m_LightningIntensity));

    return hasAlpha ? PackD3DColor(color, alpha) : PackD3DColor(color * alpha, 1.0f);
}

namespace
{
    // The DXT formats.
    // Retail: 0x00552420
    bool TextureFormatHasAlpha(int formatID)
    {
        if (formatID >= TEXTURE_FORMAT_DXT1 && formatID <= TEXTURE_FORMAT_DXT5)
            return true;
        return (PixelFormatGetDesc(formatID)->AlphaPresent & 0xff) != 0;
    }
} // namespace

bool ShapeHasAlpha(TexShape& shape)
{
    if (shape.AlphaCache < 0)
    {
        int format = PixelFormatFromD3D(D3DFMT_UNKNOWN);
        DALib::g_TextureLib->GetGroupPixelFormat(shape.Texture, nullptr, &format);
        shape.AlphaCache = TextureFormatHasAlpha(format) ? 1 : 0;
    }
    return shape.AlphaCache != 0;
}

void NormalizeWeights(float* weights, int count)
{
    float sum = 0.0f;
    for (int i = 0; i < count; ++i)
        sum += weights[i];
    for (int i = 0; i < count; ++i)
        weights[i] /= sum;
}

// Retail: 0x00552570
void NebulaLightning::LoadINI(INIReader& reader)
{
    Zone = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
            Gap = reader.GetValueFloat(0);
        else if (reader.IsValue("color"))
        {
            Color = ReadColor255(reader);
        }
        else if (reader.IsValue("size"))
            Size = reader.GetValueFloat(0);
        else if (reader.IsValue("duration"))
            Duration = reader.GetValueFloat(0);
    }
    Texture = nullptr;
    // Freelancer.exe never changes the timer afterwards, so a lightning with a positive gap stays
    // dark.
    Active = true;
    Timer = RandomLightningWait(Gap);
}

// Retail: 0x005526d0
void NebulaLightning::Disable()
{
    Active = false;
}

namespace
{
    // A segment as a picture that faces the camera.
    // Retail: 0x005526f0
    void LightningDrawSegment(NebulaLightningSegment const& segment, Vector const& eye)
    {
        Vector const mid = (segment.a + segment.b) * 0.5f;
        Vector const along = (segment.a - mid) * LIGHTNING_QUAD_SCALE;
        Vector const across =
            Normalize(Cross(segment.b - segment.a, eye - segment.a)) * Length(along);
        Vector const corners[4] = {mid + along, mid + across, mid - along, mid - across};

        float const* const uvBase = segment.UVs;

        Win3DTexCoord2f(uvBase[2], uvBase[3]);
        Win3DVertex3f(corners[0].x, corners[0].y, corners[0].z);
        Win3DTexCoord2f(uvBase[4], uvBase[3]);
        Win3DVertex3f(corners[1].x, corners[1].y, corners[1].z);
        Win3DTexCoord2f(uvBase[4], uvBase[5]);
        Win3DVertex3f(corners[2].x, corners[2].y, corners[2].z);
        Win3DTexCoord2f(uvBase[2], uvBase[5]);
        Win3DVertex3f(corners[3].x, corners[3].y, corners[3].z);
    }

} // namespace

// Nothing sets the texture of the lightning, so nothing is drawn. Freelancer 1.1 crashes here when
// the gap is not positive.
// Retail: 0x005529b0
void NebulaLightning::Draw(ICamera* camera)
{
    if (!Active || Timer < 0.0f || Texture == nullptr)
        return;

    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
    Win3DSetDepthWrite(false);

    ColorRGB const flash = Color * (RandomFraction() * Intensity);

    Win3DApplyCamera(camera);

    Win3DBindTexture(Texture->GetGPUHandle(0));

    Win3DColor3f(flash.r, flash.g, flash.b);
    Win3DBegin(WIN3D_QUADS);

    for (int i = 0; i < LIGHTNING_SEGMENT_COUNT; ++i)
    {
        if (SegmentAge[i] < LIGHTNING_SEGMENT_MAX_AGE)
            LightningDrawSegment(Segments[i], *camera->GetPosition());
    }

    Win3DEnd();
    Win3DSetDepthWrite(true);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);
}
