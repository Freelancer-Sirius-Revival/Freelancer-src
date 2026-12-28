// The FLServer.exe command-line parser: each switch fills a setting of the app's ServerControl.
//
// Retail: FLServer.exe, class CFLServerCommandLineInfo.

#include "StdAfx.h"
#include "FLServerCommandLineInfo.h"
#include "FLServerApp.h"
#include "FLServerView.h"
#include "DACOM/FdumpSeverity.h"
#include "Decomp/MsvcrtCompat.h"
#include "Decomp/TextBuffer.h"

#include <cstdio>
#include <ctime>

// Helpers local to this file.
namespace
{
    constexpr UINT IDS_BAD_SERVER_PORT = 0xf01f;       // "Could not set the server port: %u"
    constexpr UINT IDS_LOG_OPEN_FAILED = 0xf020;       // "Could not open the log file: %s"
    constexpr UINT IDS_BAD_LOG_LEVEL = 0xf021;         // "Could not set the log severity: %d (bad value)"
    constexpr UINT IDS_BAD_MAX_CONSOLE_LINES = 0xf022; // "Could not set the max lines: %d (bad value )"
    constexpr UINT IDS_BAD_CONSOLE_TRIM_LINES = 0xf023; // "Could not set trim line value: %d (bad value)"
    constexpr UINT IDS_BAD_UPDATE_RATE = 0xf024;       // "Could not set refresh rate: %f (bad value?)"
    constexpr UINT IDS_UNKNOWN_PARAMETER = 0xf025;     // "Unknown command line parameter: %s. ..."
} // namespace

template <typename ArgType>
void CFLServerCommandLineInfo::AddError(UINT formatID, ArgType formatValue)
{
    CString format;
    LoadStringChecked(format, formatID);
    CString message;
    message.Format((LPCTSTR)format, formatValue);
    m_Errors.push_back(message);
}

// At the level of an error, so that also an operator who has lowered the level sees them.
void CFLServerCommandLineInfo::LogErrors() const
{
    for (CString const& message : m_Errors)
    {
        ServerLogf(ErrorCode{ FDUMP_ERROR }, "%s", (LPCTSTR)message);
    }
}

// Retail: 0x00413880
void CFLServerCommandLineInfo::ParseParam(const TCHAR* param, BOOL flag, BOOL last)
{
    if (!flag || g_App == NULL)
    {
        CCommandLineInfo::ParseParam(param, flag, last);
        return;
    }

    ServerControl& control = g_App->GetServerControl();
    switch (param[0])
    {
    case 'B':
    case 'b':
        if (param[1] == 0)
        {
            char path[0x40];
            FormatToBuffer(path, "FLServerBWLog-%u.txt", (unsigned int)time(nullptr));
            control.SetBandwidthLogPath(path);
        }
        else
        {
            control.SetBandwidthLogPath(param + 1);
        }
        return;

    case 'P':
    case 'p':
    {
        const int value = MsvcrtAtoi(param + 1);
        if (!control.SetServerPort((unsigned int)value))
        {
            AddError(IDS_BAD_SERVER_PORT, value);
        }
        return;
    }

    case 'L':
    case 'l':
        if (!control.OpenLog(param + 1))
        {
            AddError(IDS_LOG_OPEN_FAILED, param + 1);
        }
        return;

    case 'S':
    case 's':
    {
        const int value = MsvcrtAtoi(param + 1);
        if (!control.SetLogLevel((ServerLogLevel)value))
        {
            AddError(IDS_BAD_LOG_LEVEL, value);
        }
        return;
    }

    case 'M':
    case 'm':
    {
        const int value = MsvcrtAtoi(param + 1);
        if (!control.SetMaxConsoleLines((unsigned int)value))
        {
            AddError(IDS_BAD_MAX_CONSOLE_LINES, value);
        }
        return;
    }

    case 'T':
    case 't':
    {
        const int value = MsvcrtAtoi(param + 1);
        if (!control.SetConsoleTrimLines((unsigned int)value))
        {
            AddError(IDS_BAD_CONSOLE_TRIM_LINES, value);
        }
        return;
    }

    case 'H':
    case 'h':
    {
        float rate = 0.0f;
        sscanf(param + 1, "%f", &rate);
        if (!ServerControl::IsValidUpdateRate(rate))
        {
            AddError(IDS_BAD_UPDATE_RATE, (double)rate);
        }
        return;
    }

    case 'E':
    case 'e':
        control.AddLogCategory((int)(signed char)param[1]);
        return;

    case 'X':
    case 'x':
        if (param[1] == '+' || param[1] == 0)
        {
            control.UnmaskFpuExceptions = true;
        }
        else if (param[1] == '-')
        {
            control.UnmaskFpuExceptions = false;
        }
        return;

    case 'C':
    case 'c':
        control.SetAutoAcceptConfig(true);
        return;

    default:
    {
        AddError(IDS_UNKNOWN_PARAMETER, param);
        CCommandLineInfo::ParseParam(param, flag, last);
        return;
    }
    }
}
