// The second part of IServerImpl: the requests of players in space, and trade between players.
// The start and the bases are in IServerImpl.cpp.
//
// A client can name any object. So the functions first test that it is the ship of the sender.
//
// Retail: Server.dll, Server\space\IServerS.cpp, class IServerImpl.

#include "Server/Pub.h"
#include "Common/Hierarchy.h"
#include "Common/DirectiveOps.h"
#include "Server/PlayerDB.h"
#include "Server/IServerImpl.h"
#include "SrvGameObject.h"
#include "Common/PlayerTradeOffer.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/GoodList.h"
#include "Common/Universe.h"
#include "Server/PlayerData.h"
#include "Server/Controller.h"
#include "Server/StarSystem.h"
#include "../GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Common/PhySys.h"
#include "Server/CreateInfo.h"
#include "X86Math/X86Math.h"
#include "../ServerInternal.h"
#include "../AntiCheat.h"
#include "Common/Solar.h"
#include "Common/RichText.h"
#include "Common/ActionDB.h"
#include "Common/DecompExtended.h"
#include "Decomp/BitCast.h"
#include <windows.h>
#include <cmath>
#include <vector>
#include <map>
#include <list>
#include <cstring>
#include <cstddef>

using pub::Controller::Message;
using pub::Controller::SendToAll;

// Constants, types and helpers local to this file.
namespace
{
constexpr float PLAYER_LAUNCH_THROTTLE = 0.2f;
constexpr double MIN_MUNITION_HIT_HEALTH = 0.0001;
constexpr float DOCK_QUEUE_STEP_SECONDS = 0.2f;
constexpr unsigned int MP_RANK_UNAVAILABLE = 0xffffffff;

// The answer to RequestGroupPositions is a 4-byte count and then these entries. The client reads
// them as NavMapGroupMember.
struct GroupPositionEntry
{
    Vector Position;         // zero without a ship
    UniverseBaseID BaseID;   // 0 when the member has a ship
    StarSystemID SystemID;
    unsigned int RepVibe;
};
static_assert(sizeof(GroupPositionEntry) == 0x18, "GroupPositionEntry is 0x18 bytes");

// The place where the client starts a ship that launches from launchObjID. Without a launch
// object it is shipPos.
Vector ClientLaunchStart(CStarSystem* sys, WorldObjectID launchObjID, Vector const& shipPos,
                         Matrix const& shipOrient)
{
    if (launchObjID == NO_OBJECT_ID)
        return shipPos;
    CSrvGameObject const* const launchObj = sys->FindObject(launchObjID);
    CEqObj const* const launchEq = (launchObj != nullptr) ? launchObj->Ceqobj() : nullptr;
    if (launchEq == nullptr)
        return shipPos;
    return LaunchPathStart(*launchEq, shipPos, shipOrient);
}

// Decomp-only: a move to another system without a gate. It waits until the client reports the
// switch.
struct PendingSystemMove
{
    WorldObjectID ShipID;
    StarSystemID SystemID;
    Vector Position;
    Matrix Orientation;
    unsigned long long SentTicks;  // GetTickCount64
};

// Decomp-only: by session id.
std::map<GameClientID, PendingSystemMove> s_PendingSystemMoves;

// Decomp-only: an older move is dropped.
unsigned long long const PENDING_SYSTEM_MOVE_TIMEOUT_MS = 60000;

// Decomp-only.
PendingSystemMove const* FindPendingSystemMove(GameClientID sessionID)
{
    std::map<GameClientID, PendingSystemMove>::const_iterator const entry =
        s_PendingSystemMoves.find(sessionID);
    if (entry == s_PendingSystemMoves.end())
        return nullptr;
    if (GetTickCount64() - entry->second.SentTicks > PENDING_SYSTEM_MOVE_TIMEOUT_MS)
        return nullptr;
    return &entry->second;
}

// The ship and the player leave sys. outParms gets the state of the ship.
void SwitchShipOut(GameClientID sessionID, CSrvGameObject* ship, CStarSystem* sys,
                   WorldObjectID gateID, CStarSystem* destSys, PhySys::CreateParms& outParms)
{
    StarSystemID const destSystemID = destSys->GetSystemInfo()->NicknameID;

    pub::Controller::ShipLeftSystemMessage shipLeft;
    shipLeft.ShipID = ship->GetID();
    shipLeft.GateID = gateID;
    shipLeft.SystemID = sys->GetSystemInfo()->NicknameID;
    SendToAll<Message::SHIP_LEFT_SYSTEM>(shipLeft);

    sys->RemoveShip(ship, &outParms);
    sys->PlayerSwitchedOut(sessionID, destSystemID);
    destSys->AddPlayer(sessionID);
}

// The ship appears in destSys and the clients are told. gateTypeBits are those of the gate that the
// ship left through, 0 without one. arrival can be null.
void SwitchShipIn(PlayerSlot* player, GameClientID sessionID, CSrvGameObject* ship,
                  CStarSystem* sys, CStarSystem* destSys, PhySys::CreateParms& parms,
                  unsigned int gateTypeBits, CSrvGameObject const* arrival, Vector const& pos,
                  Matrix const& orient)
{
    destSys->AddShip(ship, &parms, pos, orient);
    AntiCheat::OnServerMove(sessionID, pos);
    destSys->ArriveShip(ship, gateTypeBits, pos, orient);

    player->SystemID = destSys->GetSystemInfo()->NicknameID;

    pub::Controller::SystemEnterMessage systemEnter;
    systemEnter.SystemID = destSys->GetSystemInfo()->NicknameID;
    systemEnter.PlayerID = sessionID;
    systemEnter.OtherSystemID = sys->GetSystemInfo()->NicknameID;
    systemEnter.ArrivalObjID = (arrival != nullptr) ? arrival->GetID() : NO_OBJECT_ID;
    systemEnter.Position = pos;
    SendToAll<Message::SYSTEM_ENTER>(systemEnter);
}

// Decomp-only: the client has reported a switch without a gate. There is no automatic save.
void CompletePendingSystemMove(PlayerSlot* player, GameClientID sessionID, CSrvGameObject* ship,
                               CStarSystem* sys)
{
    PendingSystemMove const* const pending = FindPendingSystemMove(sessionID);
    if (pending == nullptr || pending->ShipID != ship->GetID())
        return;
    PendingSystemMove const move = *pending;
    s_PendingSystemMoves.erase(sessionID);

    CStarSystem* const destSys = SysDB_LookupSystem(move.SystemID);
    if (destSys == nullptr || destSys == sys)
        return;

    PhySys::CreateParms parms;
    SwitchShipOut(sessionID, ship, sys, NO_OBJECT_ID, destSys, parms);
    SwitchShipIn(player, sessionID, ship, sys, destSys, parms, 0, nullptr, move.Position,
                 move.Orientation);
}

} // namespace

// The jump animation at the gate has ended on the client. The ship goes to the other system.
// Retail: 0x06cef600
void IServerImpl::SystemSwitchOutComplete(WorldObjectID shipObjectID, GameClientID sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    if (IsSetID(player->CurrentBase)) return;
    if (!IsSetID(player->ShipObjectID)) return;
    // Freelancer 1.1 also accepts mines, missiles and countermeasures of the session.
    if (shipObjectID != player->ShipObjectID) return;

    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(shipObjectID, obj, sys)) return;
    if (sys == nullptr) return;

    CObject const* const shipRaw = obj->GetCObject();
    CSimple const* const shipSimple = ObjectCast<CSimple>(shipRaw, CObject::CLASS_SIMPLE);
    if (shipSimple->GetOwnerPlayer() != sessionID) return;

    // CompleteDock has stored the gate in DockedObjID.
    CSrvShip* const dockedShip = static_cast<CSrvShip*>(obj);
    CSrvGameObject const* const gate = sys->FindObject(dockedShip->DockedObjID, OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);
    if (gate == nullptr)
    {
        // Decomp-only.
        CompletePendingSystemMove(player, sessionID, obj, sys);
        return;
    }
    // Decomp-only.
    s_PendingSystemMoves.erase(sessionID);
    CObject* const gateRaw = gate->GetCObject();
    if (gateRaw == nullptr) return;
    if (!IsObjectClass(gateRaw, CObject::CLASS_SOLAR)) return;
    CSolar const* const gateSolar = static_cast<CSolar*>(gateRaw);

    StarSystemID const destSystemID = gateSolar->GetDestSystem();
    IDString const destGate = gateSolar->GetDestGate();
    IDString const gateName = gateSolar->GetNickname();
    unsigned int const gateTypeBits = gate->GetTypeBits();

    // The gate leads to a system that does not exist: the game cannot go on. In multiplayer only
    // this player is disconnected, and his last save stays.
    CStarSystem* const destSys = SysDB_LookupSystem(destSystemID);
    if (destSys == nullptr)
    {
        if (SinglePlayer())
        {
            DACOM_FatalError(__FILE__, __LINE__,
                             "Gate %s leads to system %s, which does not exist; the game "
                             "cannot go on",
                             gateName.GetLogString(), FormatLogID((unsigned int)destSystemID, true));
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Gate %s leads to system %s, which does not exist; player %u "
              "is disconnected\n",
              __FILE__, __LINE__, gateName.GetLogString(), FormatLogID((unsigned int)destSystemID, true),
              (unsigned int)sessionID);
        g_ClientInterface->DisconnectClient(sessionID);
        return;
    }

    // In single player this deletes the objects of the old system, the gate too.
    PhySys::CreateParms parms;
    SwitchShipOut(sessionID, obj, sys, dockedShip->DockedObjID, destSys, parms);

    // Without an arrival object the ship arrives at the origin.
    Vector pos;
    Matrix orient;
    WorldObjectID const destGateID = (WorldObjectID)destGate.ID;
    CSrvGameObject* const arrival = destSys->FindSolar(&destGateID);
    if (arrival != nullptr)
    {
        static_cast<CSrvSolar*>(arrival)->ChooseSystemArrivalLocation(obj, pos, orient);
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Gate %s names arrival object %s in system %s, which "
              "does not exist; the ship arrives at the system's origin\n",
              __FILE__, __LINE__, gateName.GetLogString(),
              destGate.GetLogString(), FormatLogID((unsigned int)destSystemID, true));
        pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(orient);
    }

    SwitchShipIn(player, sessionID, obj, sys, destSys, parms, gateTypeBits, arrival, pos, orient);

    player->AutoSave();
}

// Reserves the id of the next ship; PlayerLaunch tests it. A second request gets the same id. 0
// when there is no id.
// Retail: 0x06cef9e0
void IServerImpl::RequestCreateShip(GameClientID sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];
    player->SendLongEquipmentList();
    if (IsSetID(player->CreatedShipID))
    {
        g_ClientInterface->SendServerRequestCreateShipResp(sessionID, true, player->CreatedShipID);
        return;
    }
    WorldObjectID flid = NO_OBJECT_ID;
    bool created = false;
    FLIDMaker* maker = FLIDMaker::GetInstance();
    if (maker != nullptr)
    {
        flid = maker->AllocateObjectID();
        created = flid != NO_OBJECT_ID;
    }
    player->CreatedShipID = flid;
    g_ClientInterface->SendServerRequestCreateShipResp(sessionID, created, flid);
}

// The sender is tested before (AntiCheat::AcceptLaunchComplete).
// Retail: 0x06cefaa0
void IServerImpl::LaunchComplete(WorldObjectID baseObjID, WorldObjectID objectID)
{
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(objectID, obj, sys))
        return;
    static_cast<IObjAffect*>(obj)->LaunchComplete(baseObjID);
}

// The sender is tested before (AntiCheat::AcceptJumpInComplete).
// Retail: 0x06cefae0
void IServerImpl::JumpInComplete(StarSystemID systemID, WorldObjectID objectID)
{
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(objectID, obj, sys))
        return;
    static_cast<IObjAffect*>(obj)->JumpInComplete(systemID);
}

bool Server_CanLaunch(WorldObjectID shipID, GameClientID sessionID)
{
    PlayerSlot const* const player = PlayerDB_GetPlayer(sessionID);
    if (player == nullptr) return false;
    if (IsSetID(player->ShipObjectID)) return false; // is in a ship already
    if (!IsSetID(player->CreatedShipID)) return false; // has not called RequestCreateShip
    if (shipID != player->CreatedShipID) return false;
    if (SysDB_LookupSystem(player->SystemID) == nullptr) return false;
    // ReqShipArch accepts 0. Freelancer 1.1 crashes here.
    return Archetype::GetShip(player->GetShipArchetype()) != nullptr;
}

// The client is told the launch point before the ship is created.
// Retail: 0x06cefb20
void IServerImpl::PlayerLaunch(WorldObjectID shipID, GameClientID sessionID)
{
    if (!Server_CanLaunch(shipID, sessionID)) return;
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    CStarSystem* const sys = SysDB_LookupSystem(player->SystemID);

    sys->AddPlayer(sessionID);

    pub::Controller::PlayerLaunchMessage playerLaunch = { sessionID, player->ExitedBaseID };
    SendToAll<Message::PLAYER_LAUNCH>(playerLaunch);

    CShipCreateRequest req;
    req.ArchetypeNickname = player->GetShipArchetype();
    req.GroupID = g_Players.GetGroupID(sessionID);

    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(req.ArchetypeNickname);
    shipArch->Load();

    Vector hpPos = {0.0f, 0.0f, 0.0f};
    HardpointPositionLocal(shipArch->EngineIndex, "HpMount", &hpPos, nullptr);

    LaunchPoint const launchPoint = Server_GetLaunchPosition(sessionID);
    req.Orientation = launchPoint.Orientation;

    Matrix launchOrient = QuaternionToMatrix(req.Orientation);
    Vector const hpOffset = RotateVector(launchOrient, hpPos);

    // The hardpoint HpMount is at the launch point.
    req.Position = launchPoint.Position - hpOffset;

    ServerLaunchInfo launch;
    launch.ShipID = shipID;
    launch.LaunchObjID = launchPoint.ObjectID;
    launch.LaunchPosIndex = (unsigned int)launchPoint.Port;
    launch.Orientation = req.Orientation;
    launch.Position = req.Position;
    g_ClientInterface->SendServerLaunch(sessionID, launch);

    if (!SinglePlayer())
    {
        g_ClientInterface->SendServerMiscObjUpdateObjectGroup(sessionID, shipID, req.GroupID);
        ReputationGroupID affiliation = NO_AFFILIATION;
        int affiliationVibe = player->RepVibe;
        ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);
        g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, shipID, affiliation);
    }

    // In multiplayer the ship on the server starts where the client starts its own, so that the
    // first position from the client continues from there (GA-211).
    if (!SinglePlayer())
        req.Position = ClientLaunchStart(sys, launchPoint.ObjectID, req.Position, launchOrient);

    req.ObjID = shipID;
    req.OwnerPlayer = sessionID;

    // Too many accessories are cut.
    req.VibeHandle = player->RepVibe;
    req.CostumeHead = player->ComCostume.PartIDs[COSTUME_HEAD];
    req.CostumeBody = player->ComCostume.PartIDs[COSTUME_BODY];
    req.CostumeLeftHand = player->ComCostume.PartIDs[COSTUME_LEFT_HAND];
    req.CostumeRightHand = player->ComCostume.PartIDs[COSTUME_RIGHT_HAND];
    req.CostumeAccessoryCount = (int)player->ComCostume.AccessoryCount;
    if (req.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        req.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
    for (int index = 0; index < req.CostumeAccessoryCount; ++index)
        req.CostumeAccessory[index] = player->ComCostume.AccessoryIDs[index];

    req.VoiceID = (VoiceProfileID)CreateID(player->Voice);
    req.HitPts = (int)((double)player->GetRelativeHealth() *
                                  (double)shipArch->HitPts);

    req.Equipment = EquipDescVector(player->GetEquipment());
    req.CollisionGroups = player->GetCollisionGroups();

    ::Reputation::Vibe::GetRank(req.VibeHandle, req.ReputationRank);
    req.Throttle = PLAYER_LAUNCH_THROTTLE;

    ::CSrvShip* const newShip = sys->CreateShip(req);
    shipArch->Release();

    if (launchPoint.ObjectID != NO_OBJECT_ID)
        newShip->ApplyLaunchInvincibility(launchPoint.ObjectID);

    if (SinglePlayer())
    {
        launchOrient = QuaternionToMatrix(req.Orientation);
        newShip->GetCObject()->BeamObject(req.Position, launchOrient, false);
    }

    player->ShipObjectID = req.ObjID;
    // A save between the base exit and the launch sets it again. Without this the ship cannot
    // leave through a jump gate.
    player->CurrentBase = NO_BASE_ID;
    AntiCheat::OnLaunch(sessionID, newShip);

    pub::Controller::SpaceEnterMessage spaceEnter;
    spaceEnter.SystemID = sys->GetSystemInfo()->NicknameID;
    spaceEnter.PlayerID = sessionID;
    spaceEnter.LaunchObjID = launchPoint.ObjectID;
    spaceEnter.LaunchIndex = launchPoint.Port;
    SendToAll<Message::SPACE_ENTER>(spaceEnter);
}

// Multiplayer only. Drops invalid values, the ship of somebody else, and a position outside of
// max_distance_from_origin.
// Retail: 0x06cf0620
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, GameClientID sessionID)
{
    if (SinglePlayer()) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, system)) return;
    if (system == nullptr) return;
    if (!AntiCheat::AcceptObjUpdate(info, obj, sessionID)) return;
    if (g_Players.IsValid(sessionID))
    {
        if (!g_Players[sessionID].CheckPositionBound(&info.Position))
            return;
    }
    system->SPObjUpdate(info, sessionID);
}

// Ignored when the player has no ship or a dead one, or when AntiCheat refuses the hit.
// Retail: 0x06cf06c0
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, GameClientID sessionID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    if (!IsSetID(player->ShipObjectID)) return;
    double const health = (double)player->GetRelativeHealth();
    if (health < MIN_MUNITION_HIT_HEALTH || health == MIN_MUNITION_HIT_HEALTH) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    if (!AntiCheat::AcceptMunitionCollision(info, obj, sessionID))
        return;
    sys->MunitionCollision(info);
}

// In multiplayer only for the own ship of the sender.
// Retail: 0x06cf0750
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, GameClientID sessionID)
{
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.TargetID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    if (!AntiCheat::AcceptObjCollision(info, obj, sessionID))
        return;
    CollisionDamageInfo record;
    record.SourceID = info.SourceID;
    record.SourceSubObjID = info.SourceSubObjID;
    record.TargetID = info.TargetID;
    record.TargetSubObjID = info.TargetSubObjID;
    BitCopy(record.Damage, info.Damage);
    sys->CollisionDamage(record, obj);
}

// In multiplayer only for the own ship of the sender.
// Retail: 0x06cf0790
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, GameClientID sessionID)
{
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    if (!AntiCheat::AcceptBadLandsCollision(info, obj, sessionID))
        return;
    sys->BadlandsCollision(info);
}

// In multiplayer the position and the loot must fit (AntiCheat::AcceptMineAsteroid).
// Retail: 0x06cf07d0
void IServerImpl::MineAsteroid(StarSystemID systemID, const Vector& position, GameArchetypeID lootID,
                      GameArchetypeID secondaryLoot, unsigned int quantity, GameClientID sessionID)
{
    CStarSystem* const system = SysDB_LookupSystem(systemID);
    // Freelancer 1.1 crashes for an unknown system.
    if (system == nullptr) return;
    if (!AntiCheat::AcceptMineAsteroid(systemID, position, lootID, secondaryLoot, quantity, sessionID))
        return;
    system->SpawnMinedLoot(position, lootID, secondaryLoot, (int)quantity);
}

// The sender is tested before (AntiCheat::AcceptHail).
// Retail: 0x06cf0800
void IServerImpl::Hail(WorldObjectID shipID, WorldObjectID targetID, StarSystemID systemID)
{
    if (Server_LookupGameObject(shipID) == nullptr)
        return;
    pub::Controller::HailMessage msgData = { shipID, targetID, systemID };
    SendToAll<Message::HAIL>(msgData);
}

// The system of the listener, or else of the speaker, or 0.
// Retail: 0x06cf0850
void IServerImpl::CommComplete(WorldObjectID speakerID, WorldObjectID listenerID, VoiceLineID lastTextID,
                               CommResult result)
{
    AntiCheat::ObserveCommComplete(speakerID, listenerID);
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    StarSystemID systemRef = NO_SYSTEM_ID;
    if (Server_FindObject(listenerID, obj, sys) && sys != nullptr)
        systemRef = sys->GetSystemInfo()->NicknameID;
    else if (Server_FindObject(speakerID, obj, sys) && sys != nullptr)
        systemRef = sys->GetSystemInfo()->NicknameID;
    pub::Controller::CommCompleteMessage msgData = { listenerID, systemRef, speakerID, lastTextID,
                                                     result };
    SendToAll<Message::COMM_COMPLETE>(msgData);
}

// Helpers local to this file.
namespace
{
    // The ship with this id when it belongs to the player and is not destroyed, otherwise null.
    CSrvGameObject* FindOwnLiveShip(GameClientID playerID, WorldObjectID objectID)
    {
        if (!g_Players.IsValidShipOwner(playerID, objectID))
            return nullptr;
        CSrvGameObject* const ship = Server_LookupGameObject(objectID);
        return ship != nullptr && !ship->IsDestroyed() ? ship : nullptr;
    }
} // namespace

// Retail: 0x06cf08e0
void IServerImpl::RequestEvent(RequestEventType eventType, WorldObjectID objectID, WorldObjectID targetID, WorldObjectID secondID, bool noTimeout, GameClientID sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(objectID);
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->RequestEvent(eventType, &targetID, &secondID,
                                                 noTimeout, nullptr);
}

// Retail: 0x06cf0930
void IServerImpl::RequestCancel(RequestEventType eventType, WorldObjectID objectID, WorldObjectID targetID,
                                unsigned long unusedValue, GameClientID sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(objectID);
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->RequestCancel(eventType, &targetID, (int)unusedValue);
}

// Retail: 0x06cf0980
void IServerImpl::ActivateEquip(GameClientID playerID, const ActivateEquipInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr)
        return;
    static_cast<IObjAffect*>(ship)->ToggleItem(&info.EquipID, info.Activate,
                                           playerID);
}

// Retail: 0x06cf09e0
void IServerImpl::ActivateCruise(GameClientID playerID, const ActivateCruiseInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr)
        return;
    static_cast<IObjAffect*>(ship)->ToggleCruise(info.Activate, info.DisruptCruise,
                                           playerID);
}

// Retail: 0x06cf0a40
void IServerImpl::ActivateThrusters(GameClientID playerID, const ActivateThrustersInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr)
        return;
    static_cast<IObjAffect*>(ship)->ToggleThrusters(info.Activate, playerID);
}

// Helpers local to this file.
namespace
{
    bool IsTradeLaneRing(CStarSystem const* system, WorldObjectID objectID)
    {
        CSrvGameObject* ring = nullptr;
        CStarSystem* ringSystem = nullptr;
        if (!Server_FindObject(objectID, ring, ringSystem) || ringSystem != system)
            return false;
        unsigned int type = 0;
        ring->GetType(type);
        return (type & OBJ_TRADELANE_RING) != 0;
    }
} // namespace

// Only for the own ship of the sender and two rings of its system. The other players are told.
// Retail: 0x06cf0a90
void IServerImpl::GoTradelane(GameClientID playerID, const GoTradelaneInfo& info)
{
    if (info.ObjectID != g_Players[playerID].ShipObjectID) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    if (!IsTradeLaneRing(sys, info.TradelaneRing1) || !IsTradeLaneRing(sys, info.TradelaneRing2))
        return;
    AntiCheat::OnTradeLane(playerID, true);
    sys->NotifyGoTradelane(info.ObjectID, info.TradelaneRing1, info.TradelaneRing2,
                             info.MidLane, 0.0f);
}

// Only for the own ship of the sender.
// Retail: 0x06cf0af0
void IServerImpl::StopTradelane(GameClientID sessionID, WorldObjectID shipID, WorldObjectID tradelaneRing1, WorldObjectID tradelaneRing2)
{
    if (shipID != g_Players[sessionID].ShipObjectID) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(shipID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    AntiCheat::OnTradeLane(sessionID, false);
    sys->NotifyStopTradelane(shipID, tradelaneRing1, tradelaneRing2);
}

// Unknown targets are skipped.
// Retail: 0x06cf0b50
void IServerImpl::TractorObjects(GameClientID playerID, const TractorObjectsInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr)
        return;
    std::vector<IObjRW*> targets;
    int const count = (int)info.TargetIDs.size();
    for (int index = 0; index < count; ++index)
    {
        IObjRW* const target = Server_LookupGameObject(info.TargetIDs[index]);
        if (target == nullptr)
            continue;
        targets.push_back(target);
    }
    static_cast<IObjAffect*>(ship)->TractorAll(&info.TractorEquipID, targets,
                                           playerID);
}

// An unknown target clears the target.
// Retail: 0x06cf0c70
void IServerImpl::SetTarget(GameClientID playerID, const SetTargetInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr)
        return;
    IObjAffect* const affect = static_cast<IObjAffect*>(ship);
    if (info.SubObjID == SUBOBJ_ID_NONE)
    {
        IObjRW* const target = Server_LookupGameObject(info.TargetObjectID);
        affect->SetTarget(target, info.TargetSubObjID, playerID);
        return;
    }
    IObjRW* const target = Server_LookupGameObject(info.TargetObjectID);
    affect->SetGunTarget(&info.SubObjID, target, info.TargetSubObjID,
                    playerID);
}

// Ends the trade of the player.
// Retail: 0x06cf0d50
void IServerImpl::JettisonCargo(GameClientID playerID, const JettisonCargoInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr)
        return;
    g_Players[playerID].TerminateTrade();
    static_cast<IObjAffect*>(ship)->JettisonCargo(info.ItemID, (int)info.Count,
                                           playerID);
}

// Ends the trade of the player. Freelancer 1.1 lets a client fire the weapons of any object.

// Retail: 0x06cf0dc0
void IServerImpl::FireWeapon(GameClientID playerID, const FireWeaponInfo& info)
{
    CSrvGameObject* const ship = FindOwnLiveShip(playerID, info.ObjectID);
    if (ship == nullptr || !std::isfinite(Dot(info.TargetPos, info.TargetPos)))
        return;
    g_Players[playerID].TerminateTrade();
    static_cast<IObjAffect*>(ship)->FireWeapons(info.Hardpoints.data(),
                                           (unsigned)info.Hardpoints.size(),
                                           &info.TargetPos, playerID);
}

// Constants and helpers local to this file.
namespace
{
    constexpr char WEAPON_GROUP_PREFIX[] = "wg = ";
    constexpr int WEAPON_GROUP_PREFIX_LENGTH = sizeof(WEAPON_GROUP_PREFIX) - 1;
    constexpr int WEAPON_GROUP_LINE_SIZE = 0x1f0; // with '\n' and the terminator
    constexpr int MAX_INT_DIGITS = 10;

    // Tests for the text a client sends: lines "wg = <int>, <hardpoint>\n", each shorter than
    // WEAPON_GROUP_LINE_SIZE and without control characters, and an empty line at the end. The
    // text goes into the save as it is, so another text could add its own keys there.
    bool Server_IsWeaponGroupText(const char* text)
    {
        const char* line = text;
        for (;;)
        {
            if (line[0] == '\n')
                return line[1] == '\0';
            if (strncmp(line, WEAPON_GROUP_PREFIX, WEAPON_GROUP_PREFIX_LENGTH) != 0)
                return false;
            const char* cursor = line + WEAPON_GROUP_PREFIX_LENGTH;
            if (*cursor == '-')
                ++cursor;
            const char* const digits = cursor;
            while (*cursor >= '0' && *cursor <= '9')
                ++cursor;
            if (cursor == digits || cursor - digits > MAX_INT_DIGITS)
                return false;
            if (cursor[0] != ',' || cursor[1] != ' ')
                return false;
            cursor += 2;
            while ((unsigned char)(*cursor) >= ' ' && *cursor != ASCII_DELETE)
                ++cursor;
            if (*cursor != '\n' || cursor - line > WEAPON_GROUP_LINE_SIZE - 2)
                return false;
            line = cursor + 1;
        }
    }
} // namespace

// An invalid text leaves the old groups.
// Retail: 0x06cf0e40
void IServerImpl::SetWeaponGroup(GameClientID sessionID, unsigned char* data, int size)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // data must have a terminator; size is not used. Freelancer 1.1 stores any text.
    (void)size;
    if (!Server_IsWeaponGroupText(reinterpret_cast<const char*>(data)))
        return;
    player->SetWeaponGroupLines(reinterpret_cast<const char*>(data));
}

// Sets flags in the visit map; none can be cleared. data is a VisitedStateHeader and its entries.
// Retail: 0x06cf0e90
void IServerImpl::SetVisitedState(GameClientID sessionID, unsigned char* data, int size)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];

    // Freelancer 1.1 reads behind the end of a short block.
    if (size < (int)sizeof(VisitedStateHeader)) return;
    const VisitedStateHeader* const header = reinterpret_cast<const VisitedStateHeader*>(data);
    int count = header->Count;
    if (count < 0 ||
        count > (size - (int)sizeof(VisitedStateHeader)) / (int)sizeof(VisitedStateEntry))
        return;
    const VisitedStateEntry* entry = reinterpret_cast<const VisitedStateEntry*>(header + 1);
    for (int i = 0; i < count; i++, ++entry)
    {
        player->MergeVisitFlags(entry->ID, entry->VisitFlags);
    }
}

// The controllers compute the path.
// Retail: 0x06cf0f00
void IServerImpl::RequestBestPath(GameClientID sessionID, unsigned char* data, int size)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // Freelancer 1.1 does not test the length.
    if (size < (int)sizeof(BestPathRequest)) return;

    const BestPathRequest* const request = reinterpret_cast<const BestPathRequest*>(data);
    pub::Controller::BestPathRequestMessage msgData;
    msgData.PlayerID = sessionID;
    msgData.ClientCookie = request->Header.ClientCookie;
    msgData.FromSystemID = request->From.SystemID;
    msgData.FromPosition = request->From.Position;
    msgData.ToPosition = request->To.Position;
    msgData.ToSystemID = request->To.SystemID;
    SendToAll<Message::REQUEST_BEST_PATH>(msgData);
}

// Retail: 0x06cf0fa0
void IServerImpl::RequestPlayerStats(GameClientID sessionID, unsigned char* data, int size)
{
    (void)data; (void)size;
    PlayerSlot const* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    SendToAll<Message::REQUEST_PLAYER_STATS>(sessionID);
}

// sessionID is not tested.
// Retail: 0x06cf0ff0
void IServerImpl::PopUpDialog(GameClientID sessionID, PopUpButton button)
{
    pub::Controller::PopUpDialogMessage msgData = { sessionID, button };
    SendToAll<Message::POP_UP_DIALOG>(msgData);
}

// Sends the positions of the other members. The client interface takes over the buffer.
// Retail: 0x06cf1020
void IServerImpl::RequestGroupPositions(GameClientID sessionID, unsigned char* data, int size)
{
    (void)data; (void)size;
    PlayerSlot const* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;

    CPlayerGroup const* group = player->Group;
    if (!group)
    {
        // without a group: a count of 0
        unsigned int* empty = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
        *empty = 0;
        g_ClientInterface->SendCommonRequestGroupPositions(
            sessionID, reinterpret_cast<unsigned char*>(empty), sizeof(*empty));
        return;
    }

    unsigned int count = group->GetMemberCount();
    unsigned int others = ((int)count > 0) ? (count - 1) : count;
    unsigned int bufSize = others * sizeof(GroupPositionEntry) + sizeof(others);
    unsigned char* buf = static_cast<unsigned char*>(::operator new(bufSize));
    *reinterpret_cast<unsigned int*>(buf) = others;

    GroupPositionEntry* entry = reinterpret_cast<GroupPositionEntry*>(buf + sizeof(others));
    for (int i = 0; i < (int)count; ++i)
    {
        GameClientID memberID = group->GetMember(i);
        if (memberID == sessionID) continue;
        PlayerSlot const* member = &g_Players[memberID];
        entry->SystemID = member->SystemID;
        entry->RepVibe = (unsigned int)member->RepVibe;
        if (member->ShipObjectID != NO_OBJECT_ID)
        {
            entry->BaseID = NO_BASE_ID;
            // null when the member's last base is in a system that universe.ini does not have
            CStarSystem* const memberSystem = SysDB_LookupSystem(entry->SystemID);
            CSrvGameObject* const memberShip = (memberSystem != nullptr)
                ? memberSystem->FindObject(member->ShipObjectID, OBJ_SHIP_MASK)
                : nullptr;
            if (memberShip == nullptr)
            {
                entry->Position = {0.0f, 0.0f, 0.0f};
            }
            else
            {
                entry->Position = memberShip->GetPosition();
            }
        }
        else
        {
            entry->Position = {0.0f, 0.0f, 0.0f};
            entry->BaseID = member->CurrentBase;
        }
        ++entry;
    }

    g_ClientInterface->SendCommonRequestGroupPositions(sessionID, buf, bufSize);
}

// Helpers local to this file.
namespace
{
// Size of the longest line of a save, which is also the longest entry of the mission log.
constexpr unsigned int LOG_LINE_SIZE = 0x1000;
// The greatest length of the text that Server_FormatMissionLogEntry writes for a header and for a
// node.
const unsigned int LOG_ENTRY_HEADER_TEXT = 10 + 2 + 5;
const unsigned int LOG_NODE_TEXT = 2 + 10 + 2 + 5 + 2 + 3;

// The size of a flattened FmtStr in data, or 0 when it is invalid: too long for size, nested
// deeper than depth, a nav marker in multiplayer (the save would store its address), or a text
// that does not fit into a line of the save. text counts the length of that text.
unsigned int Server_MissionLogEntrySize(const unsigned char* data, unsigned int size,
                                        unsigned int& text, unsigned int depth)
{
    if (size < sizeof(FmtStrFlat))
        return 0;
    unsigned short const nodeCount = reinterpret_cast<const FmtStrFlat*>(data)->NodeCount;
    text += LOG_ENTRY_HEADER_TEXT;
    unsigned int used = sizeof(FmtStrFlat);
    for (unsigned int index = 0; index < nodeCount; ++index)
    {
        if (size - used < FMT_VAL_HEADER_BYTES)
            return 0;
        unsigned short const tag = reinterpret_cast<const FmtValFlat*>(data + used)->TypeTag;
        used += FMT_VAL_HEADER_BYTES;
        text += LOG_NODE_TEXT;
        if (text >= LOG_LINE_SIZE)
            return 0;
        if (tag == FmtStr::TAG_NAV_MARKER)
        {
            if (!SinglePlayer())
                return 0;
            if (size - used < sizeof(FmtStr::NavMarker))
                return 0;
            used += sizeof(FmtStr::NavMarker);
        }
        else if (tag == FmtStr::TAG_FMT_STR)
        {
            if (depth == 0)
                return 0;
            text += 1;
            unsigned int const nested =
                Server_MissionLogEntrySize(data + used, size - used, text, depth - 1);
            if (nested == 0)
                return 0;
            used += nested;
        }
        else
        {
            if (size - used < sizeof(FmtValFlat::Value))
                return 0;
            used += sizeof(FmtValFlat::Value);
        }
    }
    return text < LOG_LINE_SIZE ? used : 0;
}
} // namespace

// Operation 0 clears the log, 1 adds entries in front.
// Retail: 0x06cf11c0
void IServerImpl::SetMissionLog(GameClientID sessionID, unsigned char* data, int size)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;

    // The entries come from the client and must be tested before they are used. Freelancer 1.1
    // does not test them.
    if (size < (int)sizeof(MissionLogDataHeader)) return;
    const MissionLogDataHeader* const header = reinterpret_cast<const MissionLogDataHeader*>(data);
    if (header->Type == MISSION_LOG_DATA_ONE_FMTSTR)
    {
        unsigned int left = (unsigned int)size - sizeof(MissionLogDataHeader);
        unsigned char const* walk = data + sizeof(MissionLogDataHeader);
        for (int count = header->Count; count > 0; --count)
        {
            unsigned int text = 0;
            unsigned int const used =
                Server_MissionLogEntrySize(walk, left, text, FMT_STR_FLAT_MAX_DEPTH);
            if (used == 0) return;
            walk += used;
            left -= used;
        }
    }
    player->ApplyMissionLogUpdate(data, size);
}

// Retail: 0x06cf1210
void IServerImpl::SetInterfaceState(GameClientID sessionID, unsigned char* data, int size)
{
    if (!g_Players.IsValid(sessionID)) return;
    // Freelancer 1.1 does not test the length.
    if (size < (int)sizeof(unsigned int)) return;
    g_Players[sessionID].SetInterfaceState(*reinterpret_cast<unsigned int*>(data));
}

// 0xffffffff in multiplayer. The client interface takes over the block.
// Retail: 0x06cf1260
void IServerImpl::RequestRankLevel(GameClientID sessionID, unsigned char* data, int size)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    unsigned int* const rankBlock = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
    if (SinglePlayer())
    {
        *rankBlock = player->GetRankLevel();
    }
    else
    {
        *rankBlock = MP_RANK_UNAVAILABLE;
    }
    g_ClientInterface->SendCommonRequestRankLevel(
        sessionID, reinterpret_cast<unsigned char*>(rankBlock), sizeof(*rankBlock));
}

// Freelancer 1.1 does not test the owner of the scanner.
// Retail: 0x06cf12e0
void IServerImpl::SPScanCargo(const WorldObjectID& scannerID, const WorldObjectID& targetID,
                     GameClientID sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, scannerID)) return;
    pub::Controller::CargoScannedMessage msgData = { scannerID, targetID };
    SendToAll<Message::CARGO_SCANNED>(msgData);
}

// Ends the trade when an item was used. Freelancer 1.1 does not test the owner.
// Retail: 0x06cf1310
void IServerImpl::SPRequestUseItem(const SPUseItem& info, GameClientID sessionID)
{
    CSrvGameObject* const ship = FindOwnLiveShip(sessionID, info.ObjectID);
    if (ship == nullptr)
        return;
    if (static_cast<IObjAffect*>(ship)->UseItem(info.ItemID, info.Count,
                                               sessionID) != 0)
        return;
    g_Players[sessionID].TerminateTrade();
}

// A player can only become invincible while he waits for a dock or during a camera scene.
// Retail: 0x06cf1380
void IServerImpl::SPRequestInvincibility(WorldObjectID shipID, bool invincible,
                                InvincibilityReason reason, GameClientID sessionID)
{
    PlayerSlot const* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    if (player->ShipObjectID != shipID) return;

    Invincibility cmd = {};
    cmd.Type = reason;
    cmd.FromPlayers = invincible;
    cmd.Protect = invincible;
    if (!invincible)
    {
        cmd.MaxHPLoss = 1.0f;
    }
    else
    {
        if (reason == INVINCIBILITY_DOCKING)
        {
            CStarSystem* const system = SysDB_LookupSystem(player->SystemID);
            if (system == nullptr)
                return;
            bool queued = false;
            std::list<CSrvGameObject*> solars;
            system->CollectDockableSolars(solars, NO_BASE_ID);
            for (CSrvGameObject* solar : solars)
            {
                if (static_cast<CSrvEqObj*>(solar)->IsShipQueued(shipID))
                {
                    queued = true;
                    break;
                }
            }
            if (!queued)
                return;
        }
        else if (reason != INVINCIBILITY_CAMERA || !AntiCheat::AcceptCameraScene(sessionID))
        {
            return;
        }
    }

    CSrvGameObject* const obj = Server_LookupGameObject(shipID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    obj->SetInvincible(cmd);
}

// For an object with an AI. In single player the controllers are told too.
// Retail: 0x06cf1540
void IServerImpl::SetManeuver(GameClientID sessionID, const SetManeuverInfo& info)
{
    if (!g_Players.IsValidShipOwner(sessionID, info.ShipFrom)) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, system)) return;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr) return;
    if (!IsObjectClass(raw, CObject::CLASS_EQ_OBJ)) return;
    SendBehaviorEvent(raw, BehaviorManagerEvent::EVENT_SET_MANEUVER, &info);
    if (!SinglePlayer())
        return;
    pub::Controller::PlayerManeuverMessage msgData;
    msgData.PlayerID = sessionID;
    msgData.TargetID = info.ObjectID;
    msgData.BehaviorID = info.ManeuverID;
    SendToAll<Message::PLAYER_MANEUVER>(msgData);
}

// Single player lands on baseID. In multiplayer, where the original client does not send this,
// the ship lands only on the base it is docking with, and only when it is inside the docking
// sphere of its port.
// Retail: 0x06cf15f0
void IServerImpl::Dock(const UniverseBaseID& baseID, const GameClientID& sessionID)
{
    if (SinglePlayer())
    {
        Server_LandPlayer(baseID, sessionID);
        return;
    }
    UniverseBaseID const queuedBaseID = AntiCheat::QueuedDockBase(baseID, sessionID);
    if (queuedBaseID == NO_BASE_ID) return;
    Server_LandPlayer(queuedBaseID, sessionID);
}

// The client enters the base later with BaseEnter. sessionID is not tested.
void Server_LandPlayer(UniverseBaseID baseID, GameClientID sessionID)
{
    // A ship in a jump is in no system.
    PlayerData const& slot = g_Players[sessionID];
    CSrvGameObject* shipObj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(slot.ShipObjectID, shipObj, system)) return;
    if (system == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: landing player %u during a jump; the player is not landed\n",
              __FILE__, __LINE__, (unsigned int)sessionID);
        return;
    }

    Universe::IBase const* const base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    bool const land = true;
    system->QueueDock(shipObj, nullptr, &baseID, &land);

    // the next update lands the ship
    if (base->SystemID == slot.SystemID) return;

    // The base is in another system. The update lands the ship now, and the player changes the
    // system.
    system->Update(DOCK_QUEUE_STEP_SECONDS);

    g_Players[sessionID].FlushPendingVisits();

    pub::Controller::SystemExitMessage leaveEvent;
    leaveEvent.SystemID = system->GetSystemInfo()->NicknameID;
    leaveEvent.ToSystemID = base->SystemID;
    leaveEvent.PlayerID = sessionID;
    SendToAll<Message::SYSTEM_EXIT>(leaveEvent);

    g_Players[sessionID].SystemID = leaveEvent.ToSystemID;

    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.SystemID = leaveEvent.ToSystemID;
    enterEvent.OtherSystemID = system->GetSystemInfo()->NicknameID;
    enterEvent.PlayerID = sessionID;
    SendToAll<Message::SYSTEM_ENTER>(enterEvent);
}

// Ends the present trade of sessionID, which is not tested.
// Retail: 0x06cf1780
void IServerImpl::InitiateTrade(GameClientID sessionID, GameClientID targetSessionID)
{
    PlayerSlot const* const target = PlayerDB_GetPlayer(targetSessionID);
    if (!target || target->TradeRequestPartner != sessionID || sessionID == targetSessionID)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }

    PlayerSlot const* const player = &g_Players[sessionID];
    if (player->TradeOffer != nullptr)
        TerminateTrade(sessionID, TRADE_END_INTERRUPTED);

    if (target->TradeOffer != nullptr)
    {
        g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, TRADE_END_PARTNER_BUSY);
        return;
    }

    CPlayerTradeOffer* const sourceOffer = new CPlayerTradeOffer();
    CPlayerTradeOffer* const targetOffer = new CPlayerTradeOffer();

    sourceOffer->SetSourcePlayerID(sessionID);
    sourceOffer->SetTargetPlayerID(targetSessionID);
    sourceOffer->SetTargetOffer(targetOffer);
    targetOffer->SetSourcePlayerID(targetSessionID);
    targetOffer->SetTargetPlayerID(sessionID);
    targetOffer->SetTargetOffer(sourceOffer);

    g_Players[sessionID].TradeOffer = sourceOffer;
    g_Players[targetSessionID].TradeOffer = targetOffer;

    StopTradeRequest(targetSessionID);

    g_ClientInterface->SendCommonPlayerTradeInitiateTrade(sessionID, g_Players[targetSessionID].ShipObjectID);
    g_ClientInterface->SendCommonPlayerTradeInitiateTrade(targetSessionID, g_Players[sessionID].ShipObjectID);
}

// The player is told even without a trade.
// Retail: 0x06cf1990
void IServerImpl::TerminateTrade(GameClientID sessionID, TradeEndReason reason)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;

    CPlayerTradeOffer const* const offer = player->TradeOffer;
    if (offer != nullptr)
    {
        GameClientID const partnerID = offer->GetTargetPlayerID();
        player->TradeOffer = nullptr;
        CPlayerTradeOffer const* const partnerOffer = offer->GetTargetOffer();
        if (partnerID != NO_CLIENT_ID && partnerOffer != nullptr)
        {
            g_Players[partnerID].TradeOffer = nullptr;
            delete partnerOffer;
            g_ClientInterface->SendCommonPlayerTradeTerminateTrade(partnerID, reason);
        }
        delete offer;
    }

    g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, reason);
}

// Helpers local to this file.
namespace
{
    // null for an object that is no ship.
    CShip* TradeShipOf(CSrvGameObject* obj)
    {
        return obj != nullptr ? ObjectCast<CShip>(static_cast<CBase*>(obj)->Cobject(), CObject::CLASS_SHIP) : nullptr;
    }

    bool CanPay(PlayerSlot const& player, CPlayerTradeOffer& offer)
    {
        return offer.GetMoneyOffered() <= (unsigned long)player.GetCash();
    }

    // The item of the list with the id and the archetype of wanted. Without one an item of the same
    // archetype. null when the count is too small, or for mission items and mounted equipment.
    EquipDesc const* FindTradeItem(EquipDescList const& list, EquipDesc const& wanted)
    {
        EquipDesc const* found = list.FindEquipmentItem(wanted.ID);
        bool const fits = found != nullptr && found->ArchID == wanted.ArchID && !found->Mission &&
                          (!found->Equipped || ArchIsCombinable(found->ArchID)) && found->Count >= wanted.Count;
        if (!fits)
            found = list.FindMatchingCargo(wanted.ArchID, wanted.Count, wanted.Health);
        // FindMatchingCargo compares the count only for goods that can be stacked.
        return found != nullptr && found->Count >= wanted.Count ? found : nullptr;
    }

    // Finds the items of the offer among those of the player. false when one of them is gone.
    // outItems gets the ids and healths of the player's items and the counts of the offer.
    bool FindOfferedItems(PlayerSlot const& player, std::list<EquipDesc> const& items,
                          std::vector<EquipDesc>& outItems)
    {
        EquipDescList cargo(player.GetEquipment());
        for (EquipDesc const& item : items)
        {
            // The sum of the offered counts can overflow.
            if (item.Count <= 0)
                return false;
            EquipDesc const* const found = FindTradeItem(cargo, item);
            if (found == nullptr)
                return false;
            // Another gun of the same type can have another health than the partner has seen.
            if (found->ID != item.ID && !ArchIsCombinable(item.ArchID))
                return false;
            outItems.push_back(*found);
            outItems.back().Count = item.Count;
            cargo.RemoveEquipmentItem(found->ID, item.Count);
        }
        return true;
    }

    // The free space after the trade. false when the player has no ship.
    bool GetFreeHoldAfterTrade(PlayerSlot const& player, int givenVolume, int receivedVolume, int& outFree)
    {
        // Freelancer 1.1 crashes when one side has no ship in space.
        Archetype::CShipArchetype const* const shipArch = Archetype::GetShip(player.GetShipArchetype());
        if (shipArch == nullptr)
            return false;
        float const hold = (float)(int)shipArch->HoldSize;
        outFree = (int)((double)hold - (double)player.GetEquipment().GetCargoSpaceOccupied())
                  - receivedVolume + givenVolume;
        return true;
    }

    // items is the result of FindOfferedItems for from.
    void MoveOfferedItems(PlayerSlot& from, PlayerSlot& to, std::vector<EquipDesc> const& items)
    {
        for (EquipDesc const& item : items)
        {
            from.RemoveEquipment(item.ID, item.Count, true);
            to.AddEquipment(item.ArchID, EquipDesc::CARGO_BAY_HP_NAME, item.Count, item.Health,
                            /*equipped*/false, /*bMission*/false, /*bNotify*/true);
        }
    }
} // namespace

// When both have accepted, the money, the cargo and the free space of both are tested before
// anything is exchanged.
// Retail: 0x06cf1a40
void IServerImpl::AcceptTrade(GameClientID sessionID, bool accepted)
{
    PlayerSlot const* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    CPlayerTradeOffer* const offer = player->TradeOffer;
    if (offer == nullptr) return;

    offer->SetAccepted(accepted);

    GameClientID const partnerID = offer->GetTargetPlayerID();
    PlayerSlot& own = g_Players[sessionID];
    PlayerSlot& partner = g_Players[partnerID];
    g_ClientInterface->SendCommonPlayerTradeAcceptTrade(partnerID, own.ShipObjectID, accepted);

    CPlayerTradeOffer* const partnerOffer = partner.TradeOffer;
    if (!partnerOffer->GetAccepted()) return;
    if (!offer->GetAccepted()) return;

    if (!CanPay(own, *offer) || !CanPay(partner, *partnerOffer))
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }

    CSrvGameObject* const ownObj = Server_LookupGameObject(own.ShipObjectID);
    CSrvGameObject* const partnerObj = Server_LookupGameObject(partner.ShipObjectID);
    AntiCheat::MeasureTradeDistance(sessionID, ownObj, partnerObj);

    std::vector<EquipDesc> ownItems;
    std::vector<EquipDesc> partnerItems;
    if (!FindOfferedItems(own, offer->GetList().GetItems(), ownItems) ||
        !FindOfferedItems(partner, partnerOffer->GetList().GetItems(), partnerItems))
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }

    int const ownVolume = (int)offer->GetList().GetCargoSpaceOccupied();
    int const partnerVolume = (int)partnerOffer->GetList().GetCargoSpaceOccupied();
    int ownFree;
    int partnerFree;
    if (!GetFreeHoldAfterTrade(own, ownVolume, partnerVolume, ownFree) ||
        !GetFreeHoldAfterTrade(partner, partnerVolume, ownVolume, partnerFree))
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }
    if (ownFree < 0 || partnerFree < 0)
    {
        TerminateTrade(sessionID, TRADE_END_INSUFFICIENT_SPACE);
        return;
    }

    CShip* const ownShip = TradeShipOf(ownObj);
    CShip* const partnerShip = TradeShipOf(partnerObj);
    if (ownShip == nullptr || partnerShip == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }

    own.AdjustCash((int)(partnerOffer->GetMoneyOffered() - offer->GetMoneyOffered()),
                    true);
    partner.AdjustCash((int)(offer->GetMoneyOffered() - partnerOffer->GetMoneyOffered()),
                        true);

    MoveOfferedItems(own, partner, ownItems);
    MoveOfferedItems(partner, own, partnerItems);

    ownShip->SyncCargo(own.GetEquipment());
    partnerShip->SyncCargo(partner.GetEquipment());

    CSrvGameObject* scratchObj = nullptr;
    CStarSystem* shipSystem = nullptr;
    // a ship during a jump is in no system
    if (Server_FindObject(ownShip->GetID(), scratchObj, shipSystem) && shipSystem != nullptr)
    {
        shipSystem->SendRemoteCargoUpdate(ownObj);
        shipSystem->SendRemoteCargoUpdate(partnerObj);
    }

    TerminateTrade(sessionID, TRADE_END_COMPLETED);
}

// Helpers local to this file.
namespace
{
    // The offer of the player, with both acceptances taken back. Without a trade the player is
    // told that it has ended, and the result is null.
    CPlayerTradeOffer* OpenOfferForChange(GameClientID sessionID)
    {
        PlayerSlot const* const player = PlayerDB_GetPlayer(sessionID);
        if (!player) return nullptr;
        CPlayerTradeOffer* const offer = player->TradeOffer;
        if (offer == nullptr)
        {
            g_Server.TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
            return nullptr;
        }
        CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
        if (partnerOffer != nullptr)
            partnerOffer->SetAccepted(false);
        offer->SetAccepted(false);
        return offer;
    }

    // The item with the id and the health of the player's own one. Items that are in the offer
    // already do not count. An item that the player does not have stays as it is, and the trade
    // fails at the end.
    EquipDesc WithKnownHealth(EquipDesc const& item, CPlayerTradeOffer& offer, GameClientID sessionID)
    {
        EquipDescList cargo(g_Players[sessionID].GetEquipment());
        for (EquipDesc const& offered : offer.GetList().GetItems())
            cargo.RemoveEquipmentItem(offered.ID, offered.Count);

        EquipDesc result = item;
        EquipDesc const* const known = FindTradeItem(cargo, item);
        if (known == nullptr)
            return result;
        result.ID = known->ID;
        result.Health = known->Health;
        AntiCheat::ObserveTradeHealth(sessionID, item, known->Health);
        return result;
    }
} // namespace

// Takes back both acceptances.
// Retail: 0x06cf2010
void IServerImpl::SetTradeMoney(GameClientID sessionID, unsigned long money)
{
    CPlayerTradeOffer* const offer = OpenOfferForChange(sessionID);
    if (offer == nullptr) return;
    offer->SetMoneyOffered(money);
    g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
        sessionID, g_Players[sessionID].ShipObjectID, money);
    g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, money);
}

// Takes back both acceptances. The health in the offer is that of the player's own item.
// Retail: 0x06cf20e0
void IServerImpl::AddTradeEquip(GameClientID sessionID, const EquipDesc& equip)
{
    if (!AntiCheat::AcceptTradeItem(equip, sessionID)) return;
    CPlayerTradeOffer* const offer = OpenOfferForChange(sessionID);
    if (offer == nullptr) return;
    EquipDesc const item = WithKnownHealth(equip, *offer, sessionID);
    offer->GetList().AddEquipmentItem(item, ArchIsCombinable(item.ArchID));
    g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
        sessionID, g_Players[sessionID].ShipObjectID, item);
    g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, item);
}

// Takes back both acceptances, also when the item is not in the offer.
// Retail: 0x06cf21c0
void IServerImpl::DelTradeEquip(GameClientID sessionID, const EquipDesc& equip)
{
    if (!AntiCheat::AcceptTradeItem(equip, sessionID)) return;
    CPlayerTradeOffer* const offer = OpenOfferForChange(sessionID);
    if (offer == nullptr) return;
    EquipDescList& list = offer->GetList();
    EquipDesc const* const hit = FindTradeItem(list, equip);
    if (hit != nullptr)
        list.RemoveEquipmentItem(hit->ID, equip.Count);
    g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
        sessionID, g_Players[sessionID].ShipObjectID, equip);
    g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, equip);
}

// Starts the trade when the other player has asked for it already.
// Retail: 0x06cf22c0
void IServerImpl::RequestTrade(GameClientID sessionID, GameClientID targetSessionID)
{
    PlayerSlot const* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    PlayerSlot const* const target = PlayerDB_GetPlayer(targetSessionID);
    if (!target) return;
    if (g_Players[sessionID].TradeOffer != nullptr) return;
    if (g_Players[targetSessionID].TradeRequestPartner == sessionID)
    {
        InitiateTrade(sessionID, targetSessionID);
        return;
    }
    g_Players[sessionID].SetTradeRequest(targetSessionID);
}

// Retail: 0x06cf2350
void IServerImpl::StopTradeRequest(GameClientID sessionID)
{
    PlayerSlot const* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, TRADE_END_CANCELLED);
    g_Players[sessionID].CancelTradeRequest(true);
}

// Retail: 0x06cf23b0
void IServerImpl::DumpPacketStats(const char* name)
{
    if (g_ClientInterface) g_ClientInterface->DumpPacketStats(name);
}

// The client is told with LAUNCH without a launch object, or for another system with
// SYSTEM_SWITCH_OUT, which then names the system instead of a gate. SystemSwitchOutComplete ends
// such a move.
//
// Decomp-only.
bool Server_MovePlayerShip(GameClientID playerID, Vector const& position, Matrix const* orientation,
                           StarSystemID systemID)
{
    if (!g_Players.IsValid(playerID))
        return false;
    PlayerData const& player = g_Players[playerID];
    WorldObjectID const shipID = player.ShipObjectID;
    CSrvGameObject* ship = nullptr;
    CStarSystem* system = nullptr;
    bool const inSpace = IsSetID(shipID) &&
                         !IsSetID(player.CurrentBase) &&
                         Server_FindLiveObject(shipID, ship, system) && system != nullptr &&
                         system == SysDB_LookupSystem(player.SystemID) && ship->Cobj() != nullptr;
    if (!inSpace)
        return false;

    Matrix const rotation = orientation != nullptr ? *orientation : ship->Cobj()->GetOrientation();
    if (systemID != NO_SYSTEM_ID && systemID != player.SystemID)
    {
        // not while the ship uses a dock or gate or waits for another move
        if (static_cast<CSrvShip*>(ship)->DockedObjID != NO_OBJECT_ID ||
            FindPendingSystemMove(playerID) != nullptr || SysDB_LookupSystem(systemID) == nullptr)
        {
            return false;
        }
        s_PendingSystemMoves[playerID] = {shipID, systemID, position, rotation, GetTickCount64()};
        ServerSystemSwitchOutInfo switchOut;
        switchOut.ShipID = shipID;
        switchOut.GateID = (WorldObjectID)systemID;  // a system instead of a gate
        g_ClientInterface->SendServerSystemSwitchOut(playerID, switchOut);
        return true;
    }
    ServerLaunchInfo launch;
    launch.ShipID = shipID;
    launch.LaunchObjID = NO_OBJECT_ID;
    launch.LaunchPosIndex = (unsigned int)pub::AI::NO_DOCK_PORT;
    launch.Orientation = MatrixToQuaternion(rotation);
    launch.Position = position;
    g_ClientInterface->SendServerLaunch(playerID, launch);
    pub::SpaceObj::Relocate(shipID, player.SystemID, position, rotation);
    AntiCheat::OnServerMove(playerID, position);
    return true;
}
