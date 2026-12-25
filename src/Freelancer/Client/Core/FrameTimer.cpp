// The frame timer of the client.
//
// Retail: freelancer.exe, the frame timer.

#include "FrameTimer.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Timing.h"
#include "DALib/Net.h"
#include "Common/Audio/ClientSoundArch.h"

#include <windows.h>

namespace
{
    constexpr DWORD FRAME_CAP_SLEEP_MILLISECONDS = 1;
    constexpr UINT FRAME_CAP_TIMER_RESOLUTION_MILLISECONDS = 1;

    // After this time without a DirectPlay message the network counts as stalled.
    constexpr unsigned long NETWORK_STALL_MILLISECONDS = 1000;
} // namespace

namespace
{
    Timing::Delta s_FrameDelta;

    double s_ElapsedTime = 0.0;   // also runs during a pause
    double s_FrameDtCapped = 0.0; // at most 1 / MIN_FPS
    double s_FrameDtRaw = 0.0;
    double s_AvgFrameTime = 0.0;  // in seconds, over the last window
    // The first tick closes a window.
    double s_FpsWindow = 10.0;
    unsigned s_FrameCount = 0;
    unsigned s_FpsWindowFrames = 0;
    unsigned long s_LastTickMs = timeGetTime();
    bool s_NetworkStalled = false;
    int s_PauseDepth = 0;
    int s_ServerTickPauseDepth = 0;
    double s_AccumulatedClientTime = 0.0; // stands still during a pause

    float s_FpsCap = 200.0f;
    // A longer frame counts as one second.
    const float MIN_FPS = 1.0f;
    const double FPS_WINDOW_SECONDS = 2.0;

    bool s_FrameCapSleep = false;
    // Without the higher timer resolution Sleep(1) lasts up to 15.6 ms.
    bool s_TimerResolutionRaised = false;

    const DecompExtended::Key FRAME_TIMER_KEYS[] = {
        DecompExtended::Bool("Graphics", "frame_cap_sleep", &s_FrameCapSleep, false,
                           DecompExtended::SIDE_CLIENT,
                           "While the frame-rate cap holds the next frame back, the game sleeps 1 "
                           "ms between its checks of the time; the original sleeps too. false "
                           "checks without sleeping, which keeps one processor core fully busy."),
    };

    DecompExtended::Registration s_FrameTimerKeysRegistration(FRAME_TIMER_KEYS);

    // Runs during a pause too.
    // Retail: 0x0042d770
    void TickFrameTimer()
    {
        const double minFrameSeconds = 1.0 / s_FpsCap;
        double dt = 0.0;
        while (true)
        {
            s_FrameDelta.Stop();
            dt = s_FrameDelta.CalcDt();
            if (dt >= minFrameSeconds)
                break;
            if (!s_FrameCapSleep)
                continue;
            if (!s_TimerResolutionRaised)
            {
                timeBeginPeriod(FRAME_CAP_TIMER_RESOLUTION_MILLISECONDS);
                s_TimerResolutionRaised = true;
            }
            Sleep(FRAME_CAP_SLEEP_MILLISECONDS);
        }
        s_FrameDelta.swap();

        s_FrameDtRaw = dt;

        const double maxFrameSeconds = 1.0 / MIN_FPS;
        s_FrameDtCapped = (dt < maxFrameSeconds) ? dt : maxFrameSeconds;

        s_ElapsedTime += s_FrameDtCapped;
        s_FrameCount += 1;
        s_FpsWindowFrames += 1;
        s_FpsWindow += s_FrameDtCapped;
        if (s_FpsWindow > FPS_WINDOW_SECONDS)
        {
            s_AvgFrameTime = s_FpsWindow / s_FpsWindowFrames;
            s_FpsWindowFrames = 0;
            s_FpsWindow = 0.0;
        }

        s_LastTickMs = timeGetTime();
        s_NetworkStalled = false;
        if (!SinglePlayer())
        {
            if (s_LastTickMs - CDPClient::GetLastMsgTimestamp() > NETWORK_STALL_MILLISECONDS)
                s_NetworkStalled = true;
        }
    }
} // namespace

void TickClientFrameTimer()
{
    TickFrameTimer();
}

// Retail: 0x005b2360
void UpdateClientTiming()
{
    TickFrameTimer();
    if (SinglePlayer())
        s_AccumulatedClientTime += GetClientFrameTimeCapped();
    else
        s_AccumulatedClientTime += GetClientFrameTimeRaw();
}

void SeedClientAccumulatedTime(double seconds)
{
    s_AccumulatedClientTime = seconds;
}

// Retail: 0x0042d680
double GetClientFrameTimeCapped()
{
    if (s_PauseDepth != 0)
        return 0.0;
    return s_FrameDtCapped;
}

// Retail: 0x0042d6a0
double GetClientFrameTimeRaw()
{
    if (s_PauseDepth != 0)
        return 0.0;
    return s_FrameDtRaw;
}

// Retail: 0x0042d660
double GetClientElapsedTime()
{
    return s_ElapsedTime;
}

// Retail: 0x0042d6e0
unsigned GetClientFrameCount()
{
    return s_FrameCount;
}

// Retail: 0x0042d670
unsigned long GetClientFrameTimestampMs()
{
    return s_LastTickMs;
}

// Retail: 0x0042d6c0
void PushClientTimingPause()
{
    s_PauseDepth += 1;
}

// Retail: 0x0042d6d0
void PopClientTimingPause()
{
    s_PauseDepth -= 1;
}

// Pauses nest: only the first one stops the sounds, and only the last one starts them again.
// Retail: 0x0042d6f0
void SetClientServerTickPause(bool pause)
{
    if (pause)
    {
        if (s_ServerTickPauseDepth == 0 && SinglePlayer())
            PauseAllClientSounds();
        s_ServerTickPauseDepth += 1;
        return;
    }

    s_ServerTickPauseDepth -= 1;
    if (s_ServerTickPauseDepth != 0)
        return;
    if (SinglePlayer())
        ResumePausedClientSounds();
}

// Retail: 0x0042d730
bool IsClientServerTickPaused()
{
    return s_ServerTickPauseDepth > 0;
}

// Retail: 0x0042d740
bool ShouldSkipLocalServerTick()
{
    if (!SinglePlayer())
        return false;
    return s_ServerTickPauseDepth > 0;
}

void SetClientFpsCap(float fps)
{
    s_FpsCap = fps;
}
