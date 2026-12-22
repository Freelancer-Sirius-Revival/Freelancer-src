// The server-host settings: the server log file, the ini paths, the list-server host and port,
// the AppGUID and the StartupInfo for IServer::Startup.
//
// Retail: FLServer.exe, class ServerControl (the name follows the app member m_ServerControl).

#pragma once

#include <string>
#include <vector>
#include <fstream>

#include "Server/IServerTypes.h"
#include "ServerStringIDs.h"

// The exe's packed version.
extern unsigned int g_ServerVersion;

// The level of a ServerLogf line: the low LOG_LEVEL_BITS bits of its code, which is an FDUMP
// severity (DACOM/FdumpSeverity.h), read as a signed number. A line is written when its level is
// at most LogLevel; levels 0 and 1 also go to the error log file.
enum ServerLogLevel : int
{
    LOG_LEVEL_FATAL = 0,
    LOG_LEVEL_ERROR = 1,
    LOG_LEVEL_WARNING = 2,
    LOG_LEVEL_NOTICE = 3,
    LOG_LEVEL_TRACE1 = 4,
    LOG_LEVEL_END = 8,
};
const int LOG_LEVEL_BITS = 4;
// The category of a ServerLogf line is its code without the level bits. LOG_CATEGORY_GENERAL is
// FDUMP's "General" (0x100000).
enum ServerLogCategory : int
{
    LOG_CATEGORY_GENERAL = 0x10000,
};

// Also the default of the Server Configuration dialog.
const unsigned int DEFAULT_MAX_PLAYERS = 16;

// On failure returns false and out becomes "<Invalid resource id>".
bool LoadStringChecked(CString& out, UINT id);

class ServerControl
{
public:
    ServerControl();
    ~ServerControl();

    bool SetAppGUID(const GUID* guid);
    bool SetINIPath(const char* path);
    bool SetClientModulePath(const char* modulePath);
    bool SetMaxPlayers(unsigned int maxPlayers);
    bool OpenLog(const char* fileName);
    bool CloseLog();
    bool WriteLog(const char* data, int count);
    bool AddLogCategory(int category);
    bool SetLogLevel(ServerLogLevel level);
    bool SetMaxConsoleLines(unsigned int value);
    bool SetConsoleTrimLines(unsigned int value);
    // For the -h option, which has no effect.
    static bool IsValidUpdateRate(float rate);
    bool SetTitle(const char* prefix);
    bool SetListServerHost(const char* hostName);
    bool SetListServerPort(int port);
    bool SetServerName(const wchar_t* name);
    bool SetServerDescription(const wchar_t* text);
    bool SetServerPort(unsigned int port);
    void SetBandwidthLogPath(const char* path);
    void SetAllowNewPlayers(bool value);
    bool GetAllowNewPlayers() const;
    void SetAllowPvp(bool value);
    bool GetAllowPvp() const;
    void SetAutoAcceptConfig(bool value);

    StartupInfo const& GetStartupInfo() const { return StartupParams; }

    char INIFileName[MAX_PATH];           // "freelancer.ini"
    // "FLServerBWLog-%u.txt", from the command line.
    char BandwidthLogPath[MAX_PATH];
    char INIDir[0x100];                // directory of SetINIPath's argument
    char INIDrive[3];
    char INIPath[MAX_PATH];
    char LocalServerINIPath[MAX_PATH];    // same directory, "SrvLocal-" + INIFileName
    // Set by the Server Configuration dialog.
    std::wstring ServerPassword;
    // The "Internet Accessible" box. Without it there is no gun thread and no list server report.
    bool ListServerReporting;
    // 1..MAX_CONSOLE_LINES; with more lines ServerLogf trims the console.
    unsigned int MaxConsoleLines;
    // Lines deleted by one trim: 1..MaxConsoleLines-1.
    unsigned int ConsoleTrimLines;
    char Title[0x100];                 // "<prefix> <version>"
    std::string ListServerHost;        // [ListServer] hostname
    int ListServerPort;                // [ListServer] port
    std::wstring ServerName;           // at most 32 characters
    std::wstring ServerDescription;    // at most 128 characters
    std::ofstream* LogFile;
    // A line with a level other than 0 is written only when its category is listed. The command
    // line adds categories.
    std::vector<int> LogCategories;
    ServerLogLevel LogLevel;           // 1..7
    GUID AppGUID;                      // [Freelancer] AppGUID
    StartupInfo StartupParams;
    bool LogOpen;
    // Command line /X: zero-divide, overflow and invalid raise an exception.
    bool UnmaskFpuExceptions;
    // Command line /C: a saved FLServer.cfg is accepted without showing the dialog.
    bool AutoAcceptConfig;
};
