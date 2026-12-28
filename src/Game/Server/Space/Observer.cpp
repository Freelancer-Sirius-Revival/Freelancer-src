// CObserver: decides what the client of a player sees, and tells it about new, moved, damaged and
// destroyed objects.
//
// Retail: Server.dll, Server\space\Observer.cpp, class Observer.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Server/PlayerData.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/Object.h"
#include "Common/IBehaviorManager.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Archetype.h"
#include "Server/CreateInfo.h"
#include "SrvGameObject.h"
#include "Server/StarSystem.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"
#include "../ServerInternal.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/DecompExtended.h"

#include <cstdlib>
#include <list>
#include <vector>

// Helpers local to this file.
namespace
{
    // The relative health of an undamaged part is at most 1, so this takes all parts.
    constexpr float FULL_DAMAGE_LIST_CEILING = 2.0f;

    // Nothing more is sent in an update once the connection is this busy. In single player it is
    // never busy.
    double const BANDWIDTH_CEILING = 0.9;

    bool HasBandwidth(GameClientID playerID)
    {
        return g_ClientInterface->GetLinkSaturation(playerID) < BANDWIDTH_CEILING;
    }
} // namespace

// Retail: 0x06cf51e0
CObserver::CObserver(GameClientID playerID)
    : m_Tracked()
    , m_PendingDamageIDs()
{
    m_ShipGone = false;
    m_ElapsedTime = 0.0;
    m_PlayerID = playerID;
    m_Position = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06cf52d0
CObserver::~CObserver()
{
}

// Helpers local to this file.
namespace
{
    // The client also needs the targets of the ship and of its guns.
    void SendShipTargets(GameClientID playerID, CShip const* ship)
    {
        IObjRW const* const target = ship->GetTarget();
        unsigned short const subTarget = ship->GetSubTarget();
        if (target != nullptr)
        {
            SetTargetInfo msg;
            msg.ObjectID = ship->GetID();
            msg.SubObjID = SUBOBJ_ID_NONE;
            msg.TargetObjectID = target->GetID();
            msg.TargetSubObjID = subTarget;
            g_ClientInterface->SendCommonSetTarget(playerID, msg);
        }

        // the traversal returns only guns
        EquipTraverser walk(EQUIP_TYPE_GUN);
        while (CEGun const* const gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk)))
        {
            CSimple* gunTarget = nullptr;
            unsigned short gunSub = SUBOBJ_ID_NONE;
            gun->GetTarget(gunTarget, gunSub);
            if (gunTarget == nullptr)
                continue;

            SetTargetInfo msg;
            msg.ObjectID = ship->GetID();
            msg.SubObjID = gun->GetID();
            msg.TargetObjectID = gunTarget->GetID();
            msg.TargetSubObjID = gunSub;
            g_ClientInterface->SendCommonSetTarget(playerID, msg);
        }
    }
} // namespace

// Sends the packet that creates the object, and its targets.
void CObserver::SendObjectCreation(GameClientID playerID, CSrvGameObject const* obj)
{
    CObject* const raw = obj != nullptr ? obj->Cobj() : nullptr;
    if (raw == nullptr)
        return;

    bool const isCounter = IsObjectClass(raw, CObject::CLASS_COUNTER_MEASURE);
    if (IsObjectClass(raw, CObject::CLASS_LOOT))
    {
        CLoot* const loot = static_cast<CLoot*>(raw);
        ServerLootDesc desc;
        desc.NameOverride = 0;
        ServerLootDescFill(&desc, loot);
        desc.MarkedBy = obj->IsMarkedBy(playerID);

        ServerCreateLootRequest req;
        req.OwnerID = loot->GetOwner();
        req.Kind = LOOT_CREATE_EXISTING;
        req.Items = &desc;
        req.Count = 1;

        g_ClientInterface->SendServerCreateLoot(playerID, req);
    }
    else if (IsObjectClass(raw, CObject::CLASS_SHIP))
    {
        CShip* const ship = static_cast<CShip*>(raw);
        CShipCreateInfo info;
        CShipCreateInfoFill(&info, ship);

        info.PlayerVibeHandle = g_Players[playerID].RepVibe;
        info.MarkedBy = obj->IsMarkedBy(playerID);

        g_ClientInterface->SendServerCreateShip(playerID, info);

        SendShipTargets(playerID, ship);
    }
    else if (isCounter || IsObjectClass(raw, CObject::CLASS_MINE))
    {
        ServerCreateProjectileInfo info;
        info.AngularVelocity = {0.0f, 0.0f, 0.0f};
        ServerCreateProjectileInfoFill(&info, static_cast<CProjectile*>(raw));
        if (isCounter)
            g_ClientInterface->SendServerCreateCounter(m_PlayerID, info);
        else
            g_ClientInterface->SendServerCreateMine(playerID, info);
    }
    else if (IsObjectClass(raw, CObject::CLASS_GUIDED))
    {
        CGuided* const guided = static_cast<CGuided*>(raw);
        ServerCreateGuidedInfo info;
        ServerCreateGuidedInfoFill(&info, guided);

        g_ClientInterface->SendServerCreateGuided(m_PlayerID, info);

        IObjRW const* const target = static_cast<IObjRW*>(guided->GetTarget());
        if (target != nullptr)
        {
            SetTargetInfo msg;
            msg.ObjectID = guided->GetID();
            msg.SubObjID = SUBOBJ_ID_NONE;
            msg.TargetObjectID = target->GetID();
            msg.TargetSubObjID = guided->GetSubTarget();
            g_ClientInterface->SendCommonSetTarget(playerID, msg);
        }
    }
}

// An object without a packet of its own also counts as created.
void CObserver::CreateOnClient(SystemTrackedObject* record)
{
    SendObjectCreation(m_PlayerID, record->Object);
    record->CreatedOnClient = true;
    record->Simulation.Reset();
}

// Orders the updates by the time since the last one, the oldest first. An object out of sight is
// removed from the client instead.
void CObserver::QueuePositionUpdate(GameClientID playerID, SystemTrackedObject* record, TrackedList& pending)
{
    CSrvGameObject const* const obj = record->Object;
    if (!ShouldBeVisible(obj))
    {
        ServerDestroyObjectInfo msg;
        msg.ObjectID = obj->GetID();
        msg.DestroyType = DESTROY_VANISH;
        g_ClientInterface->SendServerDestroyObject(playerID, msg);
        record->CreatedOnClient = false;
        return;
    }

    Vector const& position = obj->GetPosition();
    Quaternion const orient = MatrixToQuaternion(obj->GetOrientation());

    // The clients of the players report their own ships.
    if (obj->Csimple()->GetOwnerPlayer() != NO_CLIENT_ID)
        return;
    if (!record->Simulation.CheckForSync(m_Position, position, orient))
        return;

    double const age = record->Simulation.GetSimulationTime();
    TrackedList::iterator where = pending.begin();
    for (; where != pending.end(); ++where)
    {
        if ((*where)->Simulation.GetSimulationTime() <= age)
            break;
    }
    pending.insert(where, record);
}

// The prediction goes on from the same position.
void CObserver::SendPositionUpdate(GameClientID playerID, SystemTrackedObject* record)
{
    CSrvGameObject const* const obj = record->Object;

    Vector const& position = obj->GetPosition();
    Quaternion const orient = MatrixToQuaternion(obj->GetOrientation());

    CommonUpdateObjectInfo msg;
    msg.ObjectID = obj->GetID();
    msg.Throttle = 0.0f;
    msg.Orientation = orient;
    msg.Position = position;
    msg.Timestamp = (float)m_ElapsedTime;
    msg.State = (unsigned char)BEHAVIOR_NONE;

    CObject const* const raw = obj->Cobj();
    CShip const* const ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
    if (ship != nullptr)
    {
        msg.Throttle = ship->GetThrottle();
        msg.State = (unsigned char)obj->GetBehaviorID();
    }

    g_ClientInterface->SendCommonUpdateObject(playerID, msg);
    record->Simulation.RemoteUpdate(position, orient, m_ElapsedTime);
}

// An object out of sight keeps waiting.
void CObserver::RetryPendingDamage(GameClientID playerID)
{
    std::vector<CSrvGameObject*> retry;
    for (WorldObjectID id : m_PendingDamageIDs)
    {
        CSrvGameObject* const obj = Server_LookupGameObject(id);
        if (obj != nullptr && ShouldBeVisible(obj))
            retry.push_back(obj);
    }

    for (CSrvGameObject const* obj : retry)
    {
        if (!HasBandwidth(playerID))
            return;

        DamageList damage;
        damage.SetCause(DamageCause::INITIAL_SYNC);

        obj->GetDamageList(damage, FULL_DAMAGE_LIST_CEILING);
        if (!damage.Entries.empty())
            g_ClientInterface->SendServerDamageObject(playerID, obj->GetID(), damage);

        m_PendingDamageIDs.erase(obj->GetID());
    }
}

// Multiplayer only. New objects come first, then the oldest positions, then damage, as long as
// the connection is free.
// Retail: 0x06cf53e0
void CObserver::Update(double dt)
{
    if (SinglePlayer())
        return;

    GameClientID const playerID = m_PlayerID;
    m_ElapsedTime += dt;
    CSrvGameObject const* const self = Server_LookupGameObject(g_Players[playerID].ShipObjectID);
    if (self != nullptr)
        m_Position = self->GetPosition();

    // All predictions advance, also when nothing can be sent.
    TrackedList uncreated;
    TrackedList created;
    TrackedList pending;
    for (std::unique_ptr<SystemTrackedObject> const& tracked : m_Tracked)
    {
        SystemTrackedObject* const record = tracked.get();
        if (record->CreatedOnClient)
        {
            created.push_back(record);
            record->Simulation.Doit(dt);
        }
        else
            uncreated.push_back(record);
    }

    if (!HasBandwidth(playerID))
        return;
    for (SystemTrackedObject* record : uncreated)
    {
        CSrvGameObject const* const obj = record->Object;
        if (!ShouldBeVisible(obj))
            continue;
        if (!HasBandwidth(playerID))
            return;

        CreateOnClient(record);
        created.push_back(record);
    }

    for (SystemTrackedObject* record : created)
    {
        if (!HasBandwidth(playerID))
            return;
        QueuePositionUpdate(playerID, record, pending);
    }

    for (SystemTrackedObject* record : pending)
    {
        if (!HasBandwidth(playerID))
            return;
        SendPositionUpdate(playerID, record);
    }

    if (HasBandwidth(playerID))
        RetryPendingDamage(playerID);
}

// The prediction uses the update even when the client does not know the object.
// Retail: 0x06cf65b0
void CObserver::SendObjectUpdate(CommonUpdateObjectInfo const* rec)
{
    if (SinglePlayer())
        return;

    for (std::unique_ptr<SystemTrackedObject> const& tracked : m_Tracked)
    {
        if (tracked->Object->GetID() != rec->ObjectID)
            continue;

        if (tracked->CreatedOnClient)
            ::g_ClientInterface->SendCommonUpdateObject(m_PlayerID, *rec);

        tracked->Simulation.RemoteUpdate(rec->Position, rec->Orientation,
                                         (double)rec->Timestamp);
        return;
    }
}

// Helpers local to this file.
namespace
{
    bool IsDeadBeforeCreation(CSrvGameObject const* obj, char const* kind)
    {
        if (!obj->IsDestroyed())
            return false;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s(%d) 'dead' before creation packet sent.",
              __FILE__, __LINE__, kind, (unsigned int)obj->GetID());
        return true;
    }
} // namespace

// These tell the client to create an object.

// In multiplayer the ship is only added; Update creates it on the client when it is near.
// Retail: 0x06cf6630
void CObserver::CreateShipForPlayer(CShipCreateInfo* info, CSrvGameObject* obj)
{
    GameClientID const ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    // the client has its own ship already
    if (ownerPlayer == m_PlayerID)
        return;

    if (m_ShipGone)
        return;

    if (IsDeadBeforeCreation(obj, "Ship"))
        return;

    AddTrackedObject(obj);

    if (!SinglePlayer())
        return;

    info->PlayerVibeHandle = g_Players[m_PlayerID].RepVibe;

    g_ClientInterface->SendServerCreateShip(m_PlayerID, *info);
}

// Solars are not tracked. A dynamic solar is sent at any distance.
// Retail: 0x06cf66f0
void CObserver::CreateSolarForPlayer(CSolarCreateInfo const* info, CSrvGameObject const* obj)
{
    if (m_ShipGone)
        return;
    if (!ShouldBeVisible(obj) && !info->Dynamic)
        return;
    g_ClientInterface->SendServerCreateSolar(m_PlayerID, *info);
}

// Only when the client knows the object.
// Retail: 0x06cf6730
void CObserver::SendRemoteCargoUpdate(CSrvGameObject const* obj)
{
    OwnedTrackedList::iterator const node = FindByPointer(obj);
    if (node == m_Tracked.end())
        return;
    if (!(*node)->CreatedOnClient)
        return;

    EquipDescVector items;
    CObject const* const cobj = obj->Cobject();
    CShip const* ship = ObjectCast<CShip>(cobj, CObject::CLASS_SHIP);
    ship->GetEquipDescList(items);
    g_ClientInterface->SendServerRemoteObjectCargoUpdate(m_PlayerID, ship->GetID(), items, 1);
}

// Constants local to this file.
namespace
{
    // Solars without waypoints. The client reads them from the file of the system, so it must be
    // told of their destruction at any distance.
    unsigned int const SOLAR_TYPE_BITS = OBJ_SOLAR_NO_WAYPOINT_MASK;
} // namespace

// Whether the object was tracked.
// Retail: 0x06cf6820
bool CObserver::OnObjectDestroyed(CSrvGameObject const* obj, DestroyType kind)
{
    ServerDestroyObjectInfo wire;
    wire.ObjectID = obj->GetID();
    wire.DestroyType = (unsigned int)kind;

    OwnedTrackedList::iterator const node = FindByID(wire.ObjectID);

    if (node == m_Tracked.end())
    {
        // the own ship of the player
        GameClientID const ownerPlayer = obj->Csimple()->GetOwnerPlayer();
        if (ownerPlayer == m_PlayerID)
        {
            g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
            return false;
        }

        if ((obj->GetTypeBits() & SOLAR_TYPE_BITS) != 0)
        {
            g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
        }
        return false;
    }

    if ((*node)->CreatedOnClient)
    {
        g_ClientInterface->SendServerDestroyObject(m_PlayerID, wire);
    }

    m_Tracked.erase(node);
    return true;
}

// Damage of a solar out of sight is sent later, when the player sees it. Damage of other objects
// out of sight is dropped.
// Retail: 0x06cf6950
void CObserver::DamageObject(WorldObjectID objID, DamageList const* primaryRecord,
                             DamageList const* deferredRecord)
{
    CSrvGameObject const* const obj = Server_LookupGameObject(objID);
    if (obj == nullptr)
        return;

    CSimple const* const solar = ObjectCast<CSimple>(obj->Cobj(), CObject::CLASS_SOLAR);

    // The state of a trade lane ring matters at any distance.
    if (IsObjectVisible(obj) || (solar != nullptr && (solar->GetType() & OBJ_TRADELANE_RING) != 0))
    {
        g_ClientInterface->SendServerDamageObject(m_PlayerID, objID, *primaryRecord);
        return;
    }

    if (solar == nullptr)
        return;
    if (deferredRecord->Count != 0)
        g_ClientInterface->SendServerDamageObject(m_PlayerID, objID, *deferredRecord);
    else
        m_PendingDamageIDs.insert(objID);
}

// In multiplayer the player must see both ships.
// Retail: 0x06cf6ac0
void CObserver::SendComm(WorldObjectID senderID, WorldObjectID receiverID, VoiceProfileID voiceID,
                         Costume const& cost, unsigned int captionIDs, VoiceLineID const* textIDs,
                         int textCount, unsigned int permutationIDs, float duration)
{
    if (!SinglePlayer())
    {
        if (!IsObjectVisible(Server_LookupGameObject(senderID)))
            return;
        if (!IsObjectVisible(Server_LookupGameObject(receiverID)))
            return;
    }

    bool const receiverIsOwnShip =
        receiverID == g_Players[m_PlayerID].ShipObjectID;
    g_ClientInterface->SendServerSendComm(m_PlayerID, senderID, receiverID, voiceID,
                                           cost, captionIDs, textIDs, textCount, permutationIDs, duration,
                                           receiverIsOwnShip);
}

// Retail: 0x06cf6bc0
void CObserver::CreateCounterForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj)
{
    if (m_ShipGone || IsDeadBeforeCreation(obj, "CounterMeasure"))
        return;
    if (TrackAndShow(obj))
        g_ClientInterface->SendServerCreateCounter(m_PlayerID, *payload);
}

// For all loot in [first, last). In multiplayer Update creates it later.
// Retail: 0x06cf6c50
void CObserver::CreateLootForPlayer(ServerCreateLootRequest const* payload, CSrvGameObject* const* first,
                                      CSrvGameObject* const* last)
{
    if (m_ShipGone)
        return;

    for (CSrvGameObject* const* it = first; it != last; ++it)
    {
        CSrvGameObject* const obj = *it;

        if (obj->IsDestroyed())
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Loot(%d) 'dead' before creation packet sent.",
                  __FILE__, __LINE__, (unsigned int)obj->GetID());
            return;
        }

        // The items have the order of [first, last).
        payload->Items[it - first].MarkedBy = obj->IsMarkedBy(m_PlayerID);

        AddTrackedObject(obj);
    }

    if (!SinglePlayer())
        return;

    g_ClientInterface->SendServerCreateLoot(m_PlayerID, *payload);
}

// Only uses the first object.
// Retail: 0x06cf6cf0
void CObserver::CreateGuidedForPlayer(ServerCreateGuidedInfo const* payload, CSrvGameObject* const* first,
                                        CSrvGameObject* const* last)
{
    if (m_ShipGone)
        return;

    if (first == nullptr || first == last)
        return;

    if (TrackAndShow(*first))
        g_ClientInterface->SendServerCreateGuided(m_PlayerID, *payload);
}

// Retail: 0x06cf6d60
void CObserver::CreateMineForPlayer(ServerCreateProjectileInfo const* payload, CSrvGameObject* obj)
{
    if (m_ShipGone || IsDeadBeforeCreation(obj, "Mine"))
        return;
    if (TrackAndShow(obj))
        g_ClientInterface->SendServerCreateMine(m_PlayerID, *payload);
}

// Retail: 0x06cf6df0
void CObserver::SendMineExplosion(MineExplosion const* rec)
{
    WorldObjectID const mineID = rec->MineID;
    if (!SinglePlayer())
    {
        CSrvGameObject const* const obj = Server_LookupGameObject(mineID);
        if (!IsObjectVisible(obj))
            return;
    }
    g_ClientInterface->SendServerExplodeAsteroidMine(m_PlayerID, *rec);
}

// After the own ship of the player has left, nothing more is created for him here.
// Retail: 0x06cf6e60
void CObserver::OnObjectLeftSystem(WorldObjectID const* objID, WorldObjectID const* destination)
{
    bool const wasCreatedOnClient = Untrack(*objID);

    if (*objID == g_Players[m_PlayerID].ShipObjectID)
    {
        m_PendingDamageIDs.clear();
        m_ShipGone = true;
    }

    if (!wasCreatedOnClient && !m_ShipGone)
        return;
    ServerSystemSwitchOutInfo wire;
    wire.ShipID = *objID;
    wire.GateID = *destination;
    g_ClientInterface->SendServerSystemSwitchOut(m_PlayerID, wire);
}

// In multiplayer the landing of the own ship also saves the character.
// Retail: 0x06cf6fc0
void CObserver::OnObjectLanded(WorldObjectID const* objID, WorldObjectID const* dockTargetID,
                                UniverseBaseID const* baseID)
{
    bool const wasCreatedOnClient = Untrack(*objID);

    ServerLandInfo wire;
    wire.ShipID = *objID;
    wire.DockID = *dockTargetID;
    wire.BaseID = *baseID;

    // the client does not know the ship
    PlayerData& owner = g_Players[m_PlayerID];
    if (!wasCreatedOnClient && wire.ShipID != owner.ShipObjectID)
        return;

    if (!SinglePlayer() && *objID == owner.ShipObjectID)
        owner.AutoSave();

    g_ClientInterface->SendServerLand(m_PlayerID, wire);
}

// Only for a visible ship.
// Retail: 0x06cf70c0
void CObserver::SendGroupChange(WorldObjectID objID)
{
    CSrvGameObject const* const obj = Server_LookupGameObject(objID);
    if (obj == nullptr)
        return;
    if (!IsObjectVisible(obj))
        return;
    CObject const* const cobj = obj->Cobject();
    if (cobj == nullptr)
        return;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return;
    PlayerGroupID const groupID = static_cast<CShip const*>(cobj)->GroupID;
    g_ClientInterface->SendServerMiscObjUpdateObjectGroup(m_PlayerID, objID, groupID);
}

bool CObserver::TrackAndShow(CSrvGameObject* obj)
{
    SystemTrackedObject* const record = AddTrackedObject(obj);
    if (!ShouldBeVisible(obj))
        return false;
    record->CreatedOnClient = true;
    return true;
}

bool CObserver::Untrack(WorldObjectID objID)
{
    OwnedTrackedList::iterator const node = FindByID(objID);
    if (node == m_Tracked.end())
        return false;
    bool const wasCreatedOnClient = (*node)->CreatedOnClient;
    m_Tracked.erase(node);
    return wasCreatedOnClient;
}

// Always adds a new entry.
// Retail: 0x06cf7140
SystemTrackedObject* CObserver::AddTrackedObject(CSrvGameObject* obj)
{
    SystemTrackedObject* const record = m_Tracked.emplace_back(std::make_unique<SystemTrackedObject>()).get();
    record->Object = obj;

    // in single player the client gets every object at once
    record->CreatedOnClient = SinglePlayer();

    if (record->CreatedOnClient)
        return record;

    Vector const& position = obj->GetPosition();
    Transform const& xform = obj->GetTransform();
    Quaternion const orientation = MatrixToQuaternion(xform.rotation);
    record->Simulation.RemoteUpdate(position, orientation, m_ElapsedTime);

    return record;
}

// Helpers local to this file.
namespace
{
    // Squared distances from [Visibility] of decomp_extended.ini: for NPCs and solars, for other
    // players and for the group.
    constexpr float DEFAULT_NPC_VIEW_DISTANCE = 6500.0f;
    constexpr float DEFAULT_PLAYER_VIEW_DISTANCE = 5000.0f;
    constexpr float DEFAULT_GROUP_VIEW_DISTANCE = 10000.0f;

    float s_ViewRadiusSqUnowned = DEFAULT_NPC_VIEW_DISTANCE * DEFAULT_NPC_VIEW_DISTANCE;
    float s_ViewRadiusSqStranger = DEFAULT_PLAYER_VIEW_DISTANCE * DEFAULT_PLAYER_VIEW_DISTANCE;
    float s_ViewRadiusSqGroupMate = DEFAULT_GROUP_VIEW_DISTANCE * DEFAULT_GROUP_VIEW_DISTANCE;

    const DecompExtended::Key VISIBILITY_KEYS[] = {
        DecompExtended::Float("Visibility", "npc_view_distance", &s_ViewRadiusSqUnowned,
                            DEFAULT_NPC_VIEW_DISTANCE,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance within which a multiplayer client sees an object no player "
                            "owns (NPC ships, solars, loot). Original: 2500.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Float("Visibility", "player_view_distance", &s_ViewRadiusSqStranger,
                            DEFAULT_PLAYER_VIEW_DISTANCE, DecompExtended::SIDE_SERVER, "m",
                            "Distance within which a multiplayer client sees the objects of "
                            "another player.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Float("Visibility", "group_view_distance", &s_ViewRadiusSqGroupMate,
                            DEFAULT_GROUP_VIEW_DISTANCE, DecompExtended::SIDE_SERVER, "m",
                            "Distance within which a multiplayer client sees the objects of a "
                            "group mate; beyond it player_view_distance applies.")
            .AtLeast(0.0)
            .Squared(),
    };

    DecompExtended::Registration s_VisibilityKeysRegistration(VISIBILITY_KEYS);
} // namespace

// By distance only. Always true for the own ship, for null and in single player.
// Retail: 0x06cf7260
bool CObserver::ShouldBeVisible(CSrvGameObject const* obj) const
{
    if (obj == nullptr)
        return true;
    if (SinglePlayer())
        return true;

    GameClientID const ownerPlayer = obj->Csimple()->GetOwnerPlayer();

    if (ownerPlayer == m_PlayerID)
        return true;

    Vector const& objPos = obj->GetPosition();

    float const dx = objPos.x - m_Position.x;
    float const dy = objPos.y - m_Position.y;
    float const dz = objPos.z - m_Position.z;
    float const distSq = dx * dx + dy * dy + dz * dz;

    if (ownerPlayer == NO_CLIENT_ID)
        return distSq <= s_ViewRadiusSqUnowned;

    // A member of the group is visible farther away.
    CPlayerGroup const* const myGroup = g_Players[m_PlayerID].Group;
    if (myGroup != nullptr && myGroup == g_Players[ownerPlayer].Group)
    {
        if (distSq <= s_ViewRadiusSqGroupMate)
            return true;
    }
    return distSq <= s_ViewRadiusSqStranger;
}

// true for an unknown object.
// Retail: 0x06cf7370
bool CObserver::IsObjectIDVisible(WorldObjectID objID)
{
    if (SinglePlayer())
        return true;
    CSrvGameObject const* const obj = Server_LookupGameObject(objID);
    return IsObjectVisible(obj);
}

CObserver::OwnedTrackedList::iterator CObserver::FindByID(WorldObjectID objID)
{
    for (OwnedTrackedList::iterator node = m_Tracked.begin();
         node != m_Tracked.end(); ++node)
    {
        if ((*node)->Object->GetID() == objID)
            return node;
    }
    return m_Tracked.end();
}

CObserver::OwnedTrackedList::iterator CObserver::FindByPointer(CSrvGameObject const* obj)
{
    for (OwnedTrackedList::iterator node = m_Tracked.begin();
         node != m_Tracked.end(); ++node)
    {
        if ((*node)->Object == obj)
            return node;
    }
    return m_Tracked.end();
}

// Whether the client knows the object. For an object that is not tracked the distance decides.
// Retail: 0x06cf73d0
bool CObserver::IsObjectVisible(CSrvGameObject const* obj)
{
    if (obj == nullptr)
        return true;
    if (SinglePlayer())
        return true;

    if (obj->Csimple()->GetOwnerPlayer() == m_PlayerID)
        return true;

    OwnedTrackedList::iterator const node = FindByPointer(obj);
    if (node != m_Tracked.end())
        return (*node)->CreatedOnClient;

    return ShouldBeVisible(obj);
}

bool CObserver::ShowObject(CSrvGameObject const* obj)
{
    if (!SinglePlayer())
    {
        OwnedTrackedList::iterator const node = FindByPointer(obj);
        if (node != m_Tracked.end() && !(*node)->CreatedOnClient && ShouldBeVisible(obj) &&
            HasBandwidth(m_PlayerID))
        {
            CreateOnClient(node->get());
        }
    }
    return IsObjectVisible(obj);
}

// Retail: 0x06cf7440
void CObserver::CollectCreatedOwners(std::set<GameClientID>* owners)
{
    for (std::unique_ptr<SystemTrackedObject> const& record : m_Tracked)
    {
        CSrvGameObject const* const obj = record->Object;
        if (obj == nullptr)
            continue;
        GameClientID const owner = obj->Csimple()->GetOwnerPlayer();
        if (owner == NO_CLIENT_ID)
            continue;
        if (!record->CreatedOnClient)
            continue;
        owners->insert(owner);
    }
}
