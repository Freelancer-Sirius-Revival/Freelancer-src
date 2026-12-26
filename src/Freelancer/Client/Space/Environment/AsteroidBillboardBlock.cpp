// The billboards of an asteroid field: rock pictures drawn beyond the real asteroids.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "AsteroidBillboardBlock.h"

#include "BillboardBatch.h"
#include "CliAsteroid.h"
#include "CliAsteroidInternal.h"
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
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"

#include <algorithm>
#include <math.h>

namespace
{
    const float LIGHT_SIDE_OFFSET = 1.0f;
    const float LIGHT_WRAP = 0.5f;
    constexpr float BYTE_TO_UNIT = 0.003921568859368563f;
    constexpr float RAND_SCALE = 1.0f / 32768.0f;
    // Half the angle of the cone that the rock sphere fills, 35 degrees.
    constexpr float ROCK_CONE_HALF_ANGLE = 0.6108652353286743f;
    // A fainter rock is not drawn.
    constexpr float ROCK_MIN_ALPHA = 0.02f;
    // A rock keeps its place up to this much beyond the squared radius of the sphere.
    constexpr float ROCK_KEEP_MARGIN_SQ = 10.0f;
    constexpr int BILLBOARD_ALPHA_REF_OPAQUE = 0x80;
    constexpr int VERTICES_PER_ROCK = 3;
    // fade_dist_percent without the key.
    constexpr float DEFAULT_FADE_DIST_PERCENT = 0.3f;
    // At detail 0. At detail 1 both scales are 1.
    constexpr float COUNT_SCALE_AT_ZERO_DETAIL = 0.25f;
    constexpr float START_DIST_SCALE_AT_ZERO_DETAIL = 0.75f;

    // 0 to 1. Light from slightly behind counts too.
    float LightWeight(float dot)
    {
        return dot < -LIGHT_WRAP ? 0.0f : (dot + LIGHT_WRAP) / (LIGHT_WRAP + 1.0f);
    }

    // Below this squared sine of the angle between them, the camera looks along the up axis.
    constexpr float MIN_SIDE_AXIS_SQ = 1e-8f;

    // dir can have any length.
    ColorRGB LightFrom(const Vector& dir, const Vector& lightDir, const ColorRGB& lightAmbient,
                       const ColorRGB& lightColor)
    {
        return lightAmbient + lightColor * LightWeight(Dot(Normalize(dir), lightDir));
    }
} // namespace

// The rocks share one colour for the tip and four for the corners, so the light is computed once
// per field.
// Retail: 0x0054e130
AsteroidBillboardColors AsteroidBillboardBlock::ComputeLighting(const Vector& pos, const Vector& forward,
                                                                const Vector& right) const
{
    CEngineLight* slots[NEARBY_LIGHT_SLOTS];
    const int lightCount =
        CollectNearbyLights(slots, NEARBY_LIGHT_SLOTS, &pos.x, NEARBY_LIGHT_RADIUS, false);

    unsigned char ambientBytes[3];
    EngineLightGetAmbientRGBBytes(ambientBytes);
    const ColorRGB systemAmbient = {(float)ambientBytes[0], (float)ambientBytes[1],
                                    (float)ambientBytes[2]};
    const ColorRGB ambient =
        systemAmbient * (m_AmbientIntensity * BYTE_TO_UNIT) * m_TintedAmbient * m_ColorShift;
    AsteroidBillboardColors colors = {ambient, {ambient, ambient, ambient, ambient}};

    // A light that is switched off gives no values; the ones of the light before it stay.
    Vector lightDir = {0.0f, 0.0f, 0.0f};
    ColorRGB lightColor = {0.0f, 0.0f, 0.0f};
    int lit = 0;
    for (int slotIndex = 0; slotIndex < lightCount; ++slotIndex)
    {
        if (lit >= m_MaxLights)
            break;
        CEngineLight* const light = slots[slotIndex];
        if (light->GetType() != LIGHT_DIRECTIONAL)
            continue;

        ColorRGB lightAmbient = {0.0f, 0.0f, 0.0f};
        light->Sample(&pos.x, &lightDir.x, &lightAmbient.r, &lightColor.r);
        lightColor = lightColor * m_TintedDiffuse;

        const Vector side = right * LIGHT_SIDE_OFFSET;
        const Vector top = m_Up * LIGHT_SIDE_OFFSET;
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

// A rock is one triangle. The tip has the colour of the centre.
// Retail: 0x0054f9f0
void AsteroidBillboardBlock::EmitRock(BillboardBatch& batch, const AsteroidBillboardRock& rock,
                                      const Vector& right, const AsteroidBillboardColors& colors) const
{
    // The corners of the texture, in turn.
    static const float CORNERS[4][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}};
    const float* const uvLow = CORNERS[rock.TextureSide];
    const float* const uvHigh = CORNERS[(rock.TextureSide + 1) % 4];

    const float size = rock.HalfSize * 2.0f;
    const Vector halfBase = (rock.SwapAxes ? right : m_Up) * size;
    const Vector toApex = (rock.SwapAxes ? m_Up : right) * (rock.NegateApex ? -size : size);

    const unsigned baseColor = PackD3DColor(colors.Corner[rock.TextureSide], rock.Alpha);
    batch.Add(rock.Pos - halfBase, baseColor, uvLow[0], uvLow[1]);
    batch.Add(rock.Pos + halfBase, baseColor, uvHigh[0], uvHigh[1]);
    batch.Add(rock.Pos + toApex, PackD3DColor(colors.Center, rock.Alpha), 0.5f, 0.5f);
}

// Sets the render states and takes them back.
// Retail: 0x0054e900
void AsteroidBillboardBlock::Draw(CSpaceCamera* camera, Exclusion::CAsteroidExclusionZoneMgr* excl)
{
    ICamera* const cam = AsCamera(camera);
    const Vector right = UpdateBillboardAxes(m_Up, *cam->GetOrientation());
    if (m_Shape == nullptr)
        return;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetModelview(cam->GetViewTransform());
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    int oldAlphaRef = 0;
    pipe->GetRenderState(D3DRS_ALPHAREF, &oldAlphaRef);
    pipe->SetRenderState(D3DRS_ALPHAREF, BILLBOARD_ALPHA_REF_OPAQUE);
    pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    PipelineApplyTssTable(pipe, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(pipe, 1, TSS_DISABLE);
    PipelineApplyRsTable(pipe, RS_VERTEX_COLOR);
    PipelineApplyRsTable(pipe, RS_UNLIT_OPAQUE);

    DrawRocks(camera, right, excl);

    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    pipe->SetRenderState(D3DRS_ALPHAREF, oldAlphaRef);
    PipelineApplyRsTable(pipe, RS_NO_VERTEX_COLOR);
    PipelineApplyRsTable(pipe, RS_LIT_OPAQUE);
}

// Moves the rocks and draws the opaque ones, then the transparent ones.
void AsteroidBillboardBlock::DrawRocks(CSpaceCamera* camera, const Vector& right,
                                       Exclusion::CAsteroidExclusionZoneMgr* excl)
{
    const ICamera* const cam = AsCamera(camera);
    const Vector camPos = *cam->GetPosition();
    const Vector forward = -GetMatrixColumn(*cam->GetOrientation(), 2);
    const Vector farCenter = camPos + forward * m_SphereAhead;
    const AsteroidBillboardColors colors =
        GetGameOption(GAME_OPT_LIGHTING) != 0
            ? ComputeLighting(camPos, forward, right)
            : AsteroidBillboardColors{m_TintedDiffuse, {m_TintedDiffuse, m_TintedDiffuse,
                                                        m_TintedDiffuse, m_TintedDiffuse}};

    BillboardBatch batch;
    if (!batch.Begin((int)m_Rocks.size() * VERTICES_PER_ROCK))
        return;

    // After a cut of the camera every rock gets a new place.
    const bool scatterAll = camera->Cut;
    std::vector<const AsteroidBillboardRock*> transparent;
    for (AsteroidBillboardRock& rock : m_Rocks)
    {
        if (!PlaceRock(rock, farCenter, scatterAll, excl) || !rock.Visible)
            continue;
        FadeRock(rock, camPos, forward, farCenter);
        if (rock.Alpha <= ROCK_MIN_ALPHA)
            continue;
        if (rock.Alpha < 1.0f)
            transparent.push_back(&rock);
        else
            EmitRock(batch, rock, right, colors);
    }
    batch.Draw();

    if (transparent.empty())
        return;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    pipe->SetRenderState(D3DRS_ALPHAREF, ASTEROID_ALPHA_REF_BLEND);
    PipelineApplyRsTable(pipe, RS_UNLIT_BLEND);
    if (!batch.Begin((int)transparent.size() * VERTICES_PER_ROCK))
        return;
    for (const AsteroidBillboardRock* const rock : transparent)
        EmitRock(batch, *rock, right, colors);
    batch.Draw();
}

Vector UpdateBillboardAxes(Vector& up, const Matrix& cameraOrientation)
{
    const Vector back = GetMatrixColumn(cameraOrientation, 2);
    Vector right = Cross(up, back);
    if (Dot(right, right) < MIN_SIDE_AXIS_SQ)
        right = GetMatrixColumn(cameraOrientation, 0);
    right = Normalize(right);
    up = Cross(back, right);
    return right;
}

// Inside the zone of the field, and outside the exclusion zones or among the rocks that such a zone
// keeps.
bool AsteroidBillboardBlock::IsPlaceAllowed(const AsteroidBillboardRock& rock,
                                            Exclusion::CAsteroidExclusionZoneMgr* excl) const
{
    if (m_Zone != nullptr && m_Zone->GetImmersion(rock.Pos) == 0.0f)
        return false;
    if (excl == nullptr)
        return true;
    float density = EXCLUSION_DIST_NONE;
    if (excl->IsExcluded(rock.Pos, Exclusion::EOT_BILLBOARD, &density))
        return false;
    return rock.Phase <= (density > 0.0f ? density : m_DensityScale);
}

// Gives rocks outside the sphere a new place, after a cut all of them. False: not drawn in this
// frame.
bool AsteroidBillboardBlock::PlaceRock(AsteroidBillboardRock& rock, const Vector& farCenter, bool scatterAll,
                                       Exclusion::CAsteroidExclusionZoneMgr* excl) const
{
    if (scatterAll)
    {
        rock.Pos = farCenter + RandomInsideSphere(m_SphereRadius);
        rock.Visible = IsPlaceAllowed(rock, excl);
        return true;
    }

    const Vector fromCenter = rock.Pos - farCenter;
    if (Dot(fromCenter, fromCenter) <= m_SphereRadius * m_SphereRadius + ROCK_KEEP_MARGIN_SQ)
        return true;

    // On the surface of the sphere. The rock fades in from the next frame on.
    rock.Pos = farCenter + RandomOnUnitSphere() * m_SphereRadius;
    rock.Alpha = 0.0f;
    rock.Visible = IsPlaceAllowed(rock, excl);
    return false;
}

// A rock is faint at the edge of the sphere and close to the camera.
void AsteroidBillboardBlock::FadeRock(AsteroidBillboardRock& rock, const Vector& camPos,
                                      const Vector& forward, const Vector& farCenter) const
{
    const float depth = Dot(rock.Pos - camPos, forward);

    // The width of the shell in which the rocks fade. Behind the centre of the sphere it grows with
    // the depth.
    float band = m_SphereFadeWidth;
    if (depth > m_SphereAhead)
    {
        const float t = std::min<float>(1.0f, (depth - m_SphereAhead) / m_SphereRadius);
        band = ((1.0f - m_FadeDistPercent) * t * 0.5f + m_FadeDistPercent) * m_SphereRadius;
    }
    const Vector fromCenter = rock.Pos - farCenter;
    const float distSq = Dot(fromCenter, fromCenter);
    rock.Alpha =
        std::min<float>(1.0f, (m_SphereRadius * m_SphereRadius - distSq) / (band * band));

    // Close rocks fade out before the real asteroids.
    if (depth < m_NearFadeStart)
        rock.Alpha = 0.0f;
    else if (depth < m_NearFadeEnd)
        rock.Alpha *= (depth - m_NearFadeStart) / (m_NearFadeEnd - m_NearFadeStart);
}

namespace
{
    bool BillboardRandomBool()
    {
        return (float)rand() * RAND_SCALE > 0.5f;
    }
    constexpr float BILLBOARD_MARGIN_SCALE = 1.25f;
} // namespace

// A lower detail gives fewer rocks and a shorter distance. Builds the rocks again.
// Retail: 0x00550000
void AsteroidBillboardBlock::SetQuality(float detail)
{
    m_CountScale = (1.0f - detail) * COUNT_SCALE_AT_ZERO_DETAIL + detail;
    const float detailSq = detail * detail;
    m_StartDistScale = (1.0f - detailSq) * START_DIST_SCALE_AT_ZERO_DETAIL + detailSq;
    EnsureRocks();
}

// Retail: 0x0054feb0
void AsteroidBillboardBlock::SetFadePlanes(float a, float b)
{
    m_NearFadeStart = std::min<float>(a, b);
    m_NearFadeEnd = std::max<float>(a, b);
}

void AsteroidBillboardBlock::RaiseCount(Exclusion::CAsteroidExclusionZoneMgr* excl)
{
    m_DensityScale = 1.0f;
    if (excl == nullptr)
        return;
    const int fieldCount = m_Count;
    m_Count = std::max<int>(m_Count, excl->GetMaxBillboardCount());
    m_DensityScale = (float)fieldCount / (float)m_Count;
    excl->NormalizeBillboardDensity(m_Count);
}

// Retail: 0x0054fee0
void AsteroidBillboardBlock::ApplyTints(const ColorRGB* diffuse, const ColorRGB* ambient)
{
    m_TintedDiffuse = CapAtOne(m_ColorShift * *diffuse);
    m_TintedAmbient = CapAtOne(*ambient);
}

// The keys of [AsteroidBillboards].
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
            m_Shape = shapes->Find(reader.GetValueString());
        }
        else if (reader.IsValue("count"))
        {
            m_Count = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("size"))
        {
            const float a = reader.GetValueFloat(0);
            const float b = reader.GetValueFloat(1);
            m_SizeMin = std::min<float>(a, b);
            m_SizeMax = std::max<float>(a, b);
        }
        else if (reader.IsValue("start_dist"))
        {
            m_StartDist = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("fade_dist_percent"))
        {
            m_FadeDistPercent = std::clamp<float>(reader.GetValueFloat(0), 0.0f, 1.0f);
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

// Until ParseINI has read the section, it only frees the rocks.
// Retail: 0x0054de10
void AsteroidBillboardBlock::EnsureRocks()
{
    m_Rocks.clear();

    if (!m_Parsed)
        return;

    const int rockCount = (int)((double)m_Count * m_CountScale);
    if (rockCount <= 0)
    {
        // The block is set up all the same.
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
        // The order of the random numbers decides how the rocks look.
        rock.TextureSide = BillboardRandomBool() ? 1 : 0;
        rock.TextureSide += BillboardRandomBool() ? 2 : 0;
        rock.SwapAxes = BillboardRandomBool();
        rock.NegateApex = BillboardRandomBool();
        rock.Phase = (float)index / (float)rockCount;
        m_Rocks.push_back(rock);
    }

    if (m_StartDist > 0.0f)
    {
        const float startDist = m_StartDistScale * m_StartDist;
        const float t = tanf(ROCK_CONE_HALF_ANGLE);
        m_SphereRadius = startDist * t / (1.0f - t);
        m_SphereAhead = m_SphereRadius + startDist;
        m_SphereFadeWidth = m_SphereRadius * m_FadeDistPercent;
    }

    // A shape without a loaded texture is dropped.
    if (m_Shape != nullptr)
    {
        const RpTextureHandle* const handle = m_Shape->GetGPUHandle(0);
        if (DALib::g_Pipeline->IsTexture(handle) != 0)
            m_Shape = nullptr;
    }
}

// False when the camera is too far from the zone to see a rock.
// Retail: 0x0054e040
bool AsteroidBillboardBlock::NearCamera(const Vector& camPos) const
{
    const Universe::IZone* const zone = m_Zone;
    if (zone == nullptr)
        return true;

    const float margin = (m_SphereAhead + m_SphereRadius) * BILLBOARD_MARGIN_SCALE;

    const Vector fromZone = camPos - zone->GetPos();
    const float dist = Length(fromZone);
    if (dist > zone->GetRadius() + margin)
        return false;
    return dist - zone->GetRadiusAlong(Normalize(fromZone)) <= margin;
}
