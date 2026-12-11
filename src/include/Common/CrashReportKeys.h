// The [Crash] key of decomp_extended.ini: whether the crash handlers of freelancer.exe
// (Client/Core/Main.cpp) and FLServer.exe (FLServer/CrashReport.cpp) run dxdiag.exe for the crash
// report. Every module that includes this header holds its own copy of the variable and
// registers it once; each process reads its own file.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Common/DecompExtended.h"

namespace CrashReport
{
    // AppendDxDiagReport runs dxdiag.exe, waits up to 60 seconds for it and adds its report to
    // the files Dr. Watson attaches.
    inline bool g_RunDxDiag = true;

    inline const DecompExtended::CKey KEYS[] = {
        DecompExtended::Bool("Crash", "run_dxdiag", &g_RunDxDiag, true, DecompExtended::SIDE_BOTH,
                           "After a crash, the game and the server run dxdiag.exe (up to 60 "
                           "seconds) and add its report to the crash report."),
    };

    inline DecompExtended::CRegistration s_KeysRegistration(KEYS);
} // namespace CrashReport
