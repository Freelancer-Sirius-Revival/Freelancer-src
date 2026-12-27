// Corrections of the scripts of three story missions, which can get stuck or fail in the original
// game.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "MissionScript.h"

// Adds the missing actions to the triggers of the script iniPath. A script that has not all of the
// expected lines, for example that of a mod, stays as it is.
void CorrectMissionTriggers(char const* iniPath, TriggerMap* triggers);
