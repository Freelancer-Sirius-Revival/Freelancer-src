// The effect of an engine: the exhaust and the sounds.
//
// Retail: freelancer.exe (the source file name is not known).

#pragma once

#include "ClientEquipFX.h"
#include "Common/EngineEquip.h"

#include <vector>

namespace Archetype
{
    struct ISound;
}

struct CParticleEffect;

// The exhaust of one nozzle. Holds references to its effects.
struct CliEngineNozzle
{
    unsigned short SubObjID;
    CParticleEffect* FlameFX = nullptr; // flame_effect
    CParticleEffect* TrailFX = nullptr; // trail_effect or trail_effect_player
};

// The order of Archetype::CCliEngineArchetype::SOUND_CUES.
enum EngineSound
{
    ENGINE_SOUND_RUMBLE = 0,
    ENGINE_SOUND_CHARACTER_START,
    ENGINE_SOUND_CHARACTER_LOOP,
    ENGINE_SOUND_KILL,
    ENGINE_SOUND_CRUISE_START,
    ENGINE_SOUND_CRUISE_LOOP,
    ENGINE_SOUND_CRUISE_STOP,
    ENGINE_SOUND_CRUISE_DISRUPT,
    ENGINE_SOUND_CRUISE_BACKFIRE,
    ENGINE_SOUND_COUNT,
};

// The engine: exhaust and sounds.
struct CCliEngineEquipFX : CClientEquip
{
    CCliEngineEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliEngineEquipFX() override;
    void Notify(Event code, void* param) override;
    bool Update(float dt) override;
    void UpdateSound(float throttle, float dt);

private:
    std::vector<CliEngineNozzle> m_Nozzles;
    float m_FXThrottle;                // the throttle that the exhaust shows
    float m_ThrottleSteadyTime;         // seconds without a change of m_FXThrottle
    float m_CruiseTime;                 // seconds
    float m_AttenMod;                   // the attenuation of the character loop
    float m_RumbleReferenceSpeed;
    CruiseState m_CruiseState;          // the last one that the engine has reported
    ISoundSource* m_SoundEmitters[ENGINE_SOUND_COUNT];   // null for a sound that is missing
    EffectArch* m_CruiseDisruptEffect;         // holds a reference

    // Only ships have an engine.
    CShip const* HostShip() const;
    // Adds the average position of the nozzles in the frame of the host to outPos, which must
    // be 0. Returns how many nozzles still exist.
    int AvgNozzleLocalPos(Vector* outPos);
    void ReleaseSoundEmitters();
    // Creates the sounds at the average position of the nozzles.
    void SoundInit();
    // A flame and a trail for every nozzle.
    void AttachExhaustEffects();
    void SetActiveSounds(bool deactivating);
    void SetCruiseState(CruiseState state);
    // The steps of SetCruiseState.
    void StartIdleLoops();
    void StopNormalSounds();
    void PlayDisruptEffect();
    // The steps of UpdateSound.
    void UpdateRumble(ISoundSource* rumble);
    void UpdateCharacterLoop(ISoundSource* loop, float throttle, float dt);
    // To the average position of the nozzles that are left.
    void RepositionSounds();
};
