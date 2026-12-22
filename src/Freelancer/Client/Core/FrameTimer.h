// The frame timer of the client: the frame times, the frame-rate cap and the pauses.
//
// Retail: freelancer.exe, the frame timer and Client\main.cpp.

#pragma once

bool PumpMessages(int* exitCode);
void UpdateClientTiming();
void TickClientFrameTimer();
void SeedClientAccumulatedTime(double seconds); // from the server's answer to the character selection
double GetClientFrameTimeCapped();      // 0 while paused
double GetClientFrameTimeRaw();         // 0 while paused
double GetClientElapsedTime();          // also runs during a pause
unsigned GetClientFrameCount();
unsigned long GetClientFrameTimestampMs();
void PushClientTimingPause();
void PopClientTimingPause();
void SetClientServerTickPause(bool pause);
bool ShouldSkipLocalServerTick();       // only in single player
bool IsClientServerTickPaused();        // also in multiplayer
void SetClientFpsCap(float fps);
