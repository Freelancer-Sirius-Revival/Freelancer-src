// The keys of decomp_extended.ini for values that the engine DLLs hold.
//
// Decomp-only: no retail counterpart.

#pragma once

// Sends every value to its engine DLL. Call it once the engine DLLs are loaded; decomp_extended.ini
// is read before that.
void SendEngineSettings();

void UpdateAudioFocus(bool active);
