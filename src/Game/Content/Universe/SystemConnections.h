// The shortest paths between the systems, and the jump gates and jump holes that lead from one
// system to the next. There is a table for all connections (CONN_TYPE_ALL), one for jump gates
// only (CONN_TYPE_JUMP_GATE) and one for jump holes only (CONN_TYPE_JUMP_HOLE). A path has all
// systems from the first to the last.
//
// Retail: Content.dll.

#pragma once

#include "Common/INIReader.h"
#include "Server/Pub.h"

#include <list>
#include <map>

// By the last system.
typedef std::map<StarSystemID, std::list<StarSystemID>> SystemPathsFrom;
// By the first system.
typedef std::map<StarSystemID, SystemPathsFrom> SystemPathTable;

extern SystemPathTable g_SystemPathsAll;
extern SystemPathTable g_SystemPathsGate;
extern SystemPathTable g_SystemPathsHole;

// The number of systems in the path, -1 without a path.
int GetSystemPathLength(StarSystemID fromSystemID, StarSystemID toSystemID, ConnectionType type);

// The object in fromSystemID where the path to toSystemID starts, 0 without a path.
WorldObjectID GetNextHopConnectionObject(StarSystemID fromSystemID, StarSystemID toSystemID, int type);

// Empty without a path.
std::list<StarSystemID> GetSystemPath(StarSystemID fromSystemID, StarSystemID toSystemID, int type);

// The position of the connection object. PUB_RESULT_NOT_FOUND when it is not in the system.
int GetConnectionPosition(StarSystemID systemID, WorldObjectID objectID, Vector* outPosition);

// The system the connection object leads to. PUB_RESULT_NOT_FOUND when it is not in the system.
int GetConnectionGotoSystem(StarSystemID systemID, WorldObjectID objectID, StarSystemID* outGotoSystemID);

// Loads the tables when Universe\systems_shortest_path.ini exists, else builds and writes them.
void __cdecl InitSystemPathTables();

// From systems_shortest_path.ini (all connections), shortest_legal_path.ini (jump gates) and
// shortest_illegal_path.ini (jump holes).
void __cdecl LoadSystemPathTables();

// One [SystemConnections] section.
void __cdecl LoadSystemPathSection(INIReader* reader, SystemPathTable* table);

// Searches the paths once per process, without the gates that are locked for every player. With
// write it also writes the files.
void __cdecl BuildSystemPathTables(bool write);

void __cdecl WriteSystemPathTables();

// Appends the systems that the connections of systemID lead to, without the gates that are
// locked for every player.
void __cdecl CollectOpenConnectionSystems(StarSystemID systemID, std::list<StarSystemID>* out,
                                          ConnectionType type);

// *out stays as it is, and the result is -1, when there is no path.
int __cdecl CopyShortestPath(std::list<std::list<StarSystemID>> const* paths, std::list<StarSystemID>* out);
