// The live objects of the client in space, one list per kind.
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

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <list>
#include <vector>
#include <windows.h>
#include "Decomp/BitCast.h"

// Types and helpers local to this file.
namespace
{
    // The NONE list stays empty.
    constexpr ClientGameobjKind FIRST_LISTED_KIND = ClientGameobjKind::SHIP;
    constexpr ClientGameobjKind LAST_LISTED_KIND = ClientGameobjKind::DEBRIS;
    constexpr int KIND_BUCKET_COUNT = (int)LAST_LISTED_KIND + 1;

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
        GameobjList Lists[KIND_BUCKET_COUNT];
        ISpatialPartition* Spatial;

        IObjRW* __thiscall GetNext(ObjDBCursor* iter) override;
        IObjRW* __thiscall FindByID(unsigned const* objectID) override;
        Universe::ISystem* __thiscall GetZoneDB() override;
        ISpatialPartition* __thiscall GetBucket(unsigned typeMask) override;
    };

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

    // The next object of list whose type has a bit of mask. Null while the cursor is in another
    // list. At the end of the list the cursor is reset.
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

    // Goes on in the list of the cursor.
    // Retail: 0x00541d60
    IObjRW* __thiscall CFIObjDB::GetNext(ObjDBCursor* iter)
    {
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
        return ClientObjDB_FindObject(*objectID, ANY_GAMEOBJ_KIND);
    }

    // Retail: 0x005422c0
    Universe::ISystem* __thiscall CFIObjDB::GetZoneDB()
    {
        return const_cast<Universe::ISystem*>(StarSysGetSystem());
    }

    // Retail: 0x005422d0
    ISpatialPartition* __thiscall CFIObjDB::GetBucket(unsigned typeMask)
    {
        // Null while a system loads and in a system without solars.
        if ((typeMask & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            return nullptr;
        return Spatial;
    }

    constexpr float SPATIAL_UPDATE_RADIUS = 10000.0f;

    // Solars with a radius above g_LargeSolarRadius, except trade lane rings. They are updated at
    // any distance from the camera.
    std::vector<CClientGameobj*> s_LargeSolars;

    struct RemotePhysBlock
    {
        // Seconds, sent as the timestamp of the update.
        double ElapsedTime;
        CShip* Ship;
        CRemotePhysicsSimulation Simulation;

        // For PaceShipUpdate: the time since the last update, an update that waits for the
        // shortest interval, engine kill in the last frame, the turn in degrees after which an
        // update is due (computed in the first frame), and the orientation in the last update.
        float SinceLastSend;
        bool SendPending;
        bool EngineKillOn;
        bool TurnThresholdSet;
        float TurnThreshold;
        Quaternion LastSentOrientation;
    };

    std::list<RemotePhysBlock*> s_RemotePhysBlocks;

    // Seconds between two updates of the ship's position: the shortest interval (elsewhere and in
    // a trade lane), the longest, and the time before a turn counts.
    constexpr float MIN_UPDATE_INTERVAL = 0.04f;
    constexpr float MIN_UPDATE_INTERVAL_IN_LANE = 0.75f;
    constexpr float MAX_UPDATE_INTERVAL = 2.0f;
    constexpr float TURN_CHECK_DELAY = 0.25f;
    // Degrees.
    constexpr float MAX_TURN_THRESHOLD = 30.0f;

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

    CFIObjDB s_ClientObjDB = {};

    GameobjList* KindList(ClientGameobjKind kind)
    {
        if (kind < FIRST_LISTED_KIND || kind > LAST_LISTED_KIND)
            return nullptr;
        return &s_ClientObjDB.Lists[(int)kind];
    }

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

    // Removes the objects that are not in keep. With null all go. The caller also clears the
    // remote physics and the large solars.
    // Retail: 0x00542410
    void GameobjList::ClearExcept(std::list<CClientGameobj*> const* keep, bool deleteFlag)
    {
        CClientGameobj* go = m_First;
        while (go != nullptr)
        {
            CClientGameobj* const next = go->GetListNext();
            bool const kept = keep != nullptr && std::find(keep->begin(), keep->end(), go) != keep->end();
            if (!kept)
            {
                UnlinkGameobj(go);
                if (deleteFlag)
                    delete go;
            }
            go = next;
        }
    }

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

namespace
{
    const DecompExtended::Key CLIENT_OBJ_DB_KEYS[] = {
        DecompExtended::Float("ContactList", "large_solar_radius", &g_LargeSolarRadius, 200.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Solars with a larger radius, except lane rings, are listed at any "
                            "range and updated every frame wherever the camera is. Multiplayer "
                            "advantage: more solars listed at any range."),
    };

    DecompExtended::Registration s_ClientObjDbKeysRegistration(CLIENT_OBJ_DB_KEYS);
} // namespace

IObjDB* GetClientObjDB()
{
    return &s_ClientObjDB;
}

// With remotePhysics the client sends the position of the ship to the server.
// Retail: 0x00540c30
void ClientObjDB_RegisterGameobj(CClientGameobj* go, bool remotePhysics)
{
    CSimple* const simple = NarrowSimple(go);

    ClientGameobjKind const kind = go->GetManagerKind();
    if (kind == ClientGameobjKind::SOLAR)
    {
        if (go->Cobject()->GetRadius() > g_LargeSolarRadius)
        {
            Uint type = 0;
            go->GetType(type);
            if ((type & OBJ_TRADELANE_RING) == 0)
                s_LargeSolars.push_back(go);
        }

        s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].LinkGameobj(go);

        // During the load of a system there is no partition. ClientObjDB_RebuildSpatial adds the
        // solars afterwards.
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
        GameobjList* const list = KindList(kind);
        if (list != nullptr)
            list->LinkGameobj(go);
    }

    if (!remotePhysics)
        return;

    RemotePhysBlock* const block = new RemotePhysBlock;
    block->ElapsedTime = 0.0;
    block->Ship = NarrowShip(go);
    block->SinceLastSend = MAX_UPDATE_INTERVAL;
    block->SendPending = true;
    block->EngineKillOn = false;
    block->TurnThresholdSet = false;
    block->TurnThreshold = MAX_TURN_THRESHOLD;
    block->LastSentOrientation = Quaternion{1.0f, 0.0f, 0.0f, 0.0f};
    s_RemotePhysBlocks.push_back(block);
}

// The caller still owns the object.
// Retail: 0x00541040
void ClientObjDB_Unregister(CClientGameobj* go)
{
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
        std::vector<CClientGameobj*>::iterator const large =
            std::find(s_LargeSolars.begin(), s_LargeSolars.end(), go);
        if (large != s_LargeSolars.end())
            s_LargeSolars.erase(large);

        // There is no partition in a system without solars at load, and between
        // ClientObjDB_FreeSpatial and the rebuild.
        Uint type = 0;
        if (go->GetType(type) == 0 && (type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0 &&
            s_ClientObjDB.Spatial != nullptr)
        {
            s_ClientObjDB.Spatial->Remove(static_cast<IObjRW*>(go));
        }
        return;
    }

    GameobjList* const list = KindList(kind);
    if (list != nullptr)
        list->UnlinkGameobj(go);
}

namespace
{
    // The partition holds the solars near the camera.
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
            // The large solars have their own loop below.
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

        // An update can change the list, so its size is read in each step.
        for (size_t index = 0; index < s_LargeSolars.size(); ++index)
            s_LargeSolars[index]->Update(dt);
    }
} // namespace

// The order of the lists is fixed; the solars come between the countermeasures and the debris.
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

// Retail: 0x00541510
void ClientObjDB_Reap()
{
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
    // Another class is not an object of the game.
    ClientGameobjKind kind = ClientGameobjKind::NONE;
    switch ((int)obj->ObjectClass)
    {
    case CObject::CLASS_SHIP: kind = ClientGameobjKind::SHIP; break;
    case CObject::CLASS_SOLAR: kind = ClientGameobjKind::SOLAR; break;
    case CObject::CLASS_BEAM: kind = ClientGameobjKind::BEAM; break;
    case CObject::CLASS_GUIDED: kind = ClientGameobjKind::GUIDED; break;
    case CObject::CLASS_MINE: kind = ClientGameobjKind::MINE; break;
    case CObject::CLASS_COUNTER_MEASURE: kind = ClientGameobjKind::COUNTER_MEASURE; break;
    case CObject::CLASS_LOOT: kind = ClientGameobjKind::LOOT; break;
    case CObject::CLASS_ASTEROID: kind = ClientGameobjKind::MED_ASTEROID; break;
    case CObject::CLASS_DYNAMIC_ASTEROID: kind = ClientGameobjKind::DYNAMIC_ASTEROID; break;
    case CObject::CLASS_OBJECT: kind = ClientGameobjKind::DEBRIS; break;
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
CClientGameobj* ClientObjDB_GetKindHead(ClientGameobjKind const* kind)
{
    if (*kind < FIRST_LISTED_KIND || *kind > LAST_LISTED_KIND)
        return nullptr;
    return s_ClientObjDB.Lists[(int)*kind].GetFirst();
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
    for (CClientGameobj const* const entry : s_LargeSolars)
    {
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
    ClientGameobjKind kind = ClientGameobjKind::BEAM;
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
    // The object and the part that was hit. A shield that works takes the hit.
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
        CObject* const obj = go->GetObject();
        if (obj == nullptr || !IsObjectClass(obj, CObject::CLASS_EQ_OBJ))
        {
            *outSubObjID = SUBOBJ_ID_ROOT;
            return;
        }
        // Without an entry for the part the instance of the object counts.
        long inst = part->GetIndex();
        if (part->SurfaceManager != nullptr)
        {
            for (PartMapEntry const& entry : part->PartMap)
            {
                if (entry.PartID == partID)
                {
                    inst = entry.EngineInstanceID;
                    break;
                }
            }
            if (inst == INVALID_INSTANCE_INDEX)
                inst = part->GetIndex();
        }
        CEqObj* const eq = static_cast<CEqObj*>(obj);
        unsigned short const subObjID = eq->InstToSubobjID(inst);
        *outSubObjID = subObjID;
        if (SubObjectID::IsShieldEquipID(subObjID))
            return;
        CEShield* const shield = CEShield::Cast(eq->GetEquipManager().FindFirst(EQUIP_TYPE_SHIELD));
        if (shield == nullptr)
            return;
        if (!shield->IsFunctioning())
            return;
        *outSubObjID = shield->GetID();
    }

    void const* SubObjArg(unsigned short subObjID)
    {
        return reinterpret_cast<void const*>((uintptr_t)subObjID);
    }
} // namespace

// Both objects of a collision hear of it.
// Retail: 0x0052fc20
void ClientObjDB_ProcessCollisions()
{
    // A beam at the end of its life is skipped.
    ClientGameobjKind kind = ClientGameobjKind::BEAM;
    for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
    {
        CObject* const obj = go->GetObject();
        CBeam* const beam = ObjectCast<CBeam>(obj, CObject::CLASS_BEAM);
        if (!(beam->GetLifetime() >= 0.0f))
            continue;
        if (go->IsDead())
            continue;
        PhySys::GenerateCollisions(beam);
    }

    PhySys::CollisionEvent const* begin = nullptr;
    PhySys::CollisionEvent const* end = nullptr;
    PhySys::GetCollisions(StarSysGetActiveSystemID(), begin, end);

    for (PhySys::CollisionEvent const* event = begin; event != end; ++event)
    {
        // An earlier collision can destroy an object of this one.
        if (event->ObjectA == nullptr || event->ObjectB == nullptr)
            continue;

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

        // Seen from object A.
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
    // False without an engine.
    bool IsEngineKillOn(CShip* ship)
    {
        CEquip* const equip = const_cast<CEquip*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
        CEEngine* const engine = CEEngine::Cast(equip);
        if (engine == nullptr)
            return false;
        return !engine->IsActive();
    }

    // In degrees. Smaller for a ship that turns slowly for its size. An archetype without angular
    // drag, steering torque or radius gives MAX_TURN_THRESHOLD.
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

    // In degrees.
    float TurnAngle(Quaternion const& from, Quaternion const& to)
    {
        float dot = from.w * to.w + from.x * to.x + from.y * to.y + from.z * to.z;
        dot = fabsf(dot);
        if (dot > 1.0f)
            dot = 1.0f;
        return acosf(dot) * 2.0f * RADIANS_TO_DEGREES_FLOAT;
    }

    // Whether an update of the ship's position is sent in this frame. One is due when the sync
    // test asks for it, after a switch of engine kill, after MAX_UPDATE_INTERVAL, or after a
    // turn. Within the shortest interval it waits. Freelancer 1.1 sends one whenever the sync
    // test asks.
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

// Only in multiplayer.
// Retail: 0x00541580
void ClientObjDB_UpdateRemotePhysics(float dt)
{
    if (SinglePlayer())
        return;

    for (RemotePhysBlock* const block : s_RemotePhysBlocks)
    {
        block->ElapsedTime += dt;
        CShip* const ship = block->Ship;
        block->Simulation.Doit(dt);

        Quaternion const orientation = MatrixToQuaternion(ship->GetOrientation());

        bool const syncDue = block->Simulation.CheckForSync(ship->GetPosition(),
                                                            ship->GetPosition(), orientation);
        if (!PaceShipUpdate(block, orientation, dt, syncDue))
            continue;

        // The server passes the throttle on to the other players. It is 0 with engine kill.
        float const throttle = IsEngineKillOn(ship) ? 0.0f : ship->GetThrottle();
        SPObjUpdateInfo info;
        info.ObjectID = ship->GetID();
        info.Orientation = orientation;
        info.Position = ship->GetPosition();
        info.Timestamp = block->ElapsedTime;
        BitCopy(info.Throttle, throttle);
        info.State = (unsigned char)ship->BehaviorIndex;
        GetLocalServerInterface()->SPObjUpdate(info,
                                               GetPlayerConnectionID());

        block->Simulation.RemoteUpdate(ship->GetPosition(), orientation, info.Timestamp);

        block->SinceLastSend = 0.0f;
        block->SendPending = false;
        block->LastSentOrientation = orientation;
    }
}

// Helpers local to this file.
namespace
{
    CClientGameobj* FindObjectInKind(ClientGameobjKind kind, unsigned objectID)
    {
        CClientGameobj* go = ClientObjDB_GetKindHead(&kind);
        for (; go != nullptr; go = go->GetListNext())
        {
            if (go->GetID() == objectID)
                return go;
        }
        return nullptr;
    }

    // Ships and solars are CEqObj.
    CClientGameobj* FindEqObjInKind(ClientGameobjKind kind, unsigned vibeID)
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
CClientGameobj* ClientObjDB_FindObject(unsigned objectID, ClientGameobjKind kind)
{
    if (!IsSetID(objectID))
        return nullptr;
    if (kind != ANY_GAMEOBJ_KIND)
        return FindObjectInKind(kind, objectID);

    ClientGameobjKind const ORDER[6] = {ClientGameobjKind::SHIP, ClientGameobjKind::GUIDED,
                                        ClientGameobjKind::MINE, ClientGameobjKind::COUNTER_MEASURE,
                                        ClientGameobjKind::LOOT, ClientGameobjKind::SOLAR};
    for (int orderIndex = 0; orderIndex < 6; ++orderIndex)
    {
        CClientGameobj* const found = FindObjectInKind(ORDER[orderIndex], objectID);
        if (found != nullptr)
            return found;
    }
    return nullptr;
}

// ANY_GAMEOBJ_KIND searches ships and solars for the vibe. With another kind vibeID is an object
// id.
// Retail: 0x00541890
CClientGameobj* ClientObjDB_FindEqObjByVibeID(unsigned vibeID, ClientGameobjKind kind)
{
    if (!IsSetID(vibeID))
        return nullptr;
    if (kind != ANY_GAMEOBJ_KIND)
        return FindObjectInKind(kind, vibeID);

    CClientGameobj* const ship = FindEqObjInKind(ClientGameobjKind::SHIP, vibeID);
    if (ship != nullptr)
        return ship;
    return FindEqObjInKind(ClientGameobjKind::SOLAR, vibeID);
}

// Called when the client leaves a system. The objects in keep stay, together with their remote
// physics.
// Retail: 0x00541210
void ClientObjDB_ClearExcept(std::list<CClientGameobj*> const* keep)
{
    std::list<RemotePhysBlock*>::iterator it = s_RemotePhysBlocks.begin();
    while (it != s_RemotePhysBlocks.end())
    {
        bool keepFlag = false;
        if (keep != nullptr)
        {
            for (CClientGameobj* const keepGo : *keep)
            {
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

// Called at the end of the load of a system.
// Retail: 0x00540eb0
void ClientObjDB_RebuildSpatial()
{
    if (s_ClientObjDB.Spatial != nullptr)
        s_ClientObjDB.Spatial->Clear();

    unsigned const solarCount = (unsigned)s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].GetCount();
    if (solarCount == 0)
        return;

    if (s_ClientObjDB.Spatial == nullptr)
    {
        s_ClientObjDB.Spatial = NewSpatial("BSP");
        if (s_ClientObjDB.Spatial == nullptr)
            return;
    }

    std::vector<SpatialEntry> entries;
    entries.reserve(solarCount);
    CClientGameobj* cursor = nullptr;
    while (s_ClientObjDB.Lists[(int)ClientGameobjKind::SOLAR].AdvanceCursor(&cursor) != nullptr)
    {
        Uint type = 0;
        if (cursor->GetType(type) != 0)
            continue;
        if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
            continue;
        SpatialEntry entry;
        entry.Object = static_cast<IObjRW*>(cursor);
        entry.Position = cursor->Cobject()->GetPosition();
        entry.Radius = cursor->Cobject()->GetRadius();
        entries.push_back(entry);
    }
    s_ClientObjDB.Spatial->AddArray(entries.data(), (unsigned)entries.size());
}

// Exports this instance of COwnerList with its virtual function table. The table needs an export
// by name.
OWNERLIST_CARGODESC_EXPORTS
#pragma comment(linker, "/EXPORT:??_7?$COwnerList@UCargoDesc@SpaceObj@pub@@@@6B@,DATA")
