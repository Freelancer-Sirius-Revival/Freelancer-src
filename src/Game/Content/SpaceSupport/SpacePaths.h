// Paths through a system over its trade lanes, tests for obstacles, and attitudes of whole
// formations.
//
// Retail: Content.dll.

#pragma once

#include "Missions/ObjListDirective.h"
#include "Common/IDTypes.h"
#include "Common/PubAI.h"

#include <list>
#include <vector>

class CContentNpcShip;
struct CSystemInfo;
struct NNPathLeg;
struct TradeLaneRing;

// False when an obstacle lies closer to the segment than its radius, plus 600 m for a moon or
// planet. Always true when the solar detection of SpacePop is off.
bool __cdecl IsSegmentClear(const Vector& from, const Vector& to, const CSystemInfo* system);

// The mean centre of the obstacles within range / 2 plus their radius, and 400 m for a moon or
// planet. False and the origin when there are none.
bool __cdecl FindObstacleCenter(StarSystemID systemID, Vector center, float range,
                                Vector* outCenter);

// A power of two, because CWanderGuide wraps the index with a mask.
const int WANDER_POINT_COUNT = 16;

// WANDER_POINT_COUNT points in the xz plane at random distances, 22.5 degrees apart or, with
// [Wander] random_directions, in random directions.
void __cdecl PickPointsAround(const Vector& center, float minRange, float maxRange,
                              Vector* outPoints);

// Where a ship at position enters the lane: at the nearest ring whose plane lies between
// position and target, else at the nearest ring. target is optional.
void __cdecl FindEntryRing(TradeLaneRing* out, const Vector& position,
                           const std::vector<TradeLaneRing>& rings, const Vector* target);

// True when the faction of reputation is at the base.
bool __cdecl IsBaseOfAffiliation(int reputation, UniverseBaseID baseID);

// An estimate of the square root, for the lengths of the paths.
double __cdecl FastLength(double lengthSquared);

// legs must be empty. A path ends with a flight to the destination. False for a direct flight
// that is already within range.
bool __cdecl BuildNNPath(CSystemInfo* system, const Vector& from, const Vector& to,
                         std::list<NNPathLeg>* legs, float range);

// BuildNNPath, but legs gets one direct flight when it returns false. Returns the result of
// BuildNNPath.
bool __cdecl BuildBestPathLegs(CSystemInfo* system, const Vector& from, const Vector& to,
                               std::list<NNPathLeg>* legs, float range);

// Appends one directive for each leg of BuildNNPath. Lanes become OBJLIST_DOCK, flights
// OBJLIST_GOTO_VEC with range.
void __cdecl BuildPathDirectives(CSystemInfo* system, const Vector& from, const Vector& to,
                                 MissionDirectiveList* directives, float range);

class CContentShipBase;

// False when otherID is not a ship of the ship's system.
bool __cdecl IsSameShipOrFormation(const CContentShipBase* ship, WorldObjectID otherID);

// Sets the attitude of shipID towards otherID, and back when mutual. With formations it applies
// to all ships of both formations. The attitude of a player's ship is never set.
void __cdecl SetFormationAttitudes(CSystemInfo* system, WorldObjectID shipID, WorldObjectID otherID,
                                   bool formations, bool mutual, float attitude);
