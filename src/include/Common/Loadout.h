// The loadouts: the equipment and cargo of ships and solars.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Archetype.h"
#include "EquipDesc.h"

class INIReader;

namespace Loadout
{
    struct COMMON_API Map
    {
        unsigned NicknameID = 0;
        // The ship of the "archetype" line, 0 without one. Only the single player console uses it.
        GameArchetypeID ShipArchetypeID = NO_ARCHETYPE_ID;
        EquipDescVector Items;
        // Gives the items their ids.
        SubObjectID::EquipIDMaker IDMaker;
    };

    COMMON_API int __cdecl Load(char const* path, bool reload);
    COMMON_API void __cdecl Free();
    COMMON_API Map const* __cdecl Get(unsigned int id);
    COMMON_API unsigned int __cdecl GetID(char const* name);

    COMMON_API bool __cdecl ReadEquipLine(INIReader& reader, EquipDesc& desc);
    // A number as the third value ends the line: hardpoint, health and mission stay unset.
    COMMON_API bool __cdecl ReadCargoLine(INIReader& reader, EquipDesc& desc);
}
