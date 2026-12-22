// The Loadout namespace: the loadout map and the INI readers for equipment and cargo lines.
//
// Implemented in Archetypes/Loadout.cpp.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "EquipDesc.h"

class INIReader;

// ---------------------------------------------------------------------------
// Loadout
// ---------------------------------------------------------------------------
namespace Loadout
{
    struct COMMON_API Map
    {
        unsigned NicknameID;
        // Decomp-only: the ship archetype the block's archetype line names, 0 without one. The
        // game reads no such line; the single player console's setship takes it.
        unsigned ShipArchetypeID;
        EquipDescVector Items;
        // Loadout::Load constructs it, resets it when a loadout is read again and draws every
        // item's id from CreateEquipID.
        SubObjectID::EquipIDMaker IDMaker;
    };

    COMMON_API int __cdecl Load(char const* path, bool reload);
    COMMON_API void __cdecl Free();
    COMMON_API Map const* __cdecl Get(unsigned int id);
    COMMON_API unsigned int __cdecl GetID(char const* name);

    COMMON_API bool __cdecl ReadEquipLine(INIReader& reader, EquipDesc& desc);
    // A nonzero numeric third field ends the line before the hardpoint is set.
    COMMON_API bool __cdecl ReadCargoLine(INIReader& reader, EquipDesc& desc);
}
