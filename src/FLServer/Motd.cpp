// The server's message of the day: the g_Motd string and SaveMotd, which writes it to motd.dat.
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
	char path[0x400] = "";
	g_Players.MakeLocalUserPath(path, "motd.dat");
	FILE* file = fopen(path, "w");
	if (file == NULL)
	{
		return;
	}
	fwrite(g_Motd.c_str(), sizeof(wchar_t), g_Motd.size(), file);
	fclose(file);
}
