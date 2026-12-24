// An effect with its sound and its light.
//
// Retail: freelancer.exe (the source file name is not known).

#pragma once

struct CEffectBase;
struct CGameLight;
struct EffectArch;
struct ISoundSource;

// Does not release its references by itself. Members and locals that hold references are an
// OwnedEffectCompanion.
struct EffectCompanion
{
    EffectArch* EffectArchetype = nullptr;
    ISoundSource* Sound = nullptr;
    CEffectBase* Effect = nullptr;
    CGameLight* Light = nullptr;

    // Releases the old parts and takes references to the new ones, except the archetype. Null is
    // allowed.
    void Init(EffectArch* arch, CEffectBase* particle, ISoundSource* newSound, CGameLight* newLight);
    // The effect, the sound or the light still runs. A light without an animation runs until it is
    // released.
    bool IsAlive() const;
    // Ends the effect, the sound and the light. The references stay.
    void Stop();
    // Releases all of them.
    void Clear();
    void StopAndClear();
};

// Releases what it holds when it is destroyed.
struct OwnedEffectCompanion : EffectCompanion
{
    OwnedEffectCompanion() = default;
    ~OwnedEffectCompanion() { Clear(); }
    OwnedEffectCompanion(OwnedEffectCompanion const&) = delete;
    OwnedEffectCompanion& operator=(OwnedEffectCompanion const&) = delete;
};
