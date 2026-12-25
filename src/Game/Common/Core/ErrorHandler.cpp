// The log channels and the FDUMP function that writes to them. See ErrorHandler.h.
//
// Retail: Common.dll, namespace ErrorHandler.

#include "Common/ErrorHandler.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/File.h"
#include "DACOM/DACOM.h"
#include "DACOM/LogSource.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // For a log line without a limit.
    constexpr int DEFAULT_SEVERITY_LIMIT = 100;
    // FDUMP flags: the signed severity in the low four bits, above it the id of the channel.
    constexpr int FDUMP_SEVERITY_BITS = 4;
    constexpr int FDUMP_SEVERITY_MASK = 0xf;
    constexpr int FDUMP_GENERAL_CATEGORY = 0x100000;
    // A longer line gets no newline at the end.
    constexpr size_t NEWLINE_BUFFER_BYTES = 512;
} // namespace

// Types and helpers local to this file.
namespace
{
    struct LogMessage
    {
        int Flags;
        char Text[0x400];

        bool Matches(int flags, char const* line) const
        {
            return Flags == flags && strcmp(Text, line) == 0;
        }
    };

    struct LogEntry
    {
        LogEntry* Next;
        bool Enabled;
        bool Timestamps;
        int LogID;
        int SeverityLimit;
        // Enabled, with at least one output.
        bool Active;
        // "$Text": errors and warnings are written in capitals.
        bool Text;
        bool Window;      // "$Window"
        ::File LogFile;

        void Configure(char const* name, int id, int limit, bool flagText, bool flagWindow);

        bool CollapseRepeats;
        LogMessage Recent[2] = {};
        unsigned Last = 0;
        unsigned RepeatLength = 0;  // 1 for one message, 2 for a pair
        unsigned Skipped = 0;

        void Write(char const* line, int flags = 0);
        bool IsRepeat(int flags, char const* line);
        void FlushRepeats();
        void WriteLine(char const* line);

        ~LogEntry();
    };

    // A name with '$' is one of the virtual outputs, any other a file.
    // Retail: 0x0630b0f0
    void LogEntry::Configure(char const* name, int id, int limit, bool flagText,
                             bool flagWindow)
    {
        LogID = id;
        SeverityLimit = limit;
        Text = flagText;
        Window = flagWindow;
        LogFile.Close();
        if (name != nullptr)
        {
            if (name[0] == '$')
            {
                if (CallDacomStricmp(name, "$Text") == 0)
                    Text = true;
                else if (CallDacomStricmp(name, "$Window") == 0)
                    Window = true;
            }
            else if (name[0] != '\0')
            {
                LogFile.SetName(name);
                LogFile.SetHandle(fopen(LogFile.GetName(), "wb"));
                if (LogFile.IsOpen())
                    LogFile.GetInfo();
            }
        }
        Active = Enabled && (Text || Window || LogFile.IsOpen());
    }

    // Retail: 0x0630b220
    LogEntry::~LogEntry()
    {
        FlushRepeats();
        LogFile.Close();
    }

    bool LogEntryRefreshActive(LogEntry* e)
    {
        e->Active = e->Enabled && (e->Text || e->Window || e->LogFile.IsOpen());
        return e->Active;
    }

    // Finds one repeated message, or two messages that take turns.
    bool LogEntry::IsRepeat(int flags, char const* line)
    {
        if (RepeatLength != 2 && Recent[Last].Matches(flags, line))
            RepeatLength = 1;
        else if (RepeatLength != 1 && Recent[1 - Last].Matches(flags, line))
        {
            RepeatLength = 2;
            Last = 1 - Last;
        }
        else
            return false;

        ++Skipped;
        return true;
    }

    void LogEntry::FlushRepeats()
    {
        if (Skipped != 0)
        {
            unsigned const copies = Skipped / RepeatLength;
            if (copies != 0)
            {
                char summary[96];
                sprintf_s(summary, "Previous %s repeated %u more %s.",
                          RepeatLength == 1 ? "message" : "two messages",
                          copies, copies == 1 ? "time" : "times");
                WriteLine(summary);
            }
            // The first message of a pair that did not finish.
            if (Skipped % RepeatLength != 0)
                WriteLine(Recent[Last].Text);

            Skipped = 0;
            RepeatLength = 0;
        }
        Recent[0].Text[0] = Recent[1].Text[0] = '\0';
    }

    void LogEntry::Write(char const* line, int flags)
    {
        if (!LogFile.IsOpen())
            return;
        if (!CollapseRepeats)
        {
            WriteLine(line);
            return;
        }

        // The lock covers the comparison and the output: other threads can write to the same
        // channel.
        FILE* file = LogFile.GetHandle();
        _lock_file(file);
        bool const eligible = (flags & FDUMP_SEVERITY_MASK) >= SEVERITY_LEVEL_WARNING &&
                              line[0] != '\0';
        if (!eligible || !IsRepeat(flags, line))
        {
            if (!eligible || Skipped != 0)
                FlushRepeats();
            if (eligible)
            {
                Last = 1 - Last;
                Recent[Last].Flags = flags;
                strcpy_s(Recent[Last].Text, line);
            }
            WriteLine(line);
        }
        _unlock_file(file);
    }

    void LogEntry::WriteLine(char const* line)
    {
        FILE* file = LogFile.GetHandle();
        size_t const length = strlen(line);
        bool const addNewline = length != 0 && line[length - 1] != '\n';
        if (Timestamps && length != 0)
        {
            SYSTEMTIME now;
            GetLocalTime(&now);
            fprintf(file, "[%04u-%02u-%02u %02u:%02u:%02u.%03u] %s%s",
                    now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute,
                    now.wSecond, now.wMilliseconds, line, addNewline ? "\n" : "");
        }
        else if (addNewline && length + 1 < NEWLINE_BUFFER_BYTES)
            fprintf(file, "%s\n", line);
        else
            fwrite(line, 1, length, file);
        fflush(file);
    }

    LogEntry* s_ErrorLogListHead = nullptr;
    LogEntry* s_ErrorLogListTail = nullptr;
    void(__cdecl* s_PreviousFdump)(int, char const*, ...) = nullptr;
} // namespace

namespace ErrorHandler
{
    // Retail: 0x0630b320
    void* __cdecl NewLog(char const* name, int logID, int severityLimit, bool text, bool window,
                         bool timestamps, bool collapseRepeats)
    {
        LogEntry* e = new LogEntry;
        e->Next = nullptr;
        e->Enabled = true;
        e->Timestamps = timestamps;
        e->CollapseRepeats = collapseRepeats;
        e->Configure(name, logID, severityLimit, text, window);

        if (!e->Active)
        {
            delete e;
            return nullptr;
        }

        // Channels with "$Window" go to the end of the list, the others to the front.
        if (!e->Window)
        {
            e->Next = s_ErrorLogListHead;
            if (s_ErrorLogListTail != nullptr)
            {
                s_ErrorLogListHead = e;
                return e;
            }
        }
        else if (s_ErrorLogListTail != nullptr)
        {
            s_ErrorLogListTail->Next = e;
        }
        if (s_ErrorLogListTail == nullptr)
            s_ErrorLogListHead = e;
        s_ErrorLogListTail = e;
        return e;
    }

    // Retail: 0x0630b460
    void __cdecl LogEnable(int logID)
    {
        for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (logID == ALL_LOG_IDS || e->LogID == logID)
            {
                e->Enabled = true;
                LogEntryRefreshActive(e);
            }
        }
    }

    // Retail: 0x0630b4b0
    void __cdecl LogDisable(int logID)
    {
        for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (logID == ALL_LOG_IDS || e->LogID == logID)
            {
                e->FlushRepeats();
                e->Enabled = false;
                e->Active = false;
            }
        }
    }

    // Retail: 0x0630b4e0
    bool __cdecl IsLogEnabled(int logID)
    {
        for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (e->LogID == logID)
                return LogEntryRefreshActive(e);
        }
        return false;
    }

    // Retail: 0x0630b540
    void __cdecl LogComment(int logID, char const* format, ...)
    {
        char buffer[0x400];
        buffer[0] = '\0';

        for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (logID != ALL_LOG_IDS && e->LogID != logID)
                continue;
            if (!LogEntryRefreshActive(e))
                continue;

            if (buffer[0] == '\0')
            {
                va_list args;
                va_start(args, format);
                _vsnprintf(buffer, sizeof(buffer), format, args);
                va_end(args);
                buffer[sizeof(buffer) - 1] = '\0';
            }

            e->Write(buffer);
        }
    }

    // Retail: 0x0630b2a0
    void __cdecl Deactivate()
    {
        g_Fdump = s_PreviousFdump;
        s_PreviousFdump = nullptr;

        LogEntry* e = s_ErrorLogListHead;
        while (e != nullptr)
        {
            LogEntry* nextEntry = e->Next;
            delete e;
            e = nextEntry;
        }
        s_ErrorLogListHead = nullptr;
        s_ErrorLogListTail = nullptr;
    }

    // Helpers local to this file.
    namespace
    {
        // Retail: 0x0630abd0
        void __cdecl FdumpHook(int flags, char const* format, ...)
        {
            // The low four bits with their sign.
            int const severity = (int)((unsigned)flags << (32 - FDUMP_SEVERITY_BITS)) >>
                                 (32 - FDUMP_SEVERITY_BITS);
            unsigned const severityBits = (unsigned)severity;

            for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
            {
                if (!e->Active)
                    continue;
                if (e->LogID != ALL_LOG_IDS && (flags >> FDUMP_SEVERITY_BITS) != e->LogID)
                    continue;
                if (severityBits > (unsigned)e->SeverityLimit)
                    continue;

                char line[0x400];
                va_list args;
                va_start(args, format);
                int const length = _vsnprintf(line, sizeof(line), format, args);
                va_end(args);
                line[sizeof(line) - 1] = '\0';
                TrimLogSourcePath(line);

                if (e->Text && severityBits <= SEVERITY_LEVEL_WARNING)
                    _strupr(line);

                // Two cut messages can be equal in the part that is kept.
                bool const complete = length >= 0 && (size_t)length < sizeof(line);
                e->Write(line, complete ? flags : 0);
            }
        }

        void ReadErrorLogs(char const* iniPath)
        {
            INIReader reader;
            if (!reader.Open(iniPath, false) || !reader.ReadHeader())
                return;
            do
            {
                if (!reader.IsHeader("Error"))
                    continue;

                while (reader.ReadValue())
                {
                    if (!reader.IsValue("log"))
                        continue;

                    // The next GetValue call overwrites the text.
                    char name[0x80];
                    name[0] = '\0';
                    char const* nameSource = reader.GetValueString(0);
                    if (nameSource != nullptr)
                    {
                        size_t nameLen = strlen(nameSource);
                        if (nameLen >= sizeof(name))
                            nameLen = sizeof(name) - 1;
                        memcpy(name, nameSource, nameLen);
                        name[nameLen] = '\0';
                    }
                    int logID = ALL_LOG_IDS;
                    int severityLimit = DEFAULT_SEVERITY_LIMIT;
                    if (!reader.IsValueEmpty(1))
                        logID = (int)(long long)reader.GetValueFloat(1);
                    if (!reader.IsValueEmpty(2))
                        severityLimit = (int)(long long)reader.GetValueFloat(2);
                    NewLog(name, logID, severityLimit, false, false);
                }
            } while (reader.ReadHeader());
        }
    } // namespace

    // Retail: 0x0630ad30
    void __cdecl Activate(char const* iniPath,
                           int (__cdecl* assertHandler)(char const*, char const*, bool))
    {
        (void)assertHandler;
        s_PreviousFdump = g_Fdump;
        g_Fdump = &FdumpHook;

        ReadErrorLogs(iniPath);

    }

    // Retail: 0x0630b680
    void __cdecl LogLastError(char const* source, int line, SeverityLevel severity,
                                 char const* format, unsigned long errorCode)
    {
        char* msgBuf = nullptr;
        FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                            FORMAT_MESSAGE_IGNORE_INSERTS,
                        nullptr, errorCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                        (LPSTR)&msgBuf, 0, nullptr);

        int flags = (severity & FDUMP_SEVERITY_MASK) | FDUMP_GENERAL_CATEGORY;
        g_Fdump(flags, format, source, line, msgBuf);

        LocalFree(msgBuf);
    }
}
