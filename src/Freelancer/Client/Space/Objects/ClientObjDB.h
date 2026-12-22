// The live objects of the client in space, one list per kind.
//
// Retail: freelancer.exe, the client IObjDB (StarSys.cpp). The concrete type CFIObjDB is in

#pragma once

#include "Common/IObjDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Object.h"
#include "Space/Objects/GameObj.h"

#include <cstddef>
#include <list>

class CClientGameobj;

namespace Universe
{
    struct ISystem;
}

IObjDB* GetClientObjDB();

// Meters. A solar with a larger radius is updated at any distance, and the contact list always
// shows it ([ContactList] large_solar_radius).
extern float g_LargeSolarRadius;

// Adds go to the list of its kind. With remotePhysics the client sends the position of the ship
// to the server.
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics = false);

// Does not delete go.
void ClientObjDB_Unregister(CClientGameobj* go);

// Updates all objects, but solars only within 10000 m of the camera, or when they are large.
void ClientObjDB_UpdateAll(float dt);

// Deletes the objects that are dead.
void ClientObjDB_Reap();

CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj);

void ClientObjDB_FreeSpatial();
// Called when the client leaves a system. Deletes all objects that are not in keep (null keeps
// none).
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep);
// Fills the partition after the load of a system.
void ClientObjDB_RebuildSpatial();

CClientGameobj* ClientObjDB_GetKindHead(ClientGameobjKind const* kind);
// Walk over the large solars. *it is the position. Null at the end.
CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it);
CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it);
bool ClientObjDB_IsLargeSolar(CClientGameobj const* go);
void ClientObjDB_MoveBeams(float dt);
// Both objects of a collision hear of it.
void ClientObjDB_ProcessCollisions();
// Only in multiplayer. Sends the positions of the ships of this client to the server.
void ClientObjDB_UpdateRemotePhysics(float dt);
// Null for the id 0.
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, ClientGameobjKind kind);

// Searches all kinds that can be found by id.
constexpr ClientGameobjKind ANY_GAMEOBJ_KIND = ClientGameobjKind::NONE;

// ANY_GAMEOBJ_KIND searches ships and solars for the vibe. With another kind vibeID is an object
// id.
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, ClientGameobjKind kind);
