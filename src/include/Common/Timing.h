// The clock of the game.
//
// Retail: Common.dll, Common\CTiming.cpp.

#pragma once

#include "Exports.h"

#include <cstddef>

namespace Timing
{
    COMMON_API void __cdecl Init();  // retail: init
    COMMON_API long long __cdecl ReadTicks();  // retail: read_ticks
    COMMON_API double __cdecl Seconds(const long long& ticks);  // retail: seconds
    COMMON_API double __cdecl Read();  // retail: read
    COMMON_API void __cdecl UpdateGlobalTime(double dt);
    COMMON_API double __cdecl GetGlobalTime();

    // The clock rate of the CPU in MHz, measured at the first call.
    COMMON_API int __cdecl GetMachineSpeed();

    // Measures the time between Start and Stop in seconds.
    struct COMMON_API Delta
    {
    public:
        Delta();

        void Init();  // retail: init
        void Start();  // retail: start
        void Stop();  // retail: stop
        // The next interval starts at the last stop. Does nothing while the timer runs.
        void swap();
        double CalcDt();  // retail: calc_dt
        // The interval up to now. The next one starts here.
        double ReadDt();  // retail: read_dt

    private:
        void CaptureStart();
        void CaptureStop();
        // Uses the tick count when the performance counter differs from it by more than 50 ms.
        double CalculateDeltaSeconds();

        double m_Dt;                     // the last result
        long long m_StartTicks;
        long long m_StopTicks;
        unsigned long m_StartTickCount;   // in ms
        unsigned long m_StopTickCount;    // in ms
        bool m_Started;
        bool m_Stopped;
    };
}
