// The log of the game: named channels that receive the lines of FDUMP and LogComment.
//
// A channel writes to a file, or to the text or window output with the names "$Text" and "$Window".
//
// Retail: Common.dll, namespace ErrorHandler.

#pragma once

#include "Exports.h"

// The low four bits of the FDUMP flags. The names are the decomp's.
enum SeverityLevel
{
    SEVERITY_LEVEL_ERROR = 1,
    SEVERITY_LEVEL_WARNING = 2
};

// A channel with this id receives every FDUMP line.
constexpr int ALL_LOG_IDS = -1;

namespace ErrorHandler
{
    // FDUMP lines go to the channels whose id is flags >> 4 or ALL_LOG_IDS and whose severityLimit
    // is at least the severity. The section [Error] of iniPath can add channels with "log =
    // <name>". assertHandler is not used.
    // retail: activate
    COMMON_API void __cdecl Activate(const char* iniPath,
                                      int (__cdecl* assertHandler)(const char*, const char*, bool));
    COMMON_API void __cdecl Deactivate();  // retail: deactivate

    // Lines with a severity above severityLimit are left out. Returns null when the channel has no
    // output. Channels are freed only by Deactivate.
    // retail: new_log
    COMMON_API void* __cdecl NewLog(const char* name, int logID, int severityLimit,
                                      bool text, bool window, bool timestamps = false,
                                      bool collapseRepeats = false);

    // ALL_LOG_IDS stands for all channels.
    COMMON_API void __cdecl LogEnable(int logID);  // retail: log_enable
    COMMON_API void __cdecl LogDisable(int logID);  // retail: log_disable
    // Here ALL_LOG_IDS stands only for a channel with that id.
    COMMON_API bool __cdecl IsLogEnabled(int logID);  // retail: is_log_enabled
    COMMON_API void __cdecl LogComment(int logID, const char* format, ...);  // retail: log_comment

    // Logs the Windows message for errorCode. format receives source, line and the message.
    // retail: log_last_error
    COMMON_API void __cdecl LogLastError(const char* source, int line, SeverityLevel severity,
                                            const char* format, unsigned long errorCode);
}
