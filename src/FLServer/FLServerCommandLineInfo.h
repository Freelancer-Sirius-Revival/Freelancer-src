// Command-line parser for FLServer.exe, handed to ParseCommandLine by InitInstance.
//
// Switches (first character, either case) fill g_App->m_ServerControl; anything else is an unknown
// parameter and is passed to MFC. ParseCommandLine runs before the console exists, so the messages
// about wrong parameters are kept for LogErrors.
//
// Retail: FLServer.exe, class CFLServerCommandLineInfo.

#pragma once

#include <vector>

class CFLServerCommandLineInfo : public CCommandLineInfo
{
public:
    virtual void ParseParam(const TCHAR* param, BOOL flag, BOOL last);

    // Writes the messages to the console.
    void LogErrors() const;

private:
    template <typename ArgType>
    void AddError(UINT formatID, ArgType formatValue);

    std::vector<CString> m_Errors;
};
