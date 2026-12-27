// The client state CLIENT_STATE_MISSION_BRIEFING between the launch from a base and space: the
// route of the mission on the nav map.
//
// Retail: freelancer.exe, class MissionBriefing.

#pragma once

#include "Core/IEnvironment.h"

IEnvironment* GetMissionBriefingState();

// True while the briefing creates its nav map, which then shows the mission and leaves with
// RequestMissionBriefingContinue.
bool IsMissionBriefingNavMapUp();
void RequestMissionBriefingContinue();
