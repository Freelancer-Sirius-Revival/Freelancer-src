// The weapon modifier database.
//
// Retail: Common.dll, Common\WeaponModDB.cpp.

#include "Common/WeaponModDB.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "DALib/DALib.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    const float DEFAULT_SHIELD_MOD = 1.0f;

    std::map<unsigned, WeaponType> s_WeaponTypes;
} // namespace

// A second [WeaponType] with the same nickname adds to the first. The first shield_mod of a shield
// type stays.
// Retail: 0x06341790
void __cdecl WeaponModDBLoad(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to open WeaponMod file %s.", __FILE__, __LINE__, path);
        return;
    }
    reader.WarnUnknownNames();

    WeaponType* current = nullptr;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("WeaponType"))
            continue;
        current = nullptr;
        while (reader.ReadValue())
        {
            if (reader.IsValue("nickname"))
            {
                unsigned nicknameID = CreateID(reader.GetValueString());
                std::map<unsigned, WeaponType>::iterator it = s_WeaponTypes.find(nicknameID);
                if (it == s_WeaponTypes.end())
                {
                    WeaponType type;
                    type.NicknameID = nicknameID;
                    it = s_WeaponTypes.insert(std::pair<unsigned, WeaponType>(nicknameID, type))
                             .first;
                }
                current = &it->second;
            }
            else if (reader.IsValue("shield_mod") && current != nullptr)
            {
                unsigned shieldID = CreateID(reader.GetValueString(0));
                float modifier = reader.GetValueFloat(1);
                if (current->ShieldMods.find(shieldID) == current->ShieldMods.end())
                    current->ShieldMods[shieldID] = modifier;
            }
        }
    }
}

// Retail: 0x06341bb0
void __cdecl WeaponModDBDestroy()
{
    s_WeaponTypes.clear();
}

// Retail: 0x06341c70
float __cdecl WeaponModDBGetShieldMod(unsigned weaponTypeID, unsigned shieldTypeID)
{
    std::map<unsigned, WeaponType>::const_iterator weaponIt = s_WeaponTypes.find(weaponTypeID);
    if (weaponIt == s_WeaponTypes.end())
        return DEFAULT_SHIELD_MOD;

    std::map<unsigned, float>::const_iterator modIt = weaponIt->second.ShieldMods.find(shieldTypeID);
    if (modIt == weaponIt->second.ShieldMods.end())
        return DEFAULT_SHIELD_MOD;
    return modIt->second;
}
