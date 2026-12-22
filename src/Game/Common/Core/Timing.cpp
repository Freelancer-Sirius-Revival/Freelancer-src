// The clock of the game. See Timing.h.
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
    const int QPC_TICK_DISAGREEMENT_MS = 50;

    // For TestClockSpeed.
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

    // In MHz, negative before the measurement.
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

// Returns 0 without a start and a stop.
double Timing::Delta::CalculateDeltaSeconds()
{
    if (!m_Started || !m_Stopped)
    {
        m_Dt = 0.0;
        return m_Dt;
    }

    const long long qpcDelta = m_StopTicks - m_StartTicks;
    m_Dt = (double)qpcDelta * s_TimingPeriod;

    // The performance counter can be wrong. The tick count is used when the two differ too much.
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
    // Hz. A round takes six samples and leaves out the smallest and the largest. It counts when the
    // others differ little from their mean.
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
    // A failure is tried again at the next call.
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
            s_TimingPeriod = 1.0 / s_TimingFrequency;
            return;
        }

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

    // Retail: 0x06308720
    void Delta::Stop()
    {
        if (!m_Started)
            CaptureStart();
        CaptureStop();
    }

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
