// The server's message of the day (g_Motd) and the call that saves it to motd.dat.
//
// Retail: FLServer.exe.

#pragma once

#include <string>

extern std::wstring g_Motd;

// Writes g_Motd to motd.dat in the local user folder, as UTF-16 through a text-mode stream,
// without BOM or terminator.
void SaveMotd();
