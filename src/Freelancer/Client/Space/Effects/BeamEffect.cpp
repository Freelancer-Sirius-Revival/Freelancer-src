// The beam effect: ctor, start/kill, visibility and per-frame update, and the camera-facing
// billboard geometry it builds for a laser beam.
//
// The class and its archetype blob are declared in BeamEffect.h; the equipment code that drives
// beams (launchers, guns) is in CliLauncher.cpp.
//
// Retail: freelancer.exe, Client\space\Effect.cpp (class BeamEffect).

#include "BeamEffect.h"

#include "EffectBase.h"
#include "EffectTypes.h"
#include "EffectTypeBucket.h"
#include "EffectVertexBatch.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDTarget.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/VisEffectArch.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Common/Csys.h"
#include "EngBase/EngBase.h"
#include "Space/Cameras/SpaceCamera.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

int g_BeamEffectLiveCount = 0;
TexShape const* g_BeamEffectTexture = nullptr;

// Helpers local to this file.
namespace
{
    constexpr float HALF = 0.5f;
    constexpr float ONE = 1.0f;
    constexpr float UV_CORE = 0.75f;
    constexpr float UV_MID = 0.25f;
    constexpr float UV_U_ALT0 = 0.55f;
    constexpr float UV_U_ALT1 = 0.45f;
    constexpr float BYTE_SCALE = 255.0f;
    // The fade a killed beam runs before it is gone; the intensity falls with it.
    constexpr float BEAM_FADE_SECONDS = 0.3f;
    // m_Age before the first tick.
    constexpr float BEAM_AGE_NOT_STARTED = -1.0f;
    // m_FadeTimeLeft of a beam that is not fading.
    constexpr float BEAM_NO_FADE = -1.0f;
    // The constructor values of m_CullRadius and m_ExtendTime.
    constexpr float BEAM_CULL_RADIUS = 50.0f;
    constexpr float BEAM_EXTEND_TIME = 0.1f;
    constexpr float PROGRESS_LENGTH_PAD = 7.5f;
    constexpr float PROGRESS_FALLBACK = 50.0f;

    bool BeamGeometryOptionEnabled()
    {
        return GetGameOption(GAME_OPT_PARTICLES) != 0;
    }

    // The low byte of the scaled colour, without a clamp.
    unsigned char ColorByte(float component, float scale)
    {
        return (unsigned char)(long)(scale * component * BYTE_SCALE);
    }

    // The V span of the beam's head texture: ball {0, 0.5}, else {0.5, 1}.
    void GetHeadTextureSpan(BeamEffectArch const* arch, float& outV0, float& outV1)
    {
        if (arch->UVModeV == BeamEffectArch::HEAD_TEXTURE_BALL)
        {
            outV0 = 0.0f;
            outV1 = HALF;
        }
        else
        {
            outV0 = HALF;
            outV1 = ONE;
        }
    }

    // The V span of the beam's trail texture: thin {0, 0.45}, else {0.55, 1}.
    void GetTrailTextureSpan(BeamEffectArch const* arch, float& outV0, float& outV1)
    {
        if (arch->UVModeU == BeamEffectArch::TRAIL_TEXTURE_THIN)
        {
            outV0 = 0.0f;
            outV1 = UV_U_ALT1;
        }
        else
        {
            outV0 = UV_U_ALT0;
            outV1 = ONE;
        }
    }

    // Append a vertex at the point with the batch's current colour and UV; returns its index.
    unsigned short AppendPoint(EffectVertexBatch* batch, Vector const& point)
    {
        return (unsigned short)batch->Append(point.x, point.y, point.z);
    }
} // namespace

void EffectVertexBatch::SetColorScaled(float scale, float r, float g, float b)
{
    m_ColorR = ColorByte(r, scale);
    m_ColorG = ColorByte(g, scale);
    m_ColorB = ColorByte(b, scale);
    m_ColorA = 0xff;
}

// Retail: 0x004f9540
CBeamEffect::CBeamEffect(unsigned typeID) : CEffectBase(typeID)
{
    m_Arch = nullptr;
    m_BeamFlags = 0;
    m_CullRadius = BEAM_CULL_RADIUS;
    m_Age = BEAM_AGE_NOT_STARTED;
    m_FadeTimeLeft = BEAM_NO_FADE;
    m_ExtendTime = BEAM_EXTEND_TIME;
    ++g_BeamEffectLiveCount;
}


// Retail: 0x004f9510
CBeamEffect::~CBeamEffect()
{
    --g_BeamEffectLiveCount;
}


// All beams share the projectile bucket and the first successful code_beam lookup.
// Retail: 0x004f9600
bool CBeamEffect::Start(EffectArch* effectArch)
{
    BeamEffectArch* const beamArch = effectArch->VisBeam;
    m_Arch = beamArch;
    if (beamArch == nullptr)
        return false;

    // The beam bucket is always EFT_CODE_PROJ_EFFECT.
    constexpr unsigned BEAM_EFFECT_TYPE_ID = EFT_CODE_PROJ_EFFECT;
    EffectTypeID = BEAM_EFFECT_TYPE_ID;
    Priority = EffectTypeInfoByIndex((int)BEAM_EFFECT_TYPE_ID)->Priority;

    EffectFlags &= ~EFFECT_FLAG_DEACTIVATED;
    LinkToTypeList();

    // Already resolved once.
    if (g_BeamEffectTexture != nullptr)
        return true;

    // "code_beam" from the effect ShapeDB; a miss is FDUMPed by Find.
    g_BeamEffectTexture = g_EffectShapeDB.Find("code_beam");

    if (g_BeamEffectTexture != nullptr)
        return true;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          __FILE__, __LINE__,
          "texture ( code_beam ) for BeamEffect not found");

    // Texture miss: frozen and marked dead (the effect is already linked).
    FreezeToWorld();
    EffectFlags |= EFFECT_FLAG_DEACTIVATED;
    return false;
}

// Beams are created by the launcher code in CliLauncher.cpp.

// The world translation out, m_CullRadius back.
// Retail: 0x004f9480
float CBeamEffect::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return m_CullRadius;
}

// Hits end immediately. Other beams can fade in place for up to 0.3 seconds.
// Retail: 0x004f97a0
void CBeamEffect::Kill()
{
    if ((m_BeamFlags & BEAM_FLAG_HIT) != 0)
    {
        LinkToTypeList();
        FreezeToWorld();
        EffectFlags |= EFFECT_FLAG_DEACTIVATED;
        return;
    }

    // Frozen; marked dead only when the owner is gone (FreezeToWorld does that).
    LinkToTypeList();
    FreezeToWorld();

    // Below 0.0 or above the cap becomes the cap; exactly 0.0 and NaN are left
    // alone.
    if (m_FadeTimeLeft < 0.0f || m_FadeTimeLeft > BEAM_FADE_SECONDS)
        m_FadeTimeLeft = BEAM_FADE_SECONDS;
}

// Only the side-plane tests replace the visibility bit. Earlier exits preserve it.
// Retail: 0x004f9980
bool CBeamEffect::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    // No code_beam texture: the visibility bit as it stands.
    if (g_BeamEffectTexture == nullptr)
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;

    // Below the perf level (or unordered) the beam is killed with the base kill: link if
    // needed, freeze to the world, then mark it deactivated.
    float const perf = GetPerfGenericEffectPerf();
    if (!(Priority >= perf))
    {
        CEffectBase::Kill();
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;
    }

    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    ICamera* const camIface = AsCamera(cam);
    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector const viewPos = TransformPoint(*viewXform, worldPos);

    // The sphere's far edge must lie strictly beyond the near plane.
    float const negZ = -viewPos.z;
    float const farEdge = negZ + radius;
    if (!(camIface->GetZNear() < farEdge))
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;

    // The pbubble test: NegZ - Radius must be strictly inside Near + (Far - Near) * (1 - perf)
    // (NaN leaves).
    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)EffectTypeID);
    float const nearDistance = negZ - radius;
    float const pbubbleNear = typeInfo->PbubbleNear * g_EffectDistanceScale;
    float const pbubbleFar = typeInfo->PbubbleFar * g_EffectDistanceScale;
    float const threshold = (pbubbleFar - pbubbleNear) * (1.0f - perf) + pbubbleNear;
    if (!(threshold > nearDistance))
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;

    // The two side planes (cam->PlaneX and cam->PlaneY): outside when the plane distance
    // is greater than the radius or NaN.
    float const distX = fabsf(viewPos.x) * cam->PlaneX.x + viewPos.z * cam->PlaneX.z;
    float const distY = fabsf(viewPos.y) * cam->PlaneY.y + viewPos.z * cam->PlaneY.z;
    if (!(distX <= radius) || !(distY <= radius))
    {
        m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;
    }

    m_BeamFlags = (unsigned char)(m_BeamFlags | BEAM_FLAG_VISIBLE);
    return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;
}

// Advance extension and fade time. Expiry deactivates the beam before geometry is built.
// Retail: 0x004f9c20
bool CBeamEffect::TickDraw(float dt, CSpaceCamera* cam)
{
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return false;

    if (ShouldSkipLocalServerTick())
        return true;

    // Below zero (or NaN) restarts at 0, else accumulates.
    if (!(m_Age >= 0.0f))
        m_Age = 0.0f;
    else
        m_Age = m_Age + dt;

    // No lifetime (<= 0 or NaN): keep drawing.
    if (!(m_FadeTimeLeft > 0.0f))
        return true;

    // Still above zero (or NaN) after the tick: keep drawing.
    m_FadeTimeLeft = m_FadeTimeLeft - dt;
    if (!(m_FadeTimeLeft <= 0.0f))
        return true;

    // The base kill, which marks the beam dead.
    CEffectBase::Kill();
    return false;
}

// Hits and the first frame use a single flash even for a multi-segment bolt.
// Retail: 0x004fa0a0
bool CBeamEffect::BuildGeometry(CSpaceCamera* cam)
{
    m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
    if (!BeamGeometryOptionEnabled())
        return false;

    Transform stackXform;
    Transform* useXform = &LocalXform;

    // With a watched object and an engine instance (EngineIndex != INVALID_INSTANCE_INDEX):
    // instance transform x local; otherwise LocalXform.
    if (WatchedObject() != nullptr && EngineIndex != INVALID_INSTANCE_INDEX)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
            EngineIndex);
        stackXform = MultiplyTransforms(*instanceXform, LocalXform);
        useXform = &stackXform;
    }

    // t = m_Age / m_ExtendTime only when m_Age is strictly below m_ExtendTime (ordered), else 1.
    float t = 1.0f;
    if (m_Age < m_ExtendTime)
        t = m_Age / m_ExtendTime;

    float const intensity = m_FadeTimeLeft > 0.0f ? m_FadeTimeLeft / BEAM_FADE_SECONDS : 1.0f;

    BeamEffectArch* const arch = this->m_Arch;

    if ((m_BeamFlags & BEAM_FLAG_HIT) != 0)
    {
        BuildSingleSegment(useXform, 0.0f, intensity);
        return true;
    }
    if (t == 0.0f)
    {
        BuildSingleSegment(useXform, 0.0f, intensity);
        return true;
    }

    if (arch->SegmentMode == BeamEffectArch::SEGMENT_SPEAR)
        BuildSingleSegment(useXform, t, intensity);
    else if (arch->SegmentMode == BeamEffectArch::SEGMENT_BOLT)
        BuildMultiSegment(useXform, t, intensity);
    return true;
}

// Append the tip fan and the crossed trail triangles to the shared beam batch.
// Retail: 0x004fa270
void CBeamEffect::BuildSingleSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    float nearR = arch->RadiusNear;
    if (t == 0.0f && (m_BeamFlags & BEAM_FLAG_USE_LOOK_DIR) != 0)
    {
        if (!IsFirstPersonCameraCurrent())
            nearR = arch->RadiusNearAlt;
    }

    float tipR = arch->RadiusTip;
    if (tipR < nearR)
        tipR = nearR;

    // How far the trail reaches behind and in front of the origin. No clamps here (unlike
    // BuildMultiSegment).
    float const behind = (arch->Radius0 - nearR) * t + nearR;
    float const inFront = (arch->Radius1 - nearR) * t + nearR;

    // Cross arms in local XY, beam extent along local Z.
    auto const append = [&](float x, float y, float z)
    {
        return AppendPoint(batch, TransformPoint(*worldXform, {x, y, z}));
    };

    float uvV0;
    float uvV1;
    GetHeadTextureSpan(arch, uvV0, uvV1);
    float const uvVMid = (uvV0 + uvV1) * HALF;

    float uvU0;
    float uvU1;
    GetTrailTextureSpan(arch, uvU0, uvU1);

    float const scale0 = intensity * arch->IntensityScale0;
    float const scale1 = intensity * arch->IntensityScale1;

    // Tip cross: V0 the origin, V1 tip+X, V2 tip+Y, V3 tip-X, V4 tip-Y.
    // Fan: (0,1,2)(0,3,2)(0,3,4)(0,1,4).
    batch->SetColorScaled(scale0, arch->ColorOuter.r, arch->ColorOuter.g, arch->ColorOuter.b);
    batch->SetU(UV_CORE);
    batch->SetV(uvVMid);
    unsigned short const i0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale0, arch->ColorTip.r, arch->ColorTip.g, arch->ColorTip.b);
    batch->SetU(HALF);
    batch->SetV(uvV0);
    unsigned short const i1 = append(tipR, 0.0f, 0.0f);

    batch->SetV(uvV1);
    unsigned short const i2 = append(0.0f, tipR, 0.0f);

    batch->SetU(ONE);
    batch->SetV(uvV1);
    unsigned short const i3 = append(-tipR, 0.0f, 0.0f);

    batch->SetV(uvV0);
    unsigned short const i4 = append(0.0f, -tipR, 0.0f);

    // The trail: the ends of the beam and the nearR cross around the origin. The tip fan's
    // indices are pushed AFTER these vertices.
    batch->SetColorScaled(scale1, arch->ColorOuter.r, arch->ColorOuter.g, arch->ColorOuter.b);
    batch->SetU(0.0f);
    batch->SetV(uvU0);
    unsigned short const a0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale1, arch->ColorCore.r, arch->ColorCore.g, arch->ColorCore.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a1 = append(0.0f, 0.0f, -behind);

    batch->SetColorScaled(scale1, arch->ColorMid.r, arch->ColorMid.g, arch->ColorMid.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a2 = append(0.0f, 0.0f, inFront);

    batch->SetColorScaled(scale1, arch->ColorTip.r, arch->ColorTip.g, arch->ColorTip.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU0);
    unsigned short const a3 = append(nearR, 0.0f, 0.0f);
    unsigned short const a4 = append(-nearR, 0.0f, 0.0f);
    unsigned short const a5 = append(0.0f, nearR, 0.0f);
    unsigned short const a6 = append(0.0f, -nearR, 0.0f);

    // All indices (tip, then second).
    batch->PushTriangle(i0, i1, i2);
    batch->PushTriangle(i0, i3, i2);
    batch->PushTriangle(i0, i3, i4);
    batch->PushTriangle(i0, i1, i4);

    batch->PushTriangle(a0, a1, a3);
    batch->PushTriangle(a0, a1, a4);
    batch->PushTriangle(a0, a1, a5);
    batch->PushTriangle(a0, a1, a6);
    batch->PushTriangle(a0, a2, a3);
    batch->PushTriangle(a0, a2, a4);
    batch->PushTriangle(a0, a2, a5);
    batch->PushTriangle(a0, a2, a6);
}

// The SEGMENT_BOLT ("BeamBolt") builder. A tip cross (tipR) fanned from the
// origin, then a tube: origin -> start behind it, the nearR ring around the origin, the ring
// pushed forward to mid, and mid -> mid+end in front.
// Retail: 0x004fb1e0
void CBeamEffect::BuildMultiSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    // nearR = core_width, or flash_size when t == 0; tipR = head_width, raised to nearR.
    float nearR = arch->RadiusNear;
    if (t == 0.0f)
        nearR = arch->RadiusNearAlt;
    float tipR = arch->RadiusTip;
    if (tipR < nearR)
        tipR = nearR;

    // How far the tube reaches behind the origin and in front of mid, and mid. At least nearR,
    // nearR and 0.
    float const behind = std::max<float>(arch->Radius0 - nearR, 0.0f) * t + nearR;
    float const inFront = std::max<float>(arch->Radius1 - nearR, 0.0f) * t + nearR;
    float const mid = std::max<float>(arch->RadiusMid, 0.0f) * t;

    auto const append = [&](float x, float y, float z)
    {
        return AppendPoint(batch, TransformPoint(*worldXform, {x, y, z}));
    };

    float uvV0;
    float uvV1;
    GetHeadTextureSpan(arch, uvV0, uvV1);
    float const uvVMid = (uvV0 + uvV1) * HALF;

    float uvU0;
    float uvU1;
    GetTrailTextureSpan(arch, uvU0, uvU1);

    // head_brightness and trail_brightness times the intensity.
    float const scale0 = intensity * arch->IntensityScale0;
    float const scale1 = intensity * arch->IntensityScale1;

    // Tip cross, head_brightness.
    batch->SetColorScaled(scale0, arch->ColorOuter.r, arch->ColorOuter.g, arch->ColorOuter.b);
    batch->SetU(UV_CORE);
    batch->SetV(uvVMid);
    unsigned short const i0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale0, arch->ColorTip.r, arch->ColorTip.g, arch->ColorTip.b);
    batch->SetU(HALF);
    batch->SetV(uvV0);
    unsigned short const i1 = append(tipR, 0.0f, 0.0f);
    // V stays uvV0 here.
    batch->SetU(ONE);
    batch->SetV(uvV0);
    unsigned short const i2 = append(0.0f, tipR, 0.0f);
    batch->SetU(ONE);
    batch->SetV(uvV1);
    unsigned short const i3 = append(-tipR, 0.0f, 0.0f);
    batch->SetU(HALF);
    batch->SetV(uvV1);
    unsigned short const i4 = append(0.0f, -tipR, 0.0f);

    // Tube, trail_brightness.
    batch->SetColorScaled(scale1, arch->ColorOuter.r, arch->ColorOuter.g, arch->ColorOuter.b);
    batch->SetU(0.0f);
    batch->SetV(uvU1);
    unsigned short const a0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale1, arch->ColorCore.r, arch->ColorCore.g, arch->ColorCore.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU0);
    unsigned short const a1 = append(0.0f, 0.0f, -behind);

    // outter_color, U 0.25, the second trail V: the nearR ring.
    batch->SetColorScaled(scale1, arch->ColorTip.r, arch->ColorTip.g, arch->ColorTip.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a2 = append(nearR, 0.0f, 0.0f);
    unsigned short const b0 = append(-nearR, 0.0f, 0.0f);
    unsigned short const b1 = append(0.0f, nearR, 0.0f);
    unsigned short const b2 = append(0.0f, -nearR, 0.0f);

    // sec_core_color, U 0, the first trail V: mid.
    batch->SetColorScaled(scale1, arch->ColorBand1.r, arch->ColorBand1.g, arch->ColorBand1.b);
    batch->SetU(0.0f);
    batch->SetV(uvU0);
    unsigned short const b3 = append(0.0f, 0.0f, mid);

    // tail_color, U 0.25, the second trail V: in front of mid.
    batch->SetColorScaled(scale1, arch->ColorMid.r, arch->ColorMid.g, arch->ColorMid.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const b4 = append(0.0f, 0.0f, mid + inFront);

    // trail_brightness * sec_outter_color, U 0.25, the first trail V: the ring pushed forward to
    // mid.
    batch->SetColor(scale1 * arch->ColorBand2.r, scale1 * arch->ColorBand2.g,
                    scale1 * arch->ColorBand2.b);
    batch->SetV(uvU0);
    batch->SetU(UV_MID);
    unsigned short const c0 = append(nearR, 0.0f, mid);
    unsigned short const c1 = append(-nearR, 0.0f, mid);
    unsigned short const c2 = append(0.0f, nearR, mid);
    unsigned short const c3 = append(0.0f, -nearR, mid);

    batch->PushTriangle(i0, i1, i2);
    batch->PushTriangle(i0, i3, i2);
    batch->PushTriangle(i0, i3, i4);
    batch->PushTriangle(i0, i1, i4);

    batch->PushTriangle(a0, a1, a2);
    batch->PushTriangle(a0, a1, b0);
    batch->PushTriangle(a0, a1, b1);
    batch->PushTriangle(a0, a1, b2);

    batch->PushQuad(a0, b3, c0, a2);
    batch->PushQuad(a0, b3, c1, b0);
    batch->PushQuad(a0, b3, c2, b1);
    batch->PushQuad(a0, b3, c3, b2);

    batch->PushTriangle(b3, b4, c0);
    batch->PushTriangle(b3, b4, c1);
    batch->PushTriangle(b3, b4, c2);
    batch->PushTriangle(b3, b4, c3);
}

// Convert the padded beam length to seconds until full extension.
// Retail: 0x004fc8b0
void CBeamEffect::SetProgressFromSpeed(float speed)
{
    BeamEffectArch* arch = this->m_Arch;
    if (arch != nullptr)
    {
        m_ExtendTime =
            (arch->RadiusMid + arch->Radius1 + PROGRESS_LENGTH_PAD) / speed;
        return;
    }
    m_ExtendTime = PROGRESS_FALLBACK / speed;
}

// Retail: 0x004fc8f0
void CBeamEffect::SetHitFlags(bool hit, bool hitPlayer)
{
    // ((hit << 1) ^ f) & 2 ^ f, then ((hitPlayer << 2) ^ that) & 4 ^ that.
    unsigned char flags = m_BeamFlags;
    flags = (unsigned char)(((((hit ? 1u : 0u) << 1) ^ flags) & BEAM_FLAG_HIT) ^ flags);
    flags = (unsigned char)(((((hitPlayer ? 1u : 0u) << 2) ^ flags) & BEAM_FLAG_HIT_PLAYER) ^ flags);
    m_BeamFlags = flags;
}
