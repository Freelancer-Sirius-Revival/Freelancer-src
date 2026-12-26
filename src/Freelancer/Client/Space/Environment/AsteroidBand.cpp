// The bands of an asteroid field: rings of particles around the zone or an exclusion zone.
//
// Retail: freelancer.exe, Client\Space\AsteroidBand.

#include "CliAsteroid.h"
#include "CliAsteroidInternal.h"
#include "AsteroidBillboardBatch.h"
#include "CliDynamicAsteroidGameobj.h"
#include "CliAsteroidMed.h"
#include "NebulaEffect.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Archetype.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DACOM/IIDs.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/INIColor.h"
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

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

namespace
{
    constexpr float BAND_LIGHT_SOFT = 0.75f;
    constexpr float BAND_INV255 = 0.003921569f;
    // A band is lit by at most this many lights.
    constexpr int BAND_MAX_LIGHTS = 4;
    // A particle seen edge-on is hidden up to BAND_EDGE_ON_CUTOFF (the cosine to its normal) and
    // drawn fully from BAND_EDGE_ON_FADE_END. The scale is 1 / (end - cutoff).
    constexpr float BAND_EDGE_ON_CUTOFF = 0.3f;
    constexpr float BAND_EDGE_ON_FADE_END = 0.5f;
    constexpr float BAND_EDGE_ON_FADE_SCALE = 5.0f;
    // With a lower alpha the update or the draw is skipped.
    constexpr double BAND_MIN_UPDATE_ALPHA = 0.001;
    constexpr float BAND_MIN_DRAW_ALPHA = 0.01f;
    // A zone thinner than this along z takes its x size, so the ring is round.
    constexpr float FLAT_ZONE_DEPTH = 0.1f;
    constexpr int MAX_BAND_PARTICLES = 1000000;
} // namespace

// Retail: 0x0054c580
AsteroidBand::AsteroidBand() = default;

// Retail: 0x0054d970
void AsteroidBand::ApplyTints(const ColorRGB* diffuse, const ColorRGB* ambient)
{
    m_TintedDiffuse = CapAtOne(m_ColorShift * *diffuse);
    m_TintedAmbient = CapAtOne(m_ColorShift * *ambient);
}

// Retail: 0x0054dab0
void AsteroidBand::SetAmbientIncrease(const ColorRGB& increase)
{
    m_AmbientIncrease = increase;
}

// The keys of [Band] and [ExclusionBand].
// Retail: 0x0054c630
void AsteroidBand::ParseINI(INIReader& reader, ShapeDB* shapes)
{
    m_Lit = false;
    m_UpdateCount = 0;
    m_AmbientIntensity = 1.0f;
    m_RenderParts = 1;

    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("shape"))
        {
            const char* name = reader.GetValueString();
            m_Shape = shapes->Find(name);
        }
        else if (reader.IsValue("texture_aspect"))
        {
            // The number of particles follows from it.
            m_TextureAspect = (float)(reader.GetValueFloat(0) * 1.15);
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
            m_ColorShift = ReadColor(reader);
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

// An index before the first piece gives the first.
// Retail: 0x0054d920
float* AsteroidBand::GetPiecePos(int pieceIndex, float* outXYZ)
{
    int rel = pieceIndex - FirstPiece;
    if (rel < 0)
        rel = 0;
    const Vector* const center = &m_Pieces[rel].Center;
    outXYZ[0] = center->x;
    outXYZ[1] = center->y;
    outXYZ[2] = center->z;
    return outXYZ;
}

// Retail: 0x0054d950
float AsteroidBand::GetPieceRadius(int pieceIndex) const
{
    int rel = pieceIndex - FirstPiece;
    if (rel < 0)
        rel = 0;
    return m_Pieces[rel].Radius;
}

namespace
{
    // 0 to 1: how strongly a light from this side reaches the particle. Light from slightly behind
    // counts too.
    float BandLightWeight(float facing)
    {
        return facing > -BAND_LIGHT_SOFT
                   ? (facing + BAND_LIGHT_SOFT) / (1.0f + BAND_LIGHT_SOFT)
                   : 0.0f;
    }
} // namespace

// Without a directional light near the zone the band is not lit and not drawn.
// Retail: 0x0054cfb0
void AsteroidBand::BakeLighting()
{
    // An exclusion band without its zone (logged at load) has no ring.
    if (m_Zone == nullptr)
        return;

    const Vector zonePos = m_Zone->GetPos();
    CEngineLight* lightSlots[NEARBY_LIGHT_SLOTS];
    const int lightCount =
        CollectNearbyLights(lightSlots, NEARBY_LIGHT_SLOTS, &zonePos.x, NEARBY_LIGHT_RADIUS, false);
    if (lightCount == 0)
        return;

    // The ambient light of the system is in bytes.
    const unsigned char* const ambientBytes = StarSysAmbientColor();
    const ColorRGB systemAmbient = {(float)ambientBytes[0], (float)ambientBytes[1],
                                    (float)ambientBytes[2]};
    ColorRGB ambient = (systemAmbient * BAND_INV255 + m_AmbientIncrease) * m_TintedAmbient;

    // The ambient part of every light counts, also of those that are not directional.
    Vector lightDirs[BAND_MAX_LIGHTS] = {};
    ColorRGB lightColors[BAND_MAX_LIGHTS] = {};
    int dirCount = 0;
    for (int i = 0; i < lightCount && dirCount < BAND_MAX_LIGHTS; ++i)
    {
        CEngineLight* const light = lightSlots[i];
        if (light->GetType() != LIGHT_DIRECTIONAL)
            continue;
        light->Sample(&zonePos.x, &lightDirs[dirCount].x, &ambient.r, &lightColors[dirCount].r);
        lightDirs[dirCount] = Normalize(lightDirs[dirCount]);
        lightColors[dirCount] = lightColors[dirCount] * m_TintedDiffuse;
        ++dirCount;
    }

    ambient = ambient * m_AmbientIntensity;

    for (AsteroidBandParticle& particle : m_Particles)
    {
        ColorRGB front = ambient;
        ColorRGB back = ambient;
        for (int l = 0; l < dirCount; ++l)
        {
            const float dot = Dot(lightDirs[l], particle.Normal);
            back += lightColors[l] * BandLightWeight(dot);
            front += lightColors[l] * BandLightWeight(-dot);
        }
        particle.ColorFront = CapAtOne(front);
        particle.ColorBack = CapAtOne(back);
    }
    m_Lit = true;
}

// The fade depends on the distance and on the angle. Facing selects the side for DrawPiece.
// Retail: 0x0054c420
void AsteroidBandParticle::UpdateFade(const Vector* camPos, float innerSq, float nearSq, float farSq, float outerSq)
{
    const Vector toCamera = *camPos - Pos;
    const float distSq = Dot(toCamera, toCamera);

    bool inside = false;
    if (distSq > nearSq)
    {
        if (distSq < farSq)
            Fade = 1.0f;
        else if (distSq > outerSq)
            Fade = 0.0f;
        else
            Fade = (outerSq - distSq) / (outerSq - farSq);
    }
    else if (distSq < innerSq)
    {
        Fade = 0.0f;
        inside = true;
    }
    else
    {
        Fade = (distSq - innerSq) / (nearSq - innerSq);
    }

    if (Fade <= 0.0f && !inside)
        return;

    const float dot = Dot(Normalize(toCamera), Normal);
    Facing = dot > 0.0f;
    const float absDot = fabsf(dot);
    if (absDot < BAND_EDGE_ON_CUTOFF)
        Fade = 0.0f;
    else if (absDot < BAND_EDGE_ON_FADE_END)
        Fade *= (absDot - BAND_EDGE_ON_CUTOFF) * BAND_EDGE_ON_FADE_SCALE;
}

// The lighting is baked on the second call, when the lights of the system exist.
// Retail: 0x0054d410
void AsteroidBand::Update(const Vector* camPos)
{
    if (!m_Lit)
    {
        ++m_UpdateCount;
        if (m_UpdateCount > 1)
            BakeLighting();
    }

    if (m_MaxAlpha < BAND_MIN_UPDATE_ALPHA)
        return;

    const float inner = m_FadeDist[0];
    const float nearFade = m_FadeDist[1];
    const float farFade = m_FadeDist[2];
    const float outer = m_FadeDist[3];
    const float innerSq = inner * inner;
    const float nearSq = nearFade * nearFade;
    const float farSq = farFade * farFade;
    const float outerSq = outer * outer;
    for (AsteroidBandParticle& particle : m_Particles)
        particle.UpdateFade(camPos, innerSq, nearSq, farSq, outerSq);
}

namespace
{
    // The colour of the side that faces the camera. outAlpha is 0 when the band does not draw that
    // side.
    const ColorRGB& DrawnSide(const AsteroidBandParticle& particle, AsteroidBandCull cullMode, float& outAlpha)
    {
        const AsteroidBandCull hiddenBy =
            particle.Facing ? ASTEROID_BAND_CULL_FRONT : ASTEROID_BAND_CULL_BACK;
        outAlpha = (cullMode == hiddenBy) ? 0.0f : particle.Fade;
        return particle.Facing ? particle.ColorFront : particle.ColorBack;
    }
} // namespace

// Retail: 0x0054d4e0
void AsteroidBand::DrawPiece(int pieceIndex)
{
    if (!m_Lit)
        BakeLighting();

    int rel = pieceIndex - FirstPiece;
    const int renderParts = this->m_RenderParts;
    if (rel >= renderParts || rel < 0)
        rel = 0;

    const float maxAlpha = this->m_MaxAlpha;
    if (maxAlpha < BAND_MIN_DRAW_ALPHA)
        return;

    const int vertInc = m_VertIncrease;
    const float invVertInc = 1.0f / (float)vertInc;
    const int pointCount = (int)m_Particles.size();
    const AsteroidBandCull cullMode = this->m_CullMode;

    const TexShape* shape = this->m_Shape;
    if (shape != nullptr)
        Win3DBindTexture(shape->GetGPUHandle(0));

    const int endIdx = m_Pieces[rel].EndParticle;
    const int startIdx = m_Pieces[rel].FirstParticle;
    int uCursor = 0;
    int uNext = 1;
    Win3DBegin(WIN3D_TRIANGLES);

    for (int pass = 0; pass < 2; ++pass)
    {
        // Pass 0 draws the back, pass 1 the front.
        if (pass + 1 == cullMode)
            continue;
        if (startIdx >= endIdx)
            continue;

        // A quad reaches from a particle to the next one.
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

            const AsteroidBandParticle* const partA = &m_Particles[aIdx];
            const AsteroidBandParticle* const partB = &m_Particles[wrapIdx];
            const bool flagA = partA->Facing;
            const bool flagB = partB->Facing;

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
                const ColorRGB& colorA = DrawnSide(*partA, cullMode, alphaA);
                const ColorRGB& colorB = DrawnSide(*partB, cullMode, alphaB);

                if (alphaA >= BAND_MIN_DRAW_ALPHA || alphaB >= BAND_MIN_DRAW_ALPHA)
                {
                    if (maxAlpha < alphaA)
                        alphaA = maxAlpha;
                    if (maxAlpha < alphaB)
                        alphaB = maxAlpha;

                    const float u0 = (float)uCursor * invVertInc;
                    const float u1 = (float)uNext * invVertInc;
                    const float halfH = partA->HalfHeight;
                    const float ax = partA->Pos.x;
                    const float ay = partA->Pos.y;
                    const float az = partA->Pos.z;
                    const float bx = partB->Pos.x;
                    const float by = partB->Pos.y;
                    const float bz = partB->Pos.z;

                    Win3DColor4f(colorA.r, colorA.g, colorA.b, alphaA);
                    Win3DTexCoord2f(u0, 1.0f);
                    Win3DVertex3f(ax, ay + halfH, az);
                    Win3DTexCoord2f(u0, 0.0f);
                    Win3DVertex3f(ax, ay - halfH, az);

                    Win3DColor4f(colorB.r, colorB.g, colorB.b, alphaB);
                    Win3DTexCoord2f(u1, 0.0f);
                    Win3DVertex3f(bx, by - halfH, bz);
                    Win3DTexCoord2f(u1, 0.0f);
                    Win3DVertex3f(bx, by - halfH, bz);
                    Win3DTexCoord2f(u1, 1.0f);
                    Win3DVertex3f(bx, by + halfH, bz);

                    Win3DColor4f(colorA.r, colorA.g, colorA.b, alphaA);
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

// Across the band, from the two neighbours.
void AsteroidBand::ComputeNormals()
{
    const Vector up = {0.0f, 1.0f, 0.0f};
    const int count = (int)m_Particles.size();
    for (int i = 1; i <= count; ++i)
    {
        int prev = i - 2;
        if (prev < 0)
            prev += count;
        int next = i;
        if (next >= count)
            next -= count;

        AsteroidBandParticle& cur = m_Particles[i - 1];
        const Vector toNext = m_Particles[next].Pos - cur.Pos;
        const Vector fromPrev = cur.Pos - m_Particles[prev].Pos;
        cur.Normal = Normalize(Normalize(Cross(up, toNext)) + Normalize(Cross(up, fromPrev)));
    }
}

// Splits the ring into render_parts pieces of consecutive particles.
void AsteroidBand::BuildPieces()
{
    // A piece has at least two particles.
    const int count = (int)m_Particles.size();
    if (m_RenderParts > count / 2)
        m_RenderParts = count / 2;

    m_Pieces.assign((size_t)m_RenderParts, AsteroidBandPiece());

    // The rounding is spread over all pieces.
    const float step = (float)count / (float)m_RenderParts;
    double acc = 0.0;
    int start = 0;
    for (AsteroidBandPiece& piece : m_Pieces)
    {
        acc += step;
        piece.FirstParticle = start;
        start = AsteroidFtol(acc + 0.0001f);
        piece.EndParticle = start;
    }

    for (AsteroidBandPiece& piece : m_Pieces)
    {
        int first = piece.FirstParticle;
        int end = piece.EndParticle;
        const int diff = end - first;
        int mid = first + diff / 2;
        if (mid >= count)
            mid -= count;

        if (diff % 2 == 0)
        {
            // An even number of particles: between the two in the middle.
            int mid2 = mid + 1;
            if (mid2 >= count)
                mid2 -= count;
            piece.Center = (m_Particles[mid].Pos + m_Particles[mid2].Pos) * 0.5f;
        }
        else
        {
            piece.Center = m_Particles[mid].Pos;
        }

        if (first >= count)
            first -= count;
        if (end >= count)
            end -= count;

        piece.Radius = std::max<float>(Length(piece.Center - m_Particles[first].Pos),
                                       Length(piece.Center - m_Particles[end].Pos));
    }
}

// The ring is an ellipse in the xz plane of the zone.
// Retail: 0x0054c8b0
void AsteroidBand::BuildExclusionRings()
{
    m_Particles.clear();
    m_Pieces.clear();
    m_Lit = false;
    m_UpdateCount = 0;

    // An exclusion band without its zone (logged at load) gets no ring. Freelancer 1.1 crashes
    // here.
    if (this->m_Zone == nullptr)
    {
        m_RenderParts = 0;
        return;
    }

    const Universe::IZone* const zone = this->m_Zone;
    Vector size = zone->GetSize();
    if (size.z < FLAT_ZONE_DEPTH)
        size.z = size.x;

    const double countD =
        ((double)size.x + size.z) * PI_FLOAT / ((double)m_TextureAspect * m_Height) + 0.5f;
    const int pointCount = AsteroidFtol(countD) * m_VertIncrease;
    // Broken values give such a count; the band has no ring.
    if (pointCount <= 0 || pointCount > MAX_BAND_PARTICLES)
    {
        m_RenderParts = 0;
        return;
    }
    m_Particles.resize((size_t)pointCount);

    // The fade distances are in units of the full height.
    for (float& fadeDist : m_FadeDist)
        fadeDist *= m_Height;
    m_Height *= 0.5f;

    size = zone->GetSize();
    const Matrix& orient = zone->GetOrientation();
    const Vector zonePos = zone->GetPos();
    if (size.z < FLAT_ZONE_DEPTH)
        size.z = size.x;

    const float offset = this->m_Offset;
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

    for (int i = 0; i < pointCount; ++i)
    {
        AsteroidBandParticle& part = m_Particles[i];
        const float angle = TWO_PI_FLOAT * (float)i / (float)pointCount;
        const Vector local = {cosf(angle) * radiusX, 0.0f, sinf(angle) * radiusZ};
        part.Pos = RotateVector(orient, local) + zonePos;
        part.HalfHeight = m_Height;
    }

    ComputeNormals();
    BuildPieces();
}
