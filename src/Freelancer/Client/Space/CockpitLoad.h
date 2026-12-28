// Loads the cockpit ini of the player's ship and the HUD elements.
//
// Retail: freelancer.exe, Client\space\space.cpp.

#pragma once

#include <cstddef>

// Reads the cockpit cameras and the HUD elements. A ship without a cockpit ini uses
// cockpits\cockpit.ini.
void LoadPlayerCockpit();

// True while the "IDR_COCKPIT" strings are loaded. The HUD buttons are visible only then.
void SetCockpitResourceStringLoading(bool loading);
bool IsCockpitResourceStringLoading();
