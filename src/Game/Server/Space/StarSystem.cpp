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
#include "Common/Timing.h"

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

    // [Server] preload_systems of decomp_extended.ini
    bool s_PreloadSystems = true;

    const DecompExtended::Key STAR_SYSTEM_KEYS[] = {
        DecompExtended::Float("Server", "object_update_radius", &s_ObjectUpdateRadius, DEFAULT_OBJECT_UPDATE_RADIUS,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance from a player ship within which the server updates solars "
                            "(guns, fuses, timers). Docking solars and, while a player is in the "
                            "system, NPC ships are updated at any distance. One scan holds 2048 "
                            "solars; a larger radius in a crowded system can drop some.")
            .AtLeast(0.0),
        DecompExtended::Bool("Server", "preload_systems", &s_PreloadSystems, true,
                             DecompExtended::SIDE_SERVER,
                             "Load all systems at the start of a multiplayer server, so that the errors in "
                             "their files are logged then and the server does not pause when the first "
                             "player enters a system. false loads a system when its first player "
                             "arrives, as in the original."),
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

        const CObject* clientA = static_cast<CObject*>(a->client_data);
        if (clientA == nullptr && a->controller_phantom != nullptr)
            return IVP_TRUE;
        if (b->client_data == nullptr && b->controller_phantom != nullptr)
            return IVP_TRUE;

        const CObject* clientB = static_cast<CObject*>(b->client_data);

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
Universe::ISystem* __thiscall CStarSystem::GetZoneDB() const
{
    return m_SystemInfo;
}

// Retail: 0x06d06e90
ISpatialPartition* __thiscall CStarSystem::GetBucket(unsigned typeMask) const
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

    const unsigned int systemID = m_SystemInfo->NicknameID;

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
        for (CSrvGameObject* const obj : m_Solars)
        {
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

    const bool single = SinglePlayer();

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
    SendDestroyedSolars(sessionID);

    const int playerRep = g_Players[sessionID].RepVibe;

    if (m_Solars.CountType(ALL_OBJECT_TYPES) != 0)
    {
        for (const CSrvGameObject* const obj : m_Solars)
        {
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
            while (CEquip* equip = solar->GetEquipManager().Traverse(walk))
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

// The client has just built every solar of the system file, the destroyed ones included.
void CStarSystem::SendDestroyedSolars(unsigned int sessionID) const
{
    for (const unsigned int solarID : m_DestroyedSolars)
    {
        ServerDestroyObjectInfo info;
        info.ObjectID = solarID;
        info.DestroyType = DESTROY_VANISH;
        g_ClientInterface->SendServerDestroyObject(sessionID, info);
    }
}

// Single player sends the ships at once; in multiplayer the observer does it later.
void CStarSystem::SyncShipsToPlayer(CObserver* view, unsigned int sessionID, bool single)
{
    for (CSrvGameObject* const obj : m_Ships)
    {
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
    }
}

void CStarSystem::SyncLootToPlayer(CObserver* view, unsigned int sessionID, bool single)
{
    const unsigned int lootCount = m_Loot.CountType(ALL_OBJECT_TYPES);
    if (lootCount == 0)
        return;

    if (single)
    {
        // The owner of the loot is not sent here.
        std::vector<CSrvGameObject*> lootObjs;
        lootObjs.reserve(lootCount);
        std::vector<ServerLootDesc> descs;
        descs.reserve(lootCount);
        for (CSrvGameObject* const obj : m_Loot)
        {
            if (descs.size() >= lootCount)
                break;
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
        for (CSrvGameObject* const obj : m_Loot)
        {
            if (!obj->IsDestroyed())
                view->AddTrackedObject(obj);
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

    for (CSrvGameObject* const obj : m_Ships)
    {
        if (obj->Csimple()->GetOwnerPlayer() == sessionID && !obj->IsDestroyed())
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
void CStarSystem::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID)
{
    const CSrvGameObject* const ship = m_Ships.FindByID(info.ObjectID);
    if (ship == nullptr)
        return;

    PhySys::RCSet(ship->Csimple(), info.Position, info.Orientation, info.Timestamp);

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
    for (const CObserver& view : m_Players)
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
unsigned int CStarSystem::ScanObjects(unsigned int* outIDs, unsigned int maxCount, const Vector* pos,
                                      float radius, unsigned int typeMask)
{
    unsigned int count = 0;

    if ((typeMask & OBJ_SHIP_MASK) != 0)
        count = m_Ships.CollectInSphere(outIDs, maxCount, pos, radius, typeMask);

    if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
        return count;

    // The spatial partition needs a radius.
    if (radius <= 0.0f)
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
    bucket->QuerySphere(&sphere, &found);

    for (unsigned int index = 0; index < found.Count; ++index)
    {
        if (count >= maxCount)
            return count;
        const IObjRW* const hit = static_cast<IObjRW*>(found.Items[index]);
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
        const unsigned int client = it->first;
        const PlayerData& slot = g_Players[client];
        const unsigned int ship = slot.ShipObjectID;
        const int vibe = slot.RepVibe;
        unsigned int affiliation = NO_AFFILIATION;
        ::Reputation::Vibe::GetAffiliation(vibe, affiliation, false);

        if (ship != 0)
        {
            const CSrvGameObject* const obj = Server_LookupGameObject(ship);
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

    for (const CObserver& view : m_Players)
    {
        const unsigned int shipID = g_Players[view.GetPlayerID()].ShipObjectID;
        const CSrvGameObject* const ship = Server_LookupGameObject(shipID);
        if (ship == nullptr)
            continue;
        Geometry::Sphere sphere;
        sphere.radius = s_ObjectUpdateRadius;
        sphere.center = ship->GetPosition();
        bucket->QuerySphere(&sphere, &scan);
    }

    for (CSrvGameObject* const solar : m_DockingSolars)
    {
        if (solar != nullptr && scan.Count < scan.Capacity)
        {
            scan.Items[scan.Count] = solar;
            ++scan.Count;
        }
    }

    for (unsigned int index = 0; index < scan.Count; ++index)
    {
        // found near another player already
        if (std::find(scan.Items, scan.Items + index, scan.Items[index]) != scan.Items + index)
            continue;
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

    const double interval = (double)dt;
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

void CStarSystem::DeleteDeferredObjects()
{
    m_Deferred.DeleteAll();
}

// All requests are finished before the players who have landed are removed.
void CStarSystem::ProcessDockQueue()
{
    std::list<unsigned int> landed;

    for (const SystemDockEntry& entry : m_DockQueue)
    {
        CSrvGameObject* const obj = SystemDockEntry::WatchedObject(entry.Object);
        const CSrvGameObject* const dockTarget = SystemDockEntry::WatchedObject(entry.Target);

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
            const CObject* const targetObject = dockTarget->GetCObject();
            const CEqObj* targetEq = ObjectCast<CEqObj>(targetObject, CObject::CLASS_EQ_OBJ);
            if (targetEq->GetBase() == 0)
                targetID = dockTarget->GetID();
        }

        // A mooring request leaves the ship in space. With [Docking] players_use_moors a player's
        // ship lands instead, if the moor belongs to a base.
        const bool lands = entry.Land || (g_PlayersUseMoors && entry.BaseID != 0 &&
                                          obj->Csimple()->GetOwnerPlayer() != 0);
        if (lands)
        {
            for (CObserver& view : m_Players)
            {
                unsigned int objID = obj->GetID();
                view.OnObjectLanded(&objID, &targetID, &entry.BaseID);
            }
        }

        pub::Controller::DockEventMessage event;
        event.ShipID = obj->GetID();
        event.BaseID = entry.BaseID;
        event.TargetID = targetID;
        event.Land = lands;
        Server_ControllerDispatch(0, pub::Controller::Message::DOCK_EVENT, &event);

        if (!lands)
            continue;
        const unsigned int owner = obj->Csimple()->GetOwnerPlayer();
        if (owner == 0)
            obj->Destroy(DESTROY_VANISH, 0);
        else
            landed.push_back(owner);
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
    for (const CSrvGameObject* const beamWrapper : m_Beams)
    {
        CObject* const beamObject =
            (beamWrapper != nullptr) ? beamWrapper->GetCObject() : nullptr;
        CBeam* beam = ObjectCast<CBeam>(beamObject, CObject::CLASS_BEAM);
        beam->Move(curStep);
    }

    PhySys::Update(m_SystemInfo->NicknameID, curStep);

    ProcessCollisions();
}

// Retail: 0x06d0c7e0
CSrvGameObject* CStarSystem::FindSolar(const unsigned int* nicknameID) const
{
    for (CSrvGameObject* const obj : m_Solars)
    {
        const CObject* const raw = obj->Cobject();
        const CSolar* const solar = ObjectCast<CSolar>(raw, CObject::CLASS_SOLAR);
        if (solar->GetNickname().ID == *nicknameID)
            return obj;
    }
    return nullptr;
}

// Does not search m_Beams.
// Retail: 0x06d0c840
CSrvGameObject* CStarSystem::FindObject(unsigned int id)
{
    if (!IsSetID(id))
        return nullptr;
    const CObjectList* const lists[] = { &m_Ships,         &m_Loot,         &m_GuidedMunitions, &m_Mines,
                                         &m_CounterMeasures, &m_MedAsteroids, &m_Solars };
    for (const CObjectList* const list : lists)
    {
        CSrvGameObject* const obj = list->FindByID(id);
        if (obj != nullptr)
            return obj;
    }
    return nullptr;
}

// typeMask selects one list, the first that fits.
// Retail: 0x06d0c8d0
CSrvGameObject* CStarSystem::FindObject(unsigned int id, unsigned int typeMask)
{
    if (!IsSetID(id))
        return nullptr;
    if (typeMask == ALL_OBJECT_TYPES)
        return FindObject(id);

    const CObjectList* list = nullptr;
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

    return list->FindByID(id);
}

// Retail: 0x06d0dd40
IObjRW* __thiscall CStarSystem::FindByID(const unsigned* objectID)
{
    return FindObject(*objectID);
}

// The observers go before the objects, physics goes last.
// Retail: 0x06d072c0
void CStarSystem::Unload()
{
    m_Players.clear();

    m_Ships.DeleteAll();
    m_Loot.DeleteAll();
    m_GuidedMunitions.DeleteAll();
    m_Beams.DeleteAll();
    m_Mines.DeleteAll();
    m_CounterMeasures.DeleteAll();

    m_Deferred.DeleteAll();
    m_Solars.DeleteAll();
    m_DestroyedSolars.clear();
    if (m_Spatial != nullptr)
    {
        FreeSpatial(m_Spatial);
        m_Spatial = nullptr;
    }

    const unsigned int systemID = m_SystemInfo->NicknameID;
    SrvAsteroid::SrvAsteroid_UnloadSystem(systemID);
    CmnAsteroid::Unload(systemID);
    m_MedAsteroids.DeleteAll();

    PhySys::Shutdown(m_SystemInfo->NicknameID);
}

// Call it only once.
// Retail: 0x06d0fb40
void SysDB_Initialize()
{

    const Universe::ISystem* sys = Universe::GetFirstSystem();
    while (sys != nullptr)
    {
        const unsigned int sysID = sys->NicknameID;
        CStarSystem temp;
        const std::pair<SysDB::SysMapType::iterator, bool> inserted =
            SysDB::g_SysMap.insert(SysDB::SysMapType::value_type(sysID, temp));
        inserted.first->second.Init(sys->NicknameID);

        sys = Universe::GetNextSystem();
    }
}

// Decomp-only.
void SysDB_PreloadSystems()
{
    if (!s_PreloadSystems)
        return;

    const long long start = Timing::ReadTicks();
    for (auto& [systemID, system] : SysDB::g_SysMap)
    {
        system.Load();
        RefreshLoadingProgress();
    }
    g_Fdump(FDUMP_NOTICE, "Loaded all %u systems in %.1f seconds\n", (unsigned int)SysDB::g_SysMap.size(),
            Timing::Seconds(Timing::ReadTicks() - start));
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
        const unsigned int systemID = player->SystemID;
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
