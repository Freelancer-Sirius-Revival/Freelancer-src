// The nebula's cloud puffs (NebulaClouds: the [Clouds] section, the per-frame update, the puff
// table and its draw) and the lightning flashes (NebulaLightning). The nebula (NebulaEffect.cpp)
// and the planetary ring (TexturePanels.cpp) each own cloud layers.
//
// The classes are declared in NebulaEffect.h.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "NebulaEffect.h"
#include "NebulaEffectInternal.h"
#include "Decomp/BitCast.h"
#include "Common/ColorRGB.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Common/ClientMath.h"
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
#include "Space/Effects/EffectVertexBatch.h"
#include "Core/PerfOptions.h"
#include "Render/RenderPipeline.h"
#include "Resources/StringIDs.h"
#include "Common/DecompExtended.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <cmath>
#include <cstddef>
#include <cstring>

CI3DMathEngine* g_CloudsMath = nullptr; // NebulaEffect.h

// Constants local to this file.
namespace
{
    // SetDetail: at detail 0 a block keeps this share of its puffs and of its puff radius.
    constexpr float CLOUDS_MIN_DETAIL_COUNT_SCALE = 0.5f;
    constexpr float CLOUDS_MIN_DETAIL_RADIUS_SCALE = 0.707f;

    // A puff's size is puff_radius * detail times a random factor in
    // [PUFF_SIZE_MIN, PUFF_SIZE_MIN + PUFF_SIZE_SPAN): 0.8 to 1.2.
    constexpr double PUFF_SIZE_MIN = (double)0.8f;
    constexpr double PUFF_SIZE_SPAN = (double)(1.2f - 0.8f);

    // A puff's lightning timer while lightning_duration is not positive.
    constexpr float PUFF_LIGHTNING_OFF = -1.0f;

    // The puff and nebula [Lightning] countdowns restart at
    // (LIGHTNING_REARM_BASE - rand fraction * LIGHTNING_REARM_SPAN) * gap: 0.8 to 1.5 gaps.
    constexpr double LIGHTNING_REARM_BASE = (double)(-0.8f);
    constexpr double LIGHTNING_REARM_SPAN = (double)0.7f;
    // Length of a puff's lightning direction.
    constexpr float LIGHTNING_DIR_LENGTH = 5.0f;

    // Update: a puff farther from the centre than the cloud radius times this is culled.
    constexpr float CLOUDS_CULL_SLACK = 1.02f;
    // A respawned puff inside an exclusion zone deeper than this stays hidden.
    constexpr float CLOUDS_EXCLUSION_DEPTH = 0.9f;

    // ParseINI: half the view angle of the near fade reach, 35 degrees in radians.
    constexpr double CLOUDS_NEAR_FADE_HALF_ANGLE = 0.6108652551968893;

    // DrawClouds: puffs deeper than this share of the centre distance fade out towards the
    // cloud sphere's edge, starting at this share of the cloud radius.
    constexpr float CLOUDS_FAR_FADE_DEPTH_SHARE = 0.8f;
    constexpr float CLOUDS_EDGE_FADE_RADIUS_SHARE = 0.7f;
    // A puff fainter than this is not drawn.
    constexpr double CLOUDS_MIN_ALPHA = 0.02;
    // D3DRS_ALPHAREF while the clouds draw.
    constexpr int CLOUDS_ALPHA_REF = 5;
    // Each puff is two triangles.
    constexpr int VERTICES_PER_PUFF = 6;

    // A lightning bolt quad reaches this far past the segment's half length.
    constexpr float LIGHTNING_QUAD_SCALE = 1.15f;
    // A bolt segment draws while its age is below this.
    constexpr int LIGHTNING_SEGMENT_MAX_AGE = 3;

    // Clouds whose texture has no alpha channel blend as ONE, INVSRCCOLOR ([Fixes]
    // nebula_cloud_dest_blend); off, the second store sets SRCBLEND again and DESTBLEND keeps
    // the previous draw's value.
    bool s_FixNebulaCloudDestBlend = false;

    const DecompExtended::Key NEBULA_CLOUD_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "nebula_cloud_dest_blend", &s_FixNebulaCloudDestBlend, false,
                             DecompExtended::SIDE_CLIENT,
                             "Nebula clouds whose puff texture has no alpha channel get their "
                             "source blend factor set twice in the original and keep the "
                             "destination factor of whatever was drawn before them. On, they "
                             "blend as source plus destination times the inverse source colour, "
                             "the factors the original meant to set."),
    };

    DecompExtended::Registration s_NebulaCloudFixKeysRegistration(NEBULA_CLOUD_FIX_KEYS);
} // namespace

// Only these fields; the rest of the block keeps what operator new left there until the
// [Clouds] parse. The puff shapes start empty: a [Clouds] section with no puff_shape fills none
// of them, and DrawClouds then finds no first shape.
// Retail: 0x00550180
void NebulaClouds::Construct()
{
    for (int i = 0; i < NEBULA_SHAPE_CAPACITY; ++i)
        m_PuffShapes[i] = nullptr;
    m_DetailCountScale = 1.0f;
    m_DetailRadiusScale = 1.0f;
    m_Centre[0] = 0.0f;
    m_Centre[1] = 0.0f;
    m_Centre[2] = 0.0f;
    m_PuffTable = nullptr;
    m_PuffCountINI = 0;
    m_PuffCount = 0;
    m_Owner = nullptr;
    m_Loaded = 0;
    m_DisableBatcher = 0;
}

// On the FPU: a = 1.0f - d; m_DetailCountScale = float(CLOUDS_MIN_DETAIL_COUNT_SCALE * a + d);
// m_DetailRadiusScale = float((1.0f - e) * CLOUDS_MIN_DETAIL_RADIUS_SCALE + e), e = 1.0f - a * a.
// No test of `this`.
// Retail: 0x00552530
void NebulaClouds::SetDetail(float detail)
{
    double const a = 1.0f - (double)detail;
    m_DetailCountScale = (float)(CLOUDS_MIN_DETAIL_COUNT_SCALE * a + detail);
    double const ease = 1.0f - a * a;
    m_DetailRadiusScale = (float)((1.0f - ease) * CLOUDS_MIN_DETAIL_RADIUS_SCALE + ease);
}

// Free every non-null puff of m_PuffTable (m_PuffCount re-read each step) and null its slot,
// then free the table. No test of the table pointer; m_PuffCountINI / m_Loaded are left alone.
// Retail: 0x00550cf0
void NebulaClouds::FreePuffTable()
{
    for (int i = 0; i < m_PuffCount; ++i)
    {
        if (m_PuffTable[i] != nullptr)
            operator delete(m_PuffTable[i]);
        m_PuffTable[i] = nullptr;
    }
    operator delete(m_PuffTable);
    m_PuffTable = nullptr;
}

// Drop the puffs and reset the configured count so the next section starts empty.
// Retail: 0x005501e0
void NebulaClouds::ReleaseBits()
{
    if (m_Loaded == 0)
        return;
    FreePuffTable();
    m_PuffCountINI = 0;
    m_Loaded = 0;
}

// Pick a fallback shape uniformly before the weighted draw, which may leave that choice intact.
// Retail: 0x00550040
void NebulaCloudPuff::Fill(Vector const& sample, float scale, Vector const& minCorner,
                           Vector const& maxCorner, float const* weights, int weightCount)
{
    Position = sample;

    int const rSize = rand();
    Size = (float)(
        ((double)rSize * RAND_SCALE * PUFF_SIZE_SPAN +
         PUFF_SIZE_MIN) *
        scale);

    // x is rounded once after the add; y and z add minCorner to the rounded product.
    float const dx = maxCorner.x - minCorner.x;
    float const dy = maxCorner.y - minCorner.y;
    float const dz = maxCorner.z - minCorner.z;
    int const rTint = rand();
    double const t = (double)rTint * RAND_SCALE;
    float const py = (float)(dy * t);
    float const pz = (float)(dz * t);
    Color.r = (float)(dx * t + minCorner.x);
    Color.g = py + minCorner.y;
    Color.b = pz + minCorner.z;

    int const rIndex = rand();
    ShapeIndex = (rIndex * weightCount) / RAND_RANGE;

    // The weights accumulate on the FPU; the first running sum strictly above the pick
    // replaces ShapeIndex.
    int const rPick = rand();
    float const pick = (float)((double)rPick * RAND_SCALE);
    double running = 0.0f;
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

// Rebuild the puff table while m_Loaded is set.
// Retail: 0x00550b60
void NebulaClouds::RebuildBits()
{
    if (m_Loaded == 0)
        return;

    // The table is the one pointer tested here.
    if (m_PuffTable != nullptr)
        FreePuffTable();

    int const count = (int)(
        (double)m_PuffCountINI * m_DetailCountScale +
        0.5f);
    m_PuffCount = count;
    NebulaCloudPuff** const table =
        static_cast<NebulaCloudPuff**>(operator new((unsigned)count * sizeof(NebulaCloudPuff*)));
    m_PuffTable = table;

    for (int i = 0; i < m_PuffCount; ++i)
    {
        NebulaCloudPuff* puff = static_cast<NebulaCloudPuff*>(operator new(sizeof(NebulaCloudPuff)));
        if (puff != nullptr)
        {
            puff->Active = 0;
            puff->Hidden = 0;
        }
        table[i] = puff;

        Vector const sample = RandomInsideSphere(m_CloudRadius);
        float const scale = m_PuffRadius * m_DetailRadiusScale;
        puff->Fill(sample, scale,
                   m_PuffColorA,
                   m_PuffColorB,
                   m_PuffWeights, m_PuffShapeCount);

        Vector const drift = RandomInsideSphere(m_PuffDrift);
        puff->Velocity[0] = drift.x;
        puff->Velocity[1] = drift.y;
        puff->Velocity[2] = drift.z;

        // A lightning duration <= 0 or unordered gives PUFF_LIGHTNING_OFF.
        if (!(m_LightningDuration > 0.0f))
        {
            puff->LightningTimer = PUFF_LIGHTNING_OFF;
        }
        else
        {
            int const rPhase = rand();
            puff->LightningTimer = (float)(
                (LIGHTNING_REARM_BASE -
                 (double)rPhase * RAND_SCALE * LIGHTNING_REARM_SPAN) *
                m_LightningGap);
        }
        puff->Active = 1;
    }
}

// Frees the table without the m_Loaded test, then the SetDetail factors and RebuildBits
// (which tests m_Loaded itself). No test of `this`.
// Retail: 0x005524a0
void NebulaClouds::ApplyDetail(float detail)
{
    FreePuffTable();
    SetDetail(detail);
    RebuildBits();
}

// Helpers local to this file.
namespace
{
    // Puff sort direction (initialised 1, read only by Update). Non-zero sorts the table by
    // descending ViewDepth, zero by ascending.
    int s_CloudsSortDescending = 1;

    // g_CloudsMath, see NebulaEffect.h.
    CI3DMathEngine* AcquireCloudsMath()
    {
        return MathEngineCached(g_CloudsMath);
    }
} // namespace

// visibility is the owner's fade (the nebula's m_InsideFade or the panels' visibility);
// manager is the nebula's exclusion manager, or null for the panels.
// Each puff drifts by its velocity; its lightning timer runs while lightning_duration is
// positive (NebulaCloudPuff).
// Retail: 0x00550d40
void NebulaClouds::Update(ICamera* camera, float dt, float visibility,
                          Exclusion::CNebulaExclusionZoneMgr* exclusionMgr)
{
    if (m_Loaded == 0)
        return;

    int const puffCount = m_PuffCount;
    int budget = (int)((double)visibility /
                                  (double)m_BudgetVisibility *
                                  (double)puffCount);
    m_PuffBudget = budget;
    if (budget < 0)
        m_PuffBudget = 0;
    else if (budget > puffCount)
        m_PuffBudget = puffCount;

    // Fade: an ordered visibility <= 0 gives 0.0; everything else below the full value
    // (including unordered) divides.
    float const fullVisibility = m_FullVisibility;
    if (visibility > fullVisibility)
        m_Fade = 1.0f;
    else if (visibility <= 0.0f)
        m_Fade = 0.0f;
    else
        m_Fade = visibility / fullVisibility;

    ICamera* const cam = camera;
    float const radius = m_CloudRadius;
    float const ahead = m_NearFadeReach + radius;
    m_CentreAhead = ahead;
    float cullDistSq = (float)((double)radius * radius *
                                          (double)CLOUDS_CULL_SLACK);
    Vector aheadLocal = {0.0f, 0.0f, -ahead};

    // m_Centre = the camera transform applied to that vector.
    Transform const camXf = cam->GetTransform();
    Vector centre;
    AcquireCloudsMath()->TransformXform(centre, camXf, aheadLocal);
    m_Centre[0] = centre.x;
    m_Centre[1] = centre.y;
    m_Centre[2] = centre.z;

    NebulaCloudPuff** const table = m_PuffTable;

    // Pass 1: cull.
    int active = 0;
    for (int i = 0; i < m_PuffCount; ++i)
    {
        NebulaCloudPuff* const puff = table[i];
        // An ordered fade <= 0 deactivates every puff.
        if (m_Fade <= 0.0f)
        {
            puff->Active = 0;
            puff->Hidden = 1;
        }
        if (puff->Active == 0)
            continue;
        // <= and unordered distances stay active.
        double const dx = (double)m_Centre[0] - puff->Position.x;
        double const dy = (double)m_Centre[1] - puff->Position.y;
        double const dz = (double)m_Centre[2] - puff->Position.z;
        double const distSq = dz * dz + dy * dy + dx * dx;
        if (distSq > cullDistSq)
        {
            puff->Active = 0;
            puff->Hidden = 1;
        }
        else
            ++active;
    }

    // The second pass lowers this to the nearest lightning anchor distance; nothing reads
    // the result.
    float nearestDistSq = (float)((double)m_LLightRange *
                                             m_LLightRange);

    // Bubble sort by ViewDepth until a pass makes no swap; unordered pairs never swap.
    for (;;)
    {
        if (m_PuffCount <= 1)
            break;
        int swaps = 0;
        for (int j = 1; j < m_PuffCount; ++j)
        {
            NebulaCloudPuff* const left = table[j - 1];
            NebulaCloudPuff* const right = table[j];
            float const l = left->ViewDepth;
            float const r = right->ViewDepth;
            bool const swap = s_CloudsSortDescending != 0 ? (l < r) : (l > r);
            if (swap)
            {
                table[j - 1] = right;
                ++swaps;
                table[j] = left;
            }
        }
        if (swaps <= 0)
            break;
    }

    // Pass 2: respawn, lightning, move.
    for (int i = 0; i < m_PuffCount; ++i)
    {
        // An inactive puff respawns while fewer than the budget are active.
        if (table[i]->Active == 0 && active < m_PuffBudget)
        {
            // On the sphere of radius R around the centre.
            float const spawnRadius = m_CloudRadius;
            Vector const onSphere = RandomOnUnitSphere();
            float const sz = (float)((double)spawnRadius * onSphere.z);
            Vector* const pos = &table[i]->Position;
            pos->x = (float)((double)spawnRadius * onSphere.x +
                                        m_Centre[0]);
            pos->y = (float)((double)spawnRadius * onSphere.y +
                                        m_Centre[1]);
            pos->z = (float)((double)sz + m_Centre[2]);

            Vector const vel = RandomInsideSphere(m_PuffDrift);
            table[i]->Velocity[0] = vel.x;
            table[i]->Velocity[1] = vel.y;
            table[i]->Velocity[2] = vel.z;

            // Visibility not below m_AcceptVisibility accepts outright; otherwise the owner
            // zone (m_Owner, null rejects) must report a density above 0 at the new position.
            bool accept = true;
            if (!(visibility >= m_AcceptVisibility))
            {
                Universe::IZoneImmersion const* const owner = m_Owner;
                if (owner == nullptr)
                    accept = false;
                else
                {
                    float const density =
                        (float)owner->GetImmersion(*pos);
                    if (!((double)density > 0.0))
                        accept = false;
                }
            }

            if (accept)
            {
                // Inside an exclusion zone deeper than 0.9 it stays hidden.
                ++active;
                table[i]->Active = 1;
                table[i]->Hidden = 0;
                if (exclusionMgr != nullptr)
                {
                    Exclusion::NebulaExclusionZone* hitZone;
                    float depth = -1.0f;
                    if (exclusionMgr->IsInExclusionZone(
                            table[i]->Position, &hitZone, &depth,
                            true) &&
                        depth > CLOUDS_EXCLUSION_DEPTH)
                        table[i]->Hidden = 1;
                }
            }
        }

        // Only active, visible puffs flash and move.
        NebulaCloudPuff* const puff = table[i];
        if (puff->Active == 0 || puff->Hidden != 0)
            continue;

        float* const timer = &puff->LightningTimer;
        float const period = m_LightningDuration;
        if (period > 0.0f)
        {
            // The branch is taken on the OLD timer value; < 0 and unordered go to the
            // zero-crossing test.
            float const oldTimer = *timer;
            *timer = (float)((double)dt + oldTimer);
            if (oldTimer >= 0.0f)
            {
                if (m_LLightRange > 0.0f)
                {
                    Vector const* const camPos = cam->GetPosition();
                    double const ax = (double)puff->LightningAnchor[0] - camPos->x;
                    double const ay = (double)puff->LightningAnchor[1] - camPos->y;
                    double const az = (double)puff->LightningAnchor[2] - camPos->z;
                    double const anchorDistSq = az * az + ay * ay + ax * ax;
                    if (anchorDistSq < nearestDistSq)
                        nearestDistSq = (float)anchorDistSq;
                }
                // Past the period the timer restarts negative.
                if (*timer > period)
                {
                    int const r = rand();
                    *timer = (float)(
                        (LIGHTNING_REARM_BASE -
                         (double)r * RAND_SCALE * LIGHTNING_REARM_SPAN) *
                        m_LightningGap);
                }
            }
            else if (*timer >= 0.0f)
            {
                // The timer just crossed zero: anchor = position; the lightning direction is
                // a random in-plane direction of LookMatrix(anchor - camera), length
                // LIGHTNING_DIR_LENGTH.
                puff->LightningAnchor[0] = puff->Position.x;
                puff->LightningAnchor[1] = puff->Position.y;
                puff->LightningAnchor[2] = puff->Position.z;
                const Vector* const camPos = cam->GetPosition();
                Vector toAnchor;
                toAnchor.x = puff->LightningAnchor[0] - camPos->x;
                toAnchor.y = puff->LightningAnchor[1] - camPos->y;
                toAnchor.z = puff->LightningAnchor[2] - camPos->z;
                Matrix const look = LookMatrix(toAnchor);

                int const rAngle = rand();
                double const angle = (double)rAngle * RAND_SCALE * (double)TWO_PI_FLOAT;
                Vector inPlane;
                inPlane.x = (float)cos(angle);
                inPlane.y = (float)sin(angle);
                inPlane.z = 0.0f;
                Vector dir;
                AcquireCloudsMath()->TransformMatrix(
                    dir, look, inPlane);
                float* const driftDir = puff->LightningDir;
                driftDir[0] = dir.x;
                driftDir[1] = dir.y;
                driftDir[2] = dir.z;
                double const len = sqrt((double)driftDir[0] * driftDir[0] +
                                        (double)driftDir[1] * driftDir[1] +
                                        (double)driftDir[2] * driftDir[2]);
                double const scale = (double)LIGHTNING_DIR_LENGTH / len;
                driftDir[0] = (float)(scale * driftDir[0]);
                driftDir[1] = (float)(scale * driftDir[1]);
                driftDir[2] = (float)(scale * driftDir[2]);

                int const rPhase = rand();
                puff->LightningPhase =
                    (float)((double)rPhase * RAND_SCALE);
            }

            // < 0 and unordered skip.
            if (*timer >= 0.0f)
            {
                int const flashRollA = rand();
                float const a = (float)((double)flashRollA * RAND_SCALE);
                int const flashRollB = rand();
                puff->LightningFlash = (float)(
                    (double)flashRollB * a * RAND_SCALE);
            }
        }

        float* const pos = &puff->Position.x;
        float const stepZ = (float)((double)dt * puff->Velocity[2]);
        pos[0] = (float)((double)dt * puff->Velocity[0] + pos[0]);
        pos[1] = (float)((double)dt * puff->Velocity[1] + pos[1]);
        pos[2] = (float)((double)stepZ + pos[2]);
    }

    m_ActiveCount = active;
}

// exclusionCtx is the nebula's exclusion manager: re-seed every puff of the table around
// m_Centre. No test of `this`, the table or a puff.
// Retail: 0x005513b0
void NebulaClouds::RegenExcluded(void* exclusionCtx)
{
    Exclusion::CNebulaExclusionZoneMgr* const exclMgr =
        static_cast<Exclusion::CNebulaExclusionZoneMgr*>(exclusionCtx);
    for (int i = 0; i < m_PuffCount; ++i)
    {
        NebulaCloudPuff* const puff = m_PuffTable[i];
        // Past m_PuffBudget -> hidden.
        if (i >= m_PuffBudget)
        {
            puff->Active = 0;
            puff->Hidden = 1;
            continue;
        }

        Vector const sample = RandomInsideSphere(m_CloudRadius);
        puff->Position.x = m_Centre[0] + sample.x;
        puff->Position.y = m_Centre[1] + sample.y;
        puff->Position.z = m_Centre[2] + sample.z;
        Vector const drift = RandomInsideSphere(m_PuffDrift);
        puff->Velocity[0] = drift.x;
        puff->Velocity[1] = drift.y;
        puff->Velocity[2] = drift.z;

        // A null m_Owner counts as outside; only an immersion strictly above 0 is in.
        Universe::IZoneImmersion const* const zone = m_Owner;
        if (zone == nullptr ||
            !(zone->GetImmersion(puff->Position) > 0.0))
        {
            puff->Active = 0;
            puff->Hidden = 1;
            continue;
        }

        // An exclusion hit deeper than CLOUDS_EXCLUSION_DEPTH hides it again.
        puff->Active = 1;
        puff->Hidden = 0;
        if (exclMgr == nullptr)
            continue;

        Exclusion::NebulaExclusionZone* hitZone = nullptr;
        float hitDist = -1.0f;
        if (exclMgr->IsInExclusionZone(puff->Position, &hitZone,
                                          &hitDist, true) &&
            hitDist > CLOUDS_EXCLUSION_DEPTH)
        {
            puff->Hidden = 1;
        }
    }
}

// Release puff storage first. DESTROY_FREE also frees the cloud layer itself.
// Retail: 0x00506f00
void NebulaClouds::Destroy(unsigned char flags)
{
    ReleaseBits();
    if ((flags & DESTROY_FREE) != 0)
        operator delete(this);
}

// Resolve shapes against the owner's ShapeDB and build the initial puff table.
// Retail: 0x00550240
void NebulaClouds::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    if (m_Loaded != 0)
    {
        FreePuffTable();
        m_PuffCountINI = 0;
        m_Loaded = 0;
    }

    // Defaults; m_DisableWisps, m_DisableBatcher, m_LightningColor, m_LightningShapes and
    // m_PuffShapes are left as they are.
    m_ZWriteClouds = 0;
    m_NoCloudBlend = 0;
    m_DisableLightningFlash = 0;
    m_DisableLightningBolts = 0;
    m_DisableClouds = 0;
    m_Up.z = 0.0f;
    m_Up.x = 1.0f;
    m_Up.y = 1.0f;
    {
        // Normalised on the FPU, no zero test.
        float* const n = &m_Up.x;
        double const inv = 1.0f / sqrt(((double)n[0] * n[0] +
                                        (double)n[1] * n[1]) +
                                       (double)n[2] * n[2]);
        n[0] = (float)(inv * n[0]);
        n[1] = (float)(inv * n[1]);
        n[2] = (float)(inv * n[2]);
    }
    m_LightningSize = 1.0f;
    m_LightningIntensity = 1.0f;
    m_PuffRadius = 50.0f;
    m_PuffMaxAlpha = 0.75f;
    m_LightningDuration = 0.0f;
    m_PuffDrift = 0.0f;
    m_MaxDistance = 1500.0f;
    m_LLightRange = 0.0f;
    m_PuffShapeCount = 0;
    for (int i = 0; i < NEBULA_SHAPE_CAPACITY; ++i)
        m_PuffWeights[i] = 1.0f;
    m_NearFadeStart = 50.0f;
    m_NearFadeEnd = 100.0f;
    m_FullVisibility = 0.1f;
    m_BudgetVisibility = 0.3f;
    m_AcceptVisibility = 0.3f;

    // How many puff_colora / puff_colorb keys were taken (at most two).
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
            // Either name fills the next of the two colour slots (m_PuffColorA, m_PuffColorB)
            // in the order the keys come; the first one also seeds the second slot. A third is
            // ignored.
            if (colorCount < 2)
            {
                ColorRGB color;
                ReadColor255(reader, &color.r);
                float* const dest = colorCount == 0 ? &m_PuffColorA.x : &m_PuffColorB.x;
                dest[0] = color.r;
                dest[1] = color.g;
                dest[2] = color.b;
                if (colorCount == 0)
                {
                    float* const second = &m_PuffColorB.x;
                    second[0] = dest[0];
                    second[1] = dest[1];
                    second[2] = dest[2];
                }
                ++colorCount;
            }
        }
        else if (reader.IsValue("puff_shape"))
        {
            // At most eight. A miss is the ShapeDB warning and then this file's own error; the
            // null shape is stored anyway.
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
            // Recognised and ignored.
        }
        else if (reader.IsValue("puff_max_alpha"))
        {
            m_PuffMaxAlpha = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("puff_drift"))
        {
            m_PuffDrift = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_shape"))
        {
            // Four shapes (m_LightningShapes); each value is copied into a 32-byte buffer (at
            // most 31 characters) before the find; a miss stores null.
            for (int i = 0; i < CLOUDS_LIGHTNING_SHAPE_COUNT; ++i)
            {
                char buf[0x20];
                buf[0] = '\0';
                char const* const src = reader.GetValueString((unsigned)i);
                if (src != nullptr)
                {
                    size_t len = strlen(src);
                    if (len >= sizeof(buf))
                        len = sizeof(buf) - 1;
                    memcpy(buf, src, len);
                    buf[len] = '\0';
                }
                m_LightningShapes[i] = shapes->Find(buf);
            }
        }
        else if (reader.IsValue("lightning_color"))
        {
            ReadColor255(reader, &m_LightningColor.r);
        }
        else if (reader.IsValue("lightning_gap"))
        {
            m_LightningGap = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_duration"))
        {
            m_LightningDuration = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("lightning_size"))
        {
            m_LightningSize = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("llight_range"))
        {
            m_LLightRange = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("llight_color"))
        {
            ReadColor255(reader, &m_LLightColor.r);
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
            // A second value strictly below the first warns and swaps the two.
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
        else if (reader.IsValue("no_cloud_blend"))
        {
            m_NoCloudBlend = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("zwrite_clouds"))
        {
            m_ZWriteClouds = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_clouds"))
        {
            m_DisableClouds = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_wisps"))
        {
            m_DisableWisps = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_lightning_flash"))
        {
            m_DisableLightningFlash = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_lightning_bolts"))
        {
            m_DisableLightningBolts = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("disable_batcher"))
        {
            m_DisableBatcher = (int)reader.GetValueFloat(0);
        }
    }

    // With no puff shape no puff can be drawn.
    if (m_PuffShapeCount == 0)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: [Clouds] has no puff_shape; its clouds are not drawn\n",
                __FILE__, __LINE__,
                reader.GetFileName());
    }

    // Weights normalised; the sum stays on the FPU, no zero test.
    m_Loaded = 1;
    {
        float* const weights = m_PuffWeights;
        int const weightCount = m_PuffShapeCount;
        double sum = 0.0f;
        for (int i = 0; i < weightCount; ++i)
            sum += weights[i];
        if (weightCount > 0)
        {
            double const invSum = 1.0f / sum;
            for (int i = 0; i < m_PuffShapeCount; ++i)
                weights[i] = (float)(invSum * weights[i]);
        }
    }

    m_PuffCount = m_PuffCountINI;
    m_PuffBudget = m_PuffCountINI;
    m_CloudRadius =
        (float)((double)m_MaxDistance * 0.5f + m_PuffRadius);
    RebuildBits();

    // m_NearFadeReach; only an m_NearFadeStart strictly above 0 computes it.
    float const nearFade = m_NearFadeStart;
    if (!(nearFade > 0.0f))
    {
        m_NearFadeReach = 0.0f;
        return;
    }
    // a is rounded to float, bReach stays on the FPU.
    double const tanValue = tan(CLOUDS_NEAR_FADE_HALF_ANGLE);
    double const reach = m_CloudRadius;
    float const a = (float)(reach * 0.8f / tanValue - nearFade);
    double const bReach =
        (tanValue * nearFade + (double)m_PuffRadius * 1.2f) * 1.25f;
    double x;
    if (bReach > reach)
        x = a;
    else
        x = sqrt(reach * reach - bReach * bReach);
    if (x > a)
        x = a;
    // Only an ordered "less" becomes 0.
    double const result = (x + nearFade) - reach;
    m_NearFadeReach = (float)result;
    if (result < 0.0)
        m_NearFadeReach = 0.0f;
}


// Helpers local to this file.
namespace
{
    // The render states DrawClouds sets.
    unsigned long const RS_CLOUDS_DRAW[] = {D3DRS_COLORVERTEX, TRUE,
                                           D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1, 0};
    // Restore after DrawClouds: only COLORVERTEX.
    unsigned long const RS_CLOUDS_RESTORE[] = {D3DRS_COLORVERTEX, FALSE, 0};
    // The texture stage 0 / 1 tables DrawClouds sets.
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

    // Incremented once per written puff; nothing reads it back.
    int s_CloudsPuffsDrawn = 0;

    // g_CloudsMath, acquired on first use.
    CI3DMathEngine* CloudsMath()
    {
        return MathEngineCached(g_CloudsMath);
    }

    // One Newton step, returned on the FPU (same body as NebulaEffect.cpp's
    // NebulaInvSqrt, which lives in that file's anonymous namespace).
    // Retail: 0x00507e70
    double CloudsInvSqrt(float x)
    {
        int xBits = BitCast<int>(x);
        int const yBits = FAST_INV_SQRT_MAGIC - (xBits >> 1);
        float y = BitCast<float>(yBits);
        return (1.5f - (double)y * y * x * 0.5f) * y;
    }

    // The MSVCRT _ftol conversion: truncation toward zero; only the low 32 bits are kept.
    unsigned CloudsFtol(double x)
    {
        return (unsigned)(long long)x;
    }

    void LockPuffVertices(int vertTotal, VertexMemoryLock& desc, BillboardVertexCursor& posCursor,
                          BillboardVertexCursor& diffCursor, BillboardVertexCursor& uvCursor)
    {
        // DrawClouds' vertex lock: on success the three cursors point into the locked memory.
        if (DALib::g_VertexBuffer->LockVertexMemory(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1, (unsigned int)vertTotal,
                                                   &desc) == GR_OK)
        {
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
        }
    }
} // namespace

// A camera cut reseeds the puffs before any visibility checks. Store view depths for the
// next update and batch the visible quads using the first shape's texture.
// Retail: 0x00551500
void NebulaClouds::DrawClouds(CSpaceCamera* camera, void* exclusionCtx)
{
    ICamera* const cam = camera;

    // CSpaceCamera::Cut: the view jumped this frame.
    if (camera->Cut != 0)
        RegenExcluded(exclusionCtx);

    // m_Loaded, the active count and the first shape.
    if (m_Loaded == 0)
        return;
    if (m_ActiveCount == 0)
        return;
    if (m_PuffShapes[0] == nullptr)
        return;

    Transform const camXform = cam->GetTransform();
    Vector unitZ = {0.0f, 0.0f, 1.0f};

    Vector w;
    CloudsMath()->Rotate(w, camXform, unitZ);

    // m_Up made square to w.
    AlignUp(w);

    float const radius = m_CloudRadius;
    float const aheadThreshold = static_cast<float>((double)m_CentreAhead * CLOUDS_FAR_FADE_DEPTH_SHARE);
    int const vertTotal = m_PuffCount * VERTICES_PER_PUFF;
    float const innerRadius = static_cast<float>((double)radius * CLOUDS_EDGE_FADE_RADIUS_SHARE);
    int vertCount = 0;

    // Three {pointer, stride} cursors.
    BillboardVertexCursor posCursor((int)sizeof(Vector));
    BillboardVertexCursor diffCursor((int)sizeof(unsigned));
    BillboardVertexCursor uvCursor((int)(2 * sizeof(float)));
    unsigned char locked = 0;

    // The first shape's alpha probe, cached in its AlphaCache while negative.
    TexShape* const shape0 = m_PuffShapes[0];
    if (shape0->AlphaCache < 0)
    {
        int fmt = PixelFormatFromD3D(D3DFMT_UNKNOWN);
        DALib::g_TextureLib->GetGroupPixelFormat(shape0->Texture, nullptr, &fmt);
        shape0->AlphaCache = (int)TextureFormatHasAlpha(fmt);
    }
    unsigned char const alphaFlag = (unsigned char)(shape0->AlphaCache != 0);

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

    // Without alpha both stores name SRCBLEND and DESTBLEND is never set, unless [Fixes]
    // nebula_cloud_dest_blend is on.
    if (alphaFlag != 0)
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

    // TSS_CLOUDS0 on stage 0, TSS_CLOUDS1 on stage 1.
    for (unsigned long const* pair = TSS_CLOUDS0; pair[0] != 0; pair += 2)
        pipe->SetTextureStageState(0, (int)pair[0], (int)pair[1]);
    for (unsigned long const* pair = TSS_CLOUDS1; pair[0] != 0; pair += 2)
        pipe->SetTextureStageState(1, (int)pair[0], (int)pair[1]);

    int savedAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, CLOUDS_ALPHA_REF);

    Vector v;
    CloudsMath()->InverseRotate(v, camXform, m_Up);

    // p = v projected onto the view XY plane and normalised. p.z is float(inv * 0); the FPU
    // keeps that product and multiplies it by 0 again for the cross product below.
    float p[3];
    double pzZero = 0.0;
    {
        double const inv = CloudsInvSqrt(static_cast<float>((double)v.x * v.x + (double)v.y * v.y));
        p[0] = static_cast<float>(v.x * inv);
        p[1] = static_cast<float>(v.y * inv);
        double const pz = inv * 0.0f;
        p[2] = (float)pz;
        pzZero = pz * 0.0f;
    }

    // q = p x (0, 0, 1) with the zero terms kept.
    float q[3];
    q[0] = static_cast<float>(p[1] - pzZero);
    q[1] = static_cast<float>(pzZero - p[0]);
    q[2] = static_cast<float>((double)p[0] * 0.0f - (double)p[1] * 0.0f);

    // q normalised.
    {
        float const lenSq = static_cast<float>(
            ((double)q[1] * q[1] + (double)q[2] * q[2]) +
            (double)q[0] * q[0]);
        double const inv = CloudsInvSqrt(lenSq);
        q[0] = static_cast<float>(q[0] * inv);
        q[1] = static_cast<float>(q[1] * inv);
        q[2] = static_cast<float>(q[2] * inv);
    }

    float const radiusSq = static_cast<float>((double)radius * radius);
    float const innerSq = static_cast<float>((double)innerRadius * innerRadius);
    float const invRing = static_cast<float>(1.0f / ((double)radiusSq - innerSq));
    float const nearLo = m_NearFadeStart;
    float const nearHi = m_NearFadeEnd;
    float const invNear = static_cast<float>(1.0f / ((double)nearHi - nearLo));

    VertexMemoryLock desc = {};
    NebulaCloudPuff** const table = m_PuffTable;
    // m_PuffCount is re-read at every iteration's test; the table pointer is read once.
    for (int i = 0; i < m_PuffCount; ++i)
    {
        // The puff must be active and not hidden.
        float alpha = static_cast<float>((double)m_PuffMaxAlpha * m_Fade);
        NebulaCloudPuff* const puff = table[i];
        if (puff->Active == 0 || puff->Hidden != 0)
            continue;

        Vector vp;
        CloudsMath()->InverseTransform(vp, camXform, puff->Position);
        double const depth = -(double)vp.z;
        puff->ViewDepth = (float)depth;

        if (depth < nearLo)
            continue;
        if (depth > aheadThreshold)
        {
            // The squared length is kept on the FPU and also stored as a float.
            Vector t = {0.0f, 0.0f, -m_CentreAhead};
            Vector d;
            Win3DVec3Sub(&d, &t, &vp);
            double const dist2 = ((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x;
            float const dist2f = (float)dist2;
            if (dist2 > radiusSq)
                continue;
            if (dist2f > innerSq)
                alpha = static_cast<float>((((double)radiusSq - dist2f) * alpha) * invRing);
        }
        if (alpha < CLOUDS_MIN_ALPHA)
            continue;

        float wisp1[3];
        ScaleVec3(wisp1, &m_LightningColor.r, puff->LightningFlash);
        float wisp2[3];
        ScaleVec3(wisp2, wisp1, m_LightningIntensity);

        // The stored float depth is tested again here.
        float const size = puff->Size;
        float alpha2 = alpha;
        float const puffDepth = puff->ViewDepth;
        if (puffDepth <= nearLo)
            continue;
        if (puffDepth < nearHi)
            alpha2 = static_cast<float>((((double)puffDepth - nearLo) * alpha) * invNear);
        if (alpha2 < CLOUDS_MIN_ALPHA)
            continue;

        unsigned const diffuse = PuffDiffuse(puff, wisp2, alpha2, alphaFlag);

        // The first puff that gets here locks the vertex buffer. The flag is set before the
        // call, so a failed lock is never retried and the cursors keep their null pointers (and
        // the writes below go through them).
        if (locked == 0)
        {
            locked = 1;
            LockPuffVertices(vertTotal, desc, posCursor, diffCursor, uvCursor);
        }

        TexShape const* const shape = m_PuffShapes[puff->ShapeIndex];
        if (shape == nullptr)
            continue;

        Vector sp;
        ScaleVec3(&sp.x, p, size);
        Vector sq;
        ScaleVec3(&sq.x, q, size);
        Vector tmp;
        Vector c0;
        Win3DVec3Sub(&tmp, &vp, &sq);
        Win3DVec3Sub(&c0, &tmp, &sp);
        Vector cc1;
        Win3DVec3Add(&tmp, &vp, &sq);
        Win3DVec3Sub(&cc1, &tmp, &sp);
        Vector cc2;
        Win3DVec3Add(&tmp, &vp, &sq);
        Win3DVec3Add(&cc2, &tmp, &sp);
        Vector cc3;
        Win3DVec3Sub(&tmp, &vp, &sq);
        Win3DVec3Add(&cc3, &tmp, &sp);

        // Two triangles, one diffuse word.
        Vector const* const pos[VERTICES_PER_PUFF] = {&c0, &cc1, &cc2, &cc2, &cc3, &c0};
        float const us[VERTICES_PER_PUFF] = {shape->u0, shape->u1, shape->u1, shape->u1, shape->u0, shape->u0};
        float const vs[VERTICES_PER_PUFF] = {shape->v0, shape->v0, shape->v1, shape->v1, shape->v1, shape->v0};
        for (int vert = 0; vert < VERTICES_PER_PUFF; ++vert)
        {
            float* const outPos = reinterpret_cast<float*>(posCursor.Ptr);
            outPos[0] = pos[vert]->x;
            outPos[1] = pos[vert]->y;
            outPos[2] = pos[vert]->z;
            *reinterpret_cast<unsigned*>(diffCursor.Ptr) = diffuse;
            float* const outUV = reinterpret_cast<float*>(uvCursor.Ptr);
            outUV[0] = us[vert];
            outUV[1] = vs[vert];
            posCursor.Ptr += posCursor.Stride;
            diffCursor.Ptr += diffCursor.Stride;
            uvCursor.Ptr += uvCursor.Stride;
        }

        ++s_CloudsPuffsDrawn;
        vertCount += VERTICES_PER_PUFF;
    }

    // After a lock (even a failed one) the buffer is unlocked and drawn.
    if (locked != 0)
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

// Project the previous billboard up direction onto the new view plane.
void NebulaClouds::AlignUp(Vector const& w)
{
    // c1 = n x w (n = m_Up), each component stored as a float.
    float* const n = &m_Up.x;
    float c1[3];
    c1[0] = static_cast<float>((double)w.z * n[1] - (double)w.y * n[2]);
    c1[1] = static_cast<float>((double)w.x * n[2] - (double)w.z * n[0]);
    c1[2] = static_cast<float>((double)w.y * n[0] - (double)w.x * n[1]);

    // c2 = w x c1, copied to n.
    float c2[3];
    c2[0] = static_cast<float>((double)w.y * c1[2] - (double)w.z * c1[1]);
    c2[1] = static_cast<float>((double)w.z * c1[0] - (double)w.x * c1[2]);
    c2[2] = static_cast<float>((double)w.x * c1[1] - (double)w.y * c1[0]);
    n[0] = c2[0];
    n[1] = c2[1];
    n[2] = c2[2];

    // n normalised through CloudsInvSqrt.
    {
        float const lenSq = static_cast<float>(
            ((double)n[0] * n[0] + (double)n[1] * n[1]) +
            (double)n[2] * n[2]);
        double const inv = CloudsInvSqrt(lenSq);
        n[0] = static_cast<float>(inv * n[0]);
        n[1] = static_cast<float>(inv * n[1]);
        n[2] = static_cast<float>(inv * n[2]);
    }
}

// When the texture lacks alpha, fold the fade into the RGB channels instead.
unsigned NebulaClouds::PuffDiffuse(NebulaCloudPuff const* puff, float const* wisp2, float alpha2,
                                    unsigned char alphaFlag)
{
    // The puff's diffuse word: its colour, the lightning wisp added, and alpha2.
    float col[3];
    col[0] = puff->Color.r;
    col[1] = puff->Color.g;
    col[2] = puff->Color.b;

    // The wisp is added and each channel not ordered-less than 1 is set to 1.0f.
    if (m_DisableLightningFlash == 0 && m_LightningIntensity > 0.0f &&
        puff->LightningTimer >= 0.0f)
    {
        Vec3AddInPlace(col, wisp2);
        if (!(col[0] < 1.0f))
            col[0] = 1.0f;
        if (!(col[1] < 1.0f))
            col[1] = 1.0f;
        if (!(col[2] < 1.0f))
            col[2] = 1.0f;
    }

    // The diffuse word through _ftol of each channel * 255. Without alpha the alpha byte is
    // 0xff and each channel is colour * alpha2. Only the low byte of each _ftol survives.
    unsigned diffuse = 0;
    if (alphaFlag != 0)
    {
        unsigned const r = CloudsFtol((double)col[0] * 255.0f);
        unsigned const a = CloudsFtol((double)alpha2 * 255.0f);
        unsigned word = ((r & 0xff) | (a << 8)) << 8;
        unsigned const g = CloudsFtol((double)col[1] * 255.0f);
        word = (word | (g & 0xff)) << 8;
        unsigned const bl = CloudsFtol((double)col[2] * 255.0f);
        diffuse = word | (bl & 0xff);
    }
    else
    {
        unsigned const r = CloudsFtol(((double)col[0] * alpha2) * 255.0f);
        unsigned word = (r | OPAQUE_ALPHA_SEED) << 8;
        unsigned const g = CloudsFtol(((double)col[1] * alpha2) * 255.0f);
        word = (word | (g & 0xff)) << 8;
        unsigned const bl = CloudsFtol(((double)col[2] * alpha2) * 255.0f);
        diffuse = word | (bl & 0xff);
    }
    return diffuse;
}

// Ids 10..14 (the DXT formats) have alpha.
// Retail: 0x00552420
unsigned char TextureFormatHasAlpha(int formatID)
{
    if (formatID >= TEXTURE_FORMAT_DXT1 && formatID <= TEXTURE_FORMAT_DXT5)
        return 1;
    return (unsigned char)(PixelFormatGetDesc(formatID)->HasAlpha & 0xff);
}

// [Lightning] INI into the nebula's lightning member; no test of `this`.
// Retail: 0x00552570
void NebulaLightning::LoadINI(INIReader& reader)
{
    if (Active != 0)
        Active = 0;
    Zone = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
            Gap = reader.GetValueFloat(0);
        else if (reader.IsValue("color"))
        {
            Color.r = reader.GetValueFloat(0) * (1.0f / 255.0f);
            Color.g = reader.GetValueFloat(1) * (1.0f / 255.0f);
            Color.b = reader.GetValueFloat(2) * (1.0f / 255.0f);
        }
        else if (reader.IsValue("size"))
            Size = reader.GetValueFloat(0);
        else if (reader.IsValue("duration"))
            Duration = reader.GetValueFloat(0);
    }
    Texture = nullptr;
    // The first flash is a negative countdown (the puff re-arm factors). This is the only
    // write of Timer in Freelancer.exe, so the draw's "Timer >= 0" test keeps a lightning with
    // a positive gap dark for good.
    int const r = rand();
    Active = 1;
    Timer = (float)(
        (LIGHTNING_REARM_BASE -
         (double)r * RAND_SCALE * LIGHTNING_REARM_SPAN) *
        Gap);
}

// Clear the lightning's Active flag.
// Retail: 0x005526d0
void NebulaLightning::Disable()
{
    if (Active != 0)
        Active = 0;
}

// Helpers local to this file.
namespace
{
    // One lightning bolt segment as a camera-facing quad. The vector steps each store float.
    // Retail: 0x005526f0
    void LightningDrawSegment(NebulaLightningSegment const* seg, float const* eye)
    {
        Vector const* const a = &seg->a;
        Vector const* const b = &seg->b;

        Vector eyeMinusA;
        eyeMinusA.x = eye[0] - a->x;
        eyeMinusA.y = eye[1] - a->y;
        eyeMinusA.z = eye[2] - a->z;

        Vector ba;
        ba.x = b->x - a->x;
        ba.y = b->y - a->y;
        ba.z = b->z - a->z;

        // Both products and the difference stay on the FPU, one float store (a float*float
        // product is exact in double).
        Vector cross;
        cross.x = (float)((double)eyeMinusA.z * ba.y -
                                      (double)ba.z * eyeMinusA.y);
        cross.y = (float)((double)ba.z * eyeMinusA.x -
                                      (double)eyeMinusA.z * ba.x);
        cross.z = (float)((double)eyeMinusA.y * ba.x -
                                      (double)ba.y * eyeMinusA.x);

        // The sum is stored to float first.
        Vector mid;
        mid.x = (a->x + b->x) * 0.5f;
        mid.y = (a->y + b->y) * 0.5f;
        mid.z = (a->z + b->z) * 0.5f;

        Vector halfChord;
        halfChord.x = mid.x - a->x;
        halfChord.y = mid.y - a->y;
        halfChord.z = mid.z - a->z;

        // Both lengths and the quotient stay on the FPU; no zero test.
        double const lenHalf = sqrt((double)halfChord.x * halfChord.x +
                                    (double)halfChord.y * halfChord.y +
                                    (double)halfChord.z * halfChord.z);
        double const lenCross = sqrt((double)cross.x * cross.x +
                                     (double)cross.y * cross.y +
                                     (double)cross.z * cross.z);
        double const scale = lenHalf / lenCross;
        cross.x = (float)(cross.x * scale);
        cross.y = (float)(cross.y * scale);
        cross.z = (float)(cross.z * scale);

        float const k = LIGHTNING_QUAD_SCALE;
        Vector edge;
        edge.x = a->x - mid.x;
        edge.y = a->y - mid.y;
        edge.z = a->z - mid.z;
        edge.x *= k;
        edge.y *= k;
        edge.z *= k;
        cross.x *= k;
        cross.y *= k;
        cross.z *= k;

        float const* const uvBase = seg->UVs;

        Win3DTexCoord2f(uvBase[2], uvBase[3]);
        Win3DVertex3f(mid.x + edge.x, mid.y + edge.y, mid.z + edge.z);
        Win3DTexCoord2f(uvBase[4], uvBase[3]);
        Win3DVertex3f(mid.x + cross.x, mid.y + cross.y, mid.z + cross.z);
        Win3DTexCoord2f(uvBase[4], uvBase[5]);
        Win3DVertex3f(mid.x - edge.x, mid.y - edge.y, mid.z - edge.z);
        Win3DTexCoord2f(uvBase[2], uvBase[5]);
        Win3DVertex3f(mid.x - cross.x, mid.y - cross.y, mid.z - cross.z);
    }

} // namespace

// The lightning flash draw.
// Retail: 0x005529b0
void NebulaLightning::Draw(ICamera* camera)
{
    // Nothing unless Active and the countdown Timer is not below zero (only an ordered "less"
    // returns), and nothing while Texture is null, before any render state is touched. Nothing
    // in Freelancer.exe loads Texture (zeroed by the load), builds the segments or advances the
    // countdown, so with gap <= 0, NaN or no gap key the original goes on and faults reading the
    // null texture.
    if (Active == 0 || Timer < 0.0f || Texture == nullptr)
        return;

    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
    Win3DSetDepthWrite(0);

    // The red product stays on the FPU between the two multiplies; green and blue are
    // rounded to float after the first.
    double const jitter = (double)rand() * RAND_SCALE;
    float const flashIntensity = Intensity;
    float const red =
        (float)((double)Color.r * jitter * flashIntensity);
    float const green = (float)(
        (double)(float)(Color.g * jitter) * flashIntensity);
    float const blue = (float)(
        (double)(float)(Color.b * jitter) * flashIntensity);

    Win3DApplyCamera(camera);

    Win3DBindTexture(Texture->GetGPUHandle(0));

    Win3DColor3f(red, green, blue);
    Win3DBegin(WIN3D_QUADS);

    // Each segment draws while its age is below LIGHTNING_SEGMENT_MAX_AGE; the eye is re-read
    // per segment.
    for (int i = 0; i < LIGHTNING_SEGMENT_COUNT; ++i)
    {
        if (SegmentAge[i] < LIGHTNING_SEGMENT_MAX_AGE)
            LightningDrawSegment(&Segments[i], (const float*)camera->GetPosition());
    }

    Win3DEnd();
    Win3DSetDepthWrite(1);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);
}
