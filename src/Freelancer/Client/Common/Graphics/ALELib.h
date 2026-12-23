// The .ale files in use. Each file is loaded once.
//
// Retail: freelancer.exe, Client\cmn\ALELib.cpp.

#pragma once

const int ALE_NO_HANDLE = -1;

// Loads an .ale file, or adds a use to one that is already loaded. Returns its handle, or
// ALE_NO_HANDLE when the name is empty or the file does not open.
int ALELibLoad(char const* aleName);
// Returns the number of uses left, or -1 for an unknown handle. The file stays loaded at 0.
int ALELibRelease(int handle);
// Logs each file still in use and returns their number. Alchemy keeps the files.
int ALELibShutdown();
