// The server's message of the day.
//
// Retail: FLServer.exe.

#include "StdAfx.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "Server/PlayerDB.h"
#include "Motd.h"

std::wstring g_Motd;

// Retail: 0x0040ac80
void SaveMotd()
{
    FILE* file = fopen(g_Players.GetLocalUserPath("motd.dat").c_str(), "wb");
    if (file == nullptr)
    {
        return;
    }
    fwrite(g_Motd.c_str(), sizeof(wchar_t), g_Motd.size(), file);
    fclose(file);
}
