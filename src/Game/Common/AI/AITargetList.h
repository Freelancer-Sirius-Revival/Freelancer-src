// A short name for the target list of the AI, which is declared in SystemManager.h.
//
// Retail: Common.dll.

#pragma once

#include "Common/Exports.h"
#include "Common/AISteer.h"
#include "Common/IObjInspectImpl.h"
#include "Common/SystemManager.h"

#include <cstddef>

using AITargetList = SystemManagerTimerTable;

AITargetList* GetAITargetList(SystemManager* sys);
