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
#include <algorithm>
#include <cmath>
#include <list>
#include "Server/IServerImpl.h"
#include "Server/Controller.h"
#include "../ServerFuse.h"
#include "Common/Solar.h"
#include <cstdio>

using pub::Controller::Message;
using pub::Controller::SendToAll;

namespace
{
    constexpr int FIRST_LAUNCH_PORT = 0;
    constexpr float LAUNCH_OFFSET_RADII = 2.2f;
} // namespace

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
    const StarSystemID systemID = slot.SystemID;
    if (!IsSetID(systemID))
    {
        return;
    }

    CStarSystem* const system = SysDB_LookupSystem(systemID);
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
void ShipForgetDockExited(const CSrvShip* exitedShip)
{
    s_DockExitedShips.remove_if([exitedShip](const CSrvShip* ship) { return ship == exitedShip; });
}

// Sends the events of the phantoms and the undocked ships after all systems were updated.
// Retail: 0x06d001d0
void Server_UpdateSpace(float dt)
{
    Server_StepSystems(dt);

    Server_PumpPhantomEvents();

    // A receiver can delete the ship, which takes it off the list.
    while (!s_DockExitedShips.empty())
    {
        const CSrvShip* const exited = s_DockExitedShips.front();
        s_DockExitedShips.pop_front();
        pub::Controller::ShipLeftSystemMessage event;
        event.SystemID = exited->GetOwnerSystem()->GetSystemInfo()->NicknameID;
        event.ShipID = exited->GetID();
        event.GateID = exited->DockedObjID;
        SendToAll<Message::SHIP_LEFT_SYSTEM>(event);
    }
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

namespace
{
    std::list<InTransitObject>::iterator FindInTransit(const CSrvGameObject* obj)
    {
        return std::find_if(s_InTransitObjects.begin(), s_InTransitObjects.end(),
                            [obj](const InTransitObject& transit) { return transit.Obj == obj; });
    }

    // The object of the last search, null when it no longer exists.
    CSrvGameObject* GetCachedObject()
    {
        const CWatchable* const watched = s_LookupCacheObject.Target();
        if (watched == nullptr)
            return nullptr;
        return static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(watched)));
    }

    void ForgetCachedObject(const CSrvGameObject* obj)
    {
        if (GetCachedObject() == obj)
            s_LookupCacheObject.Set(nullptr);
    }
} // namespace

// Ends the transit. false when the object is not in transit.
// Retail: 0x06d00380
bool Server_TakeInTransit(const CSrvGameObject* obj, PhySys::CreateParms& outParms)
{
    const std::list<InTransitObject>::iterator it = FindInTransit(obj);
    if (it == s_InTransitObjects.end())
        return false;

    outParms = it->Parms;
    s_InTransitObjects.erase(it);

    // the cached system is wrong for it now
    ForgetCachedObject(obj);
    return true;
}

// Tells the controllers and deletes the object.
// Retail: 0x06d00410
bool Server_DestroyInTransit(CSrvGameObject* obj)
{
    const std::list<InTransitObject>::iterator it = FindInTransit(obj);
    if (it == s_InTransitObjects.end())
        return false;

    s_InTransitObjects.erase(it);

    ForgetCachedObject(obj);

    ObjectDestroyedMessage event;
    event.Kind = DESTROY_VANISH;
    event.ObjID = obj->GetID();
    SendToAll<Message::OBJECT_DESTROYED>(event);

    delete obj;
    return true;
}

// Retail: 0x06d00560
void Server_PushInTransit(CSrvGameObject* obj, const PhySys::CreateParms& parms)
{
    InTransitObject entry;
    entry.Parms = parms;
    entry.Obj = obj;
    s_InTransitObjects.push_back(entry);
}

// Call it before the object goes away or changes the system.
// Retail: 0x06d005d0
void Server_LookupCacheForget(WorldObjectID objID)
{
    const CSrvGameObject* const cached = GetCachedObject();
    if (cached == nullptr || cached->Csimple()->GetID() != objID)
        return;
    s_LookupCacheObject.Set(nullptr);
    s_LookupCacheSystem = nullptr;
}

namespace
{
    CSrvGameObject* FindInTransitObject(WorldObjectID id)
    {
        for (const InTransitObject& transit : s_InTransitObjects)
        {
            if (transit.Obj->GetID() == id)
                return transit.Obj;
        }
        return nullptr;
    }

    // Every system but the one of the last search. outSys is null when none has the object.
    CSrvGameObject* FindObjectInOtherSystems(const WorldObjectID& id, CStarSystem*& outSys)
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
bool Server_FindObject(const WorldObjectID& id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    outObj = nullptr;
    outSys = s_LookupCacheSystem;

    CSrvGameObject* const cached = GetCachedObject();
    if (cached != nullptr && cached->Csimple()->GetID() == id)
    {
        outObj = cached;
        return true;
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

    s_LookupCacheObject.Set(static_cast<const CWatchable*>(outObj));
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

namespace
{
    // The point is 2.2 radii from the object, toward the origin of the system, and faces the origin.
    LaunchPoint LaunchBesideObject(const CSimple& object)
    {
        const Vector& objectPos = object.GetPosition();

        Vector dir = -objectPos;
        const double len = std::sqrt((double)dir.x * dir.x +
                                     (double)dir.y * dir.y +
                                     (double)dir.z * dir.z);
        if (len > 0.0)
        {
            const double inv = 1.0 / len;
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
        const float radius = object.GetPhysicalRadiusR(center);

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

        const CSrvGameObject* const base = system->FindBaseSolar(baseID);
        const CObject* const baseObject = (base != nullptr) ? base->GetCObject() : nullptr;
        const CSimple* const baseSimple = ObjectCast<CSimple>(baseObject, CObject::CLASS_SIMPLE);
        if (baseSimple != nullptr)
            return LaunchBesideObject(*baseSimple);

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Base %s has no object in its system to launch from; "
              "the ship launches at the system's origin\n",
              __FILE__, __LINE__, FormatLogID((unsigned int)baseID, true));
        const Matrix identity(1.0f, 0.0f, 0.0f,
                              0.0f, 1.0f, 0.0f,
                              0.0f, 0.0f, 1.0f);
        LaunchPoint point;
        point.Orientation = MatrixToQuaternion(identity);
        return point;
    }

    // The solar of the base a player's ship launches from: the first one that has a free terminal
    // for the ship, so a ship that moors leaves a planet from its mooring fixture and not from its
    // docking ring. Without one, and always in the original, it is the first solar.
    const CSrvGameObject& ChooseLaunchSolar(const std::list<CSrvGameObject*>& solars,
                                            GameClientID playerID)
    {
        if (solars.size() > 1)
        {
            for (const CSrvGameObject* const solar : solars)
            {
                if (Server_RequestFreeTerminal(solar->GetID(), playerID) != pub::AI::NO_DOCK_PORT)
                    return *solar;
            }
        }
        return *solars.front();
    }

    // CEqObj::LaunchPos turns the ship away from the dock. A ship at a moor or a pad faces the dock and
    // backs out (CLaunchBehavior), so its orientation is turned back about its own Y axis, to that of the
    // hardpoint, which NPCs launch with too.
    void FaceDock(const CEqObj& dock, int port, Matrix& orientation)
    {
        const TerminalType type = dock.Eqobjarch()->DockingSpheres[port].Type;
        if (type != TERM_PAD && !IsMooringTerminal(type))
            return;
        for (int row = 0; row < 3; ++row)
        {
            orientation.e[row][0] = -orientation.e[row][0];
            orientation.e[row][2] = -orientation.e[row][2];
        }
    }

    LaunchPoint LaunchFromPort(const CEqObj& object, int port)
    {
        LaunchPoint point;
        point.ObjectID = object.GetID();
        point.Port = port;
        Matrix orientation;
        if (object.LaunchPos(point.Position, orientation, port))
            FaceDock(object, port, orientation);
        point.Orientation = MatrixToQuaternion(orientation);
        return point;
    }

    // From a docking ring or a free terminal of the base (ChooseLaunchSolar).
    LaunchPoint LaunchFromBase(GameClientID playerID)
    {
        const PlayerData& player = g_Players[playerID];
        CStarSystem* const system = SysDB_LookupSystem(player.SystemID);
        std::list<CSrvGameObject*> docks;
        system->CollectDockableSolars(docks, player.ExitedBaseID);
        if (docks.empty())
            return LaunchWithoutDock(system, player.ExitedBaseID);

        const CSrvGameObject& dock = ChooseLaunchSolar(docks, playerID);
        int port = Archetype::DOCKING_RING_LAUNCH_PORT;
        if ((dock.GetTypeBits() & OBJ_DOCKING_RING) == 0)
        {
            const int freeTerminal = Server_RequestFreeTerminal(dock.GetID(), playerID);
            port = (freeTerminal == pub::AI::NO_DOCK_PORT) ? FIRST_LAUNCH_PORT : freeTerminal;
        }
        return LaunchFromPort(*static_cast<const CEqObj*>(dock.GetCObject()), port);
    }

    // The solar that `starting_ring` names, or null.
    const CSolar* FindStartingRing(const PlayerData& player)
    {
        CStarSystem* const system = SysDB_LookupSystem(player.SystemID);
        const WorldObjectID ringID = (WorldObjectID)player.StartingRing.ID;
        const CSrvGameObject* const found = system->FindSolar(ringID);
        const CObject* const object = (found != nullptr) ? found->GetCObject() : nullptr;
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
        const LaunchPoint point = LaunchFromBase(playerID);
        player.ExitedBaseID = NO_BASE_ID;
        return point;
    }

    if (!player.StartingRing.IsEmpty())
    {
        const CSolar* const ring = FindStartingRing(player);
        if (ring != nullptr)
        {
            const bool isDockingRing = (ring->GetType() & OBJ_DOCKING_RING) != 0;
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
