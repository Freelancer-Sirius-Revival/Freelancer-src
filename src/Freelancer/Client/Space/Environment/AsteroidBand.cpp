// The asteroid field's bands and exclusion bands (AsteroidBand): the [Band] / [ExclusionBand]
// keys, the ring mesh and its pieces, the baked lighting, the per-frame fade and the piece draw.
// The field that owns them is in CliAsteroid.cpp.
//
// The class is declared in CliAsteroid.h.
//
// Retail: freelancer.exe, Client\Space\AsteroidBand.

#include "CliAsteroid.h"
#include "CliAsteroidInternal.h"
#include "AsteroidBillboardBatch.h"
#include "CliDynamicAsteroidGameobj.h"
#include "CliAsteroidMed.h"
#include "NebulaEffect.h" // g_CloudsMath, read by BuildExclusionRings
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/IIDs.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Render/RenderPipeline.h"
#include "Render/IMesh.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SceneObjDraw.h"
#include "StarSys.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"

#include <list>
#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

// Constants local to this file.
namespace
{
    // Two-sided band light soft threshold.
    constexpr float BAND_LIGHT_SOFT = 0.75f;
    // 1/255 as a float.
    constexpr float BAND_INV255 = 0.003921569f;
    // BakeLighting lights a band with at most this many directional lights.
    constexpr int BAND_MAX_LIGHTS = 4;
    // A particle seen edge-on fades: fully hidden while |view . normal| is below
    // BAND_EDGE_ON_CUTOFF, faded in up to BAND_EDGE_ON_FADE_END; BAND_EDGE_ON_FADE_SCALE is
    // 1 / (BAND_EDGE_ON_FADE_END - BAND_EDGE_ON_CUTOFF).
    constexpr float BAND_EDGE_ON_CUTOFF = 0.3f;
    constexpr float BAND_EDGE_ON_FADE_END = 0.5f;
    constexpr float BAND_EDGE_ON_FADE_SCALE = 5.0f;
    // A band whose m_MaxAlpha is below BAND_MIN_UPDATE_ALPHA skips the fade update, below
    // BAND_MIN_DRAW_ALPHA the draw; a quad whose two alphas are below BAND_MIN_DRAW_ALPHA is
    // skipped.
    constexpr double BAND_MIN_UPDATE_ALPHA = 0.001;
    constexpr float BAND_MIN_DRAW_ALPHA = 0.01f;
    // A zone thinner than this along z is treated as round: its x extent is used.
    constexpr float FLAT_ZONE_DEPTH = 0.1f;
} // namespace

// It writes nothing else: m_AmbientIntensity, m_Lit, m_UpdateCount and the pad bytes after
// m_OffsetPercent keep whatever the storage held -- ParseINI sets m_AmbientIntensity /
// m_RenderParts / m_Lit / m_UpdateCount when a section is read.
// Retail: 0x0054c580
void AsteroidBand::Init()
{
    m_TintedDiffuse[0] = 1.0f;
    m_TintedDiffuse[1] = 1.0f;
    m_TintedDiffuse[2] = 1.0f;
    m_TintedAmbient.r = 1.0f;
    m_TintedAmbient.g = 1.0f;
    m_TintedAmbient.b = 1.0f;
    m_ColorShift.r = 1.0f;
    m_ColorShift.g = 1.0f;
    m_ColorShift.b = 1.0f;
    m_AmbientIncrease.r = 0.0f;
    m_AmbientIncrease.g = 0.0f;
    m_AmbientIncrease.b = 0.0f;
    m_Shape = nullptr;
    m_Zone = nullptr;
    m_Particles = nullptr;
    m_ParticleCount = 0;
    m_Height = 1000.0f;
    m_FadeDist[0] = 1500.0f;
    m_FadeDist[1] = 2500.0f;
    m_FadeDist[2] = 100000.0f;
    m_FadeDist[3] = 130000.0f;
    m_Offset = 0.0f;
    m_OffsetPercent = false;
    m_TextureAspect = 1.0f;
    m_VertIncrease = 1;
    m_Pieces = nullptr;
    m_RenderParts = 0;
    m_CullMode = ASTEROID_BAND_CULL_NONE;
    FirstPiece = 0;
    m_MaxAlpha = 1.0f;
}

// Tint both light components before BakeLighting samples the zone.
// Retail: 0x0054d970
void AsteroidBand::ApplyTints(ColorRGB const* diffuse, ColorRGB const* ambient)
{
    ColorRGB const* const cs = &m_ColorShift;
    m_TintedDiffuse[0] = ClampTintUpper(cs->r * diffuse->r);
    m_TintedDiffuse[1] = ClampTintUpper(cs->g * diffuse->g);
    m_TintedDiffuse[2] = ClampTintUpper(cs->b * diffuse->b);
    m_TintedAmbient.r = ClampTintUpper(cs->r * ambient->r);
    m_TintedAmbient.g = ClampTintUpper(cs->g * ambient->g);
    m_TintedAmbient.b = ClampTintUpper(cs->b * ambient->b);
}

// Retail: 0x0054dab0
void AsteroidBand::SetAmbientIncrease(ColorRGB const* rgb)
{
    m_AmbientIncrease.r = rgb->r;
    m_AmbientIncrease.g = rgb->g;
    m_AmbientIncrease.b = rgb->b;
}

// [Band] / [ExclusionBand] value keys into the band; `shape` is looked up in the field's own
// ShapeDB (an FDUMP from cmn\ShapeDB.h on a miss).
// Retail: 0x0054c630
void AsteroidBand::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    m_Lit = false; // the pad bytes after it untouched
    m_UpdateCount = 0;
    m_AmbientIntensity = 1.0f;
    m_RenderParts = 1;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("shape"))
        {
            char const* name = reader.GetValueString();
            m_Shape = shapes->Find(name);
        }
        else if (reader.IsValue("texture_aspect"))
        {
            // 1.15 as a double, rounded to float once.
            m_TextureAspect =
                (float)((double)reader.GetValueFloat(0) * 1.15);
        }
        else if (reader.IsValue("height"))
        {
            m_Height = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("offset_dist"))
        {
            m_OffsetPercent = false;
            m_Offset = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("offset_percent"))
        {
            m_OffsetPercent = true;
            m_Offset = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color_shift"))
        {
            m_ColorShift.r = reader.GetValueFloat(0);
            m_ColorShift.g = reader.GetValueFloat(1);
            m_ColorShift.b = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("fade"))
        {
            m_FadeDist[0] = reader.GetValueFloat(0);
            m_FadeDist[1] = reader.GetValueFloat(1);
            m_FadeDist[2] = reader.GetValueFloat(2);
            m_FadeDist[3] = reader.GetValueFloat(3);
        }
        else if (reader.IsValue("vert_increase"))
        {
            int v = FloatToIntTrunc(reader.GetValueFloat(0));
            if (v < 1)
                v = 1;
            m_VertIncrease = v;
        }
        else if (reader.IsValue("render_parts"))
        {
            int v = FloatToIntTrunc(reader.GetValueFloat(0));
            if (v < 1)
                v = 1;
            m_RenderParts = v;
        }
        else if (reader.IsValue("cull_mode"))
        {
            m_CullMode = (AsteroidBandCull)FloatToIntTrunc(reader.GetValueFloat(0));
        }
        else if (reader.IsValue("ambient_intensity"))
        {
            m_AmbientIntensity = reader.GetValueFloat(0);
        }
    } while (reader.ReadValue());
}

// Free the band's particles and pieces; both pointers and both counts cleared.
// Retail: 0x0054c600
void AsteroidBand::FreeRingMesh()
{
    operator delete(m_Particles);
    m_Particles = nullptr;
    m_ParticleCount = 0;
    operator delete(m_Pieces);
    m_Pieces = nullptr;
    m_RenderParts = 0;
}

// A piece's centre. pieceIndex - FirstPiece, a negative result clamped to 0; nothing is
// tested for null.
// Retail: 0x0054d920
float* AsteroidBand::GetPiecePos(int pieceIndex, float* outXYZ)
{
    int rel = pieceIndex - FirstPiece;
    if (rel < 0)
        rel = 0;
    Vector const* const center = &m_Pieces[rel].Center;
    outXYZ[0] = center->x;
    outXYZ[1] = center->y;
    outXYZ[2] = center->z;
    return outXYZ;
}

// A piece's radius, same index clamp.
// Retail: 0x0054d950
float AsteroidBand::GetPieceRadius(int pieceIndex)
{
    int rel = pieceIndex - FirstPiece;
    if (rel < 0)
        rel = 0;
    return m_Pieces[rel].Radius;
}

// Bake each particle's two lit colours from up to four directional lights near the zone.
// Nothing but the zone is tested for null (below); with no light at all m_Lit stays clear.
// Some x87 intermediates are kept unrounded as doubles.
// Retail: 0x0054cfb0
void AsteroidBand::BakeLighting()
{
    // An exclusion band whose zone was not found (logged at load) has no ring and nothing to
    // light, and returns here.
    if (m_Zone == nullptr)
        return;

    Vector const& zoneVec = m_Zone->GetPos();
    Vector zonePos = {zoneVec.x, zoneVec.y, zoneVec.z};
    CEngineLight* lightSlots[NEARBY_LIGHT_SLOTS];
    int const lightCount =
        SpaceCollectNearbyLights(lightSlots, NEARBY_LIGHT_SLOTS, &zonePos.x, NEARBY_LIGHT_RADIUS, false);
    if (lightCount == 0)
        return;

    // (system ambient / 255 + ambient_increase) * the tinted ambient. Red is rounded to float
    // at every step; green keeps the scaled byte and the sum unrounded, blue the sum.
    unsigned char const* const ambientBytes = StarSysAmbientColor();
    double const green255 = (double)ambientBytes[1] * BAND_INV255;
    float const blue255 = (float)ambientBytes[2] * BAND_INV255;
    ColorRGB ambient;
    ambient.r = ((float)ambientBytes[0] * BAND_INV255 + m_AmbientIncrease.r) * m_TintedAmbient.r;
    ambient.g = static_cast<float>((green255 + m_AmbientIncrease.g) *
                                    m_TintedAmbient.g);
    ambient.b = static_cast<float>(((double)blue255 + m_AmbientIncrease.b) * m_TintedAmbient.b);

    // LIGHT_DIRECTIONAL lights only, at most BAND_MAX_LIGHTS: direction (normalised, no zero
    // guard) then colour. The sample's result is not read, and every sample adds to ambient.
    float lights[BAND_MAX_LIGHTS][6];
    int dirCount = 0;
    for (int i = 0; i < lightCount && dirCount < BAND_MAX_LIGHTS; ++i)
    {
        CEngineLight* const light = lightSlots[i];
        if (light->GetType() != LIGHT_DIRECTIONAL)
            continue;
        float* const dir = lights[dirCount];
        light->Sample(&zonePos.x, dir, &ambient.r, dir + 3);
        ++dirCount;
        double const inv =
            1.0 / sqrt(((double)dir[0] * dir[0] + (double)dir[1] * dir[1]) +
                       (double)dir[2] * dir[2]);
        dir[0] = static_cast<float>(dir[0] * inv);
        dir[1] = static_cast<float>(dir[1] * inv);
        dir[2] = static_cast<float>(dir[2] * inv);
    }

    float const scale = m_AmbientIntensity;
    ambient.r = ambient.r * scale;
    ambient.g = ambient.g * scale;
    ambient.b = ambient.b * scale;

    double const softDenom = (double)BAND_LIGHT_SOFT + 1.0f;
    for (int p = 0; p < m_ParticleCount; ++p)
    {
        AsteroidBandParticle* const part = &m_Particles[p];
        float front[3] = {ambient.r, ambient.g, ambient.b};
        float back[3] = {ambient.r, ambient.g, ambient.b};
        for (int l = 0; l < dirCount; ++l)
        {
            float const* const dir = lights[l];
            float const* const color = lights[l] + 3;
            Vector const* const n = &part->Normal;
            // Summed x, z, then y. The first test reads the unrounded dot, everything after
            // it the float copy.
            double const dot = ((double)dir[0] * n->x + (double)dir[2] * n->z) +
                               (double)dir[1] * n->y;
            float const dotF = (float)dot;
            if (-BAND_LIGHT_SOFT < dot)
            {
                double const t = ((double)BAND_LIGHT_SOFT + dotF) / softDenom;
                for (int c = 0; c < 3; ++c)
                    back[c] = back[c] + static_cast<float>(
                                            (double)color[c] * m_TintedDiffuse[c] * t);
            }
            if (!(-BAND_LIGHT_SOFT < -dotF))
                continue;

            double const t = (static_cast<double>(-dotF) + BAND_LIGHT_SOFT) / softDenom;
            for (int c = 0; c < 3; ++c)
                front[c] = front[c] + static_cast<float>((double)color[c] * m_TintedDiffuse[c] * t);
        }
        // Capped from above only; 1.0 and NaN become 1.0.
        for (int c = 0; c < 3; ++c)
        {
            part->ColorFront[c] = ClampTintUpper(front[c]);
            part->ColorBack[c] = ClampTintUpper(back[c]);
        }
    }
    m_Lit = true;
}

// Fade by squared camera distance and viewing angle. Facing selects the lit side in DrawPiece.
// Retail: 0x0054c420
void AsteroidBandParticle::UpdateFade(Vector const* camPos, float innerSq, float nearSq, float farSq, float outerSq)
{
    float* const newFade = &this->Fade;

    // Only the offsets are rounded to float; the squared length (x*x + z*z, then + y*y)
    // stays unrounded.
    float const dx = camPos->x - Pos.x;
    float const dy = camPos->y - Pos.y;
    float const dz = camPos->z - Pos.z;
    double const distSq = ((double)dx * dx + (double)dz * dz) + (double)dy * dy;

    // inside is set only by the inner branch. Each compare is ordered (NaN takes the
    // "else" way).
    bool inside = false;
    if (distSq > nearSq)
    {
        if (distSq < farSq)
        {
            *newFade = 1.0f;
        }
        else if (distSq > outerSq)
        {
            *newFade = 0.0f;
        }
        else
        {
            *newFade = (float)((outerSq - distSq) / (outerSq - farSq));
        }
    }
    else if (distSq < innerSq)
    {
        *newFade = 0.0f;
        inside = true;
    }
    else
    {
        *newFade = (float)((distSq - innerSq) / (nearSq - innerSq));
    }

    if (!(*newFade > 0.0f) && !inside)
        return;

    // The unit offset dotted with the normal, summed z, y, then x.
    Vector const* const n = &Normal;
    double const inv = 1.0 / sqrt(distSq);
    double const dot = (dz * inv * n->z + dy * inv * n->y) + dx * inv * n->x;
    Facing = dot > 0.0;
    // |dot| rounded to float.
    float const absDot = (float)fabs(dot);
    if (absDot < BAND_EDGE_ON_CUTOFF)
    {
        *newFade = 0.0f;
        return;
    }
    if (absDot < BAND_EDGE_ON_FADE_END)
        *newFade = (absDot - BAND_EDGE_ON_CUTOFF) * *newFade * BAND_EDGE_ON_FADE_SCALE;
}

// The band's per-frame update from CliAsteroid::Update: the lighting baked on the second call
// (m_UpdateCount counts up while m_Lit is clear), then, unless m_MaxAlpha is below
// BAND_MIN_UPDATE_ALPHA,
// every particle's fade against the squares of the four fade distances.
// Retail: 0x0054d410
void AsteroidBand::Update(Vector const* camPos)
{
    if (!m_Lit)
    {
        ++m_UpdateCount;
        if (m_UpdateCount > 1)
            BakeLighting();
    }

    if (m_MaxAlpha < BAND_MIN_UPDATE_ALPHA)
        return;

    float const inner = m_FadeDist[0];
    float const nearFade = m_FadeDist[1];
    float const farFade = m_FadeDist[2];
    float const outer = m_FadeDist[3];
    float const innerSq = inner * inner;
    float const nearSq = nearFade * nearFade;
    float const farSq = farFade * farFade;
    float const outerSq = outer * outer;
    int const particleCount = this->m_ParticleCount;
    AsteroidBandParticle* const particles = this->m_Particles;
    for (int index = 0; index < particleCount; ++index)
        particles[index].UpdateFade(camPos, innerSq, nearSq, farSq, outerSq);
}

// Helpers local to this file.
namespace
{
    // The colour of the side of the particle that faces the camera, and its fade: 0 when the band
    // does not draw that side.
    float const* DrawnSide(AsteroidBandParticle const& particle, AsteroidBandCull cullMode, float& outAlpha)
    {
        AsteroidBandCull const hiddenBy =
            particle.Facing ? ASTEROID_BAND_CULL_FRONT : ASTEROID_BAND_CULL_BACK;
        outAlpha = (cullMode == hiddenBy) ? 0.0f : particle.Fade;
        return particle.Facing ? particle.ColorFront : particle.ColorBack;
    }
} // namespace

// Win3D triangle-pair quads for one piece index.
// Retail: 0x0054d4e0
void AsteroidBand::DrawPiece(int pieceIndex)
{
    if (!m_Lit)
        BakeLighting();

    // rel = pieceIndex - FirstPiece; >= m_RenderParts or < 0 -> 0.
    int rel = pieceIndex - FirstPiece;
    int const renderParts = this->m_RenderParts;
    if (rel >= renderParts || rel < 0)
        rel = 0;

    // NaN goes on.
    float const maxAlpha = this->m_MaxAlpha;
    if (maxAlpha < BAND_MIN_DRAW_ALPHA)
        return;

    int const vertInc = m_VertIncrease;
    float const invVertInc = (float)(1.0 / (double)vertInc);
    int const pointCount = m_ParticleCount;
    AsteroidBandCull const cullMode = this->m_CullMode;
    AsteroidBandParticle* const particles = this->m_Particles;

    // A shape binds its frame-0 handle, null included.
    TexShape const* shape = this->m_Shape;
    if (shape != nullptr)
        Win3DBindTexture(shape->GetGPUHandle(0));

    int const endIdx = m_Pieces[rel].EndParticle;
    int const startIdx = m_Pieces[rel].FirstParticle;
    int uCursor = 0;
    int uNext = 1;
    Win3DBegin(WIN3D_TRIANGLES);

    for (int pass = 0; pass < 2; ++pass)
    {
        // ASTEROID_BAND_CULL_BACK drops pass 0, ASTEROID_BAND_CULL_FRONT pass 1.
        if (pass + 1 == cullMode)
            continue;
        if (startIdx >= endIdx)
            continue;

        // A walks the piece's particles unwrapped; B is the next one, wrapped.
        int idx = startIdx;
        int remaining = endIdx - startIdx;
        int aIdx = idx;
        do
        {
            ++idx;
            if (uNext > vertInc)
            {
                uCursor -= vertInc;
                uNext -= vertInc;
            }
            int wrapIdx = idx;
            if (wrapIdx >= pointCount)
                wrapIdx -= pointCount;

            AsteroidBandParticle* const partA = &particles[aIdx];
            AsteroidBandParticle* const partB = &particles[wrapIdx];
            bool const flagA = partA->Facing;
            bool const flagB = partB->Facing;

            bool draw = false;
            if (pass == 0)
            {
                if (!flagA || !flagB)
                    draw = true;
            }
            else if (pass != 1 || (flagA && flagB))
            {
                draw = true;
            }

            if (draw)
            {
                float alphaA = 0.0f;
                float alphaB = 0.0f;
                float const* const colorA = DrawnSide(*partA, cullMode, alphaA);
                float const* const colorB = DrawnSide(*partB, cullMode, alphaB);

                // Skipped only when both alphas are strictly below BAND_MIN_DRAW_ALPHA (NaN
                // draws).
                if (!(alphaA < BAND_MIN_DRAW_ALPHA) || !(alphaB < BAND_MIN_DRAW_ALPHA))
                {
                    if (maxAlpha < alphaA)
                        alphaA = maxAlpha;
                    if (maxAlpha < alphaB)
                        alphaB = maxAlpha;

                    float const u0 = (float)uCursor * invVertInc;
                    float const u1 = (float)uNext * invVertInc;
                    float const halfH = partA->HalfHeight;
                    float const ax = partA->Pos.x;
                    float const ay = partA->Pos.y;
                    float const az = partA->Pos.z;
                    float const bx = partB->Pos.x;
                    float const by = partB->Pos.y;
                    float const bz = partB->Pos.z;

                    Win3DColor4f(colorA[0], colorA[1], colorA[2], alphaA);
                    Win3DTexCoord2f(u0, 1.0f);
                    Win3DVertex3f(ax, ay + halfH, az);
                    Win3DTexCoord2f(u0, 0.0f);
                    Win3DVertex3f(ax, ay - halfH, az);

                    Win3DColor4f(colorB[0], colorB[1], colorB[2], alphaB);
                    Win3DTexCoord2f(u1, 0.0f);
                    Win3DVertex3f(bx, by - halfH, bz);
                    Win3DTexCoord2f(u1, 0.0f);
                    Win3DVertex3f(bx, by - halfH, bz);
                    Win3DTexCoord2f(u1, 1.0f);
                    Win3DVertex3f(bx, by + halfH, bz);

                    Win3DColor4f(colorA[0], colorA[1], colorA[2], alphaA);
                    Win3DTexCoord2f(u0, 1.0f);
                    Win3DVertex3f(ax, ay + halfH, az);
                }
            }

            ++aIdx;
            ++uCursor;
            ++uNext;
            --remaining;
        } while (remaining != 0);
    }
    Win3DEnd();
}

// Each particle's normal, across the band's surface, from its two neighbours.
void AsteroidBand::ComputeNormals()
{
    // Each normal: up x (next - this) plus up x (this - previous), each normalised, then the
    // sum normalised (no zero guards). The products with 0.0 are kept, so a NaN offset stays
    // NaN.
    for (int i = 1; i <= m_ParticleCount; ++i)
    {
        int const count = m_ParticleCount;
        int prev = i - 2;
        if (prev < 0)
            prev += count;
        int next = i;
        if (next >= count)
            next -= count;

        AsteroidBandParticle* const cur = &this->m_Particles[i - 1];
        Vector const* const nextPos = &this->m_Particles[next].Pos;
        Vector const* const prevPos = &this->m_Particles[prev].Pos;

        double const dxN = (double)nextPos->x - cur->Pos.x;
        double const dyN = (double)nextPos->y - cur->Pos.y;
        double const dzN = (double)nextPos->z - cur->Pos.z;
        float const dxP = cur->Pos.x - prevPos->x;
        float const dyP = cur->Pos.y - prevPos->y;
        float const dzP = cur->Pos.z - prevPos->z;

        double const zeroN = dyN * 0.0;
        float const n1X = (float)(dzN - zeroN);
        double const n1Y = dxN * 0.0 - dzN * 0.0;
        float const n1Z = (float)((double)(float)zeroN - dxN);
        float const inv1 = (float)(
            1.0 / sqrt(((double)n1X * n1X + (double)n1Z * n1Z) +
                       n1Y * n1Y));
        float const n1XU = n1X * inv1;
        double const n1YU = n1Y * inv1;
        double const n1ZU = (double)n1Z * inv1;

        double const zeroP = (double)dyP * 0.0;
        double const n2X = (double)dzP - zeroP;
        float const n2Y =
            (float)((double)dxP * 0.0 - (double)dzP * 0.0);
        float const n2Z = (float)(zeroP - dxP);
        float const inv2 = (float)(
            1.0 / sqrt((n2X * n2X + (double)n2Z * n2Z) +
                       (double)n2Y * n2Y));
        double const n2XU = n2X * inv2;
        double const n2YU = (double)n2Y * inv2;
        float const n2ZU = (float)((double)n2Z * inv2);

        float const sx = (float)(n2XU + n1XU);
        float const sy = (float)(n2YU + n1YU);
        double const sz = (double)n2ZU + n1ZU;
        double const invN =
            1.0 / sqrt(((double)sx * sx + sz * sz) + (double)sy * sy);
        cur->Normal.x = (float)(sx * invN);
        cur->Normal.y = (float)(sy * invN);
        cur->Normal.z = (float)(sz * invN);
    }
}

// Split the ring into render_parts pieces of consecutive particles, each with its centre and
// radius.
void AsteroidBand::BuildPieces()
{
    // render_parts capped at half the particle count: an unrounded compare (NaN and equal
    // keep it), truncated.
    double const half = (double)m_ParticleCount * 0.5f;
    if ((double)m_RenderParts > half)
        m_RenderParts = AsteroidFtol(half);

    m_Pieces = static_cast<AsteroidBandPiece*>(operator new(
        (unsigned)m_RenderParts * sizeof(AsteroidBandPiece), std::nothrow));

    // Even pieces: count / render_parts rounded to float once (no zero test), the running sum
    // unrounded; each end is the sum + 0.0001f, truncated.
    float const step =
        (float)((double)m_ParticleCount / m_RenderParts);
    double acc = 0.0;
    int start = 0;
    for (int i = 0; i < m_RenderParts; ++i)
    {
        acc += step;
        m_Pieces[i].FirstParticle = start;
        start = AsteroidFtol(acc + 0.0001f);
        m_Pieces[i].EndParticle = start;
    }

    // Each piece's centre and radius.
    for (int i = 0; i < m_RenderParts; ++i)
    {
        AsteroidBandPiece* const piece = &m_Pieces[i];
        int first = piece->FirstParticle;
        int end = piece->EndParticle;
        int const diff = end - first;
        int mid = first - AsteroidFtol((double)diff * -0.5f);
        int const count = m_ParticleCount;
        if (mid >= count)
            mid -= count;

        if (diff % 2 == 0)
        {
            // The two middle particles, summed then halved, each step rounded to float.
            Vector const* const a = &this->m_Particles[mid].Pos;
            int mid2 = mid + 1;
            if (mid2 >= count)
                mid2 -= count;
            Vector const* const b = &this->m_Particles[mid2].Pos;
            piece->Center.x = a->x + b->x;
            piece->Center.y = a->y + b->y;
            piece->Center.z = a->z + b->z;
            piece->Center.x = piece->Center.x * 0.5f;
            piece->Center.y = piece->Center.y * 0.5f;
            piece->Center.z = piece->Center.z * 0.5f;
        }
        else
        {
            Vector const* const a = &this->m_Particles[mid].Pos;
            piece->Center = *a;
        }

        if (first >= count)
            first -= count;
        if (end >= count)
            end -= count;

        // The distances to the two end particles, (z*z + y*y) + x*x, unrounded; the larger
        // one is kept (the first on a tie or NaN).
        Vector const* const p0 = &this->m_Particles[first].Pos;
        Vector const* const p1 = &this->m_Particles[end].Pos;
        double const d0X = (double)piece->Center.x - p0->x;
        double const d0Y = (double)piece->Center.y - p0->y;
        double const d0Z = (double)piece->Center.z - p0->z;
        double const dist0 = sqrt((d0Z * d0Z + d0Y * d0Y) + d0X * d0X);
        double const d1X = (double)piece->Center.x - p1->x;
        double const d1Y = (double)piece->Center.y - p1->y;
        double const d1Z = (double)piece->Center.z - p1->z;
        double const dist1 = sqrt((d1Z * d1Z + d1Y * d1Y) + d1X * d1X);
        piece->Radius = (float)(dist1 > dist0 ? dist1 : dist0);
    }
}

// Builds the particle ring around the zone: the count from zone size * pi / (texture_aspect *
// height), positions on an ellipse in the zone's XZ plane rotated by its orientation,
// per-particle normals, then render_parts pieces. The zone and the particle allocation are
// tested (below). Some x87 intermediates are kept unrounded as doubles. Both allocations use
// the nothrow form: VC6's operator new returns null on failure (a negative count) instead of
// throwing.
// Retail: 0x0054c8b0
void AsteroidBand::BuildExclusionRings()
{
    if (this->m_Particles != nullptr)
        operator delete(this->m_Particles);

    m_Lit = false;
    m_UpdateCount = 0;

    // An exclusion band whose zone was not found (logged at load) gets no ring: no particles
    // and no pieces. The original faults at GetSize() here.
    if (this->m_Zone == nullptr)
    {
        this->m_Particles = nullptr;
        m_ParticleCount = 0;
        m_RenderParts = 0;
        return;
    }

    Universe::IZone* const zone = this->m_Zone;
    Vector size = zone->GetSize();
    // A z extent below FLAT_ZONE_DEPTH (NaN not) takes the x extent.
    if (size.z < FLAT_ZONE_DEPTH)
        size.z = size.x;

    // ((x + z) * pi) / (aspect * height) + 0.5, truncated, times vert_increase.
    double const countD = ((double)size.x + size.z) * PI_FLOAT /
                              ((double)m_TextureAspect * m_Height) +
                          0.5f;
    int const pointCount = AsteroidFtol(countD) * m_VertIncrease;
    m_ParticleCount = pointCount;

    AsteroidBandParticle* const particles = static_cast<AsteroidBandParticle*>(
        operator new((unsigned)pointCount * sizeof(AsteroidBandParticle), std::nothrow));
    if (particles != nullptr)
    {
        for (int i = 0; i < pointCount; ++i)
        {
            AsteroidBandParticle* const part = &particles[i];
            part->ColorFront[0] = 1.0f;
            part->ColorFront[1] = 1.0f;
            part->ColorFront[2] = 1.0f;
            part->ColorBack[0] = 0.2f;
            part->ColorBack[1] = 0.2f;
            part->ColorBack[2] = 0.2f;
            part->Fade = 1.0f;
            part->HalfHeight = 1000.0f;
            part->Facing = true;
        }
    }
    this->m_Particles = particles;

    // A failed allocation (an absurd count from the band's data) leaves the band without a
    // ring.
    if (particles == nullptr)
    {
        m_ParticleCount = 0;
        m_RenderParts = 0;
        return;
    }

    // The fade distances scale with the full height, then the height is halved.
    m_FadeDist[0] = m_FadeDist[0] * m_Height;
    m_FadeDist[1] = m_FadeDist[1] * m_Height;
    m_FadeDist[2] = m_FadeDist[2] * m_Height;
    m_FadeDist[3] = m_FadeDist[3] * m_Height;
    m_Height = m_Height * 0.5f;

    // GetSize again, then the orientation and the position.
    size = zone->GetSize();
    Matrix const& orient = zone->GetOrientation();
    Matrix mathOrient;
    for (int r = 0; r < 3; ++r)
    {
        for (int c = 0; c < 3; ++c)
            mathOrient.e[r][c] = orient.e[r][c];
    }
    Vector const zonePos = zone->GetPos();
    if (size.z < FLAT_ZONE_DEPTH)
        size.z = size.x;

    // The ring radii, each rounded to float.
    float const offset = this->m_Offset;
    float radiusX = 0.0f;
    float radiusZ = 0.0f;
    if (m_OffsetPercent)
    {
        radiusX = size.x * offset;
        radiusZ = offset * size.z;
    }
    else
    {
        radiusX = size.x - offset;
        radiusZ = size.z - offset;
    }

    // The count is re-read from the band on every pass.
    AsteroidBandParticle* part = particles;
    for (int i = 0; i < m_ParticleCount; ++i, ++part)
    {
        // (i / count) * 2pi, unrounded; cos and sin of the same angle.
        double const angle = ((double)i / m_ParticleCount) * TWO_PI_FLOAT;
        Vector local;
        local.x = (float)(cos(angle) * radiusX);
        local.y = 0.0f;
        local.z = (float)(sin(angle) * radiusZ);
        part->Pos = local;
        // g_CloudsMath is tested inside the loop and acquired when still null.
        Vector world;
        MathEngineCached(g_CloudsMath)->TransformMatrix(world, mathOrient, local);
        part->Pos.x = world.x + zonePos.x;
        part->Pos.y = world.y + zonePos.y;
        part->Pos.z = world.z + zonePos.z;
        part->HalfHeight = m_Height;
    }

    ComputeNormals();
    BuildPieces();
}
