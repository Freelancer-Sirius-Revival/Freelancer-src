// The placement of an encounter: where the ships of a new formation appear, and where the guide
// of their leader sends them.
//
// Retail: Content.dll.

#pragma once

#include "Encounters/EncounterParameters.h"

#include <list>
#include <vector>

struct CContentNpcShipParams;
struct SpawnPlan;
struct SpawnRequest;
struct CSystemInfo;
struct SystemZone;

// Places the ships and fills *plan. methods are the arrival methods of the formation; an
// arriving player changes them. False when no method finds a place.
bool __cdecl PlaceSpawnFormation(SpawnRequest const* request, CSystemInfo* system,
                                 SystemZone* zone, double const* zoneCreationDistance,
                                 ArrivalFlags methods, SpawnPlan* plan,
                                 unsigned int const* faction,
                                 std::list<CContentNpcShipParams>* blocks);

// Gives the guide of the leader its two trade targets. The leader must have a guide description
// (a CGuideDesc).
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   CContentNpcShipParams* leader);
