// The server-host settings: setters with range checks, and the log file.
//
// Retail: FLServer.exe, class ServerControl.

#include "StdAfx.h"

#include <string.h>

#include "ServerControl.h"
#include "Decomp/TextBuffer.h"

unsigned int g_ServerVersion = 0;

// Constants local to this file.
namespace
{
    constexpr char INI_FILE_NAME[] = "freelancer.ini";
    constexpr char LOCAL_SERVER_INI_FILE_NAME[] = "SrvLocal-freelancer.ini";
    // In hertz.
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
{
    StartupParams.Port = DEFAULT_GAME_SERVER_PORT;
    StartupParams.AllowNewPlayers = true;
}

// Retail: 0x004018b0
bool ServerControl::SetAppGUID(const GUID* guid)
{
    AppGUID = *guid;
    return true;
}

// Both files are beside the executable. Only the main path goes into StartupParams.
// Retail: 0x004018e0
bool ServerControl::SetINIPath(const char* path)
{
    std::string directory(path);
    directory.erase(directory.find_last_of("\\/:") + 1);

    INIPath = directory + INI_FILE_NAME;
    LocalServerINIPath = directory + LOCAL_SERVER_INI_FILE_NAME;
    CopyToBuffer(StartupParams.INIPath, INIPath.c_str());
    return true;
}

// False when the path is empty or does not fit.
// Retail: 0x00401a20
bool ServerControl::SetClientModulePath(const char* modulePath)
{
    if (*modulePath == '\0' || strlen(modulePath) >= sizeof(StartupParams.ModulePath))
    {
        return false;
    }
    CopyToBuffer(StartupParams.ModulePath, modulePath);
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

// LogOpen is true even when the file could not be opened.
// Retail: 0x00401a90
bool ServerControl::OpenLog(const char* fileName)
{
    CloseLog();
    LogFile.open(fileName, std::ios::out);
    LogOpen = true;
    return LogOpen;
}

// Retail: 0x00401c70
bool ServerControl::CloseLog()
{
    if (!LogOpen)
    {
        return false;
    }
    LogFile.close();
    LogOpen = false;
    return true;
}

// False without a log; a failed write is not reported.
// Retail: 0x00401cb0
bool ServerControl::WriteLog(const char* data, int count)
{
    if (!LogOpen)
    {
        return false;
    }
    LogFile.write(data, count);
    LogFile.flush();
    return true;
}

// Retail: 0x00401d40
bool ServerControl::AddLogCategory(int category)
{
    LogCategories.push_back(category);
    return true;
}

// Retail: 0x00401f00
bool ServerControl::SetLogLevel(ServerLogLevel level)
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

// Retail: 0x00401f70
bool ServerControl::IsValidUpdateRate(float rate)
{
    if ((double)rate > MAX_UPDATE_RATE)
    {
        return false;
    }
    if ((double)rate < MIN_UPDATE_RATE)
    {
        return false;
    }
    return true;
}

// Retail: 0x00401fc0
bool ServerControl::SetTitle(const char* prefix)
{
    if (prefix == nullptr || *prefix == '\0')
    {
        return false;
    }

    CString format;
    LoadStringChecked(format, IDS_SERVER_VERSION_FORMAT);

    const unsigned int high = g_ServerVersion >> 16;
    Title.Format(format, prefix, (high >> 8) & 0xff, high & 0xff, g_ServerVersion & 0xffff);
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
    BandwidthLogPath = path;
}

// Retail: 0x00402370
void ServerControl::SetAllowNewPlayers(bool value)
{
    StartupParams.AllowNewPlayers = value;
}

// Retail: 0x00402380
bool ServerControl::GetAllowNewPlayers() const
{
    return StartupParams.AllowNewPlayers;
}

// Retail: 0x00402390
void ServerControl::SetAllowPvp(bool value)
{
    StartupParams.AllowPvp = value;
}

// Retail: 0x004023a0
bool ServerControl::GetAllowPvp() const
{
    return StartupParams.AllowPvp;
}

// Retail: 0x004023b0
void ServerControl::SetAutoAcceptConfig(bool value)
{
    AutoAcceptConfig = value;
}
