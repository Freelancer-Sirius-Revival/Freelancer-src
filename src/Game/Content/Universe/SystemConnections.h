// The shortest paths between the systems, and the jump gates and jump holes that lead from one
// system to the next. There is a table for all connections (CONN_TYPE_ALL), one for jump gates
// only (CONN_TYPE_JUMP_GATE) and one for jump holes only (CONN_TYPE_JUMP_HOLE). A path has all
// systems from the first to the last.
//
// Retail: Content.dll.

#pragma once

#include "Server/Pub.h"

#include <list>
#include <map>

// By the last system.
typedef std::map<StarSystemID, std::list<StarSystemID>> SystemPathsFrom;
// By the first system.
typedef std::map<StarSystemID, SystemPathsFrom> SystemPathTable;

// The number of systems in the path, -1 without a path.
int GetSystemPathLength(StarSystemID fromSystemID, StarSystemID toSystemID, ConnectionType type);

// The object in fromSystemID where the path to toSystemID starts, 0 without a path.
WorldObjectID GetNextHopConnectionObject(StarSystemID fromSystemID, StarSystemID toSystemID,
                                         ConnectionType type);

// Empty without a path.
std::list<StarSystemID> GetSystemPath(StarSystemID fromSystemID, StarSystemID toSystemID,
                                      ConnectionType type);

// The position of the connection object. PUB_RESULT_NOT_FOUND when it is not in the system.
int GetConnectionPosition(StarSystemID systemID, WorldObjectID objectID, Vector* outPosition);

// The system the connection object leads to. PUB_RESULT_NOT_FOUND when it is not in the system.
int GetConnectionGotoSystem(StarSystemID systemID, WorldObjectID objectID, StarSystemID* outGotoSystemID);

// Loads the tables when Universe\systems_shortest_path.ini exists, else builds and writes them.
void __cdecl InitSystemPathTables();
