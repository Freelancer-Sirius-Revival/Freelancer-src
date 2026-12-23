// The [Effect] archetypes: effects that combine a visual, a sound and a light.
//
// Retail: freelancer.exe, Client\cmn\EffectArch.cpp.

#pragma once

namespace Archetype
{
    struct ISound;
}

class INIReader;
struct BeamEffectArch;
struct VisEffectArch;

// An [Effect] section.
struct EffectArch
{
    int EffectType;                      // index of EffectTypeIndexFromName
    unsigned NicknameID;
    VisEffectArch* VisEffect;
    char const* VisEffectName;
    VisEffectArch* VisGeneric;
    BeamEffectArch* VisBeam;
    Archetype::ISound* SndEffect;
    unsigned LgtEffectLen;
    char LgtEffect[0x20];
    float LgtRangeScale;
    float LgtTimeScale;
    float LgtRadius;
    unsigned char LgtColorR;
    unsigned char LgtColorG;
    unsigned char LgtColorB;
    unsigned char LgtColorA;
    // EFFECT_ARCH_FLAG_LOOPING is the only bit in use.
    unsigned char Flags;
    unsigned char FlagsHigh[3];          // always 0
    int RefCount;

    EffectArch();
    // Drops the references that are still held, with a warning.
    ~EffectArch();
    EffectArch(EffectArch const&) = delete;
    EffectArch& operator=(EffectArch const&) = delete;

    // Also adds a use to the visual effect and the sound.
    void AddRef();

    void Release();

    // Returns false for an unknown key.
    bool ParseValue(INIReader* reader);

    // Takes over changed values from a second definition, with a warning for each.
    void Merge(EffectArch const* incoming);

    // R, G, B, A.
    unsigned char const* GetLgtColor() const { return &LgtColorR; }

private:
    unsigned ColorDword() const;
    unsigned FlagsDword() const;
};

// The effect type has a run_time below 0: the effect runs until it is stopped.
static unsigned char const EFFECT_ARCH_FLAG_LOOPING = 1;

// Reads an effects ini file: [Effect], [EffectLOD], [EffectType], [VisEffect], [BeamSpear] and
// [BeamBolt]. With reload a second [Effect] of the same nickname changes the first one, otherwise
// it is ignored with a warning. Returns the number of new effects.
int EffectArchLoadINI(char const* path, bool reload);

void EffectArchShutdown();

// Null when there is no such effect.
EffectArch* FindEffectArch(unsigned const* nicknameID);
