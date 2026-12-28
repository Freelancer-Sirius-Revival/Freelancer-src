// What the files NNInventory*.cpp share.
//
// Retail: freelancer.exe, class NN_Inventory.

#pragma once

#include "NNInventory.h"

#include "Common/FLIDMaker.h"

constexpr int NO_EMPTY_SLOT_CLASS = -1;

extern VoiceLineID const NN_VOICE_MOUNTED_ID;

// The filter of the player's own inventory when it opens again.
extern NNItemFilter g_NNInventoryLastMode;

// Only guns that need no ammo, unless ammo_guns_join_on_mount is set.
void JoinFirstWeaponGroup(GameArchetypeID archID, char const* hardpoint);
