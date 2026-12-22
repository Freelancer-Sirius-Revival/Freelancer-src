// Loads the cockpit ini of the player's ship and the HUD elements.
//
// Retail: freelancer.exe, Client\space\space.cpp (the in-flight init and the ship LoadSystem
// stub).

#pragma once

#include <cstddef>

// Reads the cockpit cameras and the HUD elements. A ship without a cockpit ini uses
// cockpits\cockpit.ini. Always returns true.
bool InitPlayerCockpitSlice();

// True while the "IDR_COCKPIT" strings are loaded. The HUD buttons are visible only then.
void SetCockpitResourceStringLoading(bool loading);
bool IsCockpitResourceStringLoading();
