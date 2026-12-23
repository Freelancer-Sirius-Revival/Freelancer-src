// The beam effect: the picture of a laser shot.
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
#include "Common/Graphics/EffectArch.h"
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

namespace
{
    constexpr float HALF = 0.5f;
    constexpr float ONE = 1.0f;
    constexpr float UV_CORE = 0.75f;
    constexpr float UV_MID = 0.25f;
    constexpr float UV_U_ALT0 = 0.55f;
    constexpr float UV_U_ALT1 = 0.45f;
    constexpr float BYTE_SCALE = 255.0f;
    // Seconds until a beam that ends is gone.
    constexpr float BEAM_FADE_SECONDS = 0.3f;
    constexpr float BEAM_AGE_NOT_STARTED = -1.0f;
    // Of a beam that does not end.
    constexpr float BEAM_NO_FADE = -1.0f;
    constexpr float BEAM_CULL_RADIUS = 50.0f;
    constexpr float BEAM_EXTEND_TIME = 0.1f;
    constexpr float PROGRESS_LENGTH_PAD = 7.5f;
    constexpr float PROGRESS_FALLBACK = 50.0f;

    bool BeamGeometryOptionEnabled()
    {
        return GetGameOption(GAME_OPT_PARTICLES) != 0;
    }

    // A value above 1 wraps around.
    unsigned char ColorByte(float component, float scale)
    {
        return (unsigned char)(long)(scale * component * BYTE_SCALE);
    }

    // The part of the texture for the head.
    void GetHeadTextureSpan(BeamEffectArch const* arch, float& outV0, float& outV1)
    {
        if (arch->HeadTextureKind == BeamEffectArch::HEAD_TEXTURE_BALL)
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

    // The part of the texture for the trail.
    void GetTrailTextureSpan(BeamEffectArch const* arch, float& outV0, float& outV1)
    {
        if (arch->TrailTextureKind == BeamEffectArch::TRAIL_TEXTURE_THIN)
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

    // Uses the current colour and texture coordinates of the batch.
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

// All beams share one texture and one list.
// Retail: 0x004f9600
bool CBeamEffect::Start(EffectArch* effectArch)
{
    BeamEffectArch* const beamArch = effectArch->VisBeam;
    m_Arch = beamArch;
    if (beamArch == nullptr)
        return false;

    // Also for a beam from another section.
    constexpr unsigned BEAM_EFFECT_TYPE_ID = EFT_CODE_PROJ_EFFECT;
    EffectTypeID = BEAM_EFFECT_TYPE_ID;
    Priority = EffectTypeInfoByIndex((int)BEAM_EFFECT_TYPE_ID)->Priority;

    EffectFlags &= ~EFFECT_FLAG_DEACTIVATED;
    LinkToTypeList();

    if (g_BeamEffectTexture != nullptr)
        return true;

    // Logs an error when it is missing.
    g_BeamEffectTexture = g_EffectShapeDB.Find("code_beam");

    if (g_BeamEffectTexture != nullptr)
        return true;

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          __FILE__, __LINE__,
          "texture ( code_beam ) for BeamEffect not found");

    // Without the texture nothing is drawn.
    FreezeToWorld();
    EffectFlags |= EFFECT_FLAG_DEACTIVATED;
    return false;
}

// Returns the radius for the visibility test.
// Retail: 0x004f9480
float CBeamEffect::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return m_CullRadius;
}

// A beam that hit something ends at once, another one fades in place.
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

    LinkToTypeList();
    FreezeToWorld();

    // A shorter fade that is already running stays.
    if (m_FadeTimeLeft < 0.0f || m_FadeTimeLeft > BEAM_FADE_SECONDS)
        m_FadeTimeLeft = BEAM_FADE_SECONDS;
}

// An early return keeps the visibility of the last frame.
// Retail: 0x004f9980
bool CBeamEffect::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    if (g_BeamEffectTexture == nullptr)
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;

    // The detail of the effects is too low for the priority of beams.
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

    // Behind the camera.
    float const negZ = -viewPos.z;
    float const farEdge = negZ + radius;
    if (!(camIface->GetZNear() < farEdge))
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;

    // With a lower detail beams are visible less far.
    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)EffectTypeID);
    float const nearDistance = negZ - radius;
    float const pbubbleNear = typeInfo->PbubbleNear * g_EffectDistanceScale;
    float const pbubbleFar = typeInfo->PbubbleFar * g_EffectDistanceScale;
    float const threshold = (pbubbleFar - pbubbleNear) * (1.0f - perf) + pbubbleNear;
    if (!(threshold > nearDistance))
        return (m_BeamFlags & BEAM_FLAG_VISIBLE) != 0;

    // Outside the view to the side.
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

// Before BuildGeometry, so that a beam that has ended is not drawn.
// Retail: 0x004f9c20
bool CBeamEffect::TickDraw(float dt, CSpaceCamera* cam)
{
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return false;

    if (ShouldSkipLocalServerTick())
        return true;

    // The first tick.
    if (!(m_Age >= 0.0f))
        m_Age = 0.0f;
    else
        m_Age = m_Age + dt;

    if (!(m_FadeTimeLeft > 0.0f))
        return true;

    m_FadeTimeLeft = m_FadeTimeLeft - dt;
    if (!(m_FadeTimeLeft <= 0.0f))
        return true;

    CEffectBase::Kill();
    return false;
}

// A shot that hit something, or that is in its first frame, is only a flash.
// Retail: 0x004fa0a0
bool CBeamEffect::BuildGeometry(CSpaceCamera* cam)
{
    m_BeamFlags = (unsigned char)(m_BeamFlags & ~BEAM_FLAG_VISIBLE);
    if (!BeamGeometryOptionEnabled())
        return false;

    Transform stackXform;
    Transform* useXform = &LocalXform;

    // At the hardpoint, or in the world after the owner is gone.
    if (WatchedObject() != nullptr && EngineIndex != INVALID_INSTANCE_INDEX)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
            EngineIndex);
        stackXform = MultiplyTransforms(*instanceXform, LocalXform);
        useXform = &stackXform;
    }

    // 0 to 1: the beam grows to its full length.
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

// [BeamSpear]
// Retail: 0x004fa270
void CBeamEffect::BuildSingleSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    float nearR = arch->CoreWidth;
    if (t == 0.0f && (m_BeamFlags & BEAM_FLAG_USE_LOOK_DIR) != 0)
    {
        if (!IsFirstPersonCameraCurrent())
            nearR = arch->FlashSize;
    }

    float tipR = arch->HeadWidth;
    if (tipR < nearR)
        tipR = nearR;

    // How far the beam reaches behind and in front of the origin.
    float const behind = (arch->TipLength - nearR) * t + nearR;
    float const inFront = (arch->TailLength - nearR) * t + nearR;

    // The beam lies along z.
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

    float const scale0 = intensity * arch->HeadBrightness;
    float const scale1 = intensity * arch->TrailBrightness;

    // The head: a cross of four points around the origin.
    batch->SetColorScaled(scale0, arch->CoreColor.r, arch->CoreColor.g, arch->CoreColor.b);
    batch->SetU(UV_CORE);
    batch->SetV(uvVMid);
    unsigned short const i0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale0, arch->OuterColor.r, arch->OuterColor.g, arch->OuterColor.b);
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

    // The trail: from the ends of the beam to a cross around the origin.
    batch->SetColorScaled(scale1, arch->CoreColor.r, arch->CoreColor.g, arch->CoreColor.b);
    batch->SetU(0.0f);
    batch->SetV(uvU0);
    unsigned short const a0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale1, arch->TipColor.r, arch->TipColor.g, arch->TipColor.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a1 = append(0.0f, 0.0f, -behind);

    batch->SetColorScaled(scale1, arch->TailColor.r, arch->TailColor.g, arch->TailColor.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a2 = append(0.0f, 0.0f, inFront);

    batch->SetColorScaled(scale1, arch->OuterColor.r, arch->OuterColor.g, arch->OuterColor.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU0);
    unsigned short const a3 = append(nearR, 0.0f, 0.0f);
    unsigned short const a4 = append(-nearR, 0.0f, 0.0f);
    unsigned short const a5 = append(0.0f, nearR, 0.0f);
    unsigned short const a6 = append(0.0f, -nearR, 0.0f);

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

// [BeamBolt]: the head, then a tube from the trail through a ring to the tip.
// Retail: 0x004fb1e0
void CBeamEffect::BuildMultiSegment(Transform const* worldXform, float t, float intensity)
{
    BeamEffectArch* const arch = this->m_Arch;
    EffectVertexBatch* const batch = &g_EffectVertexBatch;

    // In the first frame flash_size is the width. The head is at least as wide as the core.
    float nearR = arch->CoreWidth;
    if (t == 0.0f)
        nearR = arch->FlashSize;
    float tipR = arch->HeadWidth;
    if (tipR < nearR)
        tipR = nearR;

    // How far the tube reaches behind the origin, how far beyond the middle, and the place of the
    // middle.
    float const behind = std::max<float>(arch->TipLength - nearR, 0.0f) * t + nearR;
    float const inFront = std::max<float>(arch->TailLength - nearR, 0.0f) * t + nearR;
    float const mid = std::max<float>(arch->CoreLength, 0.0f) * t;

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

    float const scale0 = intensity * arch->HeadBrightness;
    float const scale1 = intensity * arch->TrailBrightness;

    // The head.
    batch->SetColorScaled(scale0, arch->CoreColor.r, arch->CoreColor.g, arch->CoreColor.b);
    batch->SetU(UV_CORE);
    batch->SetV(uvVMid);
    unsigned short const i0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale0, arch->OuterColor.r, arch->OuterColor.g, arch->OuterColor.b);
    batch->SetU(HALF);
    batch->SetV(uvV0);
    unsigned short const i1 = append(tipR, 0.0f, 0.0f);
    batch->SetU(ONE);
    batch->SetV(uvV0);
    unsigned short const i2 = append(0.0f, tipR, 0.0f);
    batch->SetU(ONE);
    batch->SetV(uvV1);
    unsigned short const i3 = append(-tipR, 0.0f, 0.0f);
    batch->SetU(HALF);
    batch->SetV(uvV1);
    unsigned short const i4 = append(0.0f, -tipR, 0.0f);

    // The end behind the origin.
    batch->SetColorScaled(scale1, arch->CoreColor.r, arch->CoreColor.g, arch->CoreColor.b);
    batch->SetU(0.0f);
    batch->SetV(uvU1);
    unsigned short const a0 = append(0.0f, 0.0f, 0.0f);

    batch->SetColorScaled(scale1, arch->TipColor.r, arch->TipColor.g, arch->TipColor.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU0);
    unsigned short const a1 = append(0.0f, 0.0f, -behind);

    // The ring around the origin.
    batch->SetColorScaled(scale1, arch->OuterColor.r, arch->OuterColor.g, arch->OuterColor.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const a2 = append(nearR, 0.0f, 0.0f);
    unsigned short const b0 = append(-nearR, 0.0f, 0.0f);
    unsigned short const b1 = append(0.0f, nearR, 0.0f);
    unsigned short const b2 = append(0.0f, -nearR, 0.0f);

    // The middle of the ring at the front.
    batch->SetColorScaled(scale1, arch->SecCoreColor.r, arch->SecCoreColor.g, arch->SecCoreColor.b);
    batch->SetU(0.0f);
    batch->SetV(uvU0);
    unsigned short const b3 = append(0.0f, 0.0f, mid);

    // The front end.
    batch->SetColorScaled(scale1, arch->TailColor.r, arch->TailColor.g, arch->TailColor.b);
    batch->SetU(UV_MID);
    batch->SetV(uvU1);
    unsigned short const b4 = append(0.0f, 0.0f, mid + inFront);

    // The ring at the front.
    batch->SetColor(scale1 * arch->SecOuterColor.r, scale1 * arch->SecOuterColor.g,
                    scale1 * arch->SecOuterColor.b);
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

// The beam reaches its full length when its end leaves the gun. speed: metres per second.
// Retail: 0x004fc8b0
void CBeamEffect::SetProgressFromSpeed(float speed)
{
    BeamEffectArch* arch = this->m_Arch;
    if (arch != nullptr)
    {
        m_ExtendTime =
            (arch->CoreLength + arch->TailLength + PROGRESS_LENGTH_PAD) / speed;
        return;
    }
    m_ExtendTime = PROGRESS_FALLBACK / speed;
}

// Retail: 0x004fc8f0
void CBeamEffect::SetHitFlags(bool hit, bool hitPlayer)
{
    unsigned char flags = m_BeamFlags;
    flags = (unsigned char)(((((hit ? 1u : 0u) << 1) ^ flags) & BEAM_FLAG_HIT) ^ flags);
    flags = (unsigned char)(((((hitPlayer ? 1u : 0u) << 2) ^ flags) & BEAM_FLAG_HIT_PLAYER) ^ flags);
    m_BeamFlags = flags;
}
