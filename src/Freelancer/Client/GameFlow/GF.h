// The client state for a player who is docked at a base, and the functions it uses.
//
// Retail: freelancer.exe, Client\gf\Gameflow.cpp and Client\supt\Support.cpp.

#pragma once

// The main loop (ClientState.cpp) enters it for CLIENT_STATE_BASE, and for CLIENT_STATE_LOAD_GAME
// when the saved game is in a base. InitializeEngine calls PreInit; Shutdown runs at exit.

#include "Core/IEnvironment.h"

class CHotspot;

IEnvironment* GetGameflowState();

// Loads the room data and the animation scripts that are always needed.
void InitGameflowData();

// Returns false when a hotspot was leaked.
bool ShutdownGameflow();

// Releases the engine-instance table. Nothing adds entries to it.
void ResetEngineInstanceCache();

// locationID 0 is the start room of the base. The text on arrival is shown unless fromIntro is set.
// Always returns true.
bool EnterGameflowBase(unsigned baseID, unsigned locationID, bool fromIntro);

// Fades to black at once and lets the next frame of the base change to
// CLIENT_STATE_MISSION_BRIEFING.
void RequestGameflowMissionBriefing();

void LeaveGameflowBase();

// The next two frames of the base get a frame time of 0.
void HoldGameflowTime();

// Delay of the text on arrival: the length of the landing script.
void SetGameflowArrivalDelayMs(unsigned delayMs);

// The next frame of the base changes to CLIENT_STATE_LAUNCHING.
void RequestGameflowLaunch();

// The base of the mission briefing.
void SetGameflowLocationBase(unsigned baseID);
unsigned GetGameflowLocationBase();

// Flags of the mission briefing state (MissionBriefing.cpp): the navigation map is open, and the
// player wants to continue.
extern bool g_MissionBriefingNavMapUp;
extern bool g_MissionBriefingContinue;
bool IsMissionBriefingNavMapUp();
void RequestMissionBriefingContinue();

// Removes the black bars, for example after a change of the window size.
void ResetGameflowRoomLetterbox();

// Forgets the hotspot under the mouse without telling it, and unlocks the input.
void ResetHotspotTracking();
// Forgets the hotspot under the mouse without telling it.
void ClearHoveredHotspot();
void ClearHoveredHotspotIf(CHotspot* hotspot);
// The hotspot under the mouse gets HOTSPOT_EVENT_LEAVE.
void ReleaseHoveredHotspot();
// While the input is locked, hotspots do not react to the mouse.
void LockHotspotInput();
void UnlockHotspotInput();
