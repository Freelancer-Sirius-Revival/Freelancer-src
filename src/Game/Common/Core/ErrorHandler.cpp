// The ErrorHandler: the backend of the FDUMP logging hook, writing each message to named log
// channels (files, or the virtual "$Text" and "$Window" sinks).
//
// Activate installs the hook and creates channels from the ini file's [Error] entries;
// Deactivate restores the previous hook. The declarations are in ErrorHandler.h.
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
    // The LogID that matches every channel (LogEnable, LogDisable, LogComment, and a channel's
    // own LogID for FdumpHook).
    constexpr int ALL_LOG_IDS = -1;
    // The severity limit of a channel whose [Error] log line gives none.
    constexpr int DEFAULT_SEVERITY_LIMIT = 100;
    // An FDUMP flags word: the signed severity in the low four bits, the LogID above them, and
    // the "General" category bit LogLastError adds (DACOM/FdumpSeverity.h).
    constexpr int FDUMP_SEVERITY_BITS = 4;
    constexpr int FDUMP_SEVERITY_MASK = 0xf;
    constexpr int FDUMP_GENERAL_CATEGORY = 0x100000;
    // A line without a newline gets one only when it is shorter than this.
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

    // The log-channel node.
    struct LogEntry
    {
        LogEntry* Next;
        bool Enabled;
        bool Timestamps;
        // FdumpHook matches it against the flags' LogID unless ALL_LOG_IDS.
        int LogID;
        // FdumpHook drops a call whose severity nibble is above it (unsigned compare);
        // DEFAULT_SEVERITY_LIMIT by default, the exe passes 7.
        int SeverityLimit;
        // Cached Enabled && (Text || Window || LogFile open); the gate FdumpHook reads.
        bool Active;
        // "$Text" virtual sink; FdumpHook upper-cases the line for such a channel when
        // severity <= 2.
        bool Text;
        bool Window;      // "$Window" virtual sink
        ::File LogFile;       // the exported File class (File.h)

        // Default-reset a freshly allocated node.
        void ResetDefaults();

        // (re)configure the node's name/routing.
        void Configure(char const* name, int id, int limit, bool flagText, bool flagWindow);

        bool CollapseRepeats;
        LogMessage Recent[2] = {};
        unsigned Last = 0;
        unsigned RepeatLength = 0;  // 1 for a single message, 2 for a warning/trace pair
        unsigned Skipped = 0;

        void Write(char const* line, int flags = 0);
        bool IsRepeat(int flags, char const* line);
        void FlushRepeats();
        void WriteLine(char const* line);

        // Closes the file before the member File is destroyed.
        ~LogEntry();
    };

    // Retail: 0x0630b0d0
    void LogEntry::ResetDefaults()
    {
        LogID = ALL_LOG_IDS;
        SeverityLimit = DEFAULT_SEVERITY_LIMIT;
        Active = false;
        Text = false;
        Window = false;
        Enabled = true;
    }

    // name[0]=='$' selects a virtual sink (DACOM stricmp) instead of opening a
    // real file ("wb"). Decomp-only: the copy of name stops at the 0x80-byte buffer, which the
    // original's loop overran.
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
            else
            {
                if (LogFile.IsOpen())
                    LogFile.Close();
                if (name[0] != '\0')
                {
                    LogFile.Close();
                    LogFile.SetName(name);
                    LogFile.SetHandle(fopen(LogFile.GetName(), "wb"));
                    if (LogFile.IsOpen())
                        LogFile.GetInfo();
                }
            }
        }
        Active = Enabled && (Text || Window || LogFile.IsOpen());
    }

    // The node itself is freed by operator delete after the destructor.
    // Retail: 0x0630b220
    LogEntry::~LogEntry()
    {
        FlushRepeats();
        LogFile.Close();
    }

    // Recomputes and returns a node's cached "effectively active" flag.
    bool LogEntryRefreshActive(LogEntry* e)
    {
        e->Active = e->Enabled && (e->Text || e->Window || e->LogFile.IsOpen());
        return e->Active;
    }

    // A warning and its caller's trace can alternate for many frames. Match the whole
    // pair in order, even when both messages have the same text but different flags.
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
            // A final unpaired warning belongs after the last complete pair.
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

        // Hold the stream lock across the comparison and output. Worker threads can
        // report errors while the main thread is writing to the same channel.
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
    // FdumpHook counts warnings and errors; Activate zeroes both. Nothing reads them back.
    int s_FdumpWarningCount = 0;
    int s_FdumpErrorCount = 0;

    // The default assert handler: s_ErrorAssertHandler is statically initialised to it and
    // Activate() leaves it installed when given a null handler.
    // Retail: 0x0630ab90
    int __cdecl AssertHandlerDefault(char const* text, char const* caption, bool ignoreIcon)
    {
        UINT style = ignoreIcon ? MB_ABORTRETRYIGNORE : (MB_ICONHAND | MB_ABORTRETRYIGNORE);
        return MessageBoxA(nullptr, text, caption, style);
    }

    int(__cdecl* s_ErrorAssertHandler)(char const*, char const*, bool) =
        &AssertHandlerDefault;
} // namespace

namespace ErrorHandler
{
    // Returns a list-owned channel, or null if no output is active.
    // Retail: 0x0630b320
    void* __cdecl NewLog(char const* name, int logID, int severityLimit, bool text, bool window,
                         bool timestamps, bool collapseRepeats)
    {
        // operator new throws on failure, so there is no null branch.
        LogEntry* e = new LogEntry;
        e->Next = nullptr;
        e->ResetDefaults();
        e->Timestamps = timestamps;
        e->CollapseRepeats = collapseRepeats;
        e->Configure(name, logID, severityLimit, text, window);

        if (!LogEntryRefreshActive(e))
        {
            delete e;
            return nullptr;
        }

        // The asymmetric insert: non-$Window channels are pushed to the front
        // of the list; $Window channels are appended at the back. First-ever node becomes
        // both head and tail either way.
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

    // ALL_LOG_IDS enables every channel.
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

    // ALL_LOG_IDS disables every channel without closing any files.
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
        // No ALL_LOG_IDS wildcard here, unlike LogEnable/LogDisable.
        for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (e->LogID == logID)
                return LogEntryRefreshActive(e);
        }
        return false;
    }

    // Formats only while buffer[0] is still 0 (an empty result is re-formatted for the next
    // node) and writes only to nodes with a FILE*.
    // Decomp-only: formats into 0x400 bytes, truncated, identical for lines shorter than 0x100.
    // The original's unbounded vsprintf into 0x100 bytes overran the buffer.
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

    // Disables the LogID 0x52 nodes before freeing every node.
    // Retail: 0x0630b2a0
    void __cdecl Deactivate()
    {
        g_Fdump = s_PreviousFdump;
        s_PreviousFdump = nullptr;

        for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
        {
            if (e->LogID == 0x52)
            {
                e->Enabled = false;
                e->Active = false;
            }
        }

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
        // Installed as FDUMP by Activate. The FDUMP pointer type (DACOM.h) returns void.
        // Retail: 0x0630abd0
        void __cdecl FdumpHook(int flags, char const* format, ...)
        {
            // Severity is the signed low nibble of flags.
            int const severity = (int)((unsigned)flags << (32 - FDUMP_SEVERITY_BITS)) >>
                                 (32 - FDUMP_SEVERITY_BITS);
            unsigned const severityBits = (unsigned)severity;
            if (severityBits <= SEVERITY_LEVEL_WARNING)
            {
                if (severity == SEVERITY_LEVEL_WARNING)
                    ++s_FdumpWarningCount;
                if (severity == SEVERITY_LEVEL_ERROR)
                    ++s_FdumpErrorCount;
            }

            for (LogEntry* e = s_ErrorLogListHead; e != nullptr; e = e->Next)
            {
                // The LogID route (unless ALL_LOG_IDS) and the unsigned severity limit.
                if (!e->Active)
                    continue;
                if (e->LogID != ALL_LOG_IDS && (flags >> FDUMP_SEVERITY_BITS) != e->LogID)
                    continue;
                if (severityBits > (unsigned)e->SeverityLimit)
                    continue;

                // Formatted per node into 0x400 bytes. Decomp-only: the text is truncated at the
                // buffer (docs/deviations.md, "All modules: guards against faults the original
                // also has").
                char line[0x400];
                va_list args;
                va_start(args, format);
                int const length = _vsnprintf(line, sizeof(line), format, args);
                va_end(args);
                line[sizeof(line) - 1] = '\0';
                TrimLogSourcePath(line);

                if (e->Text && severityBits <= SEVERITY_LEVEL_WARNING)
                    _strupr(line);

                // Different messages can share the same truncated prefix.
                bool const complete = length >= 0 && (size_t)length < sizeof(line);
                e->Write(line, complete ? flags : 0);
            }
        }

        // The [Error] log lines of iniPath, one log per line.
        void ReadErrorLogs(char const* iniPath)
        {
            INIReader reader;
            if (!reader.Open(iniPath, false) || !reader.ReadHeader())
                return;
            do
            {
                if (!reader.IsHeader("Error") || !reader.ReadValue())
                    continue;

                do
                {
                    if (!reader.IsValue("log"))
                        continue;

                    // GetValueString(0) returns a shared static buffer that the GetValueFloat
                    // calls below overwrite, so the name is copied into a local 128-byte buffer
                    // first.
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
                    // The node is built by NewLog.
                    int logID = ALL_LOG_IDS;
                    int severityLimit = DEFAULT_SEVERITY_LIMIT;
                    if (!reader.IsValueEmpty(1))
                        logID = (int)(long long)reader.GetValueFloat(1);
                    if (!reader.IsValueEmpty(2))
                        severityLimit = (int)(long long)reader.GetValueFloat(2);
                    NewLog(name, logID, severityLimit, false, false);
                } while (reader.ReadValue());
            } while (reader.ReadHeader());
        }
    } // namespace

    // Installs the hook before opening the log files listed in [Error].
    // Retail: 0x0630ad30
    void __cdecl Activate(char const* iniPath,
                           int (__cdecl* assertHandler)(char const*, char const*, bool))
    {
        s_PreviousFdump = g_Fdump;
        g_Fdump = &FdumpHook;
        if (assertHandler != nullptr)
            s_ErrorAssertHandler = assertHandler;
        s_FdumpWarningCount = 0;
        s_FdumpErrorCount = 0;

        ReadErrorLogs(iniPath);
    }

    // format is the caller's; source / line / msgBuf are its substitutions.
    // Retail: 0x0630b680
    void __cdecl LogLastError(char const* source, int line, SeverityLevel severity,
                                 char* format, unsigned long errorCode)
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
