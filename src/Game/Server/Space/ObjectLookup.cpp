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

// Constants local to this file.
namespace
{
    constexpr int FIRST_LAUNCH_PORT = 0;
    constexpr float LAUNCH_OFFSET_RADII = 2.2f;
} // namespace

// Retail: 0x06cfffd0
void Server_PlayerSubsystemInit(bool allowPvp)
{
    g_AllowPvp = allowPvp;
    SysDB_Initialize();
    ServerFuseDB::LoadAll();
}

CStarSystem* g_LookupCacheSystem = nullptr;

// Retail: 0x06cffff0
void Server_CleanupPhysics()
{
    ServerFuseDB::Clear();
    SysDB_Shutdown();
    g_LookupCacheSystem = nullptr;
}

// The player leaves his system. In single player the system is unloaded.
//
// The system can be unknown, because the "system" key of a base in universe.ini is not tested.
// Then only the visits are stored and SYSTEM_EXIT is sent.
// Retail: 0x06d00010
void PlayerDB_LeaveSystem(PlayerData& slot, unsigned int sessionID)
{
    const unsigned int systemID = slot.SystemID;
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
              __FILE__, __LINE__, sessionID, FormatLogID(systemID, true));
    }

    slot.FlushPendingVisits();

    if (slot.SystemID != 0)
    {
        slot.SystemID = 0;
        pub::Controller::SystemExitMessage payload;
        payload.SystemID = (system != nullptr) ? system->GetSystemInfo()->NicknameID : systemID;
        payload.ToSystemID = 0;
        payload.PlayerID = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (!SinglePlayer() || system == nullptr || !system->Loaded)
        return;
    system->Loaded = false;
    unsigned int systemNickname = system->GetSystemInfo()->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_UNLOADED, &systemNickname);
    system->Unload();
}

// The ships that left a dock in this update.
std::list<CSrvShip*> g_DockExitedShips;

// Retail: 0x06d00130
void ShipQueueDockExited(CSrvShip* exitedShip)
{
    g_DockExitedShips.push_back(exitedShip);
}

// Removes all entries of the ship.
// Retail: 0x06d00180
void ShipForgetDockExited(const CSrvShip* exitedShip)
{
    std::list<CSrvShip*>::iterator it = g_DockExitedShips.begin();
    while (it != g_DockExitedShips.end())
    {
        if (*it == exitedShip)
            it = g_DockExitedShips.erase(it);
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

    for (std::list<CSrvShip*>::iterator it = g_DockExitedShips.begin(); it != g_DockExitedShips.end(); ++it)
    {
        const CSrvShip* const exited = *it;
        pub::Controller::ShipLeftSystemMessage event;
        event.SystemID = exited->GetOwnerSystem()->GetSystemInfo()->NicknameID;
        event.ShipID = exited->GetID();
        event.GateID = exited->DockedObjID;
        Server_ControllerDispatch(0, pub::Controller::Message::SHIP_LEFT_SYSTEM, &event);
    }
    g_DockExitedShips.clear();
}

// null for an unknown system.
// Retail: 0x06d00280
CStarSystem* SysDB_LookupSystem(unsigned int systemID)
{
    if (!IsSetID(systemID)) return nullptr;
    SysDB::SysMapType::iterator it = SysDB::g_SysMap.find(systemID);
    if (it != SysDB::g_SysMap.end()) return &it->second;
    return nullptr;
}

// The objects between two systems.

std::list<InTransitObject> g_InTransitObjects;

// The object found last. See StarSystem.h.
BaseWatcher g_LookupCacheObject;

// Ends the transit. false when the object is not in transit.
// Retail: 0x06d00380
bool Server_TakeInTransit(const CSrvGameObject* obj, PhySys::CreateParms& outParms)
{
    std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
    while (it != g_InTransitObjects.end() && it->Obj != obj)
        ++it;
    if (it == g_InTransitObjects.end())
        return false;

    outParms = it->Parms;
    g_InTransitObjects.erase(it);

    // the cached system is wrong for it now
    const CWatchable* const watched = g_LookupCacheObject.Target();
    if (watched != nullptr &&
        static_cast<const CSrvGameObject*>(static_cast<const IObjRW*>(watched)) == obj)
        g_LookupCacheObject.Set(nullptr);
    return true;
}

// Tells the controllers and deletes the object.
// Retail: 0x06d00410
bool Server_DestroyInTransit(CSrvGameObject* obj)
{
    std::list<InTransitObject>::iterator it = g_InTransitObjects.begin();
    while (it != g_InTransitObjects.end() && it->Obj != obj)
        ++it;
    if (it == g_InTransitObjects.end())
        return false;

    g_InTransitObjects.erase(it);

    const CWatchable* const watched = g_LookupCacheObject.Target();
    const CSrvGameObject* const cached = (watched != nullptr)
        ? static_cast<const CSrvGameObject*>(static_cast<const IObjRW*>(watched))
        : nullptr;
    if (cached == obj)
        g_LookupCacheObject.Set(nullptr);

    ObjectDestroyedMessage event;
    event.KillerID = 0;
    event.SystemID = 0;
    event.OwnerPlayer = 0;
    event.Kind = DESTROY_VANISH;
    event.Position = {0.0f, 0.0f, 0.0f};
    event.ObjID = obj->GetID();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DESTROYED, &event);

    delete obj;
    return true;
}

// Retail: 0x06d00560
void Server_PushInTransit(CSrvGameObject* obj, const PhySys::CreateParms& parms)
{
    InTransitObject entry;
    entry.Parms = parms;
    entry.Obj = obj;
    g_InTransitObjects.push_back(entry);
}

// Call it before the object goes away or changes the system.
// Retail: 0x06d005d0
void Server_LookupCacheForget(const unsigned int& objID)
{
    const CWatchable* const watched = g_LookupCacheObject.Target();
    if (watched == nullptr)
        return;
    const CSrvGameObject* const obj =
        static_cast<const CSrvGameObject*>(static_cast<const IObjRW*>(watched));
    if (obj->Csimple()->GetID() != objID)
        return;
    g_LookupCacheObject.Set(nullptr);
    g_LookupCacheSystem = nullptr;
}

// Also finds destroyed objects that still exist, and objects between two systems; for those
// outSys is null.
// Retail: 0x06d006c0
bool Server_FindObject(const unsigned int& id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    outObj = nullptr;
    outSys = nullptr;

    const CWatchable* const watched = g_LookupCacheObject.Target();
    if (watched != nullptr)
    {
        CSrvGameObject* const cached =
            static_cast<CSrvGameObject*>(static_cast<IObjRW*>(const_cast<CWatchable*>(watched)));
        if (cached->Csimple()->GetID() == id)
        {
            outObj = cached;
            outSys = g_LookupCacheSystem;
            return true;
        }
    }

    if (g_LookupCacheSystem != nullptr)
    {
        outObj = g_LookupCacheSystem->FindObject(id);
        outSys = g_LookupCacheSystem;
    }
    if (outObj == nullptr)
    {
        for (const InTransitObject& transit : g_InTransitObjects)
        {
            if (transit.Obj->GetID() == id)
            {
                outObj = transit.Obj;
                outSys = nullptr;
            }
        }
        if (outObj == nullptr)
        {
            for (auto& [systemID, system] : SysDB::g_SysMap)
            {
                if (&system == g_LookupCacheSystem)
                    continue;
                outObj = system.FindObject(id);
                if (outObj != nullptr)
                {
                    outSys = &system;
                    break;
                }
            }
            if (outObj == nullptr)
                return false;
        }
    }

    g_LookupCacheObject.Set(static_cast<const CWatchable*>(outObj));
    g_LookupCacheSystem = outSys;
    return true;
}

// A destroyed object is not found.
// Retail: 0x06d00630
bool Server_FindLiveObject(unsigned int id, CSrvGameObject*& outObj, CStarSystem*& outSys)
{
    if (Server_FindObject(id, outObj, outSys) && !outObj->IsDestroyed())
        return true;
    outObj = nullptr;
    return false;
}

// Also finds objects between two systems and destroyed ones that still exist. See
// Server_LookupLiveObject.
CSrvGameObject* Server_LookupGameObject(unsigned int objID)
{
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    Server_FindObject(objID, obj, sys);
    return obj;
}

// null for a destroyed object.
// Retail: 0x06d00670
CSrvGameObject* Server_LookupLiveObject(unsigned int flid)
{
    CSrvGameObject* obj = Server_LookupGameObject(flid);
    if (obj == nullptr) return nullptr;
    if (obj->IsDestroyed()) return nullptr;
    return obj;
}

// Helpers local to this file.
namespace
{
    // Asks Content for a free terminal of the solar that takes the player's ship.
    int RequestFreeTerminal(unsigned int playerID, unsigned int solarID)
    {
        g_ReportedFreeTerminal = pub::AI::NO_DOCK_PORT;
        pub::Controller::FreeTerminalRequestMessage msg;
        msg.DockTargetID = solarID;
        msg.PlayerID = playerID;
        Server_ControllerDispatch(0, pub::Controller::Message::FREE_TERMINAL_REQUEST, &msg);
        return g_ReportedFreeTerminal;
    }

    // The solar of the base a player's ship launches from: the first one. With [Docking]
    // players_use_moors it is the first one that has a free terminal for the ship, so a ship that
    // moors leaves a planet from its mooring fixture and not from its docking ring.
    CSrvGameObject* ChooseLaunchSolar(const std::list<CSrvGameObject*>& solars,
                                      unsigned int playerID)
    {
        if (g_PlayersUseMoors && solars.size() > 1)
        {
            for (CSrvGameObject* const solar : solars)
            {
                if (RequestFreeTerminal(playerID, solar->GetID()) != pub::AI::NO_DOCK_PORT)
                    return solar;
            }
        }
        return solars.front();
    }

    // CEqObj::LaunchPos turns the ship away from the dock. A moored ship faces the moor and backs
    // out (CLaunchBehavior), so with [Docking] players_use_moors its orientation is turned back
    // about its own Y axis, to that of the hardpoint, which NPCs launch with too.
    void FaceMoor(const CEqObj* dock, int terminal, Matrix& orient)
    {
        if (!g_PlayersUseMoors || !IsMooringTerminal(dock->Eqobjarch()->DockingSpheres[terminal].Type))
            return;
        for (int row = 0; row < 3; ++row)
        {
            orient.e[row][0] = -orient.e[row][0];
            orient.e[row][2] = -orient.e[row][2];
        }
    }
} // namespace

// After a base: a docking ring or a free terminal of it (ChooseLaunchSolar), or else a point
// outside of the base. A base without an object in the system gives the origin.
//
// Otherwise: the starting ring, or else the initial position of the player.
//
// The system of the player must exist.
// Retail: 0x06d00830
void Server_GetLaunchPosition(unsigned int playerID, unsigned int* outObjID, int* outKind,
                              Vector* outPos, Quaternion* outOrient)
{
    *outObjID = 0;
    *outKind = pub::AI::NO_DOCK_PORT;

    if (IsSetID(g_Players[playerID].ExitedBaseID))
    {
        std::list<CSrvGameObject*> rings;
        CStarSystem* const system = SysDB_LookupSystem(g_Players[playerID].SystemID);
        system->CollectDockableSolars(rings, g_Players[playerID].ExitedBaseID);

        if (rings.size() == 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: No docking rings for base %X",
                  __FILE__, __LINE__,
                  g_Players[playerID].ExitedBaseID);

            const CSrvGameObject* const base = system->FindObject(g_Players[playerID].ExitedBaseID);
            const CObject* const baseRaw = (base != nullptr) ? base->GetCObject() : nullptr;
            const CSimple* const baseSimple = ObjectCast<CSimple>(baseRaw, CObject::CLASS_SIMPLE);

            if (baseSimple == nullptr)
            {
                const unsigned int baseID = g_Players[playerID].ExitedBaseID;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Base %s has no object in its system to launch from; "
                      "the ship launches at the system's origin\n",
                      __FILE__, __LINE__, FormatLogID(baseID, true));
                *outPos = {0.0f, 0.0f, 0.0f};
                const Matrix identity(1.0f, 0.0f, 0.0f,
                                      0.0f, 1.0f, 0.0f,
                                      0.0f, 0.0f, 1.0f);
                *outOrient = MatrixToQuaternion(identity);
                g_Players[playerID].ExitedBaseID = 0;
                return;
            }
            const Vector& basePos = baseSimple->GetPosition();

            Vector dir = -basePos;
            const double len = std::sqrt((double)dir.x * dir.x +
                                         (double)dir.y * dir.y +
                                         (double)dir.z * dir.z);
            const double inv = 1.0 / len;
            dir.x = (float)(dir.x * inv);
            dir.y = (float)(dir.y * inv);
            dir.z = (float)(dir.z * inv);

            Vector center;
            const float radius = baseSimple->GetPhysicalRadiusR(center);

            // The point is 2.2 radii from the base, toward the origin of the system.
            Vector scaled;
            scaled.x = (float)((double)radius * dir.x);
            scaled.y = (float)((double)radius * dir.y);
            scaled.z = (float)((double)radius * dir.z);
            Vector off;
            off.x = (float)((double)LAUNCH_OFFSET_RADII * scaled.x);
            off.y = (float)((double)LAUNCH_OFFSET_RADII * scaled.y);
            off.z = (float)((double)LAUNCH_OFFSET_RADII * scaled.z);

            outPos->x = (float)((double)basePos.x + off.x);
            outPos->y = (float)((double)basePos.y + off.y);
            outPos->z = (float)((double)basePos.z + off.z);

            const Matrix look = LookMatrix(dir);
            *outOrient = MatrixToQuaternion(look);
        }
        else
        {
            const CSrvGameObject* const ring = ChooseLaunchSolar(rings, playerID);
            *outObjID = ring->GetID();
            if ((ring->GetTypeBits() & OBJ_DOCKING_RING) != 0)
            {
                *outKind = Archetype::DOCKING_RING_LAUNCH_PORT;
            }
            else
            {
                const int reported = RequestFreeTerminal(playerID, *outObjID);
                *outKind = (reported == pub::AI::NO_DOCK_PORT) ? FIRST_LAUNCH_PORT : reported;
            }

            const CObject* const ringRaw = ring->GetCObject();
            const CEqObj* const ringEq = ObjectCast<CEqObj>(ringRaw, CObject::CLASS_EQ_OBJ);
            Matrix launchOrient;
            if (ringEq->LaunchPos(*outPos, launchOrient, *outKind))
                FaceMoor(ringEq, *outKind, launchOrient);

            *outOrient = MatrixToQuaternion(launchOrient);
        }

        g_Players[playerID].ExitedBaseID = 0;
        return;
    }

    const IDString& startingRing = g_Players[playerID].StartingRing;
    if (!startingRing.IsEmpty())
    {
        CStarSystem* const system = SysDB_LookupSystem(g_Players[playerID].SystemID);
        const CSrvGameObject* const found = system->FindSolar(&startingRing.ID);
        const CObject* const foundRaw = (found != nullptr) ? found->GetCObject() : nullptr;
        const CSolar* const solar = ObjectCast<CSolar>(foundRaw, CObject::CLASS_SOLAR);
        // The initial position is used.
        if (solar != nullptr)
        {
            *outObjID = solar->GetID();
            const int kind = (solar->GetType() & OBJ_DOCKING_RING) != 0
                ? Archetype::DOCKING_RING_LAUNCH_PORT : FIRST_LAUNCH_PORT;
            *outKind = kind;
            Matrix launchOrient;
            if (solar->LaunchPos(*outPos, launchOrient, kind))
                FaceMoor(solar, kind, launchOrient);

            *outOrient = MatrixToQuaternion(launchOrient);
            return;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: The starting_ring %s of player %u is no solar in system "
              "%s; the ship launches at the saved position\n",
              __FILE__, __LINE__, startingRing.GetLogString(), playerID,
              FormatLogID(g_Players[playerID].SystemID, true));
    }

    PlayerData& slot = g_Players[playerID];
    *outPos = slot.GetInitialPos();
    *outOrient = MatrixToQuaternion(slot.GetInitialOrnt());
}
