// Finds objects and systems by id. Also the objects between two systems and the launch position
// of a player.
//
// Retail: Server.dll, Server\space\ServerSpace.cpp.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "Common/DirectiveOps.h"
#include "Server/PlayerData.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "Common/Universe.h"
#include "Server/StarSystem.h"
#include "SrvGameObject.h"
#include "Server/CreateInfo.h"
#include "RPC/IClient.h"
#include "../ServerInternal.h"
#include <windows.h>
#include <cmath>
#include <list>
#include "Server/IServerImpl.h"
#include "Server/Controller.h"
#include "../ServerFuse.h"
#include "Common/Solar.h"
#include <cstdio>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Constants local to this file.
namespace
{
    constexpr int FIRST_LAUNCH_PORT = 0;
    constexpr float LAUNCH_OFFSET_RADII = 2.2f;
} // namespace

// Types and variables local to this file.
namespace
{
    // The object that Server_FindObject found last. It is null when the object no longer exists.
    // Server_LookupCacheForget clears it before the object leaves its system.
    BaseWatcher s_LookupCacheObject;
    // The system of that object, null for an object between two systems. The next search starts in
    // this system. It stays set when the object is gone, until the systems are deleted.
    CStarSystem* s_LookupCacheSystem = nullptr;

    // The ships that left a dock in this update. ~CSrvShip takes itself out.
    std::list<CSrvShip*> s_DockExitedShips;

    struct InTransitObject
    {
        PhySys::CreateParms Parms;   // from LeaveSystem
        CSrvGameObject* Obj = nullptr;
    };

    // The objects between two systems.
    std::list<InTransitObject> s_InTransitObjects;
} // namespace

// Retail: 0x06cfffd0
void Server_PlayerSubsystemInit(bool allowPvp)
{
    Server_SetAllowPvp(allowPvp);
    SysDB_Initialize();
    ServerFuseDB::LoadAll();
}

// Retail: 0x06cffff0
void Server_CleanupPhysics()
{
    ServerFuseDB::Clear();
    SysDB_Shutdown();
    s_LookupCacheSystem = nullptr;
}

// The player leaves his system. In single player the system is unloaded.
//
// The system can be unknown, because the "system" key of a base in universe.ini is not tested.
// Then only the visits are stored and SYSTEM_EXIT is sent.
// Retail: 0x06d00010
void PlayerDB_LeaveSystem(PlayerData& slot, GameClientID sessionID)
{
    StarSystemID const systemID = slot.SystemID;
    if (!IsSetID(systemID))
    {
        return;
    }

    SysDB::SysMapType::iterator it = SysDB::g_SysMap.lower_bound(systemID);
    if (it == SysDB::g_SysMap.end() || systemID < it->first)
    {
        it = SysDB::g_SysMap.end();
    }
    CStarSystem* const system = (it != SysDB::g_SysMap.end()) ? &it->second : nullptr;
    if (system != nullptr)
    {
        system->RemovePlayer(sessionID);
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Player %u leaves system %s, which does not exist; check the "
              "base's system key in universe.ini\n",
              __FILE__, __LINE__, (unsigned int)sessionID, FormatLogID((unsigned int)systemID, true));
    }

    slot.FlushPendingVisits();

    if (slot.SystemID != NO_SYSTEM_ID)
    {
        slot.SystemID = NO_SYSTEM_ID;
        pub::Controller::SystemExitMessage payload;
        payload.SystemID = (system != nullptr) ? system->GetSystemInfo()->NicknameID : systemID;
        payload.ToSystemID = NO_SYSTEM_ID;
        payload.PlayerID = sessionID;
        SendToAll<Message::SYSTEM_EXIT>(payload);
    }

    if (!SinglePlayer() || system == nullptr || !system->Loaded)
        return;
    system->Loaded = false;
    SendToAll<Message::SYSTEM_UNLOADED>(system->GetSystemInfo()->NicknameID);
    system->Unload();
}

// Retail: 0x06d00130
void ShipQueueDockExited(CSrvShip* exitedShip)
{
    s_DockExitedShips.push_back(exitedShip);
}

// Removes all entries of the ship.
// Retail: 0x06d00180
void ShipForgetDockExited(CSrvShip const* exitedShip)
{
    std::list<CSrvShip*>::iterator it = s_DockExitedShips.begin();
    while (it != s_DockExitedShips.end())
    {
        if (*it == exitedShip)
            it = s_DockExitedShips.erase(it);
        else
            ++it;
    }
}

// Sends the events of the phantoms and the undocked ships after all systems were updated.
// Retail: 0x06d001d0
void Server_UpdateSpace(float dt)
{
    Server_StepSystems(dt);

    Server_PumpPhantomEvents();

    for (std::list<CSrvShip*>::iterator it = s_DockExitedShips.begin(); it != s_DockExitedShips.end(); ++it)
    {
        CSrvShip const* const exited = *it;
        pub::Controller::ShipLeftSystemMessage event;
        event.SystemID = exited->GetOwnerSystem()->GetSystemInfo()->NicknameID;
        event.ShipID = exited->GetID();
        event.GateID = exited->DockedObjID;
        SendToAll<Message::SHIP_LEFT_SYSTEM>(event);
    }
    s_DockExitedShips.clear();
}

// null for an unknown system.
// Retail: 0x06d00280
CStarSystem* SysDB_LookupSystem(StarSystemID systemID)
{
    if (!IsSetID(systemID)) return nullptr;
    SysDB::SysMapType::iterator it = SysDB::g_SysMap.find(systemID);
    if (it != SysDB::g_SysMap.end()) return &it->second;
    return nullptr;
}

// Ends the transit. false when the object is not in transit.
// Retail: 0x06d00380
bool Server_TakeInTransit(CSrvGameObject const* obj, PhySys::CreateParms& outParms)
{
    std::list<InTransitObject>::iterator it = s_InTransitObjects.begin();
    while (it != s_InTransitObjects.end() && it->Obj != obj)
        ++it;
    if (it == s_InTransitObjects.end())
        return false;

    outParms = it->Parms;
    s_InTransitObjects.erase(it);

    // the cached system is wrong for it now
    CWatchable const* const watched = s_LookupCacheObject.Target();
    if (watched != nullptr &&
        static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched)) == obj)
        s_LookupCacheObject.Set(nullptr);
    return true;
}

// Tells the controllers and deletes the object.
// Retail: 0x06d00410
bool Server_DestroyInTransit(CSrvGameObject* obj)
{
    std::list<InTransitObject>::iterator it = s_InTransitObjects.begin();
    while (it != s_InTransitObjects.end() && it->Obj != obj)
        ++it;
    if (it == s_InTransitObjects.end())
        return false;

    s_InTransitObjects.erase(it);

    CWatchable const* const watched = s_LookupCacheObject.Target();
    CSrvGameObject const* const cached = (watched != nullptr)
        ? static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched))
        : nullptr;
    if (cached == obj)
        s_LookupCacheObject.Set(nullptr);

    ObjectDestroyedMessage event;
    event.Kind = DESTROY_VANISH;
    event.ObjID = obj->GetID();
    SendToAll<Message::OBJECT_DESTROYED>(event);

    delete obj;
    return true;
}

// Retail: 0x06d00560
void Server_PushInTransit(CSrvGameObject* obj, PhySys::CreateParms const& parms)
{
    InTransitObject entry;
    entry.Parms = parms;
    entry.Obj = obj;
    s_InTransitObjects.push_back(entry);
}

// Call it before the object goes away or changes the system.
// Retail: 0x06d005d0
void Server_LookupCacheForget(WorldObjectID const& objID)
{
    CWatchable const* const watched = s_LookupCacheObject.Target();
    if (watched == nullptr)
        return;
    CSrvGameObject const* const obj =
        static_cast<CSrvGameObject const*>(static_cast<IObjRW const*>(watched));
    if (obj->Csimple()->GetID() != objID)
        return;
    s_LookupCacheObject.Set(nullptr);
    s_LookupCacheSystem = nullptr;
}

// Helpers local to this file.
namespace
{
    CSrvGameObject* FindInTransitObject(WorldObjectID id)
    {
        for (InTransitObject const& transit : s_InTransitObjects)
        {
            if (transit.Obj->GetID() == id)
                return transit.Obj;
        }
        return nullptr;
    }

    // Every system but the one of the last search. outSys is null when none has the object.
    CSrvGameObject* FindObjectInOtherSystems(WorldObjectID const& id, CStarSystem*& outSys)
    {
        for (auto& [systemID, system] : SysDB::g_SysMap)
        {
            if (&system == s_LookupCacheSystem)
                continue;
            CSrvGameObject* const obj = system.FindObject(id);
            if (obj != nullptr)
            {
                outSys = &system;
                return obj;
            }
        }
        outSys = nullptr;
        return nullptr;
    }
} // namespace

// Also finds destroyed objects that still exist, and objects between two systems; for those
// outSys is null.
// Retail: 0x06d006c0
bool Server_FindObject(WorldObjectID const& id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    outObj = nullptr;
    outSys = s_LookupCacheSystem;

    CWatchable const* const watched = s_LookupCacheObject.Target();
    if (watched != nullptr)
    {
        CSrvGameObject* const cached =
            static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(watched)));
        if (cached->Csimple()->GetID() == id)
        {
            outObj = cached;
            return true;
        }
    }

    if (s_LookupCacheSystem != nullptr)
        outObj = s_LookupCacheSystem->FindObject(id);
    if (outObj == nullptr)
    {
        outObj = FindInTransitObject(id);
        outSys = nullptr;
    }
    if (outObj == nullptr)
        outObj = FindObjectInOtherSystems(id, outSys);
    if (outObj == nullptr)
        return false;

    s_LookupCacheObject.Set(static_cast<CWatchable const*>(outObj));
    s_LookupCacheSystem = outSys;
    return true;
}

// A destroyed object is not found.
// Retail: 0x06d00630
bool Server_FindLiveObject(WorldObjectID id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    if (Server_FindObject(id, outObj, outSys) && !outObj->IsDestroyed())
        return true;
    outObj = nullptr;
    return false;
}

// Also finds objects between two systems and destroyed ones that still exist. See
// Server_LookupLiveObject.
CSrvGameObject* Server_LookupGameObject(WorldObjectID objID)
{
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    Server_FindObject(objID, obj, sys);
    return obj;
}

// null for a destroyed object.
// Retail: 0x06d00670
CSrvGameObject* Server_LookupLiveObject(WorldObjectID flid)
{
    CSrvGameObject* obj = Server_LookupGameObject(flid);
    if (obj == nullptr) return nullptr;
    if (obj->IsDestroyed()) return nullptr;
    return obj;
}

// Helpers local to this file.
namespace
{
    // The point is 2.2 radii from the object, toward the origin of the system, and faces the origin.
    LaunchPoint LaunchBesideObject(CSimple const& object)
    {
        Vector const& objectPos = object.GetPosition();

        Vector dir = -objectPos;
        double const len = std::sqrt((double)dir.x * dir.x +
                                     (double)dir.y * dir.y +
                                     (double)dir.z * dir.z);
        if (len > 0.0)
        {
            double const inv = 1.0 / len;
            dir.x = (float)(dir.x * inv);
            dir.y = (float)(dir.y * inv);
            dir.z = (float)(dir.z * inv);
        }
        else
        {
            // The object is at the origin.
            dir = {0.0f, 0.0f, 1.0f};
        }

        Vector center;
        float const radius = object.GetPhysicalRadiusR(center);

        Vector scaled;
        scaled.x = (float)((double)radius * dir.x);
        scaled.y = (float)((double)radius * dir.y);
        scaled.z = (float)((double)radius * dir.z);
        Vector off;
        off.x = (float)((double)LAUNCH_OFFSET_RADII * scaled.x);
        off.y = (float)((double)LAUNCH_OFFSET_RADII * scaled.y);
        off.z = (float)((double)LAUNCH_OFFSET_RADII * scaled.z);

        LaunchPoint point;
        point.Position.x = (float)((double)objectPos.x + off.x);
        point.Position.y = (float)((double)objectPos.y + off.y);
        point.Position.z = (float)((double)objectPos.z + off.z);
        point.Orientation = MatrixToQuaternion(LookMatrix(dir));
        return point;
    }

    // From a base without a dock: a point outside of the object with this `base` (GA-251), or the
    // origin of the system when there is none.
    LaunchPoint LaunchWithoutDock(CStarSystem* system, UniverseBaseID baseID)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: No docking rings for base %X",
              __FILE__, __LINE__, (unsigned int)baseID);

        CSrvGameObject const* const base = system->FindBaseSolar(baseID);
        CObject const* const baseObject = (base != nullptr) ? base->GetCObject() : nullptr;
        CSimple const* const baseSimple = ObjectCast<CSimple>(baseObject, CObject::CLASS_SIMPLE);
        if (baseSimple != nullptr)
            return LaunchBesideObject(*baseSimple);

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Base %s has no object in its system to launch from; "
              "the ship launches at the system's origin\n",
              __FILE__, __LINE__, FormatLogID((unsigned int)baseID, true));
        Matrix const identity(1.0f, 0.0f, 0.0f,
                              0.0f, 1.0f, 0.0f,
                              0.0f, 0.0f, 1.0f);
        LaunchPoint point;
        point.Orientation = MatrixToQuaternion(identity);
        return point;
    }

    LaunchPoint LaunchFromPort(CEqObj const& object, int port)
    {
        LaunchPoint point;
        point.ObjectID = object.GetID();
        point.Port = port;
        Matrix orientation;
        object.LaunchPos(point.Position, orientation, port);
        point.Orientation = MatrixToQuaternion(orientation);
        return point;
    }

    // From a docking ring or a free terminal of the base.
    LaunchPoint LaunchFromBase(GameClientID playerID)
    {
        PlayerData const& player = g_Players[playerID];
        CStarSystem* const system = SysDB_LookupSystem(player.SystemID);
        std::list<CSrvGameObject*> docks;
        system->CollectDockableSolars(docks, player.ExitedBaseID);
        if (docks.empty())
            return LaunchWithoutDock(system, player.ExitedBaseID);

        CSrvGameObject const* const dock = docks.front();
        int port = Archetype::DOCKING_RING_LAUNCH_PORT;
        if ((dock->GetTypeBits() & OBJ_DOCKING_RING) == 0)
        {
            int const freeTerminal = Server_RequestFreeTerminal(dock->GetID(), playerID);
            port = (freeTerminal == pub::AI::NO_DOCK_PORT) ? FIRST_LAUNCH_PORT : freeTerminal;
        }
        return LaunchFromPort(*static_cast<CEqObj const*>(dock->GetCObject()), port);
    }

    // The solar that `starting_ring` names, or null.
    CSolar const* FindStartingRing(PlayerData const& player)
    {
        CStarSystem* const system = SysDB_LookupSystem(player.SystemID);
        WorldObjectID const ringID = (WorldObjectID)player.StartingRing.ID;
        CSrvGameObject const* const found = system->FindSolar(&ringID);
        CObject const* const object = (found != nullptr) ? found->GetCObject() : nullptr;
        return ObjectCast<CSolar>(object, CObject::CLASS_SOLAR);
    }
} // namespace

// After a base: a dock of the base, or a point beside its object. Otherwise the starting ring, or
// else the initial position of the player.
//
// The system of the player must exist.
// Retail: 0x06d00830
LaunchPoint Server_GetLaunchPosition(GameClientID playerID)
{
    PlayerData& player = g_Players[playerID];

    if (IsSetID(player.ExitedBaseID))
    {
        LaunchPoint const point = LaunchFromBase(playerID);
        player.ExitedBaseID = NO_BASE_ID;
        return point;
    }

    if (!player.StartingRing.IsEmpty())
    {
        CSolar const* const ring = FindStartingRing(player);
        if (ring != nullptr)
        {
            bool const isDockingRing = (ring->GetType() & OBJ_DOCKING_RING) != 0;
            return LaunchFromPort(*ring, isDockingRing ? Archetype::DOCKING_RING_LAUNCH_PORT : FIRST_LAUNCH_PORT);
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: The starting_ring %s of player %u is no solar in system "
              "%s; the ship launches at the saved position\n",
              __FILE__, __LINE__, player.StartingRing.GetLogString(), (unsigned int)playerID,
              FormatLogID((unsigned int)player.SystemID, true));
    }

    LaunchPoint point;
    point.Position = player.GetInitialPos();
    point.Orientation = MatrixToQuaternion(player.GetInitialOrnt());
    return point;
}
