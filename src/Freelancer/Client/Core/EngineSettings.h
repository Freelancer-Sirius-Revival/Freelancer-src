// The decomp_extended.ini keys of values the engine DLLs keep (EngineSettings.cpp).
//
// Decomp-only: no retail counterpart.

#pragma once

// Hands every value of the engine keys to its engine DLL. The file is read before DACOM loads
// the engine DLLs, so InitializeEngine calls this once they are loaded; later changes go out
// through the keys' changed function.
void SendEngineSettings();

void UpdateAudioFocus(bool active);
