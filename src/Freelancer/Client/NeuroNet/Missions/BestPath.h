// The mission objectives of the client by mission id. The first mission is the route that the nav
// map, the objective list and the waypoint in space show.
//
// Retail: freelancer.exe.

#pragma once

#include "Common/FmtStr.h"
#include "Server/Pub.h" // MissionObjectiveState, RmMissionType

#include <vector>

struct IObjRW;
class Vector;

// A text whose tokens name the target: a base (TAG_BASE), an object (TAG_REP_INSTANCE) or a point
// in a system (TAG_NAV_MARKER).
struct BestPathWaypoint
{
    FmtStr Marker;
    // A MissionObjectiveState from the server. The low four bits say whether the objective list
    // shows a number; BestPathObjectivesChanged carries out the OBJECTIVE_REQUEST_* bits and clears
    // them.
    unsigned ObjectiveState = 0;

    // The object of the first base or object token, null when it is not in the player's system.
    IObjRW* ResolveObject() const;

    // The position of the object, or of the first nav marker without an object.
    bool ResolvePosition(Vector* outPos, StarSystemID* outSystem) const;
};

// The nav map has a marker for each waypoint, with a number of at most two digits.
unsigned constexpr MAX_BEST_PATH_WAYPOINTS = 99;

struct BestPath
{
    // At most MAX_BEST_PATH_WAYPOINTS.
    std::vector<BestPathWaypoint> Waypoints;
    // Shown in the info panel of the nav map.
    FmtStr Title;
    FmtStr Text;
    // RM_MISSION_TYPE_SCRIPTED and RM_MISSION_TYPE_UNKNOWN_8 cannot be aborted.
    RmMissionType MissionType = RM_MISSION_TYPE_SCRIPTED;
};

// The BestPath functions use the first mission.
int BestPathGetWaypointCount();

// Null for an index outside of the route.
BestPathWaypoint* BestPathGetWaypoint(int index);

// Null without a mission.
BestPath* BestPathGetFirst();

// Forgets the objectives of all missions.
void BestPathClear();

// -1 when every waypoint is complete.
int BestPathFirstIncompleteWaypoint();

bool BestPathHasText();

// 0 when there is no such waypoint. The nav map uses the hash to notice that its cached position is
// out of date.
unsigned BestPathWaypointHash(int index);

// Deletes the waypoints of the player, refreshes the nav map and the contact list and carries out
// the requests of the waypoints.
void BestPathObjectivesChanged();

struct ServerReplaceMissionObjectiveInfo; // IClientArgs.h
struct ServerSetMissionObjectivesInfo;
struct ServerMissionObjectiveStateInfo;

// The handlers of the messages REPLACEMISSIONOBJECTIVE, SETMISSIONOBJECTIVES and
// SETMISSIONOBJECTIVESTATE.
void BestPathReplaceObjective(ServerReplaceMissionObjectiveInfo const* info);
void BestPathSetObjectives(ServerSetMissionObjectivesInfo const* info);
void BestPathSetObjectiveState(ServerMissionObjectiveStateInfo const* info);
