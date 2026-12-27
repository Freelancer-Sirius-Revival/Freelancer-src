// The effect of an engine: the exhaust and the sounds.
//
// Retail: freelancer.exe (the source file name is not known).

#include "CliEngineEquipFX.h"

#include "Common/Audio/ClientSoundArch.h"
#include "Common/CliArch.h"
#include "Common/Constants.h"
#include "Common/Graphics/EffectArch.h"
#include "Core/GameOptions.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "SoundManager/SoundManager.h"
#include "Space/Objects/GameObj.h"
#include "Space/PlayerSpawn.h"

#include <algorithm>
#include <cmath>

// Constants and helpers local to this file.
namespace
{
    bool const ENGINE_SOUND_LOOP[ENGINE_SOUND_COUNT] = {true, false, true, false, false, true, false, false, false};

    VoiceLineID const ENGINE_DESTROYED_ID = (VoiceLineID)CreateID("engine_destroyed");
    float const ENGINE_FX_FULL = 1.0f;
    float const ENGINE_RUMBLE_MIN_SPEED = 0.001f;

    void CliEngineStartEmitter(ISoundSource* emitter)
    {
        emitter->Start(GetClientEquipSoundEmitterArch(emitter), 0);
    }

    // A sound that is still playing starts again.
    void CliEngineRestartEmitter(ISoundSource* emitter)
    {
        if (emitter->IsActive())
            emitter->SetStartOffset(0);
        else
            CliEngineStartEmitter(emitter);
    }

    // Ends and releases the effect and clears the pointer.
    void CliEngineKillParticle(CParticleEffect*& effect)
    {
        if (effect == nullptr)
            return;
        effect->Kill();
        effect->Release();
        effect = nullptr;
    }

    // Below cruise at most MAX_ENGINE_FX_THROTTLE. While the cruise engine charges it rises to 1.
    float ExhaustIntensity(CEEngine const* engine, float throttle)
    {
        float const maxFX = g_EngineEquipConsts.MaxEngineFXThrottle;
        if (!engine->IsCruiseEngaged())
            return throttle * maxFX;

        float const elapsed = engine->GetCruiseChargeTimeElapsed();
        if (elapsed <= 0.0f)
            return throttle * maxFX;

        float const charge = engine->EngineArch()->CruiseChargeTime;
        if (charge <= 0.0f)
            return throttle;

        return throttle * maxFX + elapsed / charge * (ENGINE_FX_FULL - maxFX);
    }
} // namespace

// Retail: 0x00527b80
CCliEngineEquipFX::CCliEngineEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_FXThrottle(0.0f)
    , m_ThrottleSteadyTime(0.0f)
    , m_CruiseTime(0.0f)
    , m_AttenMod(0.0f)
    , m_RumbleReferenceSpeed(0.0f)
    , m_CruiseState(CRUISE_STATE_OFF)
    , m_SoundEmitters{}
    , m_CruiseDisruptEffect(nullptr)
{
    CShip const* const ship =
        (m_Host != nullptr)
            ? ObjectCast<CShip>(m_Host->GetObject(), CObject::CLASS_SHIP)
            : nullptr;
    m_RumbleReferenceSpeed = ship->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);
    // [AUDIO] at 2: relative to the speed with thrusters.
    if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 2)
    {
        CShip const* const thrusterShip =
            (m_Host != nullptr)
                ? ObjectCast<CShip>(m_Host->GetObject(), CObject::CLASS_SHIP)
                : nullptr;
        m_RumbleReferenceSpeed = thrusterShip->GetSpeed(1.0f, THRUST_EQUIP_THRUSTER);
    }

    Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
        m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
    IDString const* const cruiseDisruptID = &comp->GetCruiseDisruptEffect();
    if (!cruiseDisruptID->IsEmpty())
    {
        m_CruiseDisruptEffect = FindEffectArch(&cruiseDisruptID->ID);
        m_CruiseDisruptEffect->AddRef();
    }

    AttachExhaustEffects();
    SoundInit();
}

// Retail: 0x00527d10
CCliEngineEquipFX::~CCliEngineEquipFX()
{
    for (CliEngineNozzle& nozzle : m_Nozzles)
    {
        CliEngineKillParticle(nozzle.FlameFX);
        CliEngineKillParticle(nozzle.TrailFX);
    }
    ReleaseSoundEmitters();
    if (m_CruiseDisruptEffect != nullptr)
        m_CruiseDisruptEffect->Release();
}

// Retail: 0x00528d70
int CCliEngineEquipFX::AvgNozzleLocalPos(Vector* outPos)
{
    std::vector<ExhaustNozzleInfo> const& nozzles =
        static_cast<CEEngine*>(m_Equip)->NozzleInfos();
    if (nozzles.empty())
        return 0;

    Transform hpXform;
    TransformSetIdentity(hpXform);

    int count = 0;
    for (ExhaustNozzleInfo const& nozzleInfo : nozzles)
    {
        if (!nozzleInfo.GetHardpointOffsetNS(hpXform))
            continue;
        // From the frame of the nozzle's part into the world, then into the frame of the host.
        Transform const* const instance = DALib::g_Engine->GetInstanceTransform(
            nozzleInfo.ParentInstance);
        Vector const worldPos = TransformPoint(*instance, hpXform.translation);
        *outPos += InverseTransformPoint(m_Host->GetTransform(), worldPos);
        ++count;
    }

    // The hardpoint of no nozzle was found.
    if (count == 0)
        return 0;
    *outPos /= (float)count;
    return count;
}

// Retail: 0x005295d0
void CCliEngineEquipFX::ReleaseSoundEmitters()
{
    for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
    {
        ISoundSource* src = m_SoundEmitters[index];
        if (src == nullptr)
            continue;
        src->Stop();
        src->Release();
        m_SoundEmitters[index] = nullptr;
    }
}

// Retail: 0x00528f90
void CCliEngineEquipFX::SoundInit()
{
    // All nozzles are destroyed. An indestructible engine has sounds without a nozzle.
    Vector nozzleAvg = {0.0f, 0.0f, 0.0f};
    int const nozzleCount = AvgNozzleLocalPos(&nozzleAvg);
    if (nozzleCount == 0 &&
        !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->Indestructible)
    {
        return;
    }
    if (DALib::g_Sound == nullptr)
        return;

    Transform poseXform;
    TransformSetIdentity(poseXform);
    poseXform.translation = nozzleAvg;

    Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
        m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
    float const coneInner = (float)(long long)comp->GetInsideSoundCone();
    float const coneOuter = (float)(long long)comp->GetOutsideSoundCone();
    float const coneOutsideVol = comp->GetOutsideConeAttenuation();

    // The sounds without a cone are equally loud in all directions.
    static bool const ENGINE_SOUND_CONE[ENGINE_SOUND_COUNT] = {true, true, true, false, true, true, true, false, false};
    for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
    {
        IDString const* const cue = &(comp->*Archetype::CCliEngineArchetype::SOUND_CUES[index]);
        ISoundSource* emitter = nullptr;
        if (!cue->IsEmpty())
        {
            Archetype::ISound* const soundArch = LookupClientSoundArch(cue);
            if (soundArch != nullptr)
                emitter = CreateClientEquipSoundEmitter(soundArch);
        }
        m_SoundEmitters[index] = emitter;
        if (emitter == nullptr)
            continue;
        if (ENGINE_SOUND_CONE[index])
        {
            SetClientSoundSourceCone(emitter, coneInner, coneOuter);
            SetClientSoundSourceConeOutsideVolume(emitter, coneOutsideVol);
        }
        emitter->SetPose((int)m_Host->GetIndex(),
                         &poseXform);
        emitter->SetLooping(ENGINE_SOUND_LOOP[index]);
    }

    // The engine can already be in cruise.
    if (static_cast<CEEngine*>(m_Equip)->IsCruiseEngaged())
    {
        if (m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP]);
        return;
    }
    if (m_SoundEmitters[ENGINE_SOUND_RUMBLE] != nullptr)
        CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_RUMBLE]);
    if (m_SoundEmitters[ENGINE_SOUND_CHARACTER_START] != nullptr)
        CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CHARACTER_START]);
    if (m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
        CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP]);
}

// Retail: 0x00528980
void CCliEngineEquipFX::AttachExhaustEffects()
{
    Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
        m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
    EffectArch const* flameArch = nullptr;
    EffectArch const* npcTrailArch = nullptr;
    EffectArch const* playerTrailArch = nullptr;
    IDString const* const flameID = &comp->GetFlameEffect();
    if (!flameID->IsEmpty())
        flameArch = FindEffectArch(&flameID->ID);
    // The player's ship has a trail of its own.
    if (m_Host->GetID() != GetPlayerCharacterID())
    {
        IDString const* const trailID = &comp->GetTrailEffect();
        if (!trailID->IsEmpty())
            npcTrailArch = FindEffectArch(&trailID->ID);
    }
    else
    {
        IDString const* const trailPlayerID = &comp->GetTrailEffectPlayer();
        if (!trailPlayerID->IsEmpty())
            playerTrailArch = FindEffectArch(&trailPlayerID->ID);
    }
    if (flameArch == nullptr && npcTrailArch == nullptr && playerTrailArch == nullptr)
        return;

    Transform hpXform;
    TransformSetIdentity(hpXform);
    std::vector<ExhaustNozzleInfo> const& nozzles =
        static_cast<CEEngine*>(m_Equip)->NozzleInfos();
    for (ExhaustNozzleInfo const& nozzleInfo : nozzles)
    {
        if (!nozzleInfo.GetHardpointOffsetNS(hpXform))
            continue;

        m_Nozzles.push_back(CliEngineNozzle{nozzleInfo.SubObjID});
        CliEngineNozzle& nozzle = m_Nozzles.back();
        Transform const* const local = &hpXform;
        int const part = (int)nozzleInfo.ParentInstance;

        if (flameArch != nullptr)
        {
            CParticleEffect* const effect = new CParticleEffect(0);
            effect->Attach(m_Host, part, local);
            if (effect->Start(flameArch))
                nozzle.FlameFX = effect;
            else
                effect->Release();
        }
        // The trail of the other ships follows the cruise engine.
        EffectArch const* trailArch = nullptr;
        CParticleEffect* trail = nullptr;
        if (npcTrailArch != nullptr)
        {
            trail = new CParticleEffectCruise();
            trailArch = npcTrailArch;
        }
        else if (playerTrailArch != nullptr)
        {
            trail = new CParticleEffect(0);
            trailArch = playerTrailArch;
        }
        if (trailArch == nullptr)
            continue;

        trail->Attach(m_Host, part, local);
        if (trail->Start(trailArch))
            nozzle.TrailFX = trail;
        else
            trail->Release();
    }
}

// Retail: 0x005288a0
void CCliEngineEquipFX::SetActiveSounds(bool deactivating)
{
    ISoundSource** const snd = m_SoundEmitters;
    if (deactivating)
    {
        if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
            snd[ENGINE_SOUND_RUMBLE]->Stop();
        if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
            snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
        if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
            snd[ENGINE_SOUND_CHARACTER_START]->Stop();
        // The end of cruise replaces the kill sound.
        if (snd[ENGINE_SOUND_CRUISE_STOP] != nullptr && snd[ENGINE_SOUND_CRUISE_STOP]->IsActive())
            return;
        if (snd[ENGINE_SOUND_KILL] == nullptr)
            return;
        CliEngineRestartEmitter(snd[ENGINE_SOUND_KILL]);
        return;
    }
    if (snd[ENGINE_SOUND_KILL] != nullptr)
        snd[ENGINE_SOUND_KILL]->Stop();
    if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
        CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
    if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
        CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
    if (snd[ENGINE_SOUND_CHARACTER_START] == nullptr)
        return;
    CliEngineRestartEmitter(snd[ENGINE_SOUND_CHARACTER_START]);
}

void CCliEngineEquipFX::StartIdleLoops()
{
    ISoundSource** const snd = m_SoundEmitters;
    if (snd[ENGINE_SOUND_RUMBLE] != nullptr && !snd[ENGINE_SOUND_RUMBLE]->IsActive())
        CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
    if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr && !snd[ENGINE_SOUND_CHARACTER_LOOP]->IsActive())
        CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
}

void CCliEngineEquipFX::StopNormalSounds()
{
    ISoundSource** const snd = m_SoundEmitters;
    if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
        snd[ENGINE_SOUND_RUMBLE]->Stop();
    if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
        snd[ENGINE_SOUND_CHARACTER_START]->Stop();
    if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
        snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
    if (snd[ENGINE_SOUND_KILL] != nullptr)
        snd[ENGINE_SOUND_KILL]->Stop();
}

// The cruise disrupt effect at every nozzle.
void CCliEngineEquipFX::PlayDisruptEffect()
{
    if (m_CruiseDisruptEffect == nullptr)
        return;
    Transform xform;
    TransformSetIdentity(xform);
    std::vector<ExhaustNozzleInfo> const& nozzles =
        static_cast<CEEngine*>(m_Equip)->NozzleInfos();
    for (ExhaustNozzleInfo const& nozzleInfo : nozzles)
    {
        if (nozzleInfo.GetHardpointOffsetNS(xform))
        {
            CliCreateEffectOneShot(m_CruiseDisruptEffect, m_Host,
                                   (int)nozzleInfo.ParentInstance,
                                   &xform, nullptr);
        }
    }
}

// Retail: 0x00528560
void CCliEngineEquipFX::SetCruiseState(CruiseState state)
{
    ISoundSource** const snd = m_SoundEmitters;
    switch (state)
    {
    case CRUISE_STATE_OFF:
    {
        CruiseState const old = m_CruiseState;
        if (old != CRUISE_STATE_CHARGED && old != CRUISE_STATE_CHARGING)
            break;
        if (old == CRUISE_STATE_CHARGED)
        {
            if (snd[ENGINE_SOUND_CRUISE_STOP] != nullptr)
                CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_STOP]);
            if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                snd[ENGINE_SOUND_CRUISE_LOOP]->Stop();
        }
        else
        {
            if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                snd[ENGINE_SOUND_CRUISE_START]->Stop();
        }
        StartIdleLoops();
        break;
    }
    case CRUISE_STATE_DISRUPTED:
    {
        if (m_CruiseState == CRUISE_STATE_CHARGED)
        {
            if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                snd[ENGINE_SOUND_CRUISE_LOOP]->Stop();
            if (snd[ENGINE_SOUND_CRUISE_DISRUPT] != nullptr)
                CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_DISRUPT]);
        }
        else
        {
            if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                snd[ENGINE_SOUND_CRUISE_START]->Stop();
            if (snd[ENGINE_SOUND_CRUISE_BACKFIRE] != nullptr)
                CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_BACKFIRE]);
        }
        StartIdleLoops();
        PlayDisruptEffect();
        break;
    }
    case CRUISE_STATE_CHARGING:
        StopNormalSounds();
        if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
            CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_START]);
        break;
    case CRUISE_STATE_CHARGED:
        // m_CruiseTime keeps its value.
        StopNormalSounds();
        if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
            CliEngineStartEmitter(snd[ENGINE_SOUND_CRUISE_LOOP]);
        m_CruiseState = state;
        return;
    default:
        break;
    }
    m_CruiseTime = 0.0f;
    m_CruiseState = state;
}

// Without nozzles all sounds end, except for an indestructible engine.
// Retail: 0x005296d0
void CCliEngineEquipFX::RepositionSounds()
{
    Vector avg = {0.0f, 0.0f, 0.0f};
    int const count = AvgNozzleLocalPos(&avg);
    if (count == 0 &&
        !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->Indestructible)
    {
        ReleaseSoundEmitters();
    }
    Transform pose;
    TransformSetIdentity(pose);
    pose.translation = avg;
    for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
    {
        ISoundSource* const emitter = m_SoundEmitters[index];
        if (emitter != nullptr)
        {
            emitter->SetPose((int)m_Host->GetIndex(),
                             &pose);
        }
    }
}

// Without a collision group only the effects of its nozzles end.
// Retail: 0x00527e70
void CCliEngineEquipFX::Notify(Event code, void* param)
{
    switch (code)
    {
    case EQUIP_DESTROYING:
    {
        for (CliEngineNozzle& nozzle : m_Nozzles)
        {
            CliEngineKillParticle(nozzle.FlameFX);
            CliEngineKillParticle(nozzle.TrailFX);
        }
        m_Nozzles.clear();
        ReleaseSoundEmitters();
        if (HostIsLivePlayer(CObject::CLASS_SHIP))
            NNVoiceEnqueue(ENGINE_DESTROYED_ID, false);
        break;
    }
    case EQUIP_ACTIVATING:
        SetActiveSounds(false);
        break;
    case EQUIP_DEACTIVATING:
        SetActiveSounds(true);
        break;
    case ARCH_GROUP_DESTROYED:
    {
        // param is the id of the collision group.
        unsigned short const subObjID =
            (unsigned short)reinterpret_cast<uintptr_t>(param);
        for (CliEngineNozzle& nozzle : m_Nozzles)
        {
            if (nozzle.SubObjID != subObjID)
                continue;
            CliEngineKillParticle(nozzle.FlameFX);
            CliEngineKillParticle(nozzle.TrailFX);
        }
        RepositionSounds();
        break;
    }
    case ENGINE_CRUISE_STATE_CHANGED:
        SetCruiseState(*static_cast<CruiseState const*>(param));
        break;
    default:
        break;
    }
    CClientEquip::Notify(code, param);
}

// Retail: 0x00528020
bool CCliEngineEquipFX::Update(float dt)
{
    if (m_Equip == nullptr)
        return CClientEquip::Update(dt);

    CShip const* ship = nullptr;
    if (m_Host != nullptr && m_Host->GetObject() != nullptr &&
        IsObjectClass(m_Host->GetObject(), CObject::CLASS_SHIP))
    {
        ship = static_cast<CShip const*>(m_Host->GetObject());
    }
    CEEngine const* const engine = static_cast<CEEngine const*>(m_Equip);

    float target = 0.0f;
    if (m_Equip->IsActive())
        target = engine->IsCruiseEngaged() ? ENGINE_FX_FULL : ship->GetThrottle();

    // Changes by at most MAX_DELTA_FX_THROTTLE per second.
    float const diff = (target - m_FXThrottle) * dt;
    float const step = dt * g_EngineEquipConsts.MaxDeltaFXThrottle;
    float newThrottle = target;
    if (step <= std::fabs(diff))
        newThrottle = diff > 0.0f ? m_FXThrottle + step : m_FXThrottle - step;

    if (newThrottle == m_FXThrottle)
        m_ThrottleSteadyTime += dt;
    else
        m_ThrottleSteadyTime = 0.0f;

    float const intensity = ExhaustIntensity(engine, newThrottle);

    float const particleIntensity = (intensity > 0.0f) ? intensity : 0.0f;
    for (CliEngineNozzle const& nozzle : m_Nozzles)
    {
        if (nozzle.FlameFX != nullptr)
            nozzle.FlameFX->SetIntensity(particleIntensity);
        if (nozzle.TrailFX != nullptr)
            nozzle.TrailFX->SetIntensity(particleIntensity);
    }

    UpdateSound(newThrottle, dt);
    m_FXThrottle = newThrottle;
    return CClientEquip::Update(dt);
}

void CCliEngineEquipFX::UpdateRumble(ISoundSource* rumble)
{
    // Not in a trade lane.
    bool usingTradelane = false;
    m_Host->IsUsingTradelane(&usingTradelane);
    float const speed = Length(m_Host->GetVelocity());
    if (speed > ENGINE_RUMBLE_MIN_SPEED && !usingTradelane)
    {
        if (rumble->IsActive() == 0)
            rumble->Start(GetClientEquipSoundEmitterArch(rumble), 0);

        // [AUDIO] at 2: never above 1.
        float ratio = speed / m_RumbleReferenceSpeed;
        if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 2 && ratio >= ENGINE_FX_FULL)
            ratio = ENGINE_FX_FULL;

        Archetype::CCliEngineArchetype const* const ranges = static_cast<Archetype::CCliEngineArchetype const*>(
            (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr);
        int const pitchSpan = ranges->GetRumblePitchRange()[1] - ranges->GetRumblePitchRange()[0];
        rumble->SetPitch((float)pitchSpan * ratio + (float)ranges->GetRumblePitchRange()[0]);
        int const attenSpan = ranges->GetRumbleAttenRange()[1] - ranges->GetRumbleAttenRange()[0];
        rumble->SetAttenuation((float)attenSpan * ratio +
                               (float)ranges->GetRumbleAttenRange()[0]);
    }
    else if (rumble->IsActive() != 0)
    {
        rumble->Stop();
    }
}

// The pitch follows the throttle.
void CCliEngineEquipFX::UpdateCharacterLoop(ISoundSource* loop, float throttle, float dt)
{
    if (loop->IsActive() == 0)
        loop->Start(GetClientEquipSoundEmitterArch(loop), 0);
    if (loop->IsActive() != 0)
    {
        Archetype::CCliEngineArchetype const* const ranges = static_cast<Archetype::CCliEngineArchetype const*>(
            (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr);
        int const pitchSpan =
            ranges->GetCharacterPitchRange()[1] - ranges->GetCharacterPitchRange()[0];
        loop->SetPitch((float)pitchSpan * throttle +
                       (float)ranges->GetCharacterPitchRange()[0]);
    }

    // The loop is louder while the throttle changes and gets quieter once it is steady.
    if (m_ThrottleSteadyTime < g_EngineEquipConsts.ThrottleSteadyTime)
    {
        m_AttenMod += dt * g_EngineEquipConsts.DeltaThrottleAttenModChanging;
        m_AttenMod = std::min<float>(m_AttenMod, 0.0f);
    }
    else
    {
        m_AttenMod += dt * g_EngineEquipConsts.DeltaThrottleAttenModSteady;
        m_AttenMod =
            std::max<float>(m_AttenMod, -g_EngineEquipConsts.ThrottleAttenModRange);
    }
    loop->SetAttenuation(m_AttenMod);
}

// Retail: 0x00528240
void CCliEngineEquipFX::UpdateSound(float throttle, float dt)
{
    if (!m_Equip->IsActive())
        return;
    CEEngine const* const engine = static_cast<CEEngine const*>(m_Equip);
    ISoundSource* const rumble = m_SoundEmitters[ENGINE_SOUND_RUMBLE];
    ISoundSource* const characterLoop = m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP];
    ISoundSource* const cruiseLoop = m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP];

    if (!engine->IsCruiseEngaged())
    {
        if (rumble != nullptr)
            UpdateRumble(rumble);
        if (characterLoop != nullptr)
            UpdateCharacterLoop(characterLoop, throttle, dt);
        return;
    }

    // After CRUISE_STEADY_TIME the cruise loop gets quieter down to CRUISE_ATTEN_MOD_RANGE.
    if (cruiseLoop != nullptr && cruiseLoop->IsActive() != 0)
    {
        m_CruiseTime += dt;
        float atten = 0.0f;
        if (m_CruiseTime > g_EngineEquipConsts.CruiseSteadyTime)
        {
            atten = std::max<float>((m_CruiseTime - g_EngineEquipConsts.CruiseSteadyTime) *
                                        g_EngineEquipConsts.DeltaCruiseAttenModSteady,
                                    -g_EngineEquipConsts.CruiseAttenModRange);
        }
        cruiseLoop->SetAttenuation(atten);
        return;
    }
    m_CruiseTime = 0.0f;
}
