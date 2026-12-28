// The weapon modifier database: the damage modifier of each weapon type against each shield type.
//
// Retail: Common.dll, Common\WeaponModDB.cpp.

#pragma once

#include "Exports.h"

#include <map>

// One [WeaponType] section: a nickname and shield_mod lines with a shield type and its modifier.
struct WeaponType
{
    unsigned NicknameID = 0;
    std::map<unsigned, float> ShieldMods;
};

void __cdecl WeaponModDBLoad(char const* path);
void __cdecl WeaponModDBDestroy();
// 1 without an entry.
float __cdecl WeaponModDBGetShieldMod(unsigned weaponTypeID, unsigned shieldTypeID);
