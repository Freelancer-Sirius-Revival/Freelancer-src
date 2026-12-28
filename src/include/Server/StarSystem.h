// CStarSystem: the objects, players, dock queue and physics of one star system in Server.dll,
// with CObserver (what one player sees) and the SysDB functions.
//
// Retail: Server.dll, classes StarSystem and Observer.

#pragma once

#include <list>
#include <set>

#include "Common/Universe.h"
#include "Common/IObjDB.h"
#include "Common/MetaList.h"
#include "Exports.h"
#include "Server/SpaceObjInfo.h"
#include "Common/RemotePhysics.h"
#include "RPC/IClientArgs.h"

// Not SERVER_API, because an exported class would also export its copy functions and tables.
class CSrvGameObject;
class CSrvEqObj;
class CSrvLoot;
class CSrvSolar;
class CSrvShip;
struct CShipCreateRequest;

struct DamageList;

struct TractorObjectsInfo;
struct SPObjUpdateInfo;
struct SPMunitionCollisionInfo;
struct SPBadLandsObjCollisionInfo;

namespace SrvAsteroid
{
class CSrvMedAsteroid;
class CSrvMedMine;
}
struct ExplosionDamageEvent;
struct BehaviorTradelaneEvent;
namespace pub
{
namespace Controller
{
struct TradelaneMessage;
}
}
struct FLootRecord;
struct ServerLaunchRecord;
struct ServerBulletRecord;

// A collision, seen from the object that caused it.
struct CollisionDamageInfo
{
    WorldObjectID SourceID;           // the object that damages
    unsigned int SourceSubObjID;
    WorldObjectID TargetID;           // the object that is damaged
    unsigned short TargetSubObjID;
    float Damage;
};

struct ServerBurnFuseInfo;

struct CShipCreateInfo;
struct Costume;
struct CSolarCreateInfo;
struct ServerCreateLootRequest;
enum LootCreateKind : unsigned int;
struct ServerCreateProjectileInfo;
struct ServerCreateGuidedInfo;

// A list of objects in a star system. The list does not delete them.
//
// The copy of a list is empty and keeps no free nodes. The systems in SysDB::g_SysMap are such
// copies.
struct CObjectList : public CMetaList<CSrvGameObject> // retail: ObjectList
{
    CObjectList() : CMetaList<CSrvGameObject>(true) {}
    CObjectList(CObjectList const& other) : CMetaList<CSrvGameObject>(false) { (void)other; }

    // For a range-based for. The loop also reaches objects that are appended meanwhile. The present
    // object must not be removed in the loop.
    class Iterator
    {
    public:
        explicit Iterator(MetaNode<CSrvGameObject> const* node) : m_Node(node) {}
        CSrvGameObject* operator*() const { return m_Node->Data; }
        Iterator& operator++()
        {
            m_Node = m_Node->Next;
            return *this;
        }
        bool operator!=(Iterator const& other) const { return m_Node != other.m_Node; }

    private:
        MetaNode<CSrvGameObject> const* m_Node;
    };
    Iterator begin() const { return Iterator(m_Head); }
    Iterator end() const { return Iterator(nullptr); }

    // null when the object is not in the list.
    CSrvGameObject* FindByID(WorldObjectID id) const;

    // Removes the first node of the object. false when it is not in the list.
    bool Remove(CSrvGameObject const* obj);

    // Deletes the objects and empties the list.
    void DeleteAll();

    // The objects whose type is in mask.
    unsigned int CountType(unsigned int mask) const;

    // Writes the ids of up to maxCount objects of typeMask within radius of pos and returns their
    // number. A negative radius takes all. With OBJ_SHIP_MASK destroyed objects are left out.
    unsigned int CollectInSphere(WorldObjectID* outIDs, unsigned int maxCount, Vector const* pos,
                                   float radius, unsigned int typeMask) const;

    CObjectList& operator=(CObjectList const&) = delete;

    // Updates every object. An object whose Update returns false moves to deferred.
    void Tick(float dt, CObjectList* deferred);
};

// What one player knows about the objects of the system.

// One object that the observer follows.
struct SystemTrackedObject
{
    CSrvGameObject* Object = nullptr;
    CRemotePhysicsSimulation Simulation;
    // The client has been told about the object. Always true in single player.
    bool CreatedOnClient = false;
};

// What one player in the system sees: the objects it follows and the damage that waits until an
// object is in range.
class CObserver // retail: Observer
{
public:
    explicit CObserver(GameClientID playerID);

    // The copy shares the records, so only an observer without records may be copied.
    CObserver(CObserver const& source) = default;

    // Deletes the records.
    virtual ~CObserver();

    GameClientID GetPlayerID() const { return m_PlayerID; }

private:
    // Owned; in the order in which they were added.
    typedef std::list<SystemTrackedObject*> TrackedList;
    TrackedList m_Tracked;

    void SendObjectCreation(GameClientID playerID, CSrvGameObject const* obj);
    void QueuePositionUpdate(GameClientID playerID, SystemTrackedObject* record, TrackedList& pending);
    void SendPositionUpdate(GameClientID playerID, SystemTrackedObject* record);
    void RetryPendingDamage(GameClientID playerID);
    // Follows the object. true when the client has to create it now; it counts as created then.
    bool TrackAndShow(CSrvGameObject* obj);
    // Stops following the object. true when the client knows it.
    bool Untrack(WorldObjectID objID);
    // Damaged objects that the player did not see. Update sends their damage when they come into
    // range.
    std::set<WorldObjectID> m_PendingDamageIDs;
    // The player's ship has left the system. No more objects are created on the client.
    bool m_ShipGone;
    // In seconds; sent with each FLPACKET_COMMON_UPDATEOBJECT, so that the client can order them.
    double m_ElapsedTime;
    GameClientID m_PlayerID;
    Vector m_Position;

public:
    // Follows an object.
    SystemTrackedObject* AddTrackedObject(CSrvGameObject* obj);

    // Whether the object is near enough for the client. Always true in single player, for null
    // and for the player's own objects. The range comes from [Visibility]: by default 2500 for an
    // object without a player, 5000 for another player and 10000 for a member of the group.
    bool ShouldBeVisible(CSrvGameObject const* obj) const;

    // The player's own object is always visible, a followed one when the client knows it, any
    // other by its range.
    bool IsObjectVisible(CSrvGameObject const* obj);

    // Always true in single player.
    bool IsObjectIDVisible(WorldObjectID objID);

    // Multiplayer: passes the position on to the client, if it knows the object, and to the
    // simulation.
    void SendObjectUpdate(CommonUpdateObjectInfo const* rec);

    // Sends the group of a ship that the player can see.
    void SendGroupChange(WorldObjectID objID);

    // Adds the players whose objects the client knows. They receive the local chat.
    void CollectCreatedOwners(std::set<GameClientID>* owners);

    // Sends the cargo of a ship that the client knows (FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE).
    void SendRemoteCargoUpdate(CSrvGameObject const* obj);

    // Stops following the object and tells the client when it knows the object. true when it was
    // followed. The client is also told about the player's own object and about a solar that was
    // not followed.
    bool OnObjectDestroyed(CSrvGameObject const* obj, DestroyType kind);

    // Sends primaryRecord when the player sees the object or it is a trade-lane ring. For another
    // solar deferredRecord is sent, or the damage waits when that list is empty. For any other
    // object nothing is sent.
    void DamageObject(WorldObjectID objID, DamageList const* primaryRecord, DamageList const* deferredRecord);

    // Multiplayer only: creates objects that have come into range on the client, destroys those
    // that have left it, sends the positions of the others and the damage that waits. The steps
    // stop when the client's connection has no more bandwidth (BANDWIDTH_CEILING in
    // Observer.cpp).
    void Update(double dt);

    // Stops following the object, forgets the damage that waits and sends
    // FLPACKET_SERVER_SYSTEM_SWITCH_OUT when the client knows the object or it is the player's
    // ship.
    void OnObjectLeftSystem(WorldObjectID const* objID, WorldObjectID const* destination);

    // Stops following the object and sends FLPACKET_SERVER_LAND when the client knows the object
    // or it is the player's ship. In multiplayer the player is saved first when it is his ship.
    // dockTargetID is 0 for no dock target.
    void OnObjectLanded(WorldObjectID const* objID, WorldObjectID const* dockTargetID,
                          UniverseBaseID const* baseID);

    // Follow a new object and create it on the client. Nothing happens when m_ShipGone is set or
    // the object is destroyed. In multiplayer ships, loot and objects out of range are created
    // later by Update. The player's own ship is left out.
    void CreateShipForPlayer(CShipCreateInfo* info, CSrvGameObject* obj);

    // A solar is not followed. It is sent when it is in range or info->Dynamic is set.
    void CreateSolarForPlayer(CSolarCreateInfo const* info, CSrvGameObject const* obj);

    // In multiplayer the player must see both the sender and the receiver.
    void SendComm(WorldObjectID senderID, WorldObjectID receiverID, VoiceProfileID voiceID,
                   Costume const& cost, unsigned int captionIDs, VoiceLineID const* textIDs,
                   int textCount, unsigned int permutationIDs, float duration);
    void CreateCounterForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj);
    void CreateMineForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj);

    // All objects of the range are created; for guided munitions only the first one.
    void CreateLootForPlayer(ServerCreateLootRequest const* payload, CSrvGameObject* const* first,
                                CSrvGameObject* const* last);
    void CreateGuidedForPlayer(ServerCreateGuidedInfo const* payload, CSrvGameObject* const* first, CSrvGameObject* const* last);

    // In multiplayer only when the player sees the mine.
    void SendMineExplosion(MineExplosion const* rec);

    std::list<SystemTrackedObject*>::iterator FindByID(WorldObjectID objID);

    std::list<SystemTrackedObject*>::iterator FindByPointer(CSrvGameObject const* obj);
};

// A ship that has docked and waits for ProcessDockQueue. Target is null when the player lands at
// once (IServerImpl::Dock). Land is false for the moor docking spheres.
struct SystemDockEntry
{
    BaseWatcher Object;
    BaseWatcher Target;
    UniverseBaseID BaseID;
    bool Land;

    SystemDockEntry() : BaseID(NO_BASE_ID), Land(false) {}
    // The watchers register again; a copy of their links would be wrong.
    SystemDockEntry(SystemDockEntry const& other)
        : BaseID(other.BaseID), Land(other.Land)
    {
        Object.Set(other.Object.Target());
        Target.Set(other.Target.Target());
    }
    SystemDockEntry& operator=(SystemDockEntry const&) = delete;

    // null when the object no longer exists.
    static CSrvGameObject* WatchedObject(BaseWatcher const& watcher);
};

// The state of one star system, an entry of SysDB::g_SysMap. It has no virtual destructor.
class CStarSystem : public IObjDB // retail: StarSystem
{
public:
    CStarSystem();
    // For the insertion into the map. The object lists of the copy are empty.
    CStarSystem(CStarSystem const& other) = default;
    ~CStarSystem();
    CStarSystem& operator=(CStarSystem const&) = delete;

    // Must be called after the insertion into the map.
    void Init(StarSystemID systemID);

    // Goes on from cursor. Unlike FindObject it finds beams too.
    IObjRW* __thiscall GetNext(ObjDBCursor* cursor) override;
    IObjRW* __thiscall FindByID(WorldObjectID const* objectID) override;
    Universe::ISystem* __thiscall GetZoneDB() const override;
    // The same partition of the solars for every mask.
    ISpatialPartition* __thiscall GetBucket(unsigned typeMask) const override;

    // Does not search m_Beams, m_DockingSolars and m_Deferred. null for an id without value bits.
    CSrvGameObject* FindObject(WorldObjectID id);

    // Searches only the list of the type; -1 searches as above.
    CSrvGameObject* FindObject(WorldObjectID id, unsigned int typeMask);

    Universe::ISystem* GetSystemInfo() const { return m_SystemInfo; }

private:
    void UpdateObjects(float step);

    // Calls send(playerID) for every player who sees the object. skipPlayerID can be 0.
    template <typename Send>
    void ForEachViewer(WorldObjectID objID, GameClientID skipPlayerID, Send send)
    {
        for (CObserver& view : m_Players)
        {
            if (view.GetPlayerID() != skipPlayerID && view.IsObjectIDVisible(objID))
                send(view.GetPlayerID());
        }
    }

    // A ship enters or leaves a trade lane: tells the controllers and the AI ships. Returns the
    // player of the ship, 0 for an AI ship.
    GameClientID ReportTradelane(pub::Controller::TradelaneMessage const& message,
                                 BehaviorTradelaneEvent const& event);

    Universe::ISystem* m_SystemInfo;

    // In the order of their arrival. Must stay in front of m_DockQueue, because of the order of
    // destruction.
    std::list<CObserver> m_Players;

    std::list<SystemDockEntry> m_DockQueue;

    // The partition of the solars. Load creates it and Unload frees it, not the destructor.
    ISpatialPartition* m_Spatial;

    // The object lists and the types that they hold.
    // OBJ_SHIP_MASK
    CObjectList m_Ships;
    // OBJ_LOOT
    CObjectList m_Loot;
    // OBJ_SOLAR_NO_WAYPOINT_MASK
    CObjectList m_Solars;
    // OBJ_GUIDED
    CObjectList m_GuidedMunitions;
    // OBJ_BULLET
    CObjectList m_Beams;
    // OBJ_MINE
    CObjectList m_Mines;
    // OBJ_COUNTERMEASURE
    CObjectList m_CounterMeasures;
    // OBJ_ASTEROID, OBJ_DYNAMIC_ASTEROID
    CObjectList m_MedAsteroids;
    // Solars with ships in their dock queue, one node for each ship. They are updated in every
    // step.
    CObjectList m_DockingSolars;
    // Objects that wait for their deletion.
    CObjectList m_Deferred;
    // Solars of the system file that are destroyed. A client that enters the system later creates
    // them from the file and has to remove them.
    std::vector<WorldObjectID> m_DestroyedSolarIDs;

public:
    bool Loaded;

    // Without excludeID.
    SERVER_API unsigned int CountPlayers(GameClientID excludeID) const;  // retail: count_players

    // Removes the observer of the player and destroys his ships (DESTROY_VANISH).
    void RemovePlayer(GameClientID sessionID);

    // The player leaves for destSystemID (0: leaves the game). Without a player a single player
    // system is unloaded.
    void PlayerSwitchedOut(GameClientID sessionID, StarSystemID destSystemID);

    // true also when nothing has changed. A change is sent to every player who sees the object,
    // for a solar to all.
    bool ActivateObject(CSrvGameObject* obj, bool on, unsigned int index);

    // Creates loot at pos with a random velocity. containerArchID 0 or an unknown one takes the
    // container of the contents. Nothing happens for unknown contents.
    void SpawnMinedLoot(Vector const& pos, GameArchetypeID containerArchID,
                          GameArchetypeID contentsArchID, int count);

    // Tells the players who see the ship, except skipPlayerID. Each gets only the targets that he
    // sees.
    void SendTractorObjects(GameClientID const& skipPlayerID, TractorObjectsInfo const& info);

    // The ship takes up to space units of the loot. The condition of the loot becomes the health
    // of the cargo; a commodity that decays loses hit points when it is taken completely. Loot
    // without units is destroyed. Sends LOOT_ACQUIRED and FLPACKET_SERVER_ITEMTRACTORED.
    void TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID);

    // Removes the items from the player's equipment and sends FLPACKET_SERVER_USE_ITEM.
    void UseItem(CSrvGameObject const* obj, unsigned short equipID, int count);

    // Moves the ship and passes the position on to the other players.
    void SPObjUpdate(SPObjUpdateInfo const& info, GameClientID sessionID);

    // Writes the ids of ships and solars of typeMask within radius of pos and returns their
    // number. A negative radius takes all.
    unsigned int ScanObjects(WorldObjectID* outIDs, unsigned int maxCount, Vector const* pos,
                              float radius, unsigned int typeMask);

    // Loads the system when necessary, adds an observer for the player and sends the objects. In
    // single player the client gets everything at once. In multiplayer it gets the dynamic solars
    // and the damage, reputation, targets and active states of all solars; ships and loot follow
    // when they come into range. An id without value bits is refused.
    void AddPlayer(GameClientID sessionID);
    // The parts of AddPlayer, in this order.
    void SyncSolarsToPlayer(GameClientID sessionID);
    void SyncShipsToPlayer(CObserver* view, GameClientID sessionID, bool single);
    void SyncLootToPlayer(CObserver* view, GameClientID sessionID, bool single);

    // Loads the solars and asteroid fields. In single player they are those that the client has
    // loaded; otherwise the system file is read. Sends SYSTEM_LOADED.
    void Load();

    // Single player: makes wrappers for the solars that the client has created.
    void LoadSolars();

    // Multiplayer: one [Object] section of the system file. null for an unknown archetype.
    CSrvGameObject* LoadObject(INIReader& reader);

    // Creates a solar and tells the players. req is changed.
    ::CSrvSolar* CreateSolar(CSolarCreateInfo& req);

    // Creates a ship and tells the other players. The ship of a single player exists already in
    // the client and is only wrapped.
    ::CSrvShip* CreateShip(CShipCreateRequest const& req);

    // Called while the object is being destroyed. The player's own ship ends his trade and sends
    // SPACE_EXIT; then all observers are told.
    void OnObjectDestroyed(CSrvGameObject const* obj, DestroyType kind);

    // By the nickname. null for an unknown one.
    CSrvGameObject* FindSolar(WorldObjectID const* nicknameID) const;

    // Wraps an existing asteroid or mine of the asteroid fields.
    SrvAsteroid::CSrvMedAsteroid* CreateMedAsteroid(WorldObjectID const& objID);
    SrvAsteroid::CSrvMedMine* CreateMedMine(WorldObjectID const& objID);

    void SendMineExplosion(MineExplosion const& rec);

    // Damages the objects within the radius of the explosion and pushes those without a player.
    // At most 60 parts are found. An object is damaged only once. With PvP off, players do
    // not damage each other. The exploding object and SkipCollisionGroup are left out.
    void Explode(ExplosionDamageEvent const& blast);

    // A munition has hit an object. With PvP off, players do not damage each other.
    void MunitionCollision(SPMunitionCollisionInfo const& info);

    // One object for each record.
    void CreateLoot(WorldObjectID sourceObjID, LootCreateKind mode, FLootRecord const* records, int count);

    // Tells every ship and solar that an object has left.
    void NotifyObjectLeft(WorldObjectID objID);

    // With PvP off, players do not damage each other. target can be null.
    void CollisionDamage(CollisionDamageInfo const& rec, CSrvGameObject* target);

    // Destroys the object, unless it is invincible.
    void BadlandsCollision(SPBadLandsObjCollisionInfo const& info);

    // Adds the solars that belong to baseID. 0 takes all with a base, and jump gates, jump holes
    // and airlock gates without one.
    void CollectDockableSolars(std::list<CSrvGameObject*>& out, UniverseBaseID baseID);
    // The first solar with this `base`, null without one. The solar need not have a dock.
    CSrvGameObject const* FindBaseSolar(UniverseBaseID baseID) const;

    // Sends a comm message to the players who take part or, with broadcast, are within 10000 of
    // the sender.
    void SendComm(WorldObjectID senderID, WorldObjectID receiverID, VoiceProfileID voiceID,
                   Costume const& cost, unsigned int captionIDs, VoiceLineID const* textIDs,
                   int textCount, unsigned int permutationIDs, float duration, bool broadcast);

    // To the players who see the object.
    void BroadcastFuse(ServerBurnFuseInfo const& info);

    // These functions tell the players who see the object about a change. sourceClient is the
    // player who asked for it and is left out.
    void NotifyActivateEquip(WorldObjectID const& objID, unsigned short const& equipID,
                               bool activate, GameClientID const& sourceClient);
    void NotifyCruise(WorldObjectID const& objID, bool engage, bool instant,
                       GameClientID const& sourceClient);
    void NotifyThrusters(WorldObjectID const& objID, bool activate, GameClientID const& sourceClient);
    void NotifySetTarget(WorldObjectID const& objID, unsigned short const& subObjID,
                           IObjRW const* target, unsigned short const& subTarget,
                           GameClientID const& sourceClient);
    // Removes the cargo from the player's equipment too.
    void NotifyJettison(CSrvGameObject const* obj, unsigned short equipID, int count);
    // A ship has gone into a base, gate or trade lane. Tells the NPC ships, the controllers
    // (DOCK_COMPLETE) and the observers. A player's ship becomes invincible in a jump gate or
    // hole. In multiplayer an NPC ship leaves the system 12 seconds later through a gate or hole,
    // otherwise at once. Nothing happens when the ship is already leaving.
    void CompleteDock(CSrvGameObject* shipObj, CSrvGameObject const* dock);

    // A ship comes into the system. jumpObj can be null. NPC ships fly out of the gate, hole or
    // airlock.
    void ArriveShip(CSrvGameObject* obj, CSrvGameObject const* jumpObj, Vector const& pos, Matrix const& orient);

    // Takes the ship out of the system without destroying it; it can enter another one with
    // outParms.
    void RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms);

    // Puts a ship from another system at the position. parms comes from RemoveShip and must not
    // be null.
    void AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, Vector const& pos, Matrix const& orient);

    // Only for NPC ships; a player's ship is refused with an error in the log.
    void Launch(CSrvGameObject* shipObj, CSrvGameObject const* dock, int dockPortIndex);
    // Sends TRADELANE_ENTER and tells the NPC ships and the players.
    void NotifyGoTradelane(WorldObjectID shipID, WorldObjectID entranceID, WorldObjectID secondRingID,
                             bool midLane, float spawnOffset);
    // Sends TRADELANE_EXIT and tells the NPC ships and the players.
    void NotifyStopTradelane(WorldObjectID shipID, WorldObjectID entranceID, WorldObjectID exitID);

    // Removes one node of the object.
    void RemoveDockingSolar(CSrvGameObject const* obj);

    // Adds a node, also when the object is already in the list. Only for solars.
    void AddDockingSolar(CSrvGameObject* obj);

    // Moves the solar to m_Deferred, which deletes it later. false when it is not in the system.
    bool RemoveSolar(CSrvGameObject* obj);

    // Create what an equipment has launched.
    void CreateMine(ServerLaunchRecord const& rec);
    void CreateCounterMeasure(ServerLaunchRecord const& rec);
    void CreateGuided(ServerLaunchRecord const& rec);
    void CreateBullet(ServerBulletRecord const& rec);
    // target is relative to the locked target, if there is one.
    void NotifyFireWeapon(WorldObjectID const& objID, std::vector<unsigned short> const& equipIDs,
                            Vector const& target, GameClientID sourceClient);

    // Change the cargo of a ship in space and copy the change into the player's equipment.
    unsigned short AddCargo(CSrvGameObject* obj, GameArchetypeID archID, unsigned int count,
                             float health, bool mission);
    void RemoveCargo(CSrvGameObject const* obj, unsigned short equipID, int count);

    // Deletes all objects and observers and the physics of the system. Loaded stays set and
    // m_DockingSolars keeps its nodes.
    void Unload();

    // target can be null. Copies *baseID and *land.
    void QueueDock(CSrvGameObject const* object, CSrvGameObject const* target,
                    UniverseBaseID const* baseID, bool const* land);

    // Sends SYSTEM_UNLOADED and unloads the system, if it is loaded.
    void Shutdown();

    // To all observers.
    void SendGroupChange(WorldObjectID objID);

    // To all observers except the owner of the ship.
    void SendRemoteCargoUpdate(CSrvGameObject const* obj);

    // Nothing happens when the player is not in the system.
    void CollectCreatedOwners(GameClientID playerID, std::set<GameClientID>* owners);

    // An object has been damaged: copies the damage of a player's ship into PlayerData and tells
    // the observers. For a solar, players who do not see it get only the entries of parts that
    // are gone.
    void DamageObject(CSrvGameObject const* obj, DamageList const* damage);

    void ProcessCollisions();

    // The server object of a colliding CObject or of one of its parts.
    CSrvGameObject* FindCollisionObject(CObject const* part);
    // The object and part of one side of a collision.
    void ResolveCollisionSide(CObject const* part, unsigned int partID, CSrvGameObject** outObj,
                                unsigned short* outSubObjID);

    // Returns the number of steps. In multiplayer a step is at most 0.2 seconds. The observers
    // are updated once with the whole dt.
    unsigned int Update(float dt);
    // Must run before ProcessDockQueue.
    void DeleteDeferredObjects();
    void ProcessDockQueue();
    void StepPhysics(float curStep);

    // Must run after the update of the observers.
    void SendChangedAffiliations();

    // Updates the objects near players and the solars with ships in their dock queue.
    void UpdateNearShips(float step);
};

// The systems of the server by id.
namespace SysDB
{
    typedef std::map<StarSystemID, CStarSystem> SysMapType;
    extern SERVER_API SysMapType g_SysMap;  // retail: SysMap
}

// null for an unknown system.
CStarSystem* SysDB_LookupSystem(StarSystemID systemID);

// Creates an entry for every system of the Universe.
void SysDB_Initialize();

// Multiplayer: loads every system, unless [Server] preload_systems is off. The controllers must be
// ready. A system stays loaded until SysDB_Shutdown.
void SysDB_PreloadSystems();

void SysDB_Shutdown();

// "Allow Players to Harm Other Players" of FLServer, for the start of the server. When it is off,
// players do not damage each other.
void Server_SetAllowPvp(bool allowPvp);

// Server_FindObject keeps the last object that it has found. Call this before the object goes away or
// changes its system. Does nothing for another object.
void Server_LookupCacheForget(WorldObjectID const& objID);

