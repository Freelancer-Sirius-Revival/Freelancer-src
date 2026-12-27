// Creates the player's ship, and holds its ids, the waypoints and the answer to a mission offer.
//
// Retail: freelancer.exe, player ship spawn and space-connect prelude.

#pragma once

#include "Common/IDTypes.h"
#include "Common/INIReader.h"

struct CShip;
struct CWatchable;

class CClientShipGameobj;

// A waypoint of the player. ObjectID is the object at the waypoint, 0 for none.
struct PlayerWaypointRecord
{
    Vector Pos;
    StarSystemID SystemID;
    WorldObjectID ObjectID;
    int AutoID;          // the largest id in the list + 1
};

int GetPlayerWaypointCount();
// Null out of range. Valid until the next change of the list.
PlayerWaypointRecord* GetPlayerWaypoint(int index);
void ResetPlayerWaypoints();
void RemovePlayerWaypoint(int index);
int GetPlayerWaypointMaxID();
bool AddPlayerWaypoint(Vector const& pos, StarSystemID systemID, WorldObjectID objectID);
// The object id for the last waypoint of a best path.
WorldObjectID GetPlayerWaypointTailTag();
// Asks the server for the best path. tag is the id of the object at the destination, 0 for none.
void RequestPlayerBestPath(Vector const& from, Vector const& to, WorldObjectID tag, StarSystemID toSystemID);

// The answer of the group to a mission offer in multiplayer. answered is not 0 once the server
// has sent it, acceptorID is the connection id of the player who answered. The sequence shows the
// offer and closes its dialog when the answer arrives.
struct GFScriptSequence;
void ResetMissionOfferAnswer();
void SetMissionOfferAnswer(unsigned answered, GameClientID acceptorID);
unsigned GetMissionOfferAnswered();
GameClientID GetMissionOfferAcceptorID();
GFScriptSequence* GetMissionOfferSequence();
void SetMissionOfferSequence(GFScriptSequence* sequence);

float GetPlayerShipHoldSize();    // 0 without a ship archetype
WorldObjectID GetPlayerCharacterID();
void SetPlayerCreateShipResponse(bool result, WorldObjectID characterID);
// False for the id 0.
bool IsPlayerShipID(WorldObjectID id);
WorldObjectID GetPlayerShipID();
GameClientID GetPlayerConnectionID();
void SetPlayerConnectionID(GameClientID id);
// Null once the ship is gone.
CWatchable* GetPlayerShipWatcher();
void ClearPlayerShipWatcher();
// SpawnPlayerShip clears it, the launch message of the server sets it, and the space init waits
// for it.
void SetPlayerLaunchAcknowledged(bool acknowledged);
// The space init waits for the two flags.
void ClearPlayerCreateShipResponse();
bool* GetPlayerCreateShipAnsweredByte();
bool* GetPlayerLaunchAcknowledgedByte();

CClientShipGameobj* SpawnPlayerShip();
