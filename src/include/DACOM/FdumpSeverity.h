// The severity that FDUMP takes as its first argument. The low word is the severity, 0x100000 the
// "General" category that the whole game uses. The names are the decomp's.
//
// Retail: dacom.dll, FDUMP.

#pragma once

#include <stdarg.h>
#include <stdio.h>

enum FdumpSeverity : int
{
    FDUMP_FATAL   = 0x100000,
    FDUMP_ERROR   = 0x100001,
    FDUMP_WARNING = 0x100002,
    FDUMP_NOTICE  = 0x100003,
    FDUMP_TRACE1  = 0x100004,
};

// The FDUMP format of a severity: file, line and message.
inline const char* FdumpFormat(int severity)
{
    switch (severity)
    {
    case FDUMP_FATAL:
        return "%s(%d) : FATAL:General:%s";
    case FDUMP_ERROR:
        return "%s(%d) : ERROR:General:%s";
    case FDUMP_WARNING:
        return "%s(%d) : WARNING:General:%s";
    case FDUMP_TRACE1:
        return "%s(%d) : TRACE_1:General:%s";
    default:
        return "%s(%d) : NOTICE:General:%s";
    }
}

constexpr unsigned int FDUMP_TEXT_SIZE = 0x2000;

// Formats a message for FDUMP. buffer must hold FDUMP_TEXT_SIZE bytes; a text that fills it has no
// terminator.
inline char* FormatFdumpText(char* buffer, const char* format, ...)
{
    va_list args;
    va_start(args, format);
    _vsnprintf(buffer, FDUMP_TEXT_SIZE, format, args);
    va_end(args);
    return buffer;
}
