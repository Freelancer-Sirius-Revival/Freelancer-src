// Implementation of the server-host settings object: the setters for the ini and module paths,
// log file and levels, console limits, list-server address and server name, and the log writer.
//
// The class is declared in ServerControl.h.
//
// Retail: FLServer.exe, class ServerControl.

#include "StdAfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mbstring.h>

#include "ServerControl.h"

unsigned int g_ServerVersion = 0;

// Helpers local to this file.
namespace
{
    const char* s_LocalServerPrefix = "SrvLocal-";

    // An empty wide string the ctor assigns to ServerName / ServerDescription.
    const wchar_t EMPTY_WIDE[1] = { 0 };
} // namespace

// Constants local to this file.
namespace
{
    // The largest console line limit SetMaxConsoleLines takes, also the default.
    constexpr unsigned int MAX_CONSOLE_LINES = 100000;
    // [ListServer] port before freelancer.ini is read.
    constexpr int DEFAULT_LIST_SERVER_PORT = 0x9988;
    // The server update rates SetUpdateRate takes, in hertz.
    constexpr double MIN_UPDATE_RATE = 1.0;
    constexpr double MAX_UPDATE_RATE = 60.0;
} // namespace

// Retail: 0x0040aee0
bool LoadStringChecked(CString& out, UINT id)
{
	const bool loaded = out.LoadString(id) != 0;
	if (!loaded)
	{
		out = "<Invalid resource id>";
	}
	return loaded;
}

// Retail: 0x00401440
ServerControl::ServerControl()
	: ServerPassword()
	, MaxConsoleLines(MAX_CONSOLE_LINES)
	, ConsoleTrimLines(200)
	, ListServerHost()
	, ServerName()
	, ServerDescription()
	, LogFile(nullptr)
	, LogCategories()
	, LogLevel(LOG_LEVEL_TRACE1)
	, LogOpen(false)
	, UnmaskFpuExceptions(false)
	, AutoAcceptConfig(false)
{
	memset(INIFileName, 0, sizeof(INIFileName));
	memset(INIPath, 0, sizeof(INIPath));
	memset(&StartupParams, 0, sizeof(StartupParams));
	StartupParams.AllowPvp = 0;
	StartupParams.Port = DEFAULT_GAME_SERVER_PORT;
	StartupParams.AllowNewPlayers = 1;
	memset(INIDir, 0, sizeof(INIDir));
	memset(INIDrive, 0, sizeof(INIDrive));

	strcpy(INIFileName, "freelancer.ini");
	strcpy(INIPath, "freelancer.ini");

	UpdatePeriod = 0.05f;
	memset(Title, 0, sizeof(Title));

	ListServerHost.assign("localhost");
	ListServerPort = DEFAULT_LIST_SERVER_PORT;
	ServerName.assign(EMPTY_WIDE);
	ServerDescription.assign(EMPTY_WIDE);

	memset(BandwidthLogPath, 0, sizeof(BandwidthLogPath));
	memset(LocalServerINIPath, 0, sizeof(LocalServerINIPath));

	LogCategories.push_back(LOG_CATEGORY_GENERAL);

	memset(&AppGUID, 0, sizeof(AppGUID));
}

// Retail: 0x00401730
ServerControl::~ServerControl()
{
	if (!LogOpen)
		return;

	delete LogFile;
	LogFile = nullptr;
	LogOpen = false;
}

// Retail: 0x004018b0
bool ServerControl::SetAppGUID(const GUID* guid)
{
	AppGUID = *guid;
	return true;
}

// Build both INI paths beside the executable. Only the main path goes into StartupParams.
// Retail: 0x004018e0
bool ServerControl::SetINIPath(const char* path)
{
	if (*path == '\0')
	{
		strcpy(INIPath, INIFileName);
		strcpy(LocalServerINIPath, s_LocalServerPrefix);
		strcat(LocalServerINIPath, INIFileName);
	}
	else
	{
		_splitpath(path, INIDrive, INIDir, nullptr, nullptr);
		_makepath(INIPath, INIDrive, INIDir, INIFileName, nullptr);

		char localName[MAX_PATH];
		strcpy(localName, s_LocalServerPrefix);
		strcat(localName, INIFileName);
		_makepath(LocalServerINIPath, INIDrive, INIDir, localName, nullptr);
	}
	strcpy(StartupParams.INIPath, INIPath);
	return true;
}

// A 0x104-character path passes the length test, so the copy writes its terminator into
// StartupParams.INIPath[0]. The copy goes through the struct base to keep that.
// Retail: 0x00401a20
bool ServerControl::SetClientModulePath(const char* modulePath)
{
	if (*modulePath == '\0')
	{
		return false;
	}
	const size_t length = strlen(modulePath);
	if (length > sizeof(StartupParams.ModulePath))
	{
		return false;
	}
	memcpy((char*)&StartupParams, modulePath, length + 1);
	return true;
}

// Retail: 0x00401a70
bool ServerControl::SetMaxPlayers(unsigned int maxPlayers)
{
	if (maxPlayers == 0)
	{
		return false;
	}
	StartupParams.MaxPlayers = maxPlayers;
	return true;
}

// The new stream is stored even when the open failed (failbit set). LogOpen only tracks
// that the allocation succeeded.
// Retail: 0x00401a90
bool ServerControl::OpenLog(const char* fileName)
{
	if (LogOpen)
	{
		delete LogFile;
		LogFile = nullptr;
		LogOpen = false;
	}
	LogOpen = false;
	LogFile = new std::ofstream(fileName, std::ios::out);
	if (LogFile != nullptr)
	{
		LogOpen = true;
	}
	return LogOpen;
}

// Retail: 0x00401c70
bool ServerControl::CloseLog()
{
	if (!LogOpen)
	{
		return false;
	}
	delete LogFile;
	LogFile = nullptr;
	LogOpen = false;
	return true;
}

// Flush each write. The return value reports whether a stream was available.
// Retail: 0x00401cb0
bool ServerControl::WriteLog(const char* data, int count)
{
	if (!LogOpen || LogFile == nullptr)
	{
		return false;
	}
	LogFile->write(data, count);
	LogFile->flush();
	return true;
}

// Retail: 0x00401d40
bool ServerControl::AddLogCategory(int category)
{
	LogCategories.push_back(category);
	return true;
}

// Retail: 0x00401f00
bool ServerControl::SetLogLevel(int level)
{
	if (level > LOG_LEVEL_FATAL && level < LOG_LEVEL_END)
	{
		LogLevel = level;
		return true;
	}
	return false;
}

// Retail: 0x00401f20
bool ServerControl::SetMaxConsoleLines(unsigned int value)
{
	if (value != 0 && value <= MAX_CONSOLE_LINES)
	{
		MaxConsoleLines = value;
		return true;
	}
	return false;
}

// Retail: 0x00401f40
bool ServerControl::SetConsoleTrimLines(unsigned int value)
{
	if (value != 0 && value <= MaxConsoleLines - 1)
	{
		ConsoleTrimLines = value;
		return true;
	}
	return false;
}

// x87 compares: a NaN rate passes both range tests.
// Retail: 0x00401f70
bool ServerControl::SetUpdateRate(float rate)
{
	if ((double)rate > MAX_UPDATE_RATE)
	{
		return false;
	}
	if ((double)rate < MIN_UPDATE_RATE)
	{
		return false;
	}
	UpdatePeriod = (float)(1.0 / (double)rate);
	return true;
}

// Title cut to sizeof(Title) - 1 bytes.
// Retail: 0x00401fc0
bool ServerControl::SetTitle(const char* prefix)
{
	if (prefix == nullptr || *prefix == '\0')
	{
		return false;
	}

	CString format;
	LoadStringChecked(format, IDS_SERVER_VERSION_FORMAT);

	char buffer[0x100];
	const unsigned int high = g_ServerVersion >> 16;
	sprintf(buffer, (const char*)format, prefix, (high >> 8) & 0xff, high & 0xff, g_ServerVersion & 0xffff);
	if (strlen(buffer) < sizeof(buffer))
	{
		strcpy(Title, buffer);
	}
	else
	{
		_mbsnbcpy((unsigned char*)Title, (const unsigned char*)buffer, sizeof(Title) - 1);
	}
	return true;
}

// Retail: 0x004020e0
bool ServerControl::SetListServerHost(const char* hostName)
{
	ListServerHost.assign(hostName);
	return true;
}

// Retail: 0x004021a0
bool ServerControl::SetListServerPort(int port)
{
	ListServerPort = port;
	return true;
}

// Retail: 0x004021b0
bool ServerControl::SetServerName(const wchar_t* name)
{
	ServerName.assign(name);
	return true;
}

// Retail: 0x00402270
bool ServerControl::SetServerDescription(const wchar_t* text)
{
	ServerDescription.assign(text);
	return true;
}

// Retail: 0x00402330
bool ServerControl::SetServerPort(unsigned int port)
{
	StartupParams.Port = port;
	return true;
}

// Retail: 0x00402340
void ServerControl::SetBandwidthLogPath(const char* path)
{
	strncpy(BandwidthLogPath, path, MAX_PATH);
	BandwidthLogPath[MAX_PATH - 1] = '\0';
}

// Retail: 0x00402370
void ServerControl::SetAllowNewPlayers(unsigned char value)
{
	StartupParams.AllowNewPlayers = value;
}

// Returns the raw byte.
// Retail: 0x00402380
unsigned char ServerControl::GetAllowNewPlayers() const
{
	return StartupParams.AllowNewPlayers;
}

// Retail: 0x00402390
void ServerControl::SetAllowPvp(unsigned char value)
{
	StartupParams.AllowPvp = value;
}

// Retail: 0x004023a0
unsigned char ServerControl::GetAllowPvp() const
{
	return StartupParams.AllowPvp;
}

// Retail: 0x004023b0
void ServerControl::SetAutoAcceptConfig(bool value)
{
	AutoAcceptConfig = value;
}
