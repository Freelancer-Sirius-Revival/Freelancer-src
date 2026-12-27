// Corrections of the scripts of the original story missions.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "MissionScript.h"

// Adds the missing actions and triggers to the script iniPath of the mission. A script that has not
// all of the expected lines, for example that of a mod, stays as it is.
void CorrectMissionTriggers(char const* iniPath, CMissionScript* mission, TriggerMap* triggers);
