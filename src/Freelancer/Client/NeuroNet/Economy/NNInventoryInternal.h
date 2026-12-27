// What the files NNInventory*.cpp share.
//
// Retail: freelancer.exe, class NN_Inventory.

#pragma once

#include "NNInventory.h"

#include "Common/FLIDMaker.h"


extern const VoiceLineID NN_VOICE_MOUNTED_ID;

// The filter of the player's own inventory when it opens again.
extern NNItemFilter g_NNInventoryLastMode;

// Only guns that need no ammo, unless ammo_guns_join_on_mount is set.
void JoinFirstWeaponGroup(GameArchetypeID archID, const char* hardpoint);

// The item of list on the hardpoint, null for none. Lights and effects can share it.
const EquipDesc* FindItemOnHardpoint(const EquipDescList& list, const char* hardpoint);
