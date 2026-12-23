// The visual effect archetypes of the client: visual effects (an .ale file with its textures), and
// beams and bolts.
//
// Retail: freelancer.exe, Client\cmn\VisEffectArch.cpp.

#pragma once

#include "ALELib.h"
#include "Space/Effects/BeamEffect.h"

#include <windows.h>

#include <string>
#include <vector>

namespace Archetype
{
    struct CliMaterialEntry;
}

class INIReader;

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

// Read a section into the map. Values before the nickname are ignored. False when the section has no
// nickname.
bool VisEffectLoadSection(INIReader* reader);
bool BeamEffectLoadSection(INIReader* reader);

VisEffectArch* FindVisEffectByNickname(char const* nickname);
BeamEffectArch* FindBeamEffectArchByNickname(char const* nickname);
