// Timing: a performance-counter clock, the global game time, the Delta frame timer and the
// measured CPU speed.
//
// Delta takes QueryPerformanceCounter readings and falls back to GetTickCount when the two
// disagree by more than 50 ms. The declarations are in Timing.h.
//
// Retail: Common.dll, Common\CTiming.cpp.

#include "Common/Timing.h"
#include "DACOM/DACOM.h"

#include <cmath>
#include <cstddef>
#include <intrin.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // Delta::GetDt takes the GetTickCount time when the QPC time disagrees by more than this
    // many milliseconds.
    const int QPC_TICK_DISAGREEMENT_MS = 50;

    // TestClockSpeed: the rounds it tries, the Sleep each sample spans, the deviation from the
    // mean at which the samples agree, and the result after every round failed.
    const int CLOCK_TEST_ROUNDS = 25;
    const int CLOCK_SAMPLE_SLEEP_MS = 20;
    const double CLOCK_SAMPLE_TOLERANCE = 0.001;
    const double FALLBACK_CLOCK_HZ = 1000000.0 * 750.0;
} // namespace

// Helpers local to this file.
namespace
{
    double s_TimingFrequency = 0.0;
    double s_TimingPeriod = 0.0;
    double s_TimingGlobal = 0.0;

    // The cached GetMachineSpeed() result in whole MHz; negative = not measured.
    int s_MachineSpeedMhz = -1;

    long long ReadPerformanceCounterOrZero()
    {
        LARGE_INTEGER counter;
        if (!QueryPerformanceCounter(&counter))
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
                  "QueryPerformanceCounter returned false");
            return 0;
        }
        return counter.QuadPart;
    }
} // namespace

void Timing::Delta::CaptureStart()
{
    Timing::Init();
    m_StartTicks = ReadPerformanceCounterOrZero();
    m_StartTickCount = GetTickCount();
    m_Started = true;
    m_Stopped = false;
}

void Timing::Delta::CaptureStop()
{
    Timing::Init();
    m_StopTicks = ReadPerformanceCounterOrZero();
    m_StopTickCount = GetTickCount();
    m_Stopped = true;
}

// Returns zero for an incomplete interval. The tick count checks the performance counter.
double Timing::Delta::CalculateDeltaSeconds()
{
    if (!m_Started || !m_Stopped)
    {
        m_Dt = 0.0;
        return m_Dt;
    }

    const long long qpcDelta = m_StopTicks - m_StartTicks;
    m_Dt = (double)qpcDelta * s_TimingPeriod;

    // _ftol keeps the low 32 bits; the difference and its abs wrap in 32 bits and the test
    // is signed. More than QPC_TICK_DISAGREEMENT_MS of disagreement between QPC and
    // GetTickCount falls back to the tick count (unsigned) * 0.001.
    const unsigned long ftolNegMs = (unsigned long)(long long)(m_Dt * -1000.0);
    const unsigned long tickDelta = m_StopTickCount - m_StartTickCount;
    int absDiff = (int)(0UL - ftolNegMs - tickDelta);
    if (absDiff < 0)
        absDiff = (int)(0UL - (unsigned long)absDiff);
    if (absDiff > QPC_TICK_DISAGREEMENT_MS)
        m_Dt = (double)tickDelta * 0.001;

    return m_Dt;
}

// Helpers local to this file.
namespace
{
    // Each round takes six RDTSC deltas across a CLOCK_SAMPLE_SLEEP_MS Sleep (a sample that
    // goes backward is retaken), drops the smallest and largest, and converges when the rest
    // deviate from their mean by under CLOCK_SAMPLE_TOLERANCE: Hz = mean * samples per second.
    // After CLOCK_TEST_ROUNDS failed rounds it warns and returns FALLBACK_CLOCK_HZ. The RDTSC
    // readings are compared signed.
    // Retail: 0x06307ff0
    double TestClockSpeed()
    {
        int const SAMPLE_COUNT = 6;
        for (int round = 0; round < CLOCK_TEST_ROUNDS; ++round)
        {
            double samples[SAMPLE_COUNT];
            for (int i = 0; i < SAMPLE_COUNT; ++i)
            {
                long long start, end;
                do
                {
                    start = (long long)__rdtsc();
                    Sleep(CLOCK_SAMPLE_SLEEP_MS);
                    end = (long long)__rdtsc();
                } while (end < start);
                samples[i] = (double)(end - start);
            }

            int count = SAMPLE_COUNT;
            {
                int minIdx = 0;
                for (int i = 1; i < count; ++i)
                    if (samples[i] < samples[minIdx])
                        minIdx = i;
                for (int i = minIdx; i < count - 1; ++i)
                    samples[i] = samples[i + 1];
                --count;
            }
            {
                int maxIdx = 0;
                for (int i = 1; i < count; ++i)
                    if (samples[i] > samples[maxIdx])
                        maxIdx = i;
                for (int i = maxIdx; i < count - 1; ++i)
                    samples[i] = samples[i + 1];
                --count;
            }

            double mean = 0.0;
            for (int i = 0; i < count; ++i)
                mean += samples[i];
            mean /= count;

            double maxDev = 0.0;
            for (int i = 0; i < count; ++i)
            {
                const double dev = std::fabs(samples[i] - mean);
                if (dev > maxDev)
                    maxDev = dev;
            }

            if (maxDev / mean < CLOCK_SAMPLE_TOLERANCE)
                return mean * (1000.0 / CLOCK_SAMPLE_SLEEP_MS);
        }

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
              "TestClockSpeed - failed!");
        return FALLBACK_CLOCK_HZ;

    }
} // namespace

namespace Timing
{
    // Caches seconds per tick. Failure still divides by zero and allows the next call to retry.
    void __cdecl Init()
    {
        if (s_TimingFrequency != 0.0)
            return;

        LARGE_INTEGER freq;
        if (!QueryPerformanceFrequency(&freq))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: QueryPerformanceFrequence failed. GetLastError returned %u",
                  __FILE__, __LINE__, GetLastError());
            s_TimingFrequency = 0.0;
            s_TimingPeriod = 1.0 / s_TimingFrequency;
            return;
        }

        // The signed 64-bit count.
        s_TimingFrequency = (double)freq.QuadPart;
        s_TimingPeriod = 1.0 / s_TimingFrequency;
    }

    long long __cdecl ReadTicks()
    {
        Init();
        return ReadPerformanceCounterOrZero();
    }

    double __cdecl Seconds(const long long& ticks)
    {
        return (double)ticks * s_TimingPeriod;
    }

    double __cdecl Read()
    {
        Init();
        const long long ticks = ReadPerformanceCounterOrZero();
        return (double)ticks * s_TimingPeriod;
    }

    void __cdecl UpdateGlobalTime(double dt)
    {
        s_TimingGlobal += dt;
    }

    double __cdecl GetGlobalTime()
    {
        return s_TimingGlobal;
    }

    // Whole MHz via tenths; both _ftol conversions keep the low 32 bits.
    // Retail: 0x06307f20
    int __cdecl GetMachineSpeed()
    {
        if (s_MachineSpeedMhz < 0)
        {
            int const tenthsMhz = (int)(long long)(TestClockSpeed() / 1000000.0 * 10.0);
            s_MachineSpeedMhz = (int)(long long)((double)tenthsMhz * 0.1);
        }
        return s_MachineSpeedMhz;
    }

    // Retail: 0x063084f0
    Delta::Delta()
    {
        m_Dt = 0.0;
        m_StartTicks = 0;
        m_StopTicks = 0;
        m_StartTickCount = 0;
        m_StopTickCount = 0;
        m_Started = false;
        m_Stopped = false;
    }

    // Retail: 0x06308520
    void Delta::Init()
    {
        if (m_Started)
            return;
        CaptureStart();
    }

    // Retail: 0x06308620
    void Delta::Start()
    {
        CaptureStart();
    }

    // Stopping a timer that never started takes both readings here.
    // Retail: 0x06308720
    void Delta::Stop()
    {
        if (!m_Started)
            CaptureStart();
        CaptureStop();
    }

    // Uses the last stop as the start of the next interval.
    // Retail: 0x06308900
    void Delta::swap()
    {
        if (!m_Stopped)
            return;
        m_StartTicks = m_StopTicks;
        m_StartTickCount = m_StopTickCount;
        m_Started = true;
        m_Stopped = false;
    }

    // Retail: 0x06308930
    double Delta::CalcDt()
    {
        return CalculateDeltaSeconds();
    }

    // Start, Stop, CalcDt and swap in one call.
    // Retail: 0x063089d0
    double Delta::ReadDt()
    {
        if (!m_Started)
            Start();
        Stop();
        const double elapsed = CalcDt();
        swap();
        return elapsed;
    }
}
