// CStarSystem: the objects, players, dock queue and physics of one star system in Server.dll,
// with CObserver (what one player sees) and the SysDB functions.
//
// Retail: Server.dll, classes StarSystem and Observer.

#pragma once

#include <list>
#include <set>
#include <vector>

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
    unsigned int SourceID;            // the object that damages
    unsigned int SourceSubObjID;
    unsigned int TargetID;            // the object that is damaged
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
    CObjectList(const CObjectList& other) : CMetaList<CSrvGameObject>(false) { (void)other; }

    // For a range-based for. The loop also reaches objects that are appended meanwhile. The present
    // object must not be removed in the loop.
    class Iterator
    {
    public:
        explicit Iterator(const MetaNode<CSrvGameObject>* node) : m_Node(node) {}
        CSrvGameObject* operator*() const { return m_Node->Data; }
        Iterator& operator++()
        {
            m_Node = m_Node->Next;
            return *this;
        }
        bool operator!=(const Iterator& other) const { return m_Node != other.m_Node; }

    private:
        const MetaNode<CSrvGameObject>* m_Node;
    };
    Iterator begin() const { return Iterator(m_Head); }
    Iterator end() const { return Iterator(nullptr); }

    // null when the object is not in the list.
    CSrvGameObject* FindByID(unsigned int id) const;

    // Removes the first node of the object. false when it is not in the list.
    bool Remove(const CSrvGameObject* obj);

    // Deletes the objects and empties the list.
    void DeleteAll();

    // The objects whose type is in mask.
    unsigned int CountType(unsigned int mask) const;

    // Writes the ids of up to maxCount objects of typeMask within radius of pos and returns their
    // number. A negative radius takes all. With OBJ_SHIP_MASK destroyed objects are left out.
    unsigned int CollectInSphere(unsigned int* outIDs, unsigned int maxCount, const Vector* pos,
                                   float radius, unsigned int typeMask) const;

    CObjectList& operator=(const CObjectList&) = delete;

    // Updates every object. An object whose Update returns false moves to deferred.
    void Tick(float dt, CObjectList* deferred);
};

// What one player knows about the objects of the system.

// One object that the observer follows.
struct SystemTrackedObject
{
    CSrvGameObject* Object;
    CRemotePhysicsSimulation Simulation;
    // The client has been told about the object. Always true in single player.
    bool CreatedOnClient;
};

// What one player in the system sees: the objects it follows and the damage that waits until an
// object is in range.
class CObserver // retail: Observer
{
public:
    explicit CObserver(unsigned int playerID);

    // The copy shares the records, so only an observer without records may be copied.
    CObserver(const CObserver& source) = default;

    // Deletes the records.
    virtual ~CObserver();

    unsigned int GetPlayerID() const { return m_PlayerID; }

private:
    // Owned; in the order in which they were added.
    typedef std::list<SystemTrackedObject*> TrackedList;
    TrackedList m_Tracked;

    void SendObjectCreation(unsigned int playerID, const CSrvGameObject* obj);
    void QueuePositionUpdate(unsigned int playerID, SystemTrackedObject* record, TrackedList& pending);
    void SendPositionUpdate(unsigned int playerID, SystemTrackedObject* record);
    void RetryPendingDamage(unsigned int playerID);
    // Follows the object. true when the client has to create it now; it counts as created then.
    bool TrackAndShow(CSrvGameObject* obj);
    // Stops following the object. true when the client knows it.
    bool Untrack(unsigned int objID);
    // Damaged objects that the player did not see. Update sends their damage when they come into
    // range.
    std::set<unsigned int> m_PendingDamageIDs;
    // The player's ship has left the system. No more objects are created on the client.
    bool m_ShipGone;
    // In seconds; sent with each FLPACKET_COMMON_UPDATEOBJECT, so that the client can order them.
    double m_ElapsedTime;
    unsigned int m_PlayerID;
    Vector m_Position;

public:
    // Follows an object.
    SystemTrackedObject* AddTrackedObject(CSrvGameObject* obj);

    // Whether the object is near enough for the client. Always true in single player, for null
    // and for the player's own objects. The range comes from [Visibility]: by default 2500 for an
    // object without a player, 5000 for another player and 10000 for a member of the group.
    bool ShouldBeVisible(const CSrvGameObject* obj) const;

    // The player's own object is always visible, a followed one when the client knows it, any
    // other by its range.
    bool IsObjectVisible(const CSrvGameObject* obj);

    // Always true in single player.
    bool IsObjectIDVisible(unsigned int objID);

    // Multiplayer: passes the position on to the client, if it knows the object, and to the
    // simulation.
    void SendObjectUpdate(const CommonUpdateObjectInfo* rec);

    // Sends the group of a ship that the player can see.
    void SendGroupChange(unsigned int objID);

    // Adds the players whose objects the client knows. They receive the local chat.
    void CollectCreatedOwners(std::set<unsigned int>* owners);

    // Sends the cargo of a ship that the client knows (FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE).
    void SendRemoteCargoUpdate(const CSrvGameObject* obj);

    // Stops following the object and tells the client when it knows the object. true when it was
    // followed. The client is also told about the player's own object and about a solar that was
    // not followed.
    bool OnObjectDestroyed(const CSrvGameObject* obj, DestroyType kind);

    // Sends primaryRecord when the player sees the object or it is a trade-lane ring. For another
    // solar deferredRecord is sent, or the damage waits when that list is empty. For any other
    // object nothing is sent.
    void DamageObject(unsigned int objID, const DamageList* primaryRecord, const DamageList* deferredRecord);

    // Multiplayer only: creates objects that have come into range on the client, destroys those
    // that have left it, sends the positions of the others and the damage that waits. The steps
    // stop when the client's connection has no more bandwidth (BANDWIDTH_CEILING in
    // Observer.cpp).
    void Update(double dt);

    // Stops following the object, forgets the damage that waits and sends
    // FLPACKET_SERVER_SYSTEM_SWITCH_OUT when the client knows the object or it is the player's
    // ship.
    void OnObjectLeftSystem(const unsigned int* objID, const unsigned int* destination);

    // Stops following the object and sends FLPACKET_SERVER_LAND when the client knows the object
    // or it is the player's ship. In multiplayer the player is saved first when it is his ship.
    // dockTargetID is 0 for no dock target.
    void OnObjectLanded(const unsigned int* objID, const unsigned int* dockTargetID,
                          const unsigned int* baseID);

    // Follow a new object and create it on the client. Nothing happens when m_ShipGone is set or
    // the object is destroyed. In multiplayer ships, loot and objects out of range are created
    // later by Update. The player's own ship is left out.
    void CreateShipForPlayer(CShipCreateInfo* info, CSrvGameObject* obj);

    // A solar is not followed. It is sent when it is in range or info->Dynamic is set.
    void CreateSolarForPlayer(const CSolarCreateInfo* info, const CSrvGameObject* obj);

    // In multiplayer the player must see both the sender and the receiver.
    void SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                   const Costume& cost, unsigned int captionIDs, const unsigned int* textIDs,
                   int textCount, unsigned int permutationIDs, float duration);
    void CreateCounterForPlayer(const ServerCreateProjectileInfo* payload, CSrvGameObject* obj);
    void CreateMineForPlayer(const ServerCreateProjectileInfo* payload, CSrvGameObject* obj);

    // All objects of the range are created; for guided munitions only the first one.
    void CreateLootForPlayer(const ServerCreateLootRequest* payload, CSrvGameObject* const* first,
                                CSrvGameObject* const* last);
    void CreateGuidedForPlayer(const ServerCreateGuidedInfo* payload, CSrvGameObject* const* first, CSrvGameObject* const* last);

    // In multiplayer only when the player sees the mine.
    void SendMineExplosion(const MineExplosion* rec);

    std::list<SystemTrackedObject*>::iterator FindByID(unsigned int objID);

    std::list<SystemTrackedObject*>::iterator FindByPointer(const CSrvGameObject* obj);
};

// A ship that has docked and waits for ProcessDockQueue. Target is null when the player lands at
// once (IServerImpl::Dock). Land is false for the moor docking spheres.
struct SystemDockEntry
{
    BaseWatcher Object;
    BaseWatcher Target;
    unsigned int BaseID;
    bool Land;

    SystemDockEntry() : BaseID(0), Land(false) {}
    // The watchers register again; a copy of their links would be wrong.
    SystemDockEntry(const SystemDockEntry& other)
        : BaseID(other.BaseID), Land(other.Land)
    {
        Object.Set(other.Object.Target());
        Target.Set(other.Target.Target());
    }
    SystemDockEntry& operator=(const SystemDockEntry&) = delete;

    // null when the object no longer exists.
    static CSrvGameObject* WatchedObject(const BaseWatcher& watcher);
};

// The state of one star system, an entry of SysDB::g_SysMap. It has no virtual destructor.
class CStarSystem : public IObjDB // retail: StarSystem
{
public:
    CStarSystem();
    // For the insertion into the map. The object lists of the copy are empty.
    CStarSystem(const CStarSystem& other) = default;
    ~CStarSystem();
    CStarSystem& operator=(const CStarSystem&) = delete;

    // Must be called after the insertion into the map.
    void Init(unsigned int systemID);

    // Goes on from cursor. Unlike FindObject it finds beams too.
    IObjRW* __thiscall GetNext(ObjDBCursor* cursor) override;
    IObjRW* __thiscall FindByID(const unsigned* objectID) override;
    Universe::ISystem* __thiscall GetZoneDB() const override;
    // The same partition of the solars for every mask.
    ISpatialPartition* __thiscall GetBucket(unsigned typeMask) const override;

    // Does not search m_Beams, m_DockingSolars and m_Deferred. null for an id without value bits.
    CSrvGameObject* FindObject(unsigned int id);

    // Searches only the list of the type; -1 searches as above.
    CSrvGameObject* FindObject(unsigned int id, unsigned int typeMask);

    Universe::ISystem* GetSystemInfo() const { return m_SystemInfo; }

private:
    void UpdateObjects(float step);

    // Calls send(playerID) for every player who sees the object. skipPlayerID can be 0.
    template <typename Send>
    void ForEachViewer(unsigned int objID, unsigned int skipPlayerID, Send send)
    {
        for (CObserver& view : m_Players)
        {
            if (view.GetPlayerID() != skipPlayerID && view.IsObjectIDVisible(objID))
                send(view.GetPlayerID());
        }
    }

    // A ship enters or leaves a trade lane: tells the controllers and the AI ships. Returns the
    // player of the ship, 0 for an AI ship.
    unsigned int ReportTradelane(const pub::Controller::TradelaneMessage& message,
                                 const BehaviorTradelaneEvent& event);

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
    // Multiplayer: the ids of the destroyed solars of the system file, which every client builds
    // again when it loads the system. Not in the original.
    std::vector<unsigned int> m_DestroyedSolars;

public:
    bool Loaded;

    // Without excludeID.
    SERVER_API unsigned int CountPlayers(unsigned int excludeID) const;  // retail: count_players

    // Removes the observer of the player and destroys his ships (DESTROY_VANISH).
    void RemovePlayer(unsigned int sessionID);

    // The player leaves for destSystemID (0: leaves the game). Without a player a single player
    // system is unloaded.
    void PlayerSwitchedOut(unsigned int sessionID, unsigned int destSystemID);

    // true also when nothing has changed. A change is sent to every player who sees the object,
    // for a solar to all.
    bool ActivateObject(CSrvGameObject* obj, bool on, unsigned int index);

    // Creates loot at pos with a random velocity. containerArchID 0 or an unknown one takes the
    // container of the contents. Nothing happens for unknown contents.
    void SpawnMinedLoot(const Vector& pos, unsigned int containerArchID,
                          unsigned int contentsArchID, int count);

    // Tells the players who see the ship, except skipPlayerID. Each gets only the targets that he
    // sees.
    void SendTractorObjects(const unsigned int& skipPlayerID, const TractorObjectsInfo& info);

    // The ship takes up to space units of the loot. The condition of the loot becomes the health
    // of the cargo; a commodity that decays loses hit points when it is taken completely. Loot
    // without units is destroyed. Sends LOOT_ACQUIRED and FLPACKET_SERVER_ITEMTRACTORED.
    void TractorLoot(::CSrvLoot* lootObj, CSrvEqObj* ship, unsigned int space, unsigned short tractorID);

    // Removes the items from the player's equipment and sends FLPACKET_SERVER_USE_ITEM.
    void UseItem(const CSrvGameObject* obj, unsigned short equipID, int count);

    // Moves the ship and passes the position on to the other players.
    void SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID);

    // Writes the ids of ships and solars of typeMask within radius of pos and returns their
    // number. A negative radius takes all.
    unsigned int ScanObjects(unsigned int* outIDs, unsigned int maxCount, const Vector* pos,
                              float radius, unsigned int typeMask);

    // Loads the system when necessary, adds an observer for the player and sends the objects. In
    // single player the client gets everything at once. In multiplayer it gets the dynamic solars
    // and the damage, reputation, targets and active states of all solars; ships and loot follow
    // when they come into range. An id without value bits is refused.
    void AddPlayer(unsigned int sessionID);
    // The parts of AddPlayer, in this order.
    void SyncSolarsToPlayer(unsigned int sessionID);
    // Removes the destroyed solars of the system file for a player who enters the system. Not in the
    // original, like the next one.
    void SendDestroyedSolars(unsigned int sessionID) const;
    // Adds a destroyed solar of the system file to m_DestroyedSolars. The players in the system
    // learn of it from their observers.
    void RecordDestroyedSolar(const CSrvGameObject* obj);
    void SyncShipsToPlayer(CObserver* view, unsigned int sessionID, bool single);
    void SyncLootToPlayer(CObserver* view, unsigned int sessionID, bool single);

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
    ::CSrvShip* CreateShip(const CShipCreateRequest& req);

    // Called while the object is being destroyed. The player's own ship ends his trade and sends
    // SPACE_EXIT; then all observers are told.
    void OnObjectDestroyed(const CSrvGameObject* obj, DestroyType kind);

    // By the nickname. null for an unknown one.
    CSrvGameObject* FindSolar(const unsigned int* nicknameID) const;

    // Wraps an existing asteroid or mine of the asteroid fields.
    SrvAsteroid::CSrvMedAsteroid* CreateMedAsteroid(const unsigned int& objID);
    SrvAsteroid::CSrvMedMine* CreateMedMine(const unsigned int& objID);

    void SendMineExplosion(const MineExplosion& rec);

    // Damages the objects within the radius of the explosion and pushes those without a player.
    // At most 60 parts are found. An object is damaged only once. Without g_AllowPvp players do
    // not damage each other. The exploding object and SkipCollisionGroup are left out.
    void Explode(const ExplosionDamageEvent& blast);

    // A munition has hit an object. Without g_AllowPvp players do not damage each other.
    void MunitionCollision(const SPMunitionCollisionInfo& info);

    // One object for each record.
    void CreateLoot(unsigned int sourceObjID, LootCreateKind mode, const FLootRecord* records, int count);

    // Tells every ship and solar that an object has left.
    void NotifyObjectLeft(unsigned int objID);

    // Without g_AllowPvp players do not damage each other. target can be null.
    void CollisionDamage(const CollisionDamageInfo& rec, CSrvGameObject* target);

    // Destroys the object, unless it is invincible.
    void BadlandsCollision(const SPBadLandsObjCollisionInfo& info);

    // Adds the solars that belong to baseID. 0 takes all with a base, and jump gates, jump holes
    // and airlock gates without one.
    void CollectDockableSolars(std::list<CSrvGameObject*>& out, unsigned int baseID);

    // Sends a comm message to the players who take part or, with broadcast, are within 10000 of
    // the sender.
    void SendComm(unsigned int senderID, unsigned int receiverID, unsigned int voiceID,
                   const Costume& cost, unsigned int captionIDs, const unsigned int* textIDs,
                   int textCount, unsigned int permutationIDs, float duration, bool broadcast);

    // To the players who see the object.
    void BroadcastFuse(const ServerBurnFuseInfo& info);

    // These functions tell the players who see the object about a change. sourceClient is the
    // player who asked for it and is left out.
    void NotifyActivateEquip(const unsigned int& objID, const unsigned short& equipID,
                               bool activate, const int& sourceClient);
    void NotifyCruise(const unsigned int& objID, bool engage, bool instant,
                       const int& sourceClient);
    void NotifyThrusters(const unsigned int& objID, bool activate, const int& sourceClient);
    void NotifySetTarget(const unsigned int& objID, const unsigned short& subObjID,
                           const IObjRW* target, const unsigned short& subTarget,
                           const int& sourceClient);
    // Removes the cargo from the player's equipment too.
    void NotifyJettison(const CSrvGameObject* obj, unsigned short equipID, int count);
    // A ship has gone into a base, gate or trade lane. Tells the NPC ships, the controllers
    // (DOCK_COMPLETE) and the observers. A player's ship becomes invincible in a jump gate or
    // hole. In multiplayer an NPC ship leaves the system 12 seconds later through a gate or hole,
    // otherwise at once. Nothing happens when the ship is already leaving.
    void CompleteDock(CSrvGameObject* shipObj, const CSrvGameObject* dock);

    // A ship comes into the system. jumpObj can be null. NPC ships fly out of the gate, hole or
    // airlock.
    void ArriveShip(CSrvGameObject* obj, const CSrvGameObject* jumpObj, const Vector& pos, const Matrix& orient);

    // Takes the ship out of the system without destroying it; it can enter another one with
    // outParms.
    void RemoveShip(CSrvGameObject* obj, PhySys::CreateParms* outParms);

    // Puts a ship from another system at the position. parms comes from RemoveShip and must not
    // be null.
    void AddShip(CSrvGameObject* obj, PhySys::CreateParms* parms, const Vector& pos, const Matrix& orient);

    // Only for NPC ships; a player's ship is refused with an error in the log.
    void Launch(CSrvGameObject* shipObj, const CSrvGameObject* dock, int dockPortIndex);
    // Sends TRADELANE_ENTER and tells the NPC ships and the players.
    void NotifyGoTradelane(unsigned int shipID, unsigned int entranceID, unsigned int secondRingID,
                             bool midLane, float spawnOffset);
    // Sends TRADELANE_EXIT and tells the NPC ships and the players.
    void NotifyStopTradelane(unsigned int shipID, unsigned int entranceID, unsigned int exitID);

    // Removes one node of the object.
    void RemoveDockingSolar(const CSrvGameObject* obj);

    // Adds a node, also when the object is already in the list. Only for solars.
    void AddDockingSolar(CSrvGameObject* obj);

    // Moves the solar to m_Deferred, which deletes it later. false when it is not in the system.
    bool RemoveSolar(CSrvGameObject* obj);

    // Create what an equipment has launched.
    void CreateMine(const ServerLaunchRecord& rec);
    void CreateCounterMeasure(const ServerLaunchRecord& rec);
    void CreateGuided(const ServerLaunchRecord& rec);
    void CreateBullet(const ServerBulletRecord& rec);
    // target is relative to the locked target, if there is one.
    void NotifyFireWeapon(const unsigned int& objID, const std::vector<unsigned short>& equipIDs,
                            const Vector& target, int sourceClient);

    // Change the cargo of a ship in space and copy the change into the player's equipment.
    unsigned short AddCargo(CSrvGameObject* obj, unsigned int archID, unsigned int count,
                             float health, bool mission);
    void RemoveCargo(const CSrvGameObject* obj, unsigned short equipID, int count);

    // Deletes all objects and observers and the physics of the system. Loaded stays set and
    // m_DockingSolars keeps its nodes.
    void Unload();

    // target can be null. Copies *baseID and *land.
    void QueueDock(const CSrvGameObject* object, const CSrvGameObject* target,
                    const unsigned int* baseID, const bool* land);

    // Sends SYSTEM_UNLOADED and unloads the system, if it is loaded.
    void Shutdown();

    // To all observers.
    void SendGroupChange(unsigned int objID);

    // To all observers except the owner of the ship.
    void SendRemoteCargoUpdate(const CSrvGameObject* obj);

    // Nothing happens when the player is not in the system.
    void CollectCreatedOwners(unsigned int playerID, std::set<unsigned int>* owners);

    // An object has been damaged: copies the damage of a player's ship into PlayerData and tells
    // the observers. For a solar, players who do not see it get only the entries of parts that
    // are gone.
    void DamageObject(const CSrvGameObject* obj, const DamageList* damage);

    void ProcessCollisions();

    // The object and part of one side of a collision.
    void ResolveCollisionSide(const CObject* part, unsigned int partID, CSrvGameObject** outObj,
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
    typedef std::map<unsigned int, CStarSystem> SysMapType;
    extern SERVER_API SysMapType g_SysMap;  // retail: SysMap
}

// null for an unknown system.
CStarSystem* SysDB_LookupSystem(unsigned int systemID);

// Creates an entry for every system of the Universe.
void SysDB_Initialize();

// Multiplayer: loads every system, unless [Server] preload_systems is off. The controllers must be
// ready. A system stays loaded until SysDB_Shutdown.
void SysDB_PreloadSystems();

void SysDB_Shutdown();

// "Allow Players to Harm Other Players" of FLServer; set at the start of the server.
extern bool g_AllowPvp;

// The last object that Server_LookupGameObject has found, and its system. The object is null when
// it no longer exists.
struct BaseWatcher;
extern BaseWatcher g_LookupCacheObject;
extern CStarSystem* g_LookupCacheSystem;

// Does nothing for another object.
void Server_LookupCacheForget(const unsigned int& objID);

