// The list server's log. Console output goes through WriteConsoleW so that names in any script
// show as they are; when the output is redirected the UTF-8 bytes are written unchanged.
//
// Decomp-only: the original game has no list server program.

#include "Log.h"

#include "Text.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

// Helpers local to this file.
namespace
{
    const size_t MAX_EARLY_LINES = 64;
    // Appended to an event line that is cut.
    const char CUT_MARK[] = "...";

    CRITICAL_SECTION s_LogLock;
    bool s_LogLockReady = false;

    // Guarded by s_LogLock.
    HANDLE s_LogFile = INVALID_HANDLE_VALUE;
    std::string s_LogPath;
    unsigned long long s_LogMaxBytes = 0;
    unsigned long long s_LogBytes = 0;          // size of the current file
    bool s_LogOpened = false;
    std::vector<std::string> s_EarlyLines;      // lines written before OpenLog
    DWORD s_EventSecondStart = 0;
    unsigned long s_EventLines = 0;             // event lines written in the current second
    unsigned long s_EventsLeftOut = 0;          // event lines left out in the current second

    void EnsureLock()
    {
        // The first line is written by the main thread before any other thread exists.
        if (!s_LogLockReady)
        {
            InitializeCriticalSection(&s_LogLock);
            s_LogLockReady = true;
        }
    }

    void WriteConsoleLine(const std::string& line)
    {
        const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        DWORD written = 0;
        if (GetConsoleMode(output, &mode))
        {
            const int count = MultiByteToWideChar(CP_UTF8, 0, line.data(), (int)line.size(), nullptr, 0);
            std::wstring wide(count > 0 ? count : 0, L'\0');
            if (count > 0)
                MultiByteToWideChar(CP_UTF8, 0, line.data(), (int)line.size(), &wide[0], count);
            WriteConsoleW(output, wide.data(), (DWORD)wide.size(), &written, nullptr);
        }
        else
        {
            WriteFile(output, line.data(), (DWORD)line.size(), &written, nullptr);
        }
    }

    // The file renamed to <file>.old and a new one started. When the rename fails the file is
    // emptied instead, so that the log never takes more than two files of the limit.
    void RotateFile()
    {
        CloseHandle(s_LogFile);
        const std::string old = s_LogPath + ".old";
        MoveFileExA(s_LogPath.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
        s_LogFile = CreateFileA(s_LogPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
        s_LogBytes = 0;
    }

    void WriteFileLine(const std::string& line)
    {
        if (s_LogFile == INVALID_HANDLE_VALUE)
            return;
        if (s_LogMaxBytes != 0 && s_LogBytes + line.size() > s_LogMaxBytes)
            RotateFile();
        if (s_LogFile == INVALID_HANDLE_VALUE)
            return;
        DWORD written = 0;
        WriteFile(s_LogFile, line.data(), (DWORD)line.size(), &written, nullptr);
        s_LogBytes += written;
    }

    // Writes text with the time stamp; the caller holds s_LogLock.
    void WriteStamped(const char* text)
    {
        SYSTEMTIME time;
        GetLocalTime(&time);
        char stamp[32];
        _snprintf_s(stamp, _TRUNCATE, "%04u-%02u-%02u %02u:%02u:%02u ", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
                    time.wSecond);
        const std::string line = std::string(stamp) + text + "\r\n";
        WriteConsoleLine(line);
        if (s_LogFile != INVALID_HANDLE_VALUE)
            WriteFileLine(line);
        else if (!s_LogOpened && s_EarlyLines.size() < MAX_EARLY_LINES)
            s_EarlyLines.push_back(line);
    }

    // Ends the budget's second when it is over, with one line for the event lines left out; the
    // caller holds s_LogLock.
    void EndEventSecond(DWORD now, bool force)
    {
        if (!force && now - s_EventSecondStart < 1000)
            return;
        if (s_EventsLeftOut != 0)
        {
            char text[128];
            _snprintf_s(text, _TRUNCATE, "%lu event lines left out (budget %lu a second)", s_EventsLeftOut, EVENT_LINES_PER_SECOND);
            WriteStamped(text);
        }
        s_EventSecondStart = now;
        s_EventLines = 0;
        s_EventsLeftOut = 0;
    }

    // text cut to maxBytes on a UTF-8 character boundary, "..." appended when cut.
    void CutText(char* text, size_t maxBytes)
    {
        if (strlen(text) <= maxBytes)
            return;
        size_t length = maxBytes - (sizeof(CUT_MARK) - 1);
        while (length > 0 && ((unsigned char)text[length] & UTF8_CONTINUATION_MASK) == UTF8_CONTINUATION_BITS)
            --length;
        strcpy_s(text + length, sizeof(CUT_MARK), CUT_MARK);
    }
} // namespace

// Replay the early lines to the file only. They already went to the console.
bool OpenLog(const char* path, unsigned long long maxBytes)
{
    EnsureLock();
    EnterCriticalSection(&s_LogLock);
    s_LogOpened = true;
    bool result = true;
    if (path != nullptr && path[0] != 0)
    {
        s_LogPath = path;
        s_LogMaxBytes = maxBytes;
        s_LogFile = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (s_LogFile == INVALID_HANDLE_VALUE)
        {
            result = false;
        }
        else
        {
            LARGE_INTEGER size = {};
            GetFileSizeEx(s_LogFile, &size);
            s_LogBytes = (unsigned long long)size.QuadPart;
            for (const std::string& line : s_EarlyLines)
                WriteFileLine(line);
        }
    }
    s_EarlyLines.clear();
    LeaveCriticalSection(&s_LogLock);
    return result;
}

void CloseLog()
{
    EnsureLock();
    EnterCriticalSection(&s_LogLock);
    EndEventSecond(GetTickCount(), true);
    if (s_LogFile != INVALID_HANDLE_VALUE)
        CloseHandle(s_LogFile);
    s_LogFile = INVALID_HANDLE_VALUE;
    LeaveCriticalSection(&s_LogLock);
}

void LogLine(const char* format, ...)
{
    char text[1536];
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(text, _TRUNCATE, format, arguments);
    va_end(arguments);
    EnsureLock();
    EnterCriticalSection(&s_LogLock);
    WriteStamped(text);
    LeaveCriticalSection(&s_LogLock);
}

void LogEvent(const char* format, ...)
{
    char text[1536];
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(text, _TRUNCATE, format, arguments);
    va_end(arguments);
    CutText(text, MAX_EVENT_LINE_BYTES);
    EnsureLock();
    EnterCriticalSection(&s_LogLock);
    EndEventSecond(GetTickCount(), false);
    if (s_EventLines < EVENT_LINES_PER_SECOND)
    {
        ++s_EventLines;
        WriteStamped(text);
    }
    else
    {
        ++s_EventsLeftOut;
    }
    LeaveCriticalSection(&s_LogLock);
}

// Summarise omitted events when the second ends. This does no file flush.
void FlushLog()
{
    EnsureLock();
    EnterCriticalSection(&s_LogLock);
    EndEventSecond(GetTickCount(), false);
    LeaveCriticalSection(&s_LogLock);
}
