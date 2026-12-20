// The client frame timer: per-frame delta with the capped and raw times, accumulated and
// elapsed time, the frame counter and the frame-rate window, the timing pause that the
// single-player server tick shares, and the optional frame-rate cap.
//
// The accessors are declared in Core/FrameTimer.h.
//
// Retail: freelancer.exe, the frame timer.

#include "FrameTimer.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Timing.h"
#include "DALib/Net.h"
#include "Common/Audio/ClientSoundArch.h"

#include <windows.h>

// Constants local to this file.
namespace
{
    // The frame cap's sleep between two checks of the time, and the system timer resolution it
    // raises for it.
    constexpr DWORD FRAME_CAP_SLEEP_MILLISECONDS = 1;
    constexpr UINT FRAME_CAP_TIMER_RESOLUTION_MILLISECONDS = 1;

    // In multiplayer the network counts as stalled when no DirectPlay message has arrived for
    // longer than this.
    constexpr unsigned long NETWORK_STALL_MILLISECONDS = 1000;
} // namespace

// Helpers local to this file.
namespace
{
    // The frame-timer state. TickFrameTimer is the tick, UpdateClientTiming the main-loop
    // wrapper.
    Timing::Delta s_FrameDelta;

    double s_ElapsedTime = 0.0;   // sum of capped dt, never pause-gated
    double s_FrameDtCapped = 0.0; // dt clamped to 1 / MIN_FPS
    double s_FrameDtRaw = 0.0;    // dt as measured
    double s_AvgFrameTime = 0.0;  // seconds/frame over the last window
    // Seconds accumulated in the window. It starts at 10.0, so the very first tick already
    // closes a window.
    double s_FpsWindow = 10.0;
    unsigned s_FrameCount = 0;
    unsigned s_FpsWindowFrames = 0;
    // timeGetTime() of the current frame; seeded at load.
    unsigned long s_LastTickMs = timeGetTime();
    bool s_NetworkStalled = false;
    int s_PauseDepth = 0;         // frame-time getters (GetClientFrameTimeCapped / Raw)
    int s_ServerTickPauseDepth = 0; // ShouldSkipLocalServerTick skips IServer::Update
    double s_AccumulatedClientTime = 0.0; // UpdateClientTiming's own clock

    // Busy-wait fps cap; starts at 200.0f; its writers take it from COMMON.DLL's RtcSlider.
    float s_FpsCap = 200.0f;
    // The minimum frame rate: dt is clamped to 1 / it. It is 1.0f and nothing writes it, so
    // the capped and raw dt only diverge on frames longer than a whole second.
    const float MIN_FPS = 1.0f;
    // The fps window length.
    const double FPS_WINDOW_SECONDS = 2.0;

    // The frame cap's wait sleeps 1 ms per check ([Graphics] frame_cap_sleep of
    // decomp_extended.ini).
    bool s_FrameCapSleep = false;
    // Set once the wait has raised the system timer resolution to 1 ms, so that Sleep(1) lasts
    // about 1 ms instead of a whole timer tick (15.6 ms by default). The resolution stays
    // raised until the process ends.
    bool s_TimerResolutionRaised = false;

    const DecompExtended::Key FRAME_TIMER_KEYS[] = {
        DecompExtended::Bool("Graphics", "frame_cap_sleep", &s_FrameCapSleep, false,
                           DecompExtended::SIDE_CLIENT,
                           "While the frame-rate cap holds the next frame back, the game sleeps "
                           "1 ms between its checks of the time; false checks without sleeping, "
                           "which keeps one processor core fully busy."),
    };

    DecompExtended::Registration s_FrameTimerKeysRegistration(FRAME_TIMER_KEYS);

    // Wait for the frame cap, then update elapsed time and network status even during a pause.
    // Retail: 0x0042d770
    void TickFrameTimer()
    {
        const double minFrameSeconds = 1.0 / (double)s_FpsCap;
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

        const double maxFrameSeconds = 1.0 / (double)MIN_FPS;
        // x87 compare: keep dt only when dt < max; max otherwise, including a NaN dt.
        s_FrameDtCapped = (dt < maxFrameSeconds) ? dt : maxFrameSeconds;

        s_ElapsedTime += s_FrameDtCapped;
        s_FrameCount += 1;
        s_FpsWindowFrames += 1;
        s_FpsWindow += s_FrameDtCapped;
        if (s_FpsWindow > FPS_WINDOW_SECONDS)
        {
            // Seconds per frame, not frames per second.
            s_AvgFrameTime = s_FpsWindow / (double)s_FpsWindowFrames;
            s_FpsWindowFrames = 0;
            s_FpsWindow = 0.0;
        }

        s_LastTickMs = timeGetTime();
        s_NetworkStalled = false;
        // In multiplayer the flag is set when no DirectPlay message has arrived for more than
        // NETWORK_STALL_MILLISECONDS (unsigned compare).
        if (!SinglePlayer())
        {
            if (s_LastTickMs - CDPClient::GetLastMsgTimestamp() > NETWORK_STALL_MILLISECONDS)
                s_NetworkStalled = true;
        }
    }
} // namespace

void TickClientFrameTimer()
{
    // TickFrameTimer on its own — the pre-init call primes the delta without touching the client
    // clock.
    TickFrameTimer();
}

// Retail: 0x005b2360
void UpdateClientTiming()
{
    // Tick, then accumulate the client clock: single player uses the capped dt, multiplayer the
    // raw one. Both getters return 0 while paused, so s_AccumulatedClientTime is a separate clock
    // from s_ElapsedTime. Timing::UpdateGlobalTime is not here: TickClientFrame calls it
    // (FrameTick.cpp).
    TickFrameTimer();
    if (SinglePlayer())
        s_AccumulatedClientTime += GetClientFrameTimeCapped();
    else
        s_AccumulatedClientTime += GetClientFrameTimeRaw();
}

void SeedClientAccumulatedTime(double seconds)
{
    // CLoginMgr::OnCharacterSelectResponse (both paths): the response's time goes into the
    // double UpdateClientTiming advances.
    s_AccumulatedClientTime = seconds;
}

// Retail: 0x0042d680
double GetClientFrameTimeCapped()
{
    // 0.0 while paused.
    if (s_PauseDepth != 0)
        return 0.0;
    return s_FrameDtCapped;
}

// Retail: 0x0042d6a0
double GetClientFrameTimeRaw()
{
    // One call site (UpdateClientTiming); 0.0 while paused.
    if (s_PauseDepth != 0)
        return 0.0;
    return s_FrameDtRaw;
}

// Retail: 0x0042d660
double GetClientElapsedTime()
{
    // Not pause-gated.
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

// Server pauses nest. In single player only the outer pause stops and resumes sound.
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
    // The frame loop gates IServer Update + ElapseTime on it.
    if (!SinglePlayer())
        return false;
    return s_ServerTickPauseDepth > 0;
}

void SetClientFpsCap(float fps)
{
    s_FpsCap = fps;
}
