// The client-side IObjDB: the database of every live game object in space, one bucket per
// m_ManagerKind.
//
// Retail: freelancer.exe, the client IObjDB (StarSys.cpp). The concrete type CFIObjDB is in
// ClientObjDB.cpp: ten m_ManagerKind buckets, GetNext, FindByID, GetBucket -> the spatial
// partition (built by ClientObjDB_RebuildSpatial), GetZoneDB -> the current Universe::ISystem*.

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

// Draw contract: FSpaceSceneObject proxies are not drawn. After the spawn /
// CClientGameobj::Create:
//   visual handle = IObjInspect::GetIndex()  (the CObject's engine instance id)
//   world pose    = IObjInspect::GetPosition() / GetOrientation()  (the CObject's world position)
// The mesh is bound in Create() via CRootArchetype::CreateInstance, then the archetype
// companion's CliObjLoad(1). Enumerate live objects with GetClientObjDB() GetNext/Fill, the DB
// the scanner uses.

IObjDB* GetClientObjDB();

// A solar whose CObject radius is above it (200) is a large solar: updated every frame and
// listed by the contact list at any range. [ContactList] large_solar_radius of
// decomp_extended.ini; defined in ClientObjDB.cpp.
extern float g_LargeSolarRadius;

// Link go into its m_ManagerKind bucket; a solar game object also goes into
// the large-solar vector (radius > g_LargeSolarRadius, not OBJ_TRADELANE_RING) and the spatial partition;
// remotePhysics appends a CRemotePhysicsSimulation block for its CShip.
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics = false);

// Drop go's remote-physics block, unlink it from its bucket, and for a
// solar erase it from the large-solar vector and the partition. Does not delete go.
void ClientObjDB_Unregister(CClientGameobj* go);

// The per-frame game object update -- buckets 1, 3, 4, 5, 6, then (while the
// partition exists) every solar within 10000 of the listener camera plus every large solar,
// then buckets 10, the eleventh list, 7, 8, 9.
void ClientObjDB_UpdateAll(float dt);

// Unregister and delete every game object whose IsDead reports it done.
void ClientObjDB_Reap();

// The game object wrapping obj, found in the bucket its ObjectClass selects.
CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj);

// FreeSpatial on the partition and null it (StarSysLoadINI entry).
void ClientObjDB_FreeSpatial();
// The star-system unload's ObjDB clear: every remote-physics block and
// every game object not named in keep (null = keep nothing) is removed and deleted, the
// large-solar vector emptied and the spatial partition freed.
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep);
// Clear/create the "BSP" partition and bulk-add every solar whose type has a bit of
// OBJ_SOLAR_NO_WAYPOINT_MASK (StarSysLoadINI exit).
void ClientObjDB_RebuildSpatial();

// The first game object of m_ManagerKind bucket *kind (1..10), null for any other kind
// or an empty bucket. The rest of the chain follows CClientGameobj::GetListNext.
CClientGameobj* ClientObjDB_GetKindHead(ClientGameobjKind const* kind);
// The draw pass and HUD walk the large solars, excluding trade lane rings. *it is
// a slot index. ClientObjDB_LargeSolarFirst
// starts at the first slot; ClientObjDB_LargeSolarNext advances one. Each returns the entry at
// the new slot, or null at the end.
CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it);
CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it);
// go is in the large-solar vector (the walk stops at a null entry).
bool ClientObjDB_IsLargeSolar(CClientGameobj const* go);
// CBeam::Move(dt) on the CBeam of every bucket-3 game object.
void ClientObjDB_MoveBeams(float dt);
// PhySys::GenerateCollisions for every live bucket-3 beam, then every PhySys collision of the
// active system resolved on both sides and delivered to both game objects' OnCollision.
void ClientObjDB_ProcessCollisions();
// Advance each multiplayer ship's prediction. PaceShipUpdate decides when to send a
// position update and feed the sent timestamp back into the simulation.
void ClientObjDB_UpdateRemotePhysics(float dt);
// The game object whose GetID is objectID: ANY_GAMEOBJ_KIND searches buckets
// 1, 4, 5, 6, 7, 2 in that order, any other kind searches only that bucket. Null for an id
// with no value bit set (FLIDMaker::ID_VALUE_MASK).
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, ClientGameobjKind kind);

// The kind of ClientObjDB_FindObject and ClientObjDB_FindEqObjByVibeID that searches every
// bucket.
constexpr ClientGameobjKind ANY_GAMEOBJ_KIND = ClientGameobjKind::NONE;

// ANY_GAMEOBJ_KIND: the ship (bucket 1) or else solar (bucket 2) whose CEqObj vibe equals
// vibeID; any other kind: the GetID match in that bucket, as ClientObjDB_FindObject does.
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, ClientGameobjKind kind);
