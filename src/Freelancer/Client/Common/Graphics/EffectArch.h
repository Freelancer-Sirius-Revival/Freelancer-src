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
    const char* VisEffectName;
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
    bool Looping;                        // the effect type has a run_time below 0: the effect
                                         // runs until it is stopped
    int RefCount;

    EffectArch();
    // Drops the references that are still held, with a warning.
    ~EffectArch();
    EffectArch(const EffectArch&) = delete;
    EffectArch& operator=(const EffectArch&) = delete;

    // Also adds a use to the visual effect and the sound.
    void AddRef();

    void Release();

    // Returns false for an unknown key.
    bool ParseValue(INIReader* reader);

    // Takes over changed values from a second definition, with a warning for each.
    void Merge(const EffectArch* incoming);

    // R, G, B, A.
    const unsigned char* GetLgtColor() const { return &LgtColorR; }

private:
    unsigned ColorDword() const;
};

// Reads an effects ini file: [Effect], [EffectLOD], [EffectType], [VisEffect], [BeamSpear] and
// [BeamBolt]. With reload a second [Effect] of the same nickname changes the first one, otherwise
// it is ignored with a warning. Returns the number of new effects.
int EffectArchLoadINI(const char* path, bool reload);

void EffectArchShutdown();

// Null when there is no such effect.
EffectArch* FindEffectArch(const unsigned* nicknameID);
