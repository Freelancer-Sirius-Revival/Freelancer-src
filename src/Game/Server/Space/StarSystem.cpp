// CStarSystem: loading and unloading, players entering and leaving, the update, the search for
// objects, and the table SysDB. StarSystemObjects.cpp has the objects, StarSystemEvents.cpp has
// docking, the messages to the clients and cargo.
//
// Retail: Server.dll, Server\space\StarSys.cpp, class StarSystem.

#include "Server/Pub.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "IVP/ivp_real_object.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/AsteroidSystem.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Common/IObjDB.h"
#include "DALib/DALib.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Decomp/BitCast.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <vector>
#include <list>
#include <map>
#include <set>
#include <algorithm>
#include "Server/IServerImpl.h"
#include "Server/Controller.h"
#include "Common/AnimDB.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "Common/Solar.h"
#include "Common/DecompExtended.h"

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_OBJECT_UPDATE_RADIUS = 10000.0f;
    constexpr double MAX_MP_STEP_SECONDS = 0.2;
} // namespace

// Helpers local to this file.
namespace
{
    // [Server] object_update_radius of decomp_extended.ini
    float s_ObjectUpdateRadius = DEFAULT_OBJECT_UPDATE_RADIUS;

    const DecompExtended::Key STAR_SYSTEM_KEYS[] = {
        DecompExtended::Float("Server", "object_update_radius", &s_ObjectUpdateRadius, DEFAULT_OBJECT_UPDATE_RADIUS,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance from a player ship within which the server runs objects "
                            "(AI, solar guns, fuses, timers); objects further from every player, "
                            "docking solars excepted, are not updated. One scan holds at most 2048 objects, so a larger radius "
                            "in a crowded system drops objects from the update.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_StarSystemKeysRegistration(STAR_SYSTEM_KEYS);

    // In multiplayer only munitions collide on the server.
    // Retail: 0x06d06c30
    IVP_BOOL __cdecl StarSystem_MPCollisionFilter(IVP_Real_Object* a, IVP_Real_Object* b)
    {
        if (SinglePlayer())
            return IVP_TRUE;
        if (a == nullptr)
            return IVP_TRUE;
        if (b == nullptr)
            return IVP_TRUE;

        CObject* clientA = static_cast<CObject*>(a->client_data);
        if (clientA == nullptr && a->controller_phantom != nullptr)
            return IVP_TRUE;
        if (b->client_data == nullptr && b->controller_phantom != nullptr)
            return IVP_TRUE;

        CObject* clientB = static_cast<CObject*>(b->client_data);

        if (clientA != nullptr && !IsObjectClass(clientA, CObject::CLASS_MUNITION))
            clientA = nullptr;
        if (clientB != nullptr && !IsObjectClass(clientB, CObject::CLASS_MUNITION))
            clientB = nullptr;

        if (clientA != nullptr || clientB != nullptr)
            return IVP_TRUE;
        return IVP_FALSE;
    }
} // namespace

// Retail: 0x06d06ce0
CStarSystem::CStarSystem()
    : m_SystemInfo(nullptr),
      m_Spatial(nullptr),
      Loaded(false)
{
}

// Retail: 0x06ce10f0
Universe::ISystem* __thiscall CStarSystem::GetZoneDB()
{
    return m_SystemInfo;
}

// Retail: 0x06d06e90
ISpatialPartition* __thiscall CStarSystem::GetBucket(unsigned typeMask)
{
    (void)typeMask;
    return m_Spatial;
}

// Retail: 0x06d06ea0
void CStarSystem::Init(unsigned int systemID)
{
    m_SystemInfo = const_cast<Universe::ISystem*>(Universe::GetSystem(systemID));
    if (!SinglePlayer())
    {
        PhySys::g_CollisionFilter = &StarSystem_MPCollisionFilter;
    }
}

// Single player uses the solars and asteroid fields of the client.
// Retail: 0x06d06ed0
void CStarSystem::Load()
{
    if (Loaded)
        return;

    unsigned int const systemID = m_SystemInfo->NicknameID;

    PhySys::Startup(systemID);

    if (SinglePlayer())
    {
        LoadSolars();
        SrvAsteroid::SrvAsteroid_MapSystem(systemID);
    }
    else
    {
        char systemINIPath[MAX_PATH];
        Universe::GetFilename(systemINIPath, m_SystemInfo->File.Value);

        CmnAsteroid::Load(systemID);
        SrvAsteroid::SrvAsteroid_LoadSystem(systemID, systemINIPath);

        INIReader reader;
        if (reader.Open(systemINIPath, false))
        {
            while (reader.ReadHeader())
            {
                if (reader.IsHeader("Object"))
                    LoadObject(reader);
            }
        }
    }

    m_Spatial = NewSpatial("BSP");
    if (m_Spatial != nullptr)
    {
        std::vector<SpatialEntry> entries;
        entries.reserve(m_Solars.CountType(ALL_OBJECT_TYPES));
        for (SystemListNode* node = m_Solars.m_Head; node != nullptr; node = node->Next)
        {
            CSrvGameObject* const obj = node->Data;
            SpatialEntry entry;
            entry.Object = static_cast<IObjRW*>(obj);
            entry.Position = obj->GetPosition();
            entry.Radius = obj->Cobject()->GetRadius();
            entries.push_back(entry);
        }
        m_Spatial->AddArray(entries.data(), (unsigned)entries.size());
    }

    Loaded = true;

    unsigned int eventData = systemID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_LOADED, &eventData);
}

// Loaded is false before the controllers hear of it.
// Retail: 0x06d07130
void CStarSystem::Shutdown()
{
    if (!Loaded)
        return;

    Loaded = false;

    unsigned int systemID = m_SystemInfo->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemID);

    Unload();
}

// Retail: 0x06d07170
void CStarSystem::LoadSolars()
{
    CObject* obj = CObject::FindFirst(CObject::CLASS_SOLAR);
    if (obj != nullptr)
    {
        do
        {
            // AttachExisting takes its own reference.
            obj->AddRef();
            ::CSrvSolar* const wrapper = new ::CSrvSolar();

            CObject* const attached = IsObjectClass(obj, CObject::CLASS_SOLAR) ? obj : nullptr;
            wrapper->AttachExisting(attached);

            wrapper->EnterSystem(this, nullptr);
            wrapper->CheckFuses();
            obj->Release();

            m_Solars.Append(wrapper);

            obj = CObject::FindNext();
        } while (obj != nullptr);

        return;
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
          __FILE__, __LINE__,
          "failed to find any solar objects\n");
}

// Helpers local to this file.
namespace
{
    void StarSystem_DeleteObject(CSrvGameObject* obj)
    {
        delete static_cast<CBase*>(obj);
    }
} // namespace

// Loads the system when necessary. In multiplayer the player gets the solars at once; ships and
// loot follow through his CObserver.
// Retail: 0x06d07e20
void CStarSystem::AddPlayer(unsigned int sessionID)
{
    if (!Loaded)
        Load();

    if (!IsSetID(sessionID))
        return;

    {
        CObserver temp(sessionID);
        m_Players.push_back(temp);
    }

    CObserver* const view = &m_Players.back();

    bool const single = SinglePlayer();

    if (!single)
        SyncSolarsToPlayer(sessionID);

    SyncShipsToPlayer(view, sessionID, single);

    SyncLootToPlayer(view, sessionID, single);
}

// The client has the static solars already and gets only their damage; dynamic solars are
// created. Then follow the reputation, the gun targets and the activations.
void CStarSystem::SyncSolarsToPlayer(unsigned int sessionID)
{
    g_Players.SendSystemID(sessionID, m_SystemInfo->NicknameID);

    int const playerRep = g_Players[sessionID].RepVibe;

    SystemListNode* const solarHead = m_Solars.m_Head;
    if (m_Solars.CountType(ALL_OBJECT_TYPES) != 0)
    {
        for (SystemListNode* solarNode = solarHead; solarNode != nullptr;
             solarNode = solarNode->Next)
        {
            CSrvGameObject* const obj = solarNode->Data;

            CObject* raw = const_cast<CObject*>(obj->Cobject());
            CSolar* solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);

            if (solar != nullptr && solar->IsDynamic())
            {
                CSolarCreateInfo info;
                CSolarCreateInfoFill(&info, solar);
                info.MarkedBy = obj->IsMarkedBy(sessionID);
                g_ClientInterface->SendServerCreateSolar(sessionID, info);
            }
            else
            {
                DamageList damage;
                damage.SetCause(DamageCause::INITIAL_SYNC);
                obj->GetDamageList(damage, 1.0f);
                if (!damage.Entries.empty())
                {
                    g_ClientInterface->SendServerDamageObject(sessionID, obj->GetID(), damage);
                }
            }

            if (solar == nullptr)
                continue;

            ServerSetReputationInfo rep;
            rep.Rank = 0;
            rep.Relations = nullptr;
            rep.RelationCount = 0;
            rep.DisplayName[0] = L'\0';
            rep.VibeHandle = (int)solar->GetVibe();
            ::Reputation::Vibe::AttitudeTowards(rep.VibeHandle, playerRep,
                                                rep.Attitude);
            ::Reputation::Vibe::GetAffiliation(rep.VibeHandle, rep.Affiliation,
                                               false);
            g_ClientInterface->SendServerSetReputation(sessionID, rep);

            EquipTraverser walk(EQUIP_TYPE_GUN);
            for (CEquip* equip = solar->GetEquipManager().Traverse(walk);
                 equip != nullptr;
                 equip = solar->GetEquipManager().Traverse(walk))
            {
                if (!equip->IsFunctioning())
                    continue;
                CSimple* target = nullptr;
                unsigned short targetSub = SUBOBJ_ID_NONE;
                static_cast<CEGun*>(equip)->GetTarget(target, targetSub);
                if (target == nullptr)
                    continue;
                SetTargetInfo msg;
                msg.ObjectID = solar->GetID();
                msg.SubObjID = equip->GetID();
                msg.TargetObjectID = target->GetID();
                msg.TargetSubObjID = targetSub;
                g_ClientInterface->SendCommonSetTarget(sessionID, msg);
            }

            std::vector<bool> states;
            if (!solar->GetActivateState(states))
                continue;
            for (unsigned int index = 0;
                 index < (unsigned int)states.size(); ++index)
            {
                if (!states[index])
                    continue;
                PayloadServerActivateObject activate;
                activate.ObjectID = solar->GetID();
                activate.Activate = 1;
                activate.ActivateParam = index;
                g_ClientInterface->SendServerActivateObject(sessionID, activate);
            }
        }
    }
}

// Single player sends the ships at once; in multiplayer the observer does it later.
void CStarSystem::SyncShipsToPlayer(CObserver* view, unsigned int sessionID, bool single)
{
    SystemListNode* shipNode = m_Ships.m_Head;
    while (shipNode != nullptr)
    {
        SystemListNode* const next = shipNode->Next;
        CSrvGameObject* const obj = shipNode->Data;
        if (single)
        {
            CObject* const raw = obj->Cobj();
            CShip* const ship = ObjectCast<CShip>(raw, CObject::CLASS_SHIP);
            if (ship != nullptr)
            {
                CShipCreateInfo info;
                CShipCreateInfoFill(&info, ship);
                info.MarkedBy = obj->IsMarkedBy(sessionID);
                view->CreateShipForPlayer(&info, obj);
            }
        }
        else if (!obj->IsDestroyed())
        {
            view->AddTrackedObject(obj);
        }
        shipNode = next;
    }
}

void CStarSystem::SyncLootToPlayer(CObserver* view, unsigned int sessionID, bool single)
{
    SystemListNode* const lootHead = m_Loot.m_Head;
    unsigned int const lootCount = m_Loot.CountType(ALL_OBJECT_TYPES);
    if (lootCount == 0)
        return;

    if (single)
    {
        // The owner of the loot is not sent here.
        std::vector<CSrvGameObject*> lootObjs;
        lootObjs.reserve(lootCount);
        std::vector<ServerLootDesc> descs;
        descs.reserve(lootCount);
        for (SystemListNode* lootNode = lootHead; lootNode != nullptr;
             lootNode = lootNode->Next)
        {
            if (descs.size() >= lootCount)
                break;
            CSrvGameObject* const obj = lootNode->Data;
            CObject* const raw = obj->Cobj();
            CLoot* const loot = ObjectCast<CLoot>(raw, CObject::CLASS_LOOT);
            ServerLootDesc desc = {};
            ServerLootDescFill(&desc, loot);
            desc.MarkedBy = obj->IsMarkedBy(sessionID);
            descs.push_back(desc);
            lootObjs.push_back(obj);
        }

        ServerCreateLootRequest req;
        req.OwnerID = 0;
        req.Kind = LOOT_CREATE_EXISTING;
        req.Items = descs.data();
        req.Count = (unsigned char)descs.size();

        if (!descs.empty())
        {
            view->CreateLootForPlayer(&req, &lootObjs[0], &lootObjs[0] + lootObjs.size());
        }
    }
    else
    {
        SystemListNode* lootNode = lootHead;
        while (lootNode != nullptr)
        {
            SystemListNode* const next = lootNode->Next;
            CSrvGameObject* const obj = lootNode->Data;
            if (!obj->IsDestroyed())
            {
                view->AddTrackedObject(obj);
            }
            lootNode = next;
        }
    }
}

// Also destroys the ships of the player.
// Retail: 0x06d08740
void CStarSystem::RemovePlayer(unsigned int sessionID)
{
    for (std::list<CObserver>::iterator view = m_Players.begin(); view != m_Players.end(); ++view)
    {
        if (view->GetPlayerID() != sessionID)
            continue;
        m_Players.erase(view);
        break;
    }

    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        if (obj->Csimple()->GetOwnerPlayer() != sessionID)
            continue;
        if (obj->IsDestroyed())
            continue;
        obj->Destroy(DESTROY_VANISH, obj->GetID());
    }
}

// Single player also unloads the system.
// Retail: 0x06d087f0
void CStarSystem::PlayerSwitchedOut(unsigned int sessionID, unsigned int destSystemID)
{
    RemovePlayer(sessionID);

    g_Players[sessionID].FlushPendingVisits();

    if (destSystemID != 0)
    {
        pub::Controller::SystemExitMessage payload;
        payload.SystemID = m_SystemInfo->NicknameID;
        payload.ToSystemID = destSystemID;
        payload.PlayerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (!SinglePlayer() || !Loaded)
        return;

    Loaded = false;
    unsigned int systemNickname = m_SystemInfo->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemNickname);
    Unload();
}

// A client reports the position of an object. The other players get it.
// Retail: 0x06d0bbc0
void CStarSystem::SPObjUpdate(SPObjUpdateInfo const& info, unsigned int sessionID)
{
    CSimple* ship = nullptr;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Ships.m_Head : node->Next;
        if (node == nullptr)
            return;
        ship = (node->Data != nullptr) ? node->Data->Csimple() : nullptr;
        if (ship->GetID() == info.ObjectID)
            break;
    }

    PhySys::RCSet(ship, info.Position, info.Orientation, info.Timestamp);

    CommonUpdateObjectInfo rec;
    rec.ObjectID = info.ObjectID;
    rec.Orientation = info.Orientation;
    rec.Position = info.Position;
    rec.Timestamp = (float)info.Timestamp;
    BitCopy(rec.Throttle, info.Throttle);
    rec.State = info.State;

    for (CObserver& view : m_Players)
    {
        if (view.GetPlayerID() == sessionID)
            continue;
        view.SendObjectUpdate(&rec);
    }
}

// Retail: 0x06d0bcb0
unsigned int CStarSystem::CountPlayers(unsigned int excludeID) const
{
    unsigned int count = 0;
    for (CObserver const& view : m_Players)
    {
        if (view.GetPlayerID() != excludeID)
        {
            count++;
        }
    }
    return count;
}

// Ships first, then solars, at most maxCount ids.
// Retail: 0x06d0bcd0
unsigned int CStarSystem::ScanObjects(unsigned int* outIDs, unsigned int maxCount, Vector const* pos,
                                      float radius, unsigned int typeMask)
{
    unsigned int count = 0;

    if ((typeMask & OBJ_SHIP_MASK) != 0)
        count = m_Ships.CollectInSphere(outIDs, maxCount, pos, radius, typeMask);

    if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
        return count;

    // The spatial partition needs a radius.
    if (!(radius > 0.0f))
    {
        count += m_Solars.CollectInSphere(outIDs + count, maxCount - count, pos, radius, typeMask);
        return count;
    }

    ISpatialPartition* const bucket = GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    if (bucket == nullptr)
        return count;

    Geometry::Sphere sphere;
    sphere.center = *pos;
    sphere.radius = radius;
    SpatialQueryResult found;
    found.Capacity = (unsigned)_countof(found.Items);
    found.Count = 0;
    bucket->QuerySphere(&sphere, &found);

    for (unsigned int index = 0; index < found.Count; ++index)
    {
        if (count >= maxCount)
            return count;
        IObjRW* const hit = static_cast<IObjRW*>(found.Items[index]);
        unsigned int hitType;
        if (hit->GetType(hitType) != 0)
            continue;
        if ((hitType & typeMask) == 0)
            continue;
        outIDs[count] = hit->GetID();
        ++count;
    }
    return count;
}

// The map belongs to all systems: the first system in a frame empties it, so only its players
// hear of the changes.
void CStarSystem::SendChangedAffiliations()
{
    std::map<unsigned int, unsigned int>* const changed =
        ::Reputation::GetChangedAffiliationClientMap();
    if (changed == nullptr)
        return;

    std::map<unsigned int, unsigned int>::const_iterator it = changed->begin();
    for (; it != changed->end(); ++it)
    {
        unsigned int const client = it->first;
        PlayerData& slot = g_Players[client];
        unsigned int const ship = slot.ShipObjectID;
        int const vibe = slot.RepVibe;
        unsigned int affiliation = NO_AFFILIATION;
        ::Reputation::Vibe::GetAffiliation(vibe, affiliation, false);

        if (ship != 0)
        {
            CSrvGameObject* const obj = Server_LookupGameObject(ship);
            for (CObserver& view : m_Players)
            {
                if (view.IsObjectVisible(obj))
                    g_ClientInterface->SendServerMiscObjUpdateAffiliation(view.GetPlayerID(), ship, affiliation);
            }
        }
        else
        {
            g_ClientInterface->SendServerMiscObjUpdateAffiliation(client, 0, affiliation);
        }
    }

    changed->clear();
}

// Updates the solars near a player, and each only once (GA-071).
void CStarSystem::UpdateNearShips(float step)
{
    ISpatialPartition* const bucket = GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    if (bucket == nullptr)
        return;

    SpatialQueryResult scan;
    scan.Capacity = (unsigned)_countof(scan.Items);
    scan.Count = 0;

    for (CObserver& view : m_Players)
    {
        unsigned int const shipID = g_Players[view.GetPlayerID()].ShipObjectID;
        CSrvGameObject* const ship = Server_LookupGameObject(shipID);
        if (ship == nullptr)
            continue;
        Geometry::Sphere sphere;
        sphere.radius = s_ObjectUpdateRadius;
        sphere.center = ship->GetPosition();
        bucket->QuerySphere(&sphere, &scan);
    }

    SystemListNode* it = nullptr;
    while (m_DockingSolars.Traverse(it, true))
    {
        if (it->Data == nullptr)
            continue;
        if (scan.Count < scan.Capacity)
        {
            scan.Items[scan.Count] = it->Data;
            ++scan.Count;
        }
    }

    if (scan.Count > 1)
    {
        int const count = (int)scan.Count;
        int kept = 0;
        for (int index = 0; index < count; ++index)
        {
            IObjRW* const item = static_cast<IObjRW*>(scan.Items[index]);
            if (item == nullptr)
                continue;
            for (int later = index + 1; later < count; ++later)
            {
                if (scan.Items[later] != item)
                    continue;
                scan.Items[later] = nullptr;
            }
            scan.Items[kept] = scan.Items[index];
            ++kept;
        }
        scan.Count = (unsigned int)kept;
    }

    for (unsigned int index = 0; index < scan.Count; ++index)
    {
        CSrvGameObject* const obj =
            dynamic_cast<CSrvGameObject*>(static_cast<IObjRW*>(scan.Items[index]));
        if (obj != nullptr)
            obj->Update(step);
    }
}

// Dead objects wait in m_Deferred until all lists have run.
void CStarSystem::UpdateObjects(float step)
{
    m_Ships.Tick(step, &m_Deferred);
    m_GuidedMunitions.Tick(step, &m_Deferred);
    UpdateNearShips(step);
    m_Loot.Tick(step, &m_Deferred);
    m_Beams.Tick(step, &m_Deferred);
    m_Mines.Tick(step, &m_Deferred);
    m_CounterMeasures.Tick(step, &m_Deferred);

    CmnAsteroid::Update(this, step);
    SrvAsteroid::SrvAsteroid_UpdateSystem(this);
    m_MedAsteroids.Tick(step, &m_Deferred);
}

// Multiplayer splits the time into steps of at most MAX_MP_STEP_SECONDS. The observers get the
// whole time once.
// Retail: 0x06d0be50
unsigned int CStarSystem::Update(float dt)
{
    float step = dt;
    if (!SinglePlayer() && (double)step > MAX_MP_STEP_SECONDS)
        step = (float)MAX_MP_STEP_SECONDS;

    double const interval = (double)dt;
    double elapsed = 0.0;
    unsigned int steps = 0;
    while (elapsed < interval)
    {
        elapsed += (double)step;
        ++steps;

        UpdateObjects(step);
        DeleteDeferredObjects();
        if (!m_DockQueue.empty())
            ProcessDockQueue();

        // Docking can remove the last player. In single player the client runs the physics.
        if (!SinglePlayer() && !m_Players.empty())
            StepPhysics(step);

        if (interval - elapsed < (double)step)
            step = (float)(interval - elapsed);
    }

    for (CObserver& view : m_Players)
        view.Update(interval);
    SendChangedAffiliations();
    return steps;
}

// Remove makes the position invalid, so the search starts again.
void CStarSystem::DeleteDeferredObjects()
{
    SystemListNode* node = nullptr;
    while (m_Deferred.Traverse(node, true))
    {
        delete static_cast<CBase*>(node->Data);
        m_Deferred.Remove(node);
    }
}

// All requests are finished before the players who have landed are removed.
void CStarSystem::ProcessDockQueue()
{
    std::list<unsigned int> landed;

    for (SystemDockEntry& entry : m_DockQueue)
    {
        CSrvGameObject* const obj = SystemDockEntry::WatchedObject(entry.Object);
        CSrvGameObject* const dockTarget = SystemDockEntry::WatchedObject(entry.Target);

        // destroyed in the same step
        if (obj == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: A ship queued to dock at base %s no longer exists; "
                  "its dock is dropped\n",
                  __FILE__, __LINE__, FormatLogID(entry.BaseID, true));
            continue;
        }

        // only for a target without a base
        unsigned int targetID = 0;
        if (dockTarget != nullptr)
        {
            CObject* const targetObject = dockTarget->GetCObject();
            CEqObj* targetEq = ObjectCast<CEqObj>(targetObject, CObject::CLASS_EQ_OBJ);
            if (targetEq->GetBase() == 0)
                targetID = dockTarget->GetID();
        }

        if (entry.Land)
        {
            for (CObserver& view : m_Players)
            {
                unsigned int objID = obj->GetID();
                view.OnObjectLanded(&objID, &targetID, &entry.BaseID);
            }

            pub::Controller::DockEventMessage event;
            event.ShipID = obj->GetID();
            event.BaseID = entry.BaseID;
            event.TargetID = targetID;
            event.Land = true;
            Server_ControllerDispatch(0, pub::Controller::Message::DOCK_EVENT, &event);

            unsigned int const owner = obj->Csimple()->GetOwnerPlayer();
            if (owner == 0)
            {
                obj->Destroy(DESTROY_VANISH, 0);
            }
            else
            {
                landed.push_back(owner);
            }
        }
        else
        {
            pub::Controller::DockEventMessage event;
            event.ShipID = obj->GetID();
            event.BaseID = entry.BaseID;
            event.TargetID = targetID;
            event.Land = false;
            Server_ControllerDispatch(0, pub::Controller::Message::DOCK_EVENT, &event);
        }
    }

    for (unsigned int playerID : landed)
    {
        RemovePlayer(playerID);
        g_Players[playerID].FlushPendingVisits();
        if (SinglePlayer())
            Shutdown();
    }

    landed.clear();
    m_DockQueue.clear();
}

void CStarSystem::StepPhysics(float curStep)
{
    SystemListNode* beamNode = nullptr;
    while (m_Beams.Traverse(beamNode, true))
    {
        CSrvGameObject* const beamWrapper = beamNode->Data;
        CObject* const beamObject =
            (beamWrapper != nullptr) ? beamWrapper->GetCObject() : nullptr;
        CBeam* beam = ObjectCast<CBeam>(beamObject, CObject::CLASS_BEAM);
        beam->Move(curStep);
    }

    PhySys::Update(m_SystemInfo->NicknameID, curStep);

    ProcessCollisions();
}

// Retail: 0x06d0c7e0
CSrvGameObject* CStarSystem::FindSolar(unsigned int const* nicknameID) const
{
    CSrvGameObject* found = nullptr;
    SystemListNode* node = nullptr;
    for (;;)
    {
        node = (node == nullptr) ? m_Solars.m_Head : node->Next;
        if (node == nullptr || found != nullptr)
            break;
        CSrvGameObject* const obj = node->Data;
        CObject const* const raw = obj->Cobject();
        CSolar const* const solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);
        if (solar->GetNickname().ID == *nicknameID)
            found = obj;
    }
    return found;
}

// Does not search m_Beams.
// Retail: 0x06d0c840
CSrvGameObject* CStarSystem::FindObject(unsigned int id)
{
    if (!IsSetID(id))
        return nullptr;
    SystemListNode* node = m_Ships.FindByID(id);
    if (node == nullptr)
        node = m_Loot.FindByID(id);
    if (node == nullptr)
        node = m_GuidedMunitions.FindByID(id);
    if (node == nullptr)
        node = m_Mines.FindByID(id);
    if (node == nullptr)
        node = m_CounterMeasures.FindByID(id);
    if (node == nullptr)
        node = m_MedAsteroids.FindByID(id);
    if (node == nullptr)
        node = m_Solars.FindByID(id);
    return (node != nullptr) ? node->Data : nullptr;
}

// typeMask selects one list, the first that fits.
// Retail: 0x06d0c8d0
CSrvGameObject* CStarSystem::FindObject(unsigned int id, unsigned int typeMask)
{
    if (!IsSetID(id))
        return nullptr;
    if (typeMask == ALL_OBJECT_TYPES)
        return FindObject(id);

    CObjectList* list = nullptr;
    if ((typeMask & OBJ_SHIP_MASK) != 0)
        list = &m_Ships;
    else if ((typeMask & OBJ_LOOT) != 0)
        list = &m_Loot;
    else if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        list = &m_Solars;
    else if ((typeMask & OBJ_MINE) != 0)
        list = &m_Mines;
    else if ((typeMask & OBJ_GUIDED) != 0)
        list = &m_GuidedMunitions;
    else if ((typeMask & OBJ_COUNTERMEASURE) != 0)
        list = &m_CounterMeasures;
    else if ((typeMask & (OBJ_ASTEROID | OBJ_DYNAMIC_ASTEROID)) != 0)
        list = &m_MedAsteroids;
    else
        return nullptr;

    SystemListNode* const node = list->FindByID(id);
    return (node != nullptr) ? node->Data : nullptr;
}

// Retail: 0x06d0dd40
IObjRW* __thiscall CStarSystem::FindByID(unsigned const* objectID)
{
    return FindObject(*objectID);
}

// Helpers local to this file.
namespace
{
    void StarSystem_DeleteBlock(CObjectList& list)
    {
        SystemListNode* node = nullptr;
        for (;;)
        {
            node = (node == nullptr) ? list.m_Head : node->Next;
            if (node == nullptr)
                break;
            StarSystem_DeleteObject(node->Data);
        }

        node = list.m_Head;
        while (node != nullptr)
        {
            SystemListNode* const current = node;
            node = node->Next;
            list.FreeNode(current);
        }
        list.m_Tail = nullptr;
        list.m_Head = nullptr;
    }
} // namespace

// The observers go before the objects, physics goes last.
// Retail: 0x06d072c0
void CStarSystem::Unload()
{
    m_Players.clear();

    StarSystem_DeleteBlock(m_Ships);
    StarSystem_DeleteBlock(m_Loot);
    StarSystem_DeleteBlock(m_GuidedMunitions);
    StarSystem_DeleteBlock(m_Beams);
    StarSystem_DeleteBlock(m_Mines);
    StarSystem_DeleteBlock(m_CounterMeasures);

    {
        SystemListNode* node = nullptr;
        while (m_Deferred.Traverse(node, true))
        {
            StarSystem_DeleteObject(node->Data);
        }
        m_Deferred.Free();
    }

    StarSystem_DeleteBlock(m_Solars);
    if (m_Spatial != nullptr)
    {
        FreeSpatial(m_Spatial);
        m_Spatial = nullptr;
    }

    unsigned int const systemID = m_SystemInfo->NicknameID;
    SrvAsteroid::SrvAsteroid_UnloadSystem(systemID);
    CmnAsteroid::Unload(systemID);
    StarSystem_DeleteBlock(m_MedAsteroids);

    PhySys::Shutdown(m_SystemInfo->NicknameID);
}

// Call it only once.
// Retail: 0x06d0fb40
void SysDB_Initialize()
{

    Universe::ISystem* sys = Universe::GetFirstSystem();
    while (sys != nullptr)
    {
        unsigned int const sysID = sys->NicknameID;
        CStarSystem temp;
        std::pair<SysDB::SysMapType::iterator, bool> const inserted =
            SysDB::g_SysMap.insert(SysDB::SysMapType::value_type(sysID, temp));
        inserted.first->second.Init(sys->NicknameID);

        sys = Universe::GetNextSystem();
    }
}

// Unload must come first: it frees the objects and the spatial partition.
// Retail: 0x06d10030
CStarSystem::~CStarSystem()
{
}

// Retail: 0x06d10200
void SysDB_Shutdown()
{
    for (auto& [systemID, system] : SysDB::g_SysMap)
    {
        system.Shutdown();
    }
    SysDB::g_SysMap.clear();
}

// Retail: 0x06d10320
void Server_StepSystems(float dt)
{
    if (!SinglePlayer())
        AnimDB::Update(dt);

    static std::vector<unsigned int> steppedSystems;
    for (PlayerData* player = g_Players.TraverseActive(nullptr); player != nullptr;
         player = g_Players.TraverseActive(player))
    {
        unsigned int const systemID = player->SystemID;
        if (std::find(steppedSystems.begin(), steppedSystems.end(), systemID) != steppedSystems.end())
            continue;

        SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(systemID);
        if (system != SysDB::g_SysMap.end())
            system->second.Update(dt);

        // Update can run callbacks that have changed the list.
        if (std::find(steppedSystems.begin(), steppedSystems.end(), systemID) == steppedSystems.end())
            steppedSystems.push_back(systemID);
    }
    steppedSystems.clear();
}

namespace SysDB
{
    SysMapType g_SysMap;
}
