// The effect archetypes of the client: visual effects (an .ale file with its textures), beams and
// bolts, and effects that combine a visual, a sound and a light.
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp, EffectArch.cpp and ALELib.cpp.

#pragma once

#include "Space/Effects/BeamEffect.h"

#include <windows.h>

#include <string>
#include <vector>

namespace Archetype
{
    struct CliMaterialEntry;
    struct ISound;
}

class INIReader;

const int ALE_NO_HANDLE = -1;

// A [VisEffect] section. The .ale file and the textures are loaded while it is in use.
struct VisEffectArch
{
    char const* Nickname = "";
    char AlchemyPath[MAX_PATH];      // alchemy
    unsigned long EffectCRC = 0;     // effect_crc
    std::vector<std::string> Textures; // textures, one per value
    bool Translucent = false;          // has_alpha
    int RefCount = 0;
    int ALEHandle = ALE_NO_HANDLE;
    // One per loaded texture file.
    std::vector<Archetype::CliMaterialEntry*> TextureSlots;

    VisEffectArch() = default;
    // Releases the textures and the .ale file when the effect is still in use.
    ~VisEffectArch();
    VisEffectArch(VisEffectArch const&) = delete;
    VisEffectArch& operator=(VisEffectArch const&) = delete;

    // The first reference loads the textures and the .ale file. Returns true only when this call
    // loaded the .ale file.
    bool AddRef();

    // The last reference releases the textures and the .ale file. Returns true only then.
    bool Release();

private:
    // False when there are no textures or the last one could not be loaded.
    bool LoadTextures();
    void ReleaseTextures();
};

// Loads an .ale file, or adds a use to one that is already loaded. Returns its handle, or
// ALE_NO_HANDLE when the name is empty or the file does not open.
int ALELibLoad(char const* aleName);
// Returns the number of uses left, or -1 for an unknown handle. The file stays loaded at 0.
int ALELibRelease(int handle);
// Logs each file still in use and returns their number. Alchemy keeps the files.
int ALELibShutdown();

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

    // Also adds a use to the visual effect and the sound. The parameter is not used.
    void AddRef(unsigned param1);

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

VisEffectArch* FindVisEffectByNickname(char const* nickname);
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
// Null when there is no such effect.
EffectArch* FindEffectArch(unsigned const* nicknameID);

