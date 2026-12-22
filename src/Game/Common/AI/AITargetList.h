// The AI hostile-candidate target list of Common.dll: the list of AITarget records the AI picks
// its next enemy from.
//
// The owner is always the SystemManagerTimerTable of a SystemManager.
//
// Retail: Common.dll.

#pragma once

#include "Common/Exports.h"
#include "Common/AISteer.h"
#include "Common/IObjInspectImpl.h"
// SystemManagerTimerTable. SystemManager.h does not include this header,
// so the dependency runs one way only.
#include "Common/SystemManager.h"

#include <cstddef>

// ============================================================================
// The AI "hostile candidate" target list. The list is the table's std::vector<AITarget>
// (m_Targets), which BuildAITargetList fills and returns.
// ============================================================================

// ----------------------------------------------------------------------------
// The owner's timer table; its fields (m_Owner, m_ScannerEquipID, m_Targets, m_Built,
// m_KeepCache) are declared on SystemManagerTimerTable in SystemManager.h.
// ----------------------------------------------------------------------------
using AITargetList = SystemManagerTimerTable;

// Returns the AITargetList of a SystemManager.
AITargetList* GetAITargetList(SystemManager* sys);

// ----------------------------------------------------------------------------
// The three methods of AITargetList (BuildAITargetList, GetClosestTrailingShipDistance,
// FindClosestHostileTarget) are declared on SystemManagerTimerTable in SystemManager.h.
// ----------------------------------------------------------------------------

