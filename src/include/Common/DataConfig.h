// Reads the files of the [Data] section of freelancer.ini and frees their data again.
//
// The client passes a factory for its own part of the archetypes, the server passes null.
//
// Retail: Common.dll, namespace DataConfig.

#pragma once

#include "Exports.h"

namespace Archetype
{
    struct ICliObjFactory;
}

namespace DataConfig
{
    // Called with each value of the section. A result other than 0 ends the loading, and Startup
    // returns 1.
    struct CProgressCB  // retail: ProgressCB
    {
        virtual int OnProgress(const char* valueString) = 0;
    };

    // retail: startup
    COMMON_API int __cdecl Startup(const char* iniPath, Archetype::ICliObjFactory* factory,
                        CProgressCB* progress);
    COMMON_API void __cdecl Shutdown();  // retail: shutdown
}
