// Formations of ships in space, ship relocation and the counts of ships near a point.
//
// Retail: Content.dll.

#pragma once

#include "Common/IDTypes.h"
#include "Common/PubTypes.h"

#include <list>
#include <vector>

class CContentShipBase;
struct SpaceObjPlacement;
class Transform;
class Matrix;
struct Formation;
class Vector;
struct ContentNpcShipParams;
struct CSystemInfo;

// Appends the ships of the formation in all systems and sorts the whole of *out by slot.
// Appends nothing for NO_FORMATION_ID.
void __cdecl CollectFormationMembers(std::vector<CContentShipBase*>* out, ShipFormationID formationID);

// The ship in slot 0, or null.
CContentShipBase* __cdecl FindFormationLeader(ShipFormationID formationID);

// Tells the AI of the ship whether it leads or follows, and where.
void __cdecl ResetFormationState(CContentShipBase const* ship);

// Also cancels a docking behind the leader, but does not tell the AI of the ship. Nothing
// happens to a ship without a formation.
void LeaveFormation(CContentShipBase* ship);

// The formation ends when its leader leaves.
void __cdecl RemoveFromFormation(CContentShipBase* ship);

// Defined in GameSupport.cpp.
ShipFormationID __cdecl AllocateFormationID();

// Takes the other ships out of the formation of the ship. The players among them are appended
// to *ships.
void __cdecl ReleaseFormationMembers(CContentShipBase const* ship, std::list<CContentShipBase*>* ships);

// Puts the ships into a new formation. The NPC ships take the slots before the first player
// slot in the order of the list; all the players take the first player slot.
void __cdecl FormFormation(std::list<CContentShipBase*>* ships, Formation* formation,
                           bool releaseLeaderFollowers);

// System 0 cancels the docking of the ship.
void __cdecl RelocateShip(WorldObjectID shipID, StarSystemID systemID,
                          Vector const& position, Matrix const& orientation);

// Sets a random attitude from lo to hi and returns it. NO_ATTITUDE when an object has no
// reputation.
float __cdecl SetObjectAttitude(WorldObjectID objA, WorldObjectID objB, float lo, float hi);

// shipID asks to join the formation of leaderID. REFUSED: the players are not in the same
// group, a formation of the game is missing, or the leader's formation has no leader.
// DOCK_TARGET_LOCKED: the leader docks where the player may not follow.
FormationRtype __cdecl HandleFormationRequest(WorldObjectID shipID,
                                              WorldObjectID leaderID, CSystemInfo* system);

// Places the ships of a new formation around placement. A ship whose place is a player slot
// gets no slot.
void __cdecl PlaceFormationBlocks(std::list<ContentNpcShipParams>* blocks, Formation* formation,
                                  Transform const& placement);

// The NPC ships within radius of the placement, or, when coneRange is above 0, those within
// coneRange and 35 degrees of its -z axis. classID is optional.
int __cdecl CountNpcShipsNear(CSystemInfo const* system, SpaceObjPlacement const* placement,
                              float radius, float coneRange,
                              unsigned int const* classID);
