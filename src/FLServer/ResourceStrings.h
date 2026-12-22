// String-table access through FLServer's list of resource DLLs. An "ids" value carries the DLL
// index in its high word and the string id in its low word, the scheme the game's data files
// use (strid_name, ids_info).
//
// Retail: FLServer.exe.

#pragma once

#include <windows.h>
#include <vector>

// In load order.
extern std::vector<HMODULE> g_ResourceDlls;

// Returns the module's ids base, (index << 16).
unsigned int AddResourceDll(HMODULE module);

// Returns the copied length (at most bufChars - 1, terminated), or the length of the string when
// buf is null. A missing string gives 0 and an empty buf.
int LoadResourceString(HMODULE module, unsigned int id, wchar_t* buf, int bufChars);

// An ids value whose DLL index is not in g_ResourceDlls reads from the EXE.
int LoadIDsString(unsigned int ids, wchar_t* buf, int bufChars);
