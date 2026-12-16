// The client object database: the ten per-kind buckets of live game objects, registration,
// per-frame update, reaping, and lookups by object, archetype and kind.
//
// The interface is declared in ClientObjDB.h.
//
// Retail: freelancer.exe, the client IObjDB (set up by StarSys.cpp).

#include "ClientObjDB.h"
#include "Common/EShield.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Common/Projectile.h"

#include "GameObj.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/RemotePhysics.h"
#include "Server/IServerTypes.h"
#include "Common/Universe.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Space/PlayerSpawn.h"
#include "Network/ServerConnect.h"
#include "Space/Environment/StarSys.h"
#include "X86Math/X86Math.h"
#include "Common/FLIDMaker.h"
#include "Common/DecompExtended.h"
#include "Common/EngineEquip.h"
#include "Common/Ship.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <new>
#include <vector>
#include <windows.h>

// ============================================================================
// The client IObjDB.
//
// Type buckets (ClientObjDB_GetKindHead):
//   kind 1 ships   mask walk OBJ_SHIP_MASK
//   kind 2 solars  mask walk OBJ_SOLAR_NO_WAYPOINT_MASK
//   kind 3..10     the other ClientGameobjKind values
// GetBucket: a Common ISpatialPartition, freed by ClientObjDB_FreeSpatial and (re)built with
// NewSpatial("BSP") by ClientObjDB_RebuildSpatial around every system INI load.
// GetZoneDB: the current Universe::ISystem* (EnterStarSystem).
// ============================================================================

// Types and helpers local to this file.
namespace
{
    struct GameobjList
    {
    private:
        int m_Count;
        CClientGameobj* m_First;
        CClientGameobj* m_Last;

    public:
        int GetCount() const { return m_Count; }
        CClientGameobj* GetFirst() const { return m_First; }

        void LinkGameobj(CClientGameobj* go);
        void UnlinkGameobj(CClientGameobj* go);
        CClientGameobj* AdvanceCursor(CClientGameobj** cursorInOut);
        void Update(float dt);
        void ClearExcept(std::list<CClientGameobj*> const* keep, bool deleteFlag);
        void Reap();
    };

    struct CFIObjDB : public IObjDB
    {
        // The ten object kinds each have a bucket. The extra NONE bucket stays empty because nothing
        // links into it, but ClientObjDB_ClearExcept, ClientObjDB_UpdateAll and
        // ClientObjDB_Reap all walk it, so it is kept.
        GameobjList Lists[11];
        ISpatialPartition* Spatial;

        IObjRW* __thiscall GetNext(ObjDBCursor* iter) override;
        IObjRW* __thiscall FindByID(unsigned const* objectID) override;
        Universe::ISystem* __thiscall GetZoneDB() override;
        ISpatialPartition* __thiscall GetBucket(unsigned typeMask) override;
    };

    // Append at the tail. A null game object is a no-op.
    // Retail: 0x00542350
    void GameobjList::LinkGameobj(CClientGameobj* go)
    {
        if (go == nullptr)
            return;

        go->SetListPrev(m_Last);
        if (m_Last != nullptr)
        {
            m_Last->SetListNext(go);
            m_Last = go;
        }
        else
        {
            m_First = go;
            m_Last = go;
        }
        go->SetListNext(nullptr);
        ++m_Count;
    }

    // The three shapes are the original's own branches. A null game object skips the unlink
    // but still decrements the count; no caller passes one.
    // Retail: 0x00542390
    void GameobjList::UnlinkGameobj(CClientGameobj* go)
    {
        if (go != nullptr)
        {
            CClientGameobj* const prev = go->GetListPrev();
            CClientGameobj* const next = go->GetListNext();
            if (prev == nullptr)
            {
                m_First = next;
                if (next != nullptr)
                    next->SetListPrev(nullptr);
                else
                    m_Last = nullptr;
            }
            else if (next == nullptr)
            {
                m_Last = prev;
                prev->SetListNext(nullptr);
            }
            else
            {
                prev->SetListNext(next);
                next->SetListPrev(prev);
            }
            go->SetListPrev(nullptr);
            go->SetListNext(nullptr);
        }
        --m_Count;
    }

    // A null cursor starts at First, otherwise the cursor's ListNext. No null
    // tests.
    // Retail: 0x00542330
    CClientGameobj* GameobjList::AdvanceCursor(CClientGameobj** cursorInOut)
    {
        if (*cursorInOut == nullptr)
        {
            *cursorInOut = m_First;
            return m_First;
        }
        *cursorInOut = (*cursorInOut)->GetListNext();
        return *cursorInOut;
    }

    // One arm of GetNext (the original has an out-of-line copy for the last three arms). A walk
    // already parked in another list yields nothing for this arm. Otherwise the saved cursor
    // advances until a game object whose CSimple has a m_TypeBits bit in mask; the narrowed
    // pointer is dereferenced without a test. The list's end clears the iterator and yields
    // nothing. The cursor's node is a CClientGameobj, its list a GameobjList.
    // Retail: 0x005420a0
    CClientGameobj* WalkListArm(ObjDBCursor* iter, GameobjList* list, unsigned mask)
    {
        if (iter->List != nullptr && iter->List != list)
            return nullptr;

        CClientGameobj* cursorScratch = static_cast<CClientGameobj*>(iter->Node);
        for (;;)
        {
            CClientGameobj* const go = list->AdvanceCursor(&cursorScratch);
            if (go == nullptr)
            {
                iter->Node = nullptr;
                iter->List = nullptr;
                return nullptr;
            }
            CObject const* const obj = go->Cobject();
            CSimple const* const simple = ObjectCast<CSimple>(obj, CObject::CLASS_SIMPLE);
            if ((simple->GetType() & mask) == 0)
                continue;
            iter->Node = cursorScratch;
            iter->List = list;
            return go;
        }
    }

    // Resume the matching bucket first, then continue in mask search order.
    // Retail: 0x00541d60
    IObjRW* __thiscall CFIObjDB::GetNext(ObjDBCursor* iter)
    {
        // The mask is re-read before every arm, and an arm runs only while nothing has been
        // found. No null test on the iterator.
        CClientGameobj* hit = nullptr;

        if ((iter->Mask & OBJ_SHIP_MASK) != 0)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::SHIP], iter->Mask);
        if ((iter->Mask & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::SOLAR], iter->Mask);
        if ((iter->Mask & OBJ_LOOT) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::LOOT], iter->Mask);
        if ((iter->Mask & OBJ_ASTEROID) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::MED_ASTEROID], iter->Mask);
        if ((iter->Mask & OBJ_DYNAMIC_ASTEROID) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::DYNAMIC_ASTEROID], iter->Mask);
        if ((iter->Mask & OBJ_GUIDED) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::GUIDED], iter->Mask);
        if ((iter->Mask & OBJ_MINE) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::MINE], iter->Mask);
        if ((iter->Mask & OBJ_COUNTERMEASURE) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::COUNTER_MEASURE], iter->Mask);
        if ((iter->Mask & OBJ_BULLET) != 0 && hit == nullptr)
            hit = WalkListArm(iter, &Lists[(int)ClientGameobjKind::BEAM], iter->Mask);

        return hit;
    }

    // Retail: 0x00542130
    IObjRW* __thiscall CFIObjDB::FindByID(unsigned const* objectID)
    {
        // ClientObjDB_FindObject(*objectID, 0). The id is dereferenced unconditionally.
        return ClientObjDB_FindObject(*objectID, 0);
    }

    // Retail: 0x005422c0
    Universe::ISystem* __thiscall CFIObjDB::GetZoneDB()
    {
        // The current system (owned by StarSys.cpp).
        return const_cast<Universe::ISystem*>(StarSysGetSystem());
    }

    // Retail: 0x005422d0
    ISpatialPartition* __thiscall CFIObjDB::GetBucket(unsigned typeMask)
    {
        // The partition is only created by ClientObjDB_RebuildSpatial at the end of a system
        // load.
        if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return nullptr;
        return Spatial;
    }

    // Incremented by ClientObjDB_RebuildSpatial on every non-empty rebuild; nothing reads it.
    unsigned s_ClientSpatialRebuildCount = 0;

    // The radius of ClientObjDB_UpdateAll's update sphere around the listener camera.
    constexpr float SPATIAL_UPDATE_RADIUS = 10000.0f;

    // Large solars. A solar game object goes in when its radius is above g_LargeSolarRadius
    // (200) and its type is not OBJ_TRADELANE_RING. ClientObjDB_UpdateAll updates them every frame no matter where the
    // camera is, and skips them in its sphere query; ClientObjDB_Unregister erases them.
    std::vector<CClientGameobj*> s_LargeSolars;

    // The block ClientObjDB_RegisterGameobj allocates for a remote-physics game object;
    // ClientObjDB_Unregister frees it.
    struct RemotePhysBlock
    {
        // ClientObjDB_UpdateRemotePhysics adds dt to it as a double every multiplayer frame and
        // sends it as SPObjUpdateInfo::Timestamp.
        double ElapsedTime;
        CShip* Ship;                           // ClientObjDB_Unregister matches blocks on it
        // The original has an alignment dword here, before the 8-aligned simulation, that
        // nothing writes or reads.
        CRemotePhysicsSimulation Simulation;

        // The pacing of the ship's position updates (PaceShipUpdate): the time since the
        // last update was sent, an update due but held back by the shortest interval, whether
        // engine kill was on at the last look, the turn after which an update is due (degrees,
        // worked out on the first frame) and the orientation last sent.
        float SinceLastSend;
        bool SendPending;
        bool EngineKillOn;
        bool TurnThresholdSet;
        float TurnThreshold;
        Quaternion LastSentOrientation;
    };

    // ClientObjDB_Unregister erases the first node whose block's Ship matches.
    std::list<RemotePhysBlock*> s_RemotePhysBlocks;

    // The intervals of PaceShipUpdate in seconds: the shortest between two updates (in a trade
    // lane and elsewhere), the longest, and the time after an update before a turn counts.
    constexpr float MIN_UPDATE_INTERVAL = 0.04f;
    constexpr float MIN_UPDATE_INTERVAL_IN_LANE = 0.75f;
    constexpr float MAX_UPDATE_INTERVAL = 2.0f;
    constexpr float TURN_CHECK_DELAY = 0.25f;
    // The largest turn (degrees) after which PaceShipUpdate sends an update.
    constexpr float MAX_TURN_THRESHOLD = 30.0f;

    // The CObject a game object wraps, narrowed the way ClientObjDB_RegisterGameobj /
    // ClientObjDB_Unregister do it. Both dereference the game object unconditionally.
    CSimple* NarrowSimple(CClientGameobj* go)
    {
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SIMPLE))
            return nullptr;
        return static_cast<CSimple*>(obj);
    }

    CShip* NarrowShip(CClientGameobj* go)
    {
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_SHIP))
            return nullptr;
        return static_cast<CShip*>(obj);
    }

    // Every list starts empty and the partition null; the value-initialized static object
    // starts in exactly that state.
    static CFIObjDB s_ClientObjDB = {};

    // The list ClientObjDB_RegisterGameobj / ClientObjDB_Unregister switch m_ManagerKind into.
    GameobjList* KindList(int kind)
    {
        if ((unsigned)(kind - 1) > 9)
            return nullptr;
        return &s_ClientObjDB.Lists[kind];
    }

    // The next link is read after the update.
    // Retail: 0x005424b0
    void GameobjList::Update(float dt)
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            go->Update(dt);
            go = go->GetListNext();
        }
    }

    // Unlink (and, with deleteFlag, delete) every game object that is not in keep (a null keep
    // keeps nothing). Unlike Reap it does not go through ClientObjDB_Unregister: the
    // remote-physics blocks and the large-solar vector are cleared by the caller.
    // Retail: 0x00542410
    void GameobjList::ClearExcept(std::list<CClientGameobj*> const* keep, bool deleteFlag)
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            CClientGameobj* const next = go->GetListNext();
            bool keepFlag = false;
            if (keep != nullptr)
            {
                std::list<CClientGameobj*>::const_iterator it = keep->begin();
                for (; it != keep->end(); ++it)
                {
                    if (*it == go)
                    {
                        keepFlag = true;
                        break;
                    }
                }
            }
            if (!keepFlag)
            {
                UnlinkGameobj(go);
                if (deleteFlag)
                    delete go;
            }
            go = next;
        }
    }

    // The next link is read first.
    // Retail: 0x005424e0
    void GameobjList::Reap()
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            CClientGameobj* const next = go->GetListNext();
            if (go->IsDead())
            {
                ClientObjDB_Unregister(go);
                delete go;
            }
            go = next;
        }
    }
} // namespace

float g_LargeSolarRadius = 200.0f;

// The key of this file.
namespace
{
    const DecompExtended::Key CLIENT_OBJ_DB_KEYS[] = {
        DecompExtended::Float("ContactList", "large_solar_radius", &g_LargeSolarRadius, 200.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "A solar with a radius above this (and not a lane ring) is a large "
                            "solar: the contact list shows it at any range, and the client "
                            "updates it every frame wherever the camera is. "
                            "In multiplayer this gives the player more solars in the contact list "
                            "at any range; servers that forbid it need their own check."),
    };

    DecompExtended::Registration s_ClientObjDbKeysRegistration(CLIENT_OBJ_DB_KEYS);
} // namespace

IObjDB* GetClientObjDB()
{
    return &s_ClientObjDB;
}

// Index the object by kind and optionally start tracking its multiplayer position updates.
// Retail: 0x00540c30
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics)
{
    CSimple* const simple = NarrowSimple(go);

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        // GetType's result is not tested.
        if (go->Cobject()->GetRadius() > g_LargeSolarRadius)
        {
            Uint type = 0;
            go->GetType(type);
            if ((type & OBJ_TRADELANE_RING) == 0)
                s_LargeSolars.push_back(go);
        }

        s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].LinkGameobj(go);

        // Nothing is created here: during a system load the partition was freed by
        // ClientObjDB_FreeSpatial and ClientObjDB_RebuildSpatial bulk-adds every solar
        // afterwards. simple is not null-tested.
        if (s_ClientObjDB.Spatial != nullptr && (simple->GetType() & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        {
            SpatialEntry entry;
            entry.Object = static_cast<IObjRW*>(go);
            entry.Position = simple->GetPosition();
            entry.Radius = simple->GetRadius();
            SpatialAddObject(s_ClientObjDB.Spatial, &entry);
        }
    }
    else
    {
        GameobjList* const list = KindList((int)kind);
        if (list != nullptr)
            list->LinkGameobj(go);
    }

    if (!remotePhysics)
        return;

    RemotePhysBlock* const block = new RemotePhysBlock;
    block->ElapsedTime = 0.0;
    block->Ship = NarrowShip(go);
    // The first frame sends an update.
    block->SinceLastSend = MAX_UPDATE_INTERVAL;
    block->SendPending = true;
    block->EngineKillOn = false;
    block->TurnThresholdSet = false;
    block->TurnThreshold = MAX_TURN_THRESHOLD;
    block->LastSentOrientation = Quaternion{1.0f, 0.0f, 0.0f, 0.0f};
    s_RemotePhysBlocks.push_back(block);
}

// Release the associated tracking state. The caller still owns the object.
// Retail: 0x00541040
void ClientObjDB_Unregister(CClientGameobj* go)
{
    // A non-ship (null CShip) matches a block whose Ship is null.
    CShip* const ship = NarrowShip(go);
    std::list<RemotePhysBlock*>::iterator it = s_RemotePhysBlocks.begin();
    for (; it != s_RemotePhysBlocks.end(); ++it)
    {
        if ((*it)->Ship == ship)
        {
            delete *it;
            s_RemotePhysBlocks.erase(it);
            break;
        }
    }

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].UnlinkGameobj(go);
        std::vector<CClientGameobj*>::iterator large = s_LargeSolars.begin();
        for (; large != s_LargeSolars.end(); ++large)
        {
            if (*large == go)
            {
                s_LargeSolars.erase(large);
                break;
            }
        }

        // The partition is missing in a system without solars at load (a solar created later
        // is not added to it) and between ClientObjDB_FreeSpatial and the next rebuild.
        Uint type = 0;
        if (go->GetType(type) == 0 && (type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0 &&
            s_ClientObjDB.Spatial != nullptr)
        {
            s_ClientObjDB.Spatial->Remove(static_cast<IObjRW*>(go));
        }
        return;
    }

    GameobjList* const list = KindList((int)kind);
    if (list != nullptr)
        list->UnlinkGameobj(go);
}

namespace
{
    // Large solars update at any distance, but both passes require the partition.
    void UpdateClientSolars(float dt)
    {
        ISpatialPartition* const spatial = s_ClientObjDB.Spatial;
        if (spatial == nullptr)
            return;

        ICamera* const camera = GetClientSoundListenerObject();
        const Vector* const cameraPos = camera->GetPosition();
        Geometry::Sphere query;
        query.center = *cameraPos;
        query.radius = SPATIAL_UPDATE_RADIUS;
        SpatialQueryResult result;
        result.Capacity = (unsigned)_countof(result.Items);
        result.Count = 0;
        SpatialFill(spatial, &query, &result);

        for (unsigned index = 0; index < result.Count; ++index)
        {
            IObjRW* const item = static_cast<IObjRW*>(result.Items[index]);
            // Trade lane rings stay in the local pass regardless of radius.
            if (item->Cobject()->GetRadius() > g_LargeSolarRadius)
            {
                Uint type = 0;
                item->GetType(type);
                if ((type & OBJ_TRADELANE_RING) == 0)
                    continue;
            }
            CClientGameobj* const go = dynamic_cast<CClientGameobj*>(item);
            if (go != nullptr)
                go->Update(dt);
        }

        // An update can change the list. Recheck its size on each pass.
        for (size_t index = 0; index < s_LargeSolars.size(); ++index)
            s_LargeSolars[index]->Update(dt);
    }
} // namespace

// Solar updates run between the projectile and debris lists.
// Retail: 0x00541380
void ClientObjDB_UpdateAll(float dt)
{
    s_ClientObjDB.Lists[(int)ClientGameobjKind::SHIP].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::BEAM].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::GUIDED].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::MINE].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::COUNTER_MEASURE].Update(dt);

    UpdateClientSolars(dt);

    s_ClientObjDB.Lists[(int)ClientGameobjKind::DEBRIS].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::NONE].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::LOOT].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::MED_ASTEROID].Update(dt);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::DYNAMIC_ASTEROID].Update(dt);
}

// Unregister each dead object before deleting it.
// Retail: 0x00541510
void ClientObjDB_Reap()
{
    // Every list, in this order.
    s_ClientObjDB.Lists[(int)ClientGameobjKind::SHIP].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::BEAM].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::GUIDED].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::MINE].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::COUNTER_MEASURE].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::DEBRIS].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::NONE].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::LOOT].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::MED_ASTEROID].Reap();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::DYNAMIC_ASTEROID].Reap();
}

// Retail: 0x005419a0
CClientGameobj* ClientObjDB_FindByCObject(CObject const* obj)
{
    // ObjectClass picks the bucket. Any other class is no game object.
    int kind = 0;
    switch ((int)obj->ObjectClass)
    {
    case CObject::CLASS_SHIP: kind = (int)ClientGameobjKind::SHIP; break;
    case CObject::CLASS_SOLAR: kind = (int)ClientGameobjKind::SOLAR; break;
    case CObject::CLASS_BEAM: kind = (int)ClientGameobjKind::BEAM; break;
    case CObject::CLASS_GUIDED: kind = (int)ClientGameobjKind::GUIDED; break;
    case CObject::CLASS_MINE: kind = (int)ClientGameobjKind::MINE; break;
    case CObject::CLASS_COUNTER_MEASURE: kind = (int)ClientGameobjKind::COUNTER_MEASURE; break;
    case CObject::CLASS_LOOT: kind = (int)ClientGameobjKind::LOOT; break;
    case CObject::CLASS_ASTEROID: kind = (int)ClientGameobjKind::MED_ASTEROID; break;
    case CObject::CLASS_DYNAMIC_ASTEROID: kind = (int)ClientGameobjKind::DYNAMIC_ASTEROID; break;
    case CObject::CLASS_OBJECT: kind = (int)ClientGameobjKind::DEBRIS; break;
    default: return nullptr;
    }

    CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
    for (; go != nullptr; go = go->GetListNext())
    {
        if (go->Cobject() == obj)
            return go;
    }
    return nullptr;
}

// Retail: 0x00540fc0
CClientGameobj* ClientObjDB_GetKindHead(int const* kind)
{
    // Each kind returns one bucket's head.
    int const index = *kind;
    if (index < 1 || index > 10)
        return nullptr;
    return s_ClientObjDB.Lists[index].GetFirst();
}

// Retail: 0x00540a00
CClientGameobj* ClientObjDB_LargeSolarFirst(size_t* it)
{
    *it = 0;
    if (*it == s_LargeSolars.size())
        return nullptr;
    return s_LargeSolars[*it];
}

// Retail: 0x00540a20
CClientGameobj* ClientObjDB_LargeSolarNext(size_t* it)
{
    *it = *it + 1;
    if (*it == s_LargeSolars.size())
        return nullptr;
    return s_LargeSolars[*it];
}

// Retail: 0x00540a40
bool ClientObjDB_IsLargeSolar(CClientGameobj const* go)
{
    // A null entry ends the walk with false.
    for (size_t index = 0; index < s_LargeSolars.size(); ++index)
    {
        CClientGameobj const* const entry = s_LargeSolars[index];
        if (entry == nullptr)
            return false;
        if (entry == go)
            return true;
    }
    return false;
}

// Retail: 0x00540bd0
void ClientObjDB_MoveBeams(float dt)
{
    // Called from the space frame; no null test on the narrowed CBeam.
    int kind = (int)ClientGameobjKind::BEAM;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
    {
        CObject* const obj = go->GetObject();
        CBeam* const beam = ObjectCast<CBeam>(obj, CObject::CLASS_BEAM);
        beam->Move(dt);
    }
}

// Helpers local to this file.
namespace
{
    // The number of PhySys collision events ClientObjDB_ProcessCollisions has walked. Its only
    // reader is that increment.
    int s_ClientCollisionEventCount = 0;

    // One side of a PhySys collision -> the game object of the part's root
    // (ClientObjDB_FindByCObject) and the sub-object it was hit on.
    // Retail: 0x0052fe60
    void ResolveCollisionSide(CObject* part, unsigned partID, CClientGameobj** outGo,
                              unsigned short* outSubObjID)
    {
        *outGo = nullptr;
        *outSubObjID = SUBOBJ_ID_NONE;
        CClientGameobj* const go = ClientObjDB_FindByCObject(GetRoot(part));
        *outGo = go;
        if (go == nullptr)
            return;
        // A non-CEqObj was hit on its root.
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        {
            *outSubObjID = SUBOBJ_ID_ROOT;
            return;
        }
        // CObject::PartToInst inlined on the part. No entry, or an entry of -1, falls back to
        // the part's own engine instance.
        long inst = part->GetIndex();
        if (part->SurfaceManager != nullptr)
        {
            for (std::vector<PartMapEntry>::const_iterator entry = part->PartMap.begin();
                 entry != part->PartMap.end(); ++entry)
            {
                if (entry->PartID == partID)
                {
                    inst = entry->EngineInstanceID;
                    break;
                }
            }
            if (inst == -1)
                inst = part->GetIndex();
        }
        CEqObj* const eq = static_cast<CEqObj*>(obj);
        unsigned short const subObjID = eq->InstToSubobjID(inst);
        *outSubObjID = subObjID;
        if (SubObjectID::IsShieldEquipID(subObjID))
            return;
        // A functioning shield takes the hit.
        CEShield* const shield = CEShield::Cast(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
        if (shield == nullptr)
            return;
        if (!shield->IsFunctioning())
            return;
        *outSubObjID = shield->GetID();
    }

    void const* SubObjArg(unsigned short subObjID)
    {
        // OnCollision takes the sub-object ids as dwords.
        return reinterpret_cast<void const*>((uintptr_t)subObjID);
    }
} // namespace

// Generate beam contacts first, then deliver each resolved collision to both objects.
// Retail: 0x0052fc20
void ClientObjDB_ProcessCollisions()
{
    // Called from the space frame. Each beam's life is read with no null test on the narrowed
    // CBeam; a life below 0 or NaN skips.
    int count = 0;
    int kind = (int)ClientGameobjKind::BEAM;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
    {
        CObject* const obj = go->GetObject();
        CBeam* const beam = ObjectCast<CBeam>(obj, CObject::CLASS_BEAM);
        if (!(beam->GetLifetime() >= 0.0f))
            continue;
        if (go->IsDead())
            continue;
        ++count;
        PhySys::GenerateCollisions(beam);
    }

    LogStream::LogEvent("Timing_cu.collide.num_bullets", (float)count, 4);

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(StarSysGetActiveSystemID(), begin, end);

    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        ++s_ClientCollisionEventCount;

        CClientGameobj* goA = nullptr;
        unsigned short subA = 0;
        ResolveCollisionSide(event->ObjectA, event->PartIDA, &goA, &subA);
        if (goA == nullptr)
            continue;
        CClientGameobj* goB = nullptr;
        unsigned short subB = 0;
        ResolveCollisionSide(event->ObjectB, event->PartIDB, &goB, &subB);
        if (goB == nullptr)
            continue;

        // Side A's record has both vectors negated.
        ClientCollisionRecord rec;
        rec.Point = event->Point;
        rec.SurfaceNormal.x = -event->SurfaceNormal.x;
        rec.SurfaceNormal.y = -event->SurfaceNormal.y;
        rec.SurfaceNormal.z = -event->SurfaceNormal.z;
        rec.RelativeVelocity.x = -event->RelativeVelocity.x;
        rec.RelativeVelocity.y = -event->RelativeVelocity.y;
        rec.RelativeVelocity.z = -event->RelativeVelocity.z;
        goA->OnCollision(&rec, SubObjArg(subA), goB, SubObjArg(subB));

        rec.SurfaceNormal = event->SurfaceNormal;
        rec.RelativeVelocity = event->RelativeVelocity;
        goB->OnCollision(&rec, SubObjArg(subB), goA, SubObjArg(subA));
    }
}

// Variables and helpers local to this file.
namespace
{
    // This file's lazily acquired 3D math engine; ClientObjDB_UpdateRemotePhysics is its only
    // user.
    CI3DMathEngine* s_RemotePhysMathEngine = nullptr;

    // Whether the ship's engine is off (engine kill). A ship without an engine counts as on.
    bool IsEngineKillOn(CShip* ship)
    {
        CEquip* const equip = const_cast<CEquip*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
        CEEngine* const engine = CEEngine::Cast(equip);
        if (engine == nullptr)
            return false;
        return !engine->IsActive();
    }

    // The turn after which PaceShipUpdate sends an update: smaller for a ship that turns slowly
    // for its size, at most MAX_TURN_THRESHOLD; MAX_TURN_THRESHOLD for an archetype without
    // angular drag, steering torque or radius.
    float ShipTurnThreshold(CShip* ship)
    {
        Archetype::CShipArchetype const* const arch = ship->Shiparch();
        float const drag = (arch->AngularDragX + arch->AngularDragY) / 2.0f;
        float const torque = (arch->SteeringTorqueX + arch->SteeringTorqueY) / 2.0f;
        float const radius = ship->GetRadius();
        if (!(drag > 0.0f) || !(torque > 0.0f) || !(radius > 0.0f))
            return MAX_TURN_THRESHOLD;
        float const maxTurnSpeed = torque / drag * RADIANS_TO_DEGREES_FLOAT;
        float const threshold = 15.0f * sqrtf(maxTurnSpeed) / sqrtf(radius);
        return threshold < MAX_TURN_THRESHOLD ? threshold : MAX_TURN_THRESHOLD;
    }

    // The angle in degrees between two orientations.
    float TurnAngle(Quaternion const& from, Quaternion const& to)
    {
        float dot = from.w * to.w + from.x * to.x + from.y * to.y + from.z * to.z;
        dot = fabsf(dot);
        if (dot > 1.0f)
            dot = 1.0f;
        return acosf(dot) * 2.0f * RADIANS_TO_DEGREES_FLOAT;
    }

    // Whether this frame sends the ship's position update: the client paces the updates of
    // its ship itself, where the original sends one whenever the sync test asks. An update
    // is due when the sync test asks for one, when engine kill was switched, when the last one
    // is MAX_UPDATE_INTERVAL old, or when the ship has turned by its turn threshold since then
    // (looked at from TURN_CHECK_DELAY on). Within the shortest interval a due update waits and
    // is sent as soon as the interval has passed.
    bool PaceShipUpdate(RemotePhysBlock* block, Quaternion const& orientation, float dt,
                        bool syncDue)
    {
        CShip* const ship = block->Ship;
        block->SinceLastSend += dt;
        if (!block->TurnThresholdSet)
        {
            block->TurnThreshold = ShipTurnThreshold(ship);
            block->TurnThresholdSet = true;
        }

        bool const engineKillOn = IsEngineKillOn(ship);
        bool const engineKillSwitched = engineKillOn != block->EngineKillOn;
        block->EngineKillOn = engineKillOn;

        bool const turned = block->SinceLastSend >= TURN_CHECK_DELAY &&
                            TurnAngle(block->LastSentOrientation, orientation) >= block->TurnThreshold;
        bool const due = syncDue || engineKillSwitched ||
                         block->SinceLastSend >= MAX_UPDATE_INTERVAL || turned;

        float const minInterval =
            ship->IsUsingTradelane() ? MIN_UPDATE_INTERVAL_IN_LANE : MIN_UPDATE_INTERVAL;
        if (block->SinceLastSend < minInterval)
        {
            if (due)
                block->SendPending = true;
            return false;
        }
        return block->SendPending || due;
    }
} // namespace

// Advance multiplayer prediction every frame and send position updates at paced intervals.
// Retail: 0x00541580
void ClientObjDB_UpdateRemotePhysics(float dt)
{
    if (SinglePlayer())
        return;

    std::list<RemotePhysBlock*>::iterator it = s_RemotePhysBlocks.begin();
    for (; it != s_RemotePhysBlocks.end(); ++it)
    {
        RemotePhysBlock* const block = *it;
        // The sum is formed in double.
        block->ElapsedTime = (double)dt + block->ElapsedTime;
        CShip* const ship = block->Ship;
        block->Simulation.Doit((double)dt);

        // No null test on the ship anywhere below.
        Quaternion orientation;
        MathEngineCached(s_RemotePhysMathEngine)->MatrixToQuaternion(orientation,
                                                                      ship->GetOrientation());

        // The position is passed twice.
        bool const syncDue = block->Simulation.CheckForSync(ship->GetPosition(),
                                                            ship->GetPosition(), orientation);
        if (!PaceShipUpdate(block, orientation, dt, syncDue))
            continue;

        // The throttle is the ship's, 0 under engine kill; the server passes it on to the other
        // players. The original never writes ThrottleBits (stack contents) and the three pad
        // bytes after State; here the pad bytes are 0.
        float const throttle = IsEngineKillOn(ship) ? 0.0f : ship->GetThrottle();
        SPObjUpdateInfo info;
        info.ObjectID = ship->GetID();
        info.Orientation = orientation;
        info.Position = ship->GetPosition();
        info.Timestamp = block->ElapsedTime;
        std::memcpy(&info.ThrottleBits, &throttle, sizeof(info.ThrottleBits));
        info.State = (unsigned char)ship->BehaviorIndex;
        info.Pad_0x2d[0] = 0;
        info.Pad_0x2d[1] = 0;
        info.Pad_0x2d[2] = 0;
        GetLocalServerInterface()->SPObjUpdate(info,
                                               GetPlayerConnectionID());

        // The Timestamp is re-read from the info.
        block->Simulation.RemoteUpdate(ship->GetPosition(), orientation, info.Timestamp);

        block->SinceLastSend = 0.0f;
        block->SendPending = false;
        block->LastSentOrientation = orientation;
    }
}

// Helpers local to this file.
namespace
{
    // The loop ClientObjDB_FindObject repeats once per bucket.
    CClientGameobj* FindObjectInKind(int kind, unsigned objectID)
    {
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->GetListNext())
        {
            if (go->GetID() == objectID)
                return go;
        }
        return nullptr;
    }

    // The loop ClientObjDB_FindEqObjByVibeID runs over buckets 1 and 2. The narrowed pointer
    // is not null-tested; buckets 1 and 2 only ever hold ships and solars, both CEqObj.
    CClientGameobj* FindEqObjInKind(int kind, unsigned vibeID)
    {
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->GetListNext())
        {
            CObject const* const obj = go->Cobject();
            CEqObj const* const eqObj = ObjectCast<CEqObj>(obj, CObject::CLASS_EQ_OBJ);
            if (eqObj->GetVibe() == vibeID)
                return go;
        }
        return nullptr;
    }
} // namespace

// Retail: 0x005416c0
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, int kind)
{
    if ((objectID & FLIDMaker::ID_VALUE_MASK) == 0)
        return nullptr;
    if (kind != 0)
        return FindObjectInKind(kind, objectID);

    int const ORDER[6] = {(int)ClientGameobjKind::SHIP, (int)ClientGameobjKind::GUIDED,
                           (int)ClientGameobjKind::MINE, (int)ClientGameobjKind::COUNTER_MEASURE,
                           (int)ClientGameobjKind::LOOT, (int)ClientGameobjKind::SOLAR};
    for (int orderIndex = 0; orderIndex < 6; ++orderIndex)
    {
        CClientGameobj* const found = FindObjectInKind(ORDER[orderIndex], objectID);
        if (found != nullptr)
            return found;
    }
    return nullptr;
}

// Only an unrestricted search compares vibes. A specific bucket compares object IDs.
// Retail: 0x00541890
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, int kind)
{
    if ((vibeID & FLIDMaker::ID_VALUE_MASK) == 0)
        return nullptr;
    if (kind != 0)
        return FindObjectInKind(kind, vibeID);

    CClientGameobj* const ship = FindEqObjInKind((int)ClientGameobjKind::SHIP, vibeID);
    if (ship != nullptr)
        return ship;
    return FindEqObjInKind((int)ClientGameobjKind::SOLAR, vibeID);
}

// Unload a system, preserving the listed game objects and their remote physics blocks.
// Retail: 0x00541210
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep)
{
    // The star-system unload. A remote-physics block survives only when its Ship is some
    // keep-list value's CShip (a null value, or a non-ship, keeps a block whose Ship is null).
    // A null keep erases every block.
    std::list<RemotePhysBlock*>::iterator it = s_RemotePhysBlocks.begin();
    while (it != s_RemotePhysBlocks.end())
    {
        bool keepFlag = false;
        if (keep != nullptr)
        {
            std::list<CClientGameobj*>::const_iterator keepIt = keep->begin();
            for (; keepIt != keep->end(); ++keepIt)
            {
                CClientGameobj* const keepGo = *keepIt;
                CShip* const keepShip = keepGo != nullptr ? NarrowShip(keepGo) : nullptr;
                if (keepShip == (*it)->Ship)
                {
                    keepFlag = true;
                    break;
                }
            }
        }
        if (keepFlag)
        {
            ++it;
        }
        else
        {
            delete *it;
            it = s_RemotePhysBlocks.erase(it);
        }
    }

    // GameobjList::ClearExcept on every list in this order; the large-solar vector is emptied
    // between.
    s_ClientObjDB.Lists[(int)ClientGameobjKind::SHIP].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::BEAM].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::GUIDED].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::MINE].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::COUNTER_MEASURE].ClearExcept(keep, true);
    s_LargeSolars.clear();
    s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::DEBRIS].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::NONE].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::LOOT].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::MED_ASTEROID].ClearExcept(keep, true);
    s_ClientObjDB.Lists[(int)ClientGameobjKind::DYNAMIC_ASTEROID].ClearExcept(keep, true);

    ClientObjDB_FreeSpatial();
}

// Retail: 0x00540e90
void ClientObjDB_FreeSpatial()
{
    if (s_ClientObjDB.Spatial != nullptr)
    {
        FreeSpatial(s_ClientObjDB.Spatial);
        s_ClientObjDB.Spatial = nullptr;
    }
}

// Bulk-load the system's solar partition after the INI pass, excluding waypoints.
// Retail: 0x00540eb0
void ClientObjDB_RebuildSpatial()
{
    if (s_ClientObjDB.Spatial != nullptr)
        s_ClientObjDB.Spatial->Clear();

    // The count compares unsigned.
    unsigned const solarCount = (unsigned)s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].GetCount();
    if (solarCount == 0)
        return;

    ++s_ClientSpatialRebuildCount;
    if (s_ClientObjDB.Spatial == nullptr)
    {
        s_ClientObjDB.Spatial = NewSpatial("BSP");
        if (s_ClientObjDB.Spatial == nullptr)
            return;
    }

    SpatialEntry* const entries =
        static_cast<SpatialEntry*>(operator new(solarCount * sizeof(SpatialEntry)));
    unsigned added = 0;
    CClientGameobj* cursor = nullptr;
    while (s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].AdvanceCursor(&cursor) != nullptr)
    {
        Uint type = 0;
        if (cursor->GetType(type) != 0)
            continue;
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            continue;
        entries[added].Object = static_cast<IObjRW*>(cursor);
        entries[added].Position = cursor->Cobject()->GetPosition();
        entries[added].Radius = cursor->Cobject()->GetRadius();
        ++added;
    }
    s_ClientObjDB.Spatial->AddArray(entries, added);
    operator delete(entries);
}

// ===========================================================================
// COwnerList<pub::SpaceObj::CargoDesc> -- template defined in src/include/Server/Pub.h.
// FreeLancer.exe exports its own copy of all six members (the same code as Common.dll's and
// Server.dll's): the constructor, the copy constructor, the destructor, operator=, the vftable
// and free. This explicit instantiation definition, with SHARED_INLINE_API = dllexport under
// FREELANCER_EXPORTS, emits and exports them here.
// ===========================================================================
// Member-level export cannot emit ??_7, so the vftable is exported by name. The explicit
// instantiation of the constructors above references the vftable, so this TU always defines
// the symbol.
OWNERLIST_CARGODESC_EXPORTS
#pragma comment(linker, "/EXPORT:??_7?$COwnerList@UCargoDesc@SpaceObj@pub@@@@6B@,DATA")
