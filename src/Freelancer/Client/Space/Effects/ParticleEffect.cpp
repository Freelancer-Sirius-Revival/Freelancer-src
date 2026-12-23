// The particle effects of space and the factories that create an effect with its sound and light.

#include "ParticleEffect.h"

#include "CliLauncher.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Space/Objects/GameObj.h"
#include "EffectBase.h"
#include "EffectTypes.h"
#include "EffectTypeBucket.h"
#include "EffectVertexBatch.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/FadeToBlack.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Core/PerfOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Cameras/GameCam.h"
#include "Space/SceneObjDraw.h"

#include "DALib/DALib.h"
#include "Common/Object.h"
#include "Common/DecompExtended.h"
#include "Common/Csys.h"
#include "DACOM/DACOM.h"
#include "SoundManager/SoundManager.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace
{
    // [Effects] max_time_after_stop: the seconds in which the particles of an ended effect fade.
    float s_KillRunTime = 1.0f;

    const DecompExtended::Key PARTICLE_EFFECT_KEYS[] = {
        DecompExtended::Float("Effects", "max_time_after_stop", &s_KillRunTime, 1.0f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Maximum time that existing particles remain after "
                            "emission stops. If the effect expires sooner, "
                            "the client removes it at the original time.")
            .AtLeast(0.01),
    };

    DecompExtended::Registration s_ParticleEffectKeysRegistration(PARTICLE_EFFECT_KEYS);

    // Metres.
    constexpr float CRUISE_MIN_RADIUS = 10.0f;
    // Per second.
    constexpr float CRUISE_LOD_FADE_RATE = 0.5f;
} // namespace

// Retail: 0x005033e0
bool CJumpParticleEffect::UpdateVisibility(float /*Dt*/, CSpaceCamera* /*Cam*/)
{
    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_VISIBLE);
    return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;
}

// Retail: 0x005134c0
bool CParticleTunnel::UpdateVisibility(float /*Dt*/, CSpaceCamera* cam)
{
    bool const cockpitView = cam == GetFirstPersonSpaceCamera() || cam == GetThirdPersonSpaceCamera() ||
                             cam == GetTurretSpaceCamera();
    if (cockpitView)
        m_ParticleFlags |= PARTICLE_FLAG_VISIBLE;
    else
        m_ParticleFlags &= ~PARTICLE_FLAG_VISIBLE;
    return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;
}

// Retail: 0x00513510
bool CParticleTunnel::TickDraw(float dt, CSpaceCamera* cam)
{
    // The effect stays at the camera.
    Transform world;
    GetWorldTransform(&world);
    const Vector* const camPos = AsCamera(cam)->GetPosition();
    Transform local;
    local.rotation = world.rotation;
    local.translation = *camPos;
    LocalXform = local;
    return CParticleEffect::TickDraw(dt, cam);
}

// Retail: 0x004f8060
CParticleEffect::CParticleEffect(unsigned typeID) : CEffectBase(typeID)
{
    m_FXEffect = nullptr;
    m_FXNode = nullptr;
    m_ParticleFlags = 0;
    m_RunTime = EFFECT_RUN_TIME_UNLIMITED;
    m_LOD = 1.0f;
}

CParticleEffectCruise::CParticleEffectCruise() : CParticleEffect(0)
{
    m_CruiseScale = 1.0f;
}

float CParticleEffect::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return m_Radius;
}

// Retail: 0x004f8110
void CParticleEffect::CleanupAlchemy()
{
    if (m_FXEffect != nullptr)
    {
        m_FXEffect->DestroyNodes(FX_NODE_CLASS_ALL);
        static_cast<IDAComponent*>(m_FXEffect)->Release();
        m_FXEffect = nullptr;
    }
    if (m_FXNode != nullptr)
    {
        DALib::g_Alchemy->DetachNode(m_FXNode);
        m_FXNode->Release();
        m_FXNode = nullptr;
    }
}

// Retail: 0x004f8360
bool CParticleEffect::CreateAlchemyNodes()
{
    if ((m_ParticleFlags & PARTICLE_FLAG_FX_CREATED) != 0)
        return true;
    if ((m_ParticleFlags & PARTICLE_FLAG_STARTED) == 0)
        return false;

    ComponentDesc desc = {sizeof(ComponentDesc), "FxNode"};
    Genresult const nodeHr = DALib::g_Dacom->CreateInstance(
        &desc, reinterpret_cast<void**>(&m_FXNode));
    if (nodeHr != GR_OK)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: ParticleEffect::start_effect: couldnt create ale.tree "
              "for %s",
              __FILE__, __LINE__, Vis->Nickname);
        m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_STARTED);
        return false;
    }

    Vis->AddRef();
    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_ARCH_REF);

    unsigned long const key = Vis->EffectCRC;
    Genresult const hr = DALib::g_FxEffectLibrary->CreateEffect(
        m_FXNode, reinterpret_cast<void*>(key), &m_FXEffect);
    if (hr != GR_OK)
    {
        if (hr == GR_NOT_FOUND)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not find alchemy effect (%s) in file (%s)",
                  __FILE__, __LINE__, Vis->Nickname,
                  Vis->AlchemyPath);
            return false;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ParticleEffect::start_effect: couldnt create ale.eff "
              "(%s) in file (%s) ... Effect is most likely corrupted",
              __FILE__, __LINE__,
              Vis->Nickname, Vis->AlchemyPath);
        m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_STARTED);
        return false;
    }

    IDAComponent* rootRaw = nullptr;
    DALib::g_Alchemy->GetRootNode(&rootRaw);
    DALib::g_Alchemy->AttachNode(rootRaw, m_FXNode);
    rootRaw->Release();

    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_FX_CREATED);
    return true;
}

// The particles are created at the first tick that needs them.
// Retail: 0x004f8160
bool CParticleEffect::Start(EffectArch* effectArch)
{
    // A failed Start ends the effect.
    EffectFlags |= EFFECT_FLAG_DEACTIVATED;
    m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_STARTED);

    if (effectArch == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "ParticleEffect::start_effect: archetype invalid (null archetype passed "
              "specified)");
        Kill();
        return false;
    }

    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
    {
        Kill();
        return false;
    }
    if (DALib::g_Alchemy == nullptr)
    {
        Kill();
        return false;
    }

    if ((int)EffectTypeID <= 0)
        EffectTypeID = (unsigned)effectArch->EffectType;

    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)EffectTypeID);

    // The generic version is for a performance level that leaves out the full one.
    float const perf = GetPerfGenericEffectPerf();
    if (!(typeInfo->Priority < perf) || !(typeInfo->GenericPriority >= perf) ||
        effectArch->VisGeneric == nullptr)
    {
        Vis = effectArch->VisEffect;
        Priority = typeInfo->Priority;
    }
    else
    {
        Vis = effectArch->VisGeneric;
        Priority = typeInfo->GenericPriority;
    }

    if (Vis == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "ParticleEffect::start_effect: archetype invalid (no visarch specified)");
        Kill();
        return false;
    }

    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_STARTED);
    EffectFlags &= ~EFFECT_FLAG_DEACTIVATED;
    m_RunTime = typeInfo->RunTime;
    m_Radius = typeInfo->Radius;

    // The list holds the reference.
    if (IsAlive())
        LinkToTypeList();

    return (m_ParticleFlags & PARTICLE_FLAG_STARTED) != 0;
}

// The particles that exist fade out.
// Retail: 0x004f84d0
void CParticleEffect::Kill()
{
    if (m_FXEffect == nullptr)
    {
        CEffectBase::Kill();
        return;
    }

    // The effect stays in the world. Without its owner FreezeToWorld ends it.
    LinkToTypeList();
    FreezeToWorld();

    if (m_RunTime < 0.0f || m_RunTime > s_KillRunTime)
        m_RunTime = s_KillRunTime;

    m_FXEffect->DestroyNodes(FX_NODE_CLASS_EMITTER);
}

// Retail: 0x004f8c20
void CParticleEffect::SetIntensity(float intensity)
{
    if (m_FXEffect != nullptr)
        m_FXEffect->SetOuterTime(std::clamp(intensity, 0.0f, 1.0f));
}

// The ship or solar of the effect is cloaked, or fog lies between it and the camera.
bool CParticleEffect::HiddenWithWatchedObject(ICamera* camera) const
{
    CClientGameobj* const watched = static_cast<CClientGameobj*>(WatchedObject());
    if (watched == nullptr || (watched->GetManagerKind() != ClientGameobjKind::SHIP &&
                               watched->GetManagerKind() != ClientGameobjKind::SOLAR))
        return false;

    CObject const* const obj = watched->Cobject();
    if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_EQ_OBJ) &&
        static_cast<CEqObj const*>(obj)->GetCloakPercentage() >= 1.0f)
        return true;

    CNebulaEffect* const field = GetSpaceFieldController();
    if (field == nullptr)
        return false;
    float fogFactor = 0.0f;
    CNebulaEffect* const nebula = watched->GetNebula(&fogFactor);
    if (nebula == nullptr)
    {
        // The object is outside of all nebulae and the camera inside of one.
        if (GetSpaceFieldEnclosure() == FIELD_ENCLOSURE_INSIDE)
            return true;
    }
    else
    {
        // In another nebula.
        if (nebula != field)
            return true;

        Transform world;
        GetWorldTransform(&world);

        // Behind the fog.
        Vector const toEffect = world.translation - *camera->GetPosition();
        if (Dot(toEffect, toEffect) > GetSpaceFieldRadiusSq())
            return true;
    }
    return false;
}

// BuildGeometry clears the bit PARTICLE_FLAG_VISIBLE, so every early return means hidden after a
// draw.
// Retail: 0x004f86c0
bool CParticleEffect::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return false;

    ICamera* const camIface = AsCamera(cam);

    if (HiddenWithWatchedObject(camIface))
        return false;

    // Left out by the effects option.
    if (!(Priority >= GetPerfGenericEffectPerf()))
        return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;

    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector const viewPos = TransformPoint(*viewXform, worldPos);

    // Behind the camera.
    float const negZ = -viewPos.z;
    float const farEdge = negZ + radius;
    if (!(camIface->GetZNear() < farEdge))
        return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;

    // Too far away. The limit is pbubble far at the performance level 0 and pbubble near at 1.
    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)EffectTypeID);
    float const nearDistance = negZ - radius;
    float const pbubbleNear = typeInfo->PbubbleNear * g_EffectDistanceScale;
    float const pbubbleFar = typeInfo->PbubbleFar * g_EffectDistanceScale;
    float const threshold =
        (pbubbleFar - pbubbleNear) * (1.0f - GetPerfGenericEffectPerf()) + pbubbleNear;
    if (!(threshold > nearDistance))
        return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;

    // Too small on the screen.
    if (GetGameOption(GAME_OPT_ALCHEMY_LOD) != 0)
    {
        if (!EffectTypeLODBlend((int)EffectTypeID, camIface, negZ,
                                &m_LOD))
        {
            m_LOD = 0.0f;
            return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;
        }
    }

    // The sides of the view.
    float const distX = fabsf(viewPos.x) * cam->PlaneX.x + viewPos.z * cam->PlaneX.z;
    float const distY = fabsf(viewPos.y) * cam->PlaneY.y + viewPos.z * cam->PlaneY.z;
    if (distX <= radius && distY <= radius)
        m_ParticleFlags |= PARTICLE_FLAG_VISIBLE;
    else
        m_ParticleFlags &= ~PARTICLE_FLAG_VISIBLE;
    return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;
}

// An effect that is not visible can expire too.
// Retail: 0x004f8a20
bool CParticleEffect::TickDraw(float dt, CSpaceCamera* cam)
{
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return false;

    if (ShouldSkipLocalServerTick())
        return true;

    unsigned char const flags = m_ParticleFlags;
    bool finished = true;
    if ((flags & PARTICLE_FLAG_STARTED) != 0)
    {
        finished = false;
        if (m_RunTime > 0.0f)
        {
            m_RunTime -= dt;
            if (m_RunTime <= 0.0f)
                finished = true;
        }
        // An effect ends when its particles are gone, although its emitters may still exist.
        if (!finished && (flags & PARTICLE_FLAG_FX_CREATED) != 0 &&
            (unsigned char)m_FXEffect->IsFinished(FX_NODE_CLASS_APPEARANCE) != 0)
            finished = true;
    }
    if (finished)
    {
        CEffectBase::Kill();
        return false;
    }

    EffectTypeInfo const* const typeInfo =
        EffectTypeInfoByIndex((int)EffectTypeID);

    if (!typeInfo->UpdateOffscreen && (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) == 0)
        return false;

    if (!CreateAlchemyNodes())
    {
        Kill();
        return false;
    }

    if (m_FXEffect == nullptr)
        return true;

    Transform world;
    GetWorldTransform(&world);
    SetLOD(m_LOD);
    IFxEffect* const fx = m_FXEffect;
    fx->SetTransform(0, &world);
    fx->ComposeTransforms(nullptr);
    // Update takes the bits of the float as a pointer.
    fx->Update(BitCast<void*>(dt));
    return true;
}

// Retail: 0x004f8be0
bool CParticleEffect::BuildGeometry(CSpaceCamera* cam)
{
    // UpdateVisibility must set the bit again for the next frame.
    m_ParticleFlags = (unsigned char)(m_ParticleFlags & ~PARTICLE_FLAG_VISIBLE);
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return false;
    if (m_FXEffect != nullptr)
        m_FXEffect->Draw(cam);
    return true;
}

// Retail: 0x004f8c80
void CParticleEffect::SetLOD(float lod)
{
    if (m_FXEffect == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "Trying to set LOD on effect that does not exist - ADO");
        return;
    }
    m_FXEffect->SetLODInput(std::clamp(lod, 0.0f, 1.0f));
}

// Retail: 0x004f91c0
float CParticleEffectCruise::GetWorldPos(Vector* out)
{
    Transform world;
    GetWorldTransform(&world);
    *out = world.translation;
    return std::max<float>(m_CruiseScale * m_Radius, CRUISE_MIN_RADIUS);
}

// Retail: 0x004f92f0
void CParticleEffectCruise::SetIntensity(float scale)
{
    // GetWorldPos also uses the value without the limits.
    m_CruiseScale = scale;
    if (m_FXEffect != nullptr)
        m_FXEffect->SetOuterTime(std::clamp(scale, 0.0f, 1.0f));
}

// A hidden exhaust stays visible until its level of detail has faded to 0.
// Retail: 0x004f9270
bool CParticleEffectCruise::UpdateVisibility(float dt, CSpaceCamera* cam)
{
    float const savedLOD = m_LOD;
    bool const visible = CParticleEffect::UpdateVisibility(dt, cam);
    if (visible)
        m_ParticleFlags |= PARTICLE_FLAG_VISIBLE;
    else
        m_ParticleFlags &= ~PARTICLE_FLAG_VISIBLE;
    if (!((m_ParticleFlags & PARTICLE_FLAG_VISIBLE) == 0 && savedLOD > 0.0f))
        return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;

    m_LOD = std::max<float>(savedLOD - dt * CRUISE_LOD_FADE_RATE, 0.0f);
    m_ParticleFlags = (unsigned char)(m_ParticleFlags | PARTICLE_FLAG_VISIBLE);
    return (m_ParticleFlags & PARTICLE_FLAG_VISIBLE) != 0;
}

CParticleEffect::~CParticleEffect()
{
    if ((m_ParticleFlags & PARTICLE_FLAG_FX_CREATED) != 0)
        CleanupAlchemy();
    if ((m_ParticleFlags & PARTICLE_FLAG_ARCH_REF) != 0 && Vis != nullptr)
        Vis->Release();
}

namespace
{
    // Seconds.
    constexpr float CAMERA_PARTICLES_FADE_TIME = 0.4f;
    // Metres.
    constexpr float CAMERA_PARTICLES_NEAR_DISTANCE = 2000.0f;
    constexpr float CAMERA_PARTICLES_FAR_DISTANCE = 3000.0f;
    float const CAMERA_PARTICLES_WHITE[3] = {1.0f, 1.0f, 1.0f};
    // Metres, about the origin.
    constexpr float CAMERA_PARTICLES_RADIUS = 100.0f;

} // namespace

// Without a camera in space the flash has its full length.
// Retail: 0x004f8e10
bool CCameraParticles::Start(EffectArch* arch)
{
    Transform world;
    GetWorldTransform(&world);

    CSpaceCamera* const camera = static_cast<CSpaceCamera*>(GetClientSoundListenerObject());
    this->m_Camera = camera;
    if (camera != nullptr)
    {
        float const distance = Length(*AsCamera(camera)->GetPosition() - world.translation);
        float const factor = (distance - CAMERA_PARTICLES_NEAR_DISTANCE) /
                             (CAMERA_PARTICLES_FAR_DISTANCE - CAMERA_PARTICLES_NEAR_DISTANCE);

        m_StartOpaque = factor <= 0.0f;
        if (!m_StartOpaque)
        {
            // Too far away.
            if (factor > 1.0f)
                return false;
            m_Timer = factor * m_Timer;
        }
    }

    LinkToTypeList();

    FadeOutColoured(CAMERA_PARTICLES_WHITE, CAMERA_PARTICLES_FADE_TIME);

    return CEffectBase::Start(arch);
}

// Retail: 0x004f8df0
float CCameraParticles::GetWorldPos(Vector* out)
{
    *out = {0.0f, 0.0f, 0.0f};
    return CAMERA_PARTICLES_RADIUS;
}

// Retail: 0x004f8fd0
bool CCameraParticles::TickDraw(float dt, CSpaceCamera* cam)
{
    // The player has changed the view: the time starts again.
    if (m_Camera != nullptr && m_Camera != cam)
        m_Timer = CAMERA_PARTICLES_FADE_TIME + CAMERA_PARTICLES_FADE_TIME;

    if (!IsFadeOpaque())
    {
        // The time is over, but the screen is not white yet.
        if (!(m_Timer > 0.0f))
            return true;
        m_Timer = m_Timer - dt;
        if (!(m_Timer <= 0.0f))
            return true;
    }

    FadeInColoured(CAMERA_PARTICLES_WHITE, CAMERA_PARTICLES_FADE_TIME, m_StartOpaque);

    CEffectBase::Kill();
    return false;
}

// Retail: 0x004f8d00
CCameraParticles::CCameraParticles() : CEffectBase(EFT_CODE_PROJ_EFFECT)
{
    m_Camera = nullptr;
    m_StartOpaque = true;
    m_Timer = CAMERA_PARTICLES_FADE_TIME + CAMERA_PARTICLES_FADE_TIME;
}

namespace
{
    // Retail: 0x00513480
    CGameLight* CreateEffectGameLight()
    {
        void* const mem = GameLightHeapAlloc(sizeof(CGameLight));
        if (mem == nullptr)
            return nullptr;
        return GameLightConstruct(static_cast<CGameLight*>(mem));
    }
} // namespace

CEffectBase* CStandardCliEffectFactory::CreateParticle() const { return new CParticleEffect(0); }
ISoundSource* CStandardCliEffectFactory::CreateSound() const { return CreateClientSoundSource3D(); }
CGameLight* CStandardCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }
CEffectBase* CJumpCliEffectFactory::CreateParticle() const { return new CJumpParticleEffect(); }
CEffectBase* CCameraCliEffectFactory::CreateParticle() const { return new CCameraParticles(); }
ISoundSource* CCameraCliEffectFactory::CreateSound() const { return CreateClientSoundSource(); }
CEffectBase* CTunnelCliEffectFactory::CreateParticle() const { return new CParticleTunnel(); }

ISoundSource* CJumpCliEffectFactory::CreateSound() const { return CreateClientSoundSource3D(); }
CGameLight* CJumpCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }
CGameLight* CCameraCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }
ISoundSource* CTunnelCliEffectFactory::CreateSound() const { return CreateClientSoundSource(); }
CGameLight* CTunnelCliEffectFactory::CreateLight() const { return CreateEffectGameLight(); }

CStandardCliEffectFactory const CLI_EFFECT_FACTORY_STANDARD;
CJumpCliEffectFactory const CLI_EFFECT_FACTORY_JUMP;
CCameraCliEffectFactory const CLI_EFFECT_FACTORY_CAMERA_PARTICLES;
CTunnelCliEffectFactory const CLI_EFFECT_FACTORY_TUNNEL;

// Retail: 0x00503330
bool CreateEffectCompanionAlive(EffectCompanion const* companion)
{
    CEffectBase* particle = companion->Effect;
    if (particle != nullptr && (particle->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
        return true;
    ISoundSource* sound = companion->Sound;
    if (sound != nullptr && sound->IsActive())
        return true;
    CGameLight* light = companion->Light;
    if (light != nullptr)
    {
        // A light without an animation runs until it is released.
        if (light->GetAnim().Keys == nullptr)
            return true;
    }
    return false;
}

namespace
{
    // A part that does not start is released and set to null.
    void StartParts(EffectArch* effectArch, CEffectBase*& particle, ISoundSource*& sound,
                    CGameLight*& light)
    {
        if (particle != nullptr)
        {
            if (!particle->Start(effectArch))
            {
                particle->Release();
                particle = nullptr;
            }
        }
        if (sound != nullptr)
        {
            sound->SetLooping((effectArch->Flags & EFFECT_ARCH_FLAG_LOOPING) != 0);
            if (effectArch->SndEffect == nullptr ||
                !sound->Start(effectArch->SndEffect, 0))
            {
                sound->Release();
                sound = nullptr;
            }
        }
        if (light != nullptr)
        {
            light->SetType(LIGHT_POINT, true);
            unsigned char const rgb[3] = {effectArch->LgtColorR, effectArch->LgtColorG,
                                          effectArch->LgtColorB};
            light->SetColorBytes(rgb);
            light->SetRadius(effectArch->LgtRadius);
            if (!light->Enable())
            {
                light->Release();
                light = nullptr;
            }
            else if (effectArch->LgtEffectLen != 0)
            {
                Light::CAnimationArch* anim = GameLightFindAnimByName(effectArch->LgtEffect);
                if (anim != nullptr)
                    light->AttachAnim(anim, effectArch->LgtRangeScale,
                                      effectArch->LgtTimeScale, 0.0f);
            }
        }
    }

    void ReleaseParts(CEffectBase* particle, ISoundSource* sound, CGameLight* light)
    {
        if (particle != nullptr)
            particle->Release();
        if (sound != nullptr)
            sound->Release();
        if (light != nullptr)
            light->Release();
    }
} // namespace

// The archetype and the options can leave out parts, which then are null.
void CCliEffectFactory::CreateParts(EffectArch const* effectArch, CEffectBase*& outParticle,
                                    ISoundSource*& outSound, CGameLight*& outLight) const
{
    if (GetGameOption(GAME_OPT_PARTICLES) != 0 && effectArch->VisEffect != nullptr &&
        effectArch->VisEffect->Nickname[0] != '\0')
    {
        outParticle = CreateParticle();
    }
    if (effectArch->SndEffect != nullptr)
        outSound = CreateSound();
    if (effectArch->LgtRadius > 0.0f)
        outLight = CreateLight();
}

bool CliCreateEffectOneShot(EffectArch* effectArch, CClientGameobj* listOwner,
                            int engineIndex, Transform const* localXform,
                            EffectCompanion* companionOut)
{
    return CLI_EFFECT_FACTORY_STANDARD.CreateEffectOneShotOn(effectArch, listOwner, engineIndex,
                                                       localXform, companionOut);
}

// Retail: 0x00503070
bool CCliEffectFactory::CreateEffectOneShotOn(EffectArch* effectArch, CClientGameobj* listOwner,
                                              int engineIndex, Transform const* localXform,
                                              EffectCompanion* companionOut) const
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0 || effectArch == nullptr)
        return false;

    CEffectBase* particle = nullptr;
    ISoundSource* sound = nullptr;
    CGameLight* light = nullptr;
    CreateParts(effectArch, particle, sound, light);

    if (particle != nullptr)
        particle->Attach(listOwner, engineIndex, localXform);
    if (sound != nullptr && localXform != nullptr)
        sound->SetPose(engineIndex, localXform);
    if (light != nullptr && localXform != nullptr)
        light->AttachLocalXform(engineIndex, localXform);

    StartParts(effectArch, particle, sound, light);

    EffectCompanion localCompanion;
    localCompanion.EffectArchetype = effectArch;
    localCompanion.Sound = sound;
    localCompanion.Effect = particle;
    localCompanion.Light = light;

    if (!CreateEffectCompanionAlive(&localCompanion))
    {
        ReleaseParts(particle, sound, light);
        return false;
    }

    if (companionOut != nullptr)
        companionOut->Init(effectArch, particle, sound, light);

    if (listOwner != nullptr)
        listOwner->InsertEffect(&localCompanion);

    ReleaseParts(particle, sound, light);
    return true;
}

bool CliCreateEffectWorldOneShot(EffectArch* effectArch, Transform const* localXform,
                                 Vector const* velocity, EffectCompanion* companionOut)
{
    return CLI_EFFECT_FACTORY_STANDARD.CreateEffectWorldOneShotOn(effectArch, localXform, velocity,
                                                            companionOut);
}

// Retail: 0x00503f40
bool CCliEffectFactory::CreateEffectWorldOneShotOn(EffectArch* effectArch,
                                                   Transform const* localXform,
                                                   Vector const* velocity,
                                                   EffectCompanion* companionOut) const
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0 || effectArch == nullptr)
        return false;

    CEffectBase* particle = nullptr;
    ISoundSource* sound = nullptr;
    CGameLight* light = nullptr;
    CreateParts(effectArch, particle, sound, light);

    if (particle != nullptr)
        particle->LocalXform = *localXform;

    // A sound of the camera effects has no place.
    if (sound != nullptr)
    {
        sound->SetPosition(const_cast<float*>(&localXform->translation.x));
        sound->SetVelocity(velocity);
    }

    if (light != nullptr)
    {
        if ((int)light->GetEngineIndex() == INVALID_INSTANCE_INDEX)
        {
            light->SetTransform(&localXform->rotation, &localXform->translation);
        }
        else
        {
            light->SetLocalXform(*localXform);
        }
        light->SetFreeMotionOffset(&velocity->x);
    }

    if (particle != nullptr)
    {
        particle->FrozenVelocity = {velocity->x, velocity->y, velocity->z};
    }

    StartParts(effectArch, particle, sound, light);

    EffectCompanion localCompanion;
    localCompanion.EffectArchetype = effectArch;
    localCompanion.Sound = sound;
    localCompanion.Effect = particle;
    localCompanion.Light = light;

    if (!CreateEffectCompanionAlive(&localCompanion))
    {
        ReleaseParts(particle, sound, light);
        return false;
    }

    if (companionOut != nullptr)
        companionOut->Init(effectArch, particle, sound, light);

    ReleaseParts(particle, sound, light);
    return true;
}

// Retail: 0x00514070
bool CCliEffectFactory::CreateEffectFromID(IDString const* id, CClientGameobj* listOwner,
                                            int engineIndex, Transform const* xform,
                                            EffectCompanion* companionOut) const
{
    if (id->IsEmpty())
        return false;
    return CreateEffectOneShotOn(FindEffectArch(&id->ID), listOwner, engineIndex, xform,
                                 companionOut);
}

// Retail: 0x00515dd0
bool CCliEffectFactory::CreateWorldEffectFromID(IDString const* id, Transform const* xform,
                                                 Vector const* velocity,
                                                 EffectCompanion* companionOut) const
{
    if (id->IsEmpty())
        return false;
    return CreateEffectWorldOneShotOn(FindEffectArch(&id->ID), xform, velocity, companionOut);
}
