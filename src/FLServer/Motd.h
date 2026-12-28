// The server's message of the day (g_Motd) and the call that saves it to motd.dat.
//
// Retail: FLServer.exe.

#pragma once

#include <string>

extern std::wstring g_Motd;

// Writes g_Motd to motd.dat in the local user folder, as UTF-16 without BOM and terminator.
void SaveMotd();
