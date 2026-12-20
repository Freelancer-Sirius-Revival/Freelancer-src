// The in-space half of IServerImpl: weapons fire, equipment, cruise and thruster activation,
// targeting, tradelanes, docking, jettison and mining, player-to-player trade, hail and comm,
// and the single-player collision and object-update reports (SP*).
//
// The class is declared in IServerImpl.h; startup, login and base requests are in
// IServerImpl.cpp.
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
#include <vector>
#include <map>
#include <list>
#include <cstring>
#include <cstddef>

// Constants, types and helpers local to this file.
namespace
{
constexpr float PLAYER_LAUNCH_THROTTLE = 0.2f;
constexpr double MIN_MUNITION_HIT_HEALTH = 0.0001;
constexpr float DOCK_QUEUE_STEP_SECONDS = 0.2f;
constexpr unsigned int MP_RANK_UNAVAILABLE = 0xffffffff;

// One entry of the block RequestGroupPositions sends (SendCommonRequestGroupPositions), after
// a dword count of the entries. The client reads it as NavMapGroupMember.
struct GroupPositionEntry
{
    Vector Position;         // +0x00 zero when the ship lookup fails; unwritten when in a base
    unsigned int BaseID;     // +0x0c zero when the member has a ship
    unsigned int SystemID;   // +0x10
    unsigned int RepVibe;    // +0x14 PlayerData::RepVibe
};
static_assert(sizeof(GroupPositionEntry) == 0x18, "GroupPositionEntry is 0x18 bytes");

// Where the owner's client has a ship that launches from the object launchObjID of sys when the
// launch starts, for a ship placed at shipPos with orientation shipOrient (LaunchPathStart).
// Without a launch object the client starts the ship at shipPos.
Vector ClientLaunchStart(CStarSystem* sys, unsigned int launchObjID, Vector const& shipPos,
                         Matrix const& shipOrient)
{
    if (launchObjID == 0)
        return shipPos;
    CSrvGameObject* const launchObj = sys->FindObject(launchObjID);
    CEqObj const* const launchEq = (launchObj != nullptr) ? launchObj->Ceqobj() : nullptr;
    if (launchEq == nullptr)
        return shipPos;
    return LaunchPathStart(*launchEq, shipPos, shipOrient);
}

// Decomp-only: a move of a player's ship to another system without a gate
// (Server_MovePlayerShip). It waits from the SYSTEM_SWITCH_OUT sent to the client until the
// client reports the switch with SystemSwitchOutComplete.
struct PendingSystemMove
{
    unsigned int ShipID;
    unsigned int SystemID;
    Vector Position;
    Matrix Orientation;
    unsigned long long SentTicks;  // GetTickCount64 when the SYSTEM_SWITCH_OUT was sent
};

// Decomp-only: the moves that wait for their client, by session id.
std::map<unsigned int, PendingSystemMove> s_PendingSystemMoves;

// Decomp-only: a move the client has not reported within this time is dropped.
unsigned long long const PENDING_SYSTEM_MOVE_TIMEOUT_MS = 60000;

// Decomp-only: the session's pending move, or null when it has none or it is older than the
// timeout.
PendingSystemMove const* FindPendingSystemMove(unsigned int sessionID)
{
    std::map<unsigned int, PendingSystemMove>::const_iterator const entry =
        s_PendingSystemMoves.find(sessionID);
    if (entry == s_PendingSystemMoves.end())
        return nullptr;
    if (GetTickCount64() - entry->second.SentTicks > PENDING_SYSTEM_MOVE_TIMEOUT_MS)
        return nullptr;
    return &entry->second;
}

// The first half of a system switch: the SHIP_LEFT_SYSTEM message with gateID, the ship out
// of sys with its transit parameters in outParms, the player out of sys and into destSys.
void SwitchShipOut(unsigned int sessionID, CSrvGameObject* ship, CStarSystem* sys,
                   unsigned int gateID, CStarSystem* destSys, PhySys::CreateParms& outParms)
{
    unsigned int const destSystemID = destSys->GetSystemInfo()->NicknameID;

    pub::Controller::ShipLeftSystemMessage shipLeft;
    shipLeft.ShipID = ship->GetID();
    shipLeft.GateID = gateID;
    shipLeft.SystemID = sys->GetSystemInfo()->NicknameID;
    Server_ControllerDispatch(0, pub::Controller::Message::SHIP_LEFT_SYSTEM, &shipLeft);

    // RemoveShip fills the transit parameters from the body.
    sys->RemoveShip(ship, &outParms);
    sys->PlayerSwitchedOut(sessionID, destSystemID);
    destSys->AddPlayer(sessionID);
}

// The second half: the ship into destSys at pos and orient, the arrival sent to the clients
// (through arrival, which may be null), the player's system and the SYSTEM_ENTER message.
void SwitchShipIn(PlayerSlot* player, unsigned int sessionID, CSrvGameObject* ship,
                  CStarSystem* sys, CStarSystem* destSys, PhySys::CreateParms& parms,
                  CSrvGameObject* arrival, Vector const& pos, Matrix const& orient)
{
    // ArriveShip is handed the possibly-null arrival object.
    destSys->AddShip(ship, &parms, pos, orient);
    destSys->ArriveShip(ship, arrival, pos, orient);

    player->SystemID = destSys->GetSystemInfo()->NicknameID;

    pub::Controller::SystemEnterMessage systemEnter;
    systemEnter.SystemID = destSys->GetSystemInfo()->NicknameID;
    systemEnter.PlayerID = sessionID;
    systemEnter.OtherSystemID = sys->GetSystemInfo()->NicknameID;
    systemEnter.ArrivalObjID = (arrival != nullptr) ? arrival->GetID() : 0;
    systemEnter.Position = pos;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &systemEnter);
}

// Decomp-only: completes the session's pending move of Server_MovePlayerShip for a client that
// reports a switch without a gate. The ship arrives without an arrival object, so its client
// places it with AirlockIn; no autosave follows.
void CompletePendingSystemMove(PlayerSlot* player, unsigned int sessionID, CSrvGameObject* ship,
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
    SwitchShipOut(sessionID, ship, sys, 0, destSys, parms);
    SwitchShipIn(player, sessionID, ship, sys, destSys, parms, nullptr, move.Position,
                 move.Orientation);
    AntiCheat::OnAdminTeleport(sessionID, move.Position);
}

} // namespace

// The player's ship has finished the jump-out animation at a gate/hole; move it into the
// destination system at the arrival object.
// Retail: 0x06cef600
void IServerImpl::SystemSwitchOutComplete(unsigned int shipID, unsigned int sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // Not in a base, in a ship.
    if ((player->CurrentBase & FLIDMaker::ID_VALUE_MASK) != 0) return;
    if ((player->ShipObjectID & FLIDMaker::ID_VALUE_MASK) == 0) return;
    // Only the session's own ship is taken. The original reads any object the session owns
    // as a ship, its mines, missiles and countermeasures included.
    if (shipID != player->ShipObjectID) return;

    // A miss or a null system (in transit) ends it. obj is not null-tested.
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(shipID, obj, sys)) return;
    if (sys == nullptr) return;

    // The object's CSimple must be owned by this session.
    CObject* const shipRaw = obj->GetCObject();
    CSimple* const shipSimple = ObjectCast<CSimple>(shipRaw, CObject::CLASS_SIMPLE);
    if (shipSimple->GetOwnerPlayer() != sessionID) return;

    // The gate is the ship's DockedObjID (read with no class test; CompleteDock stores the
    // jump object's id right after its controller message), found among the jump gates,
    // airlock gates and jump holes; its CObject must be a CSolar.
    CSrvShip* const dockedShip = static_cast<CSrvShip*>(obj);
    CSrvGameObject* const gate = sys->FindObject(dockedShip->DockedObjID, OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);
    if (gate == nullptr)
    {
        // Decomp-only: without a gate, a move of Server_MovePlayerShip to another system.
        CompletePendingSystemMove(player, sessionID, obj, sys);
        return;
    }
    // Decomp-only: a jump through a gate ends any pending move.
    s_PendingSystemMoves.erase(sessionID);
    CObject* const gateRaw = gate->GetCObject();
    if (gateRaw == nullptr) return;
    if (!IsObjectClass(gateRaw, CObject::CLASS_SOLAR)) return;
    CSolar* const gateSolar = static_cast<CSolar*>(gateRaw);

    // GetTypeBits is called and its result dropped.
    (void)gate->GetTypeBits();

    unsigned int const destSystemID = gateSolar->GetDestSystem();
    IDString destGate = gateSolar->GetDestGate();

    // A gate that leads to a system that does not exist leaves the ship mid-jump with nowhere
    // to arrive. Single player cannot go on; in multiplayer the player is disconnected (the
    // character keeps its last save) and the server goes on.
    CStarSystem* const destSys = SysDB_LookupSystem(destSystemID);
    if (destSys == nullptr)
    {
        char const* const gateName = gateSolar->GetNickname().GetLogString();
        if (SinglePlayer())
        {
            DACOM_FatalError(__FILE__, __LINE__,
                             "Gate %s leads to system %s, which does not exist; the game "
                             "cannot go on",
                             gateName, FormatLogID(destSystemID, true));
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Gate %s leads to system %s, which does not exist; player %u "
              "is disconnected\n",
              __FILE__, __LINE__, gateName, FormatLogID(destSystemID, true), sessionID);
        g_ClientInterface->DisconnectClient(sessionID);
        return;
    }

    // The transit CreateParms, the defaults; RemoveShip fills it from the body.
    PhySys::CreateParms parms;
    SwitchShipOut(sessionID, obj, sys, dockedShip->DockedObjID, destSys, parms);

    // The arrival object picks the spot; without one, an FDUMP, the origin and the
    // identity orientation, and the SYSTEM_ENTER message names no arrival object.
    Vector pos;
    Matrix orient;
    CSrvGameObject* const arrival = destSys->FindSolar(&destGate.ID);
    if (arrival != nullptr)
    {
        static_cast<CSrvSolar*>(arrival)->ChooseSystemArrivalLocation(obj, pos, orient);
    }
    else
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Gate %s names arrival object %s in system %s, which "
              "does not exist; the ship arrives at the system's origin\n",
              __FILE__, __LINE__, gateSolar->GetNickname().GetLogString(),
              destGate.GetLogString(), FormatLogID(destSystemID, true));
        pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(orient);
    }

    SwitchShipIn(player, sessionID, obj, sys, destSys, parms, arrival, pos, orient);

    player->AutoSave();
}

// Reserves the ship id in CreatedShipID (which PlayerLaunch checks) and answers with
// SendServerRequestCreateShipResp. Without a FLIDMaker, flid and flag are 0.
// Retail: 0x06cef9e0
void IServerImpl::RequestCreateShip(unsigned int sessionID)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];
    if ((player->CreatedShipID & FLIDMaker::ID_VALUE_MASK) != 0)
    {
        g_ClientInterface->SendServerRequestCreateShipResp(sessionID, true, player->CreatedShipID);
        return;
    }
    unsigned int flid = 0;
    bool created = false;
    FLIDMaker* maker = FLIDMaker::GetInstance();
    if (maker != nullptr)
    {
        flid = maker->AllocateObjectID();
        created = flid != 0;
    }
    player->CreatedShipID = flid;
    g_ClientInterface->SendServerRequestCreateShipResp(sessionID, created, flid);
}

// Passes the base object ID to the ship. Both IDs come from the launch report.
// Retail: 0x06cefaa0
void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID)
{
    // rpclocal serializes both arguments, so neither is an implicit session id; baseObjID
    // goes to IObjAffect::LaunchComplete (CSrvShip::LaunchComplete sends it as the first
    // field of its controller message). No controller message of its own.
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    AntiCheat::ObserveCompletion("launch_complete", objectID);
    if (!Server_FindObject(objectID, obj, sys))
        return;
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->LaunchComplete(baseObjID);
}

// Passes the arrival system ID to the ship for its jump completion event.
// Retail: 0x06cefae0
void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID)
{
    // As LaunchComplete, with IObjAffect::JumpInComplete (CSrvShip::JumpInComplete sends
    // systemID in its controller message).
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    AntiCheat::ObserveCompletion("jump_in_complete", objectID);
    if (!Server_FindObject(objectID, obj, sys))
        return;
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->JumpInComplete(systemID);
}

// Sends the launch point to the client before creating the server ship with its reserved ID.
// Retail: 0x06cefb20
void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // Not in a ship, and shipID must be the ship RequestCreateShip reserved.
    if ((player->ShipObjectID & FLIDMaker::ID_VALUE_MASK) != 0) return; // Already in ship
    if ((player->CreatedShipID & FLIDMaker::ID_VALUE_MASK) == 0) return; // No ship reserved
    if (shipID != player->CreatedShipID) return; // Ship ID mismatch

    CStarSystem* const sys = SysDB_LookupSystem(player->SystemID);
    if (sys == nullptr) return;
    // A ship archetype that does not resolve (ReqShipArch accepts 0) refuses the launch,
    // before the player joins the system. The original loads the hull without a test.
    if (Archetype::GetShip(player->GetShipArchetype()) == nullptr) return;

    sys->AddPlayer(sessionID);

    // PLAYER_LAUNCH with ExitedBaseID (the base the session just left).
    pub::Controller::PlayerLaunchMessage playerLaunch = { sessionID, player->ExitedBaseID };
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LAUNCH, &playerLaunch);

    CShipCreateRequest req;
    req.EquipStateData = nullptr;
    req.MarkPlayerID = 0;

    req.ArchetypeNickname = player->GetShipArchetype();
    req.GroupID = g_Players.GetGroupID(sessionID);

    Archetype::CShipArchetype* const shipArch = Archetype::GetShip(req.ArchetypeNickname);
    shipArch->Load();

    // The result is not tested. hpPos starts at zero.
    Vector hpPos = {0.0f, 0.0f, 0.0f};
    HardpointPositionLocal(shipArch->EngineIndex, "HpMount", &hpPos, nullptr);

    unsigned int launchObjID = 0;
    int launchKind = pub::AI::NO_DOCK_PORT;
    Server_GetLaunchPosition(sessionID, &launchObjID, &launchKind, &req.Position,
                             &req.Orientation);

    Matrix launchOrient;
    Server_MathEngine()->QuaternionToMatrix(launchOrient, req.Orientation);
    Vector hpOffset;
    Server_MathEngine()->TransformMatrix(hpOffset, launchOrient, hpPos);

    // The ship's origin sits HpMount behind the launch point (float per component).
    req.Position.x = req.Position.x - hpOffset.x;
    req.Position.y = req.Position.y - hpOffset.y;
    req.Position.z = req.Position.z - hpOffset.z;

    ServerLaunchInfo launch;
    launch.ShipID = shipID;
    launch.LaunchObjID = launchObjID;
    launch.LaunchPosIndex = (unsigned int)launchKind;
    launch.Orientation = req.Orientation;
    launch.Position = req.Position;
    g_ClientInterface->SendServerLaunch(sessionID, launch);

    if (!SinglePlayer())
    {
        g_ClientInterface->SendServerMiscObjUpdateObjectGroup(sessionID, shipID, req.GroupID);
        unsigned int affiliation = NO_AFFILIATION;
        int affiliationVibe = player->RepVibe;
        ::Reputation::Vibe::GetAffiliation(affiliationVibe, affiliation, false);
        g_ClientInterface->SendServerMiscObjUpdateAffiliation(sessionID, shipID, affiliation);
    }

    // LAUNCH above carries the launch point. In multiplayer the server's copy starts where the
    // owner's client starts the launch, so that the client's first position report continues
    // from the copy's place (GA-211).
    if (!SinglePlayer())
        req.Position = ClientLaunchStart(sys, launchObjID, req.Position, launchOrient);

    // The zero velocities are stored again although the request already holds them.
    req.Velocity = {0.0f, 0.0f, 0.0f};
    req.ObjID = shipID;
    req.OwnerPlayer = sessionID;
    req.AngularVelocity = {0.0f, 0.0f, 0.0f};

    // The com_ costume; the accessory loop count is signed. A count above the accessory
    // slots is cut to COSTUME_ACCESSORY_CAPACITY.
    req.VibeGroupID = player->RepVibe;
    req.CostumeHead = player->ComCostume.PartIDs[COSTUME_HEAD];
    req.CostumeBody = player->ComCostume.PartIDs[COSTUME_BODY];
    req.CostumeLeftHand = player->ComCostume.PartIDs[COSTUME_LEFT_HAND];
    req.CostumeRightHand = player->ComCostume.PartIDs[COSTUME_RIGHT_HAND];
    req.CostumeAccessoryCount = (int)player->ComCostume.AccessoryCount;
    if (req.CostumeAccessoryCount > (int)COSTUME_ACCESSORY_CAPACITY)
        req.CostumeAccessoryCount = (int)COSTUME_ACCESSORY_CAPACITY;
    for (int index = 0; index < req.CostumeAccessoryCount; ++index)
        req.CostumeAccessory[index] = player->ComCostume.AccessoryIDs[index];

    req.VoiceID = CreateID(player->Voice);
    req.HitPts = (int)((double)player->GetRelativeHealth() *
                                  (double)shipArch->HitPts);

    req.Equipment = EquipDescVector(player->GetEquipment());
    req.CollisionGroups = player->GetCollisionGroups();

    unsigned int rank = 0;
    ::Reputation::Vibe::GetRank(req.VibeGroupID, rank);
    req.Throttle = PLAYER_LAUNCH_THROTTLE;
    req.ReputationRank = rank;
    req.MarkPlayerID = 0;

    ::CSrvShip* const newShip = sys->CreateShip(req);
    shipArch->Release();

    // Launched from an object: launch invincibility on the new wrapper (not null-tested).
    if (launchObjID != 0)
        newShip->ApplyLaunchInvincibility();

    // Single player: the orientation matrix again and BeamObject on the wrapper's raw
    // object under the CLASS_OBJECT test -- called whatever that test yields.
    if (SinglePlayer())
    {
        Server_MathEngine()->QuaternionToMatrix(launchOrient, req.Orientation);
        CObject* raw = nullptr;
        if (newShip != nullptr)
        {
            CObject* const obj = newShip->GetCObject();
            if (obj != nullptr && IsObjectClass(obj, CObject::CLASS_OBJECT))
                raw = obj;
        }
        raw->BeamObject(req.Position, launchOrient, false);
    }

    player->ShipObjectID = req.ObjID;
    AntiCheat::OnLaunch(sessionID, newShip);

    pub::Controller::SpaceEnterMessage spaceEnter;
    spaceEnter.SystemID = sys->GetSystemInfo()->NicknameID;
    spaceEnter.PlayerID = sessionID;
    spaceEnter.LaunchObjID = launchObjID;
    spaceEnter.LaunchIndex = launchKind;
    Server_ControllerDispatch(0, pub::Controller::Message::SPACE_ENTER, &spaceEnter);
}

// An update from a session without a player, of an object other than the sender's ship, with
// values that are not valid (AntiCheat::AcceptObjUpdate) or outside the position bound is
// dropped; the rest goes to CStarSystem::SPObjUpdate.
// Retail: 0x06cf0620
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID)
{
    if (SinglePlayer()) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, system)) return;
    if (system == nullptr) return;
    if (!AntiCheat::AcceptObjUpdate(info, obj, sessionID)) return;
    if (g_Players.IsValid(sessionID))
    {
        // The bound check reads only the position (PlayerData.h).
        if (!g_Players[sessionID].CheckPositionBound(&info.Position))
            return;
    }
    system->SPObjUpdate(info, sessionID);
}

// Passes the impact to the system containing the struck object.
// Retail: 0x06cf06c0
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    if ((player->ShipObjectID & FLIDMaker::ID_VALUE_MASK) == 0) return;
    double const health = (double)player->GetRelativeHealth();
    // x87 compare against 0.0001: an unordered health continues.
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

// Looks up the target and hands the collision on as the CollisionDamageInfo record
// CSrvGameObject::OnCollision builds on the server side. In multiplayer the target must be
// the sender's own object.
// Retail: 0x06cf0750
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID)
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
    record.Damage = BitCast<float>(info.DamageBits);
    sys->CollisionDamage(record, obj);
}

// In multiplayer the destroyed object must be the sender's own.
// Retail: 0x06cf0790
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID)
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

// No controller message. In multiplayer the report must fit the sender's place and a
// lootable zone (AntiCheat::AcceptMineAsteroid).
// Retail: 0x06cf07d0
void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                      unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID)
{
    CStarSystem* const system = SysDB_LookupSystem(systemID);
    // A system id that names no system of the universe is ignored. The original calls
    // SpawnMinedLoot on the lookup's result without a test.
    if (system == nullptr) return;
    if (!AntiCheat::AcceptMineAsteroid(systemID, position, lootID, secondaryLoot, quantity, sessionID))
        return;
    system->SpawnMinedLoot(position, lootID, secondaryLoot, (int)quantity);
}

// Only the found flag is tested. All three arguments are serialized by rpclocal -- no
// session id; in multiplayer the sender is recorded when the ship is not its own.
// Retail: 0x06cf0800
void IServerImpl::Hail(unsigned int shipID, unsigned int targetID, unsigned int systemID)
{
    AntiCheat::ObserveHail(shipID);
    if (Server_LookupGameObject(shipID) == nullptr)
        return;
    pub::Controller::HailMessage msgData = { shipID, targetID, systemID };
    Server_ControllerDispatch(0, pub::Controller::Message::HAIL, &msgData);
}

// The system comes from the listener's object, else the speaker's. When neither resolves,
// the system id is 0.
// Retail: 0x06cf0850
void IServerImpl::CommComplete(unsigned int speakerID, unsigned int listenerID, unsigned int lastTextID,
                               CommResult result)
{
    AntiCheat::ObserveCommComplete(speakerID, listenerID);
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    unsigned int systemRef = 0;
    if (Server_FindObject(listenerID, obj, sys) && sys != nullptr)
        systemRef = sys->GetSystemInfo()->NicknameID;
    else if (Server_FindObject(speakerID, obj, sys) && sys != nullptr)
        systemRef = sys->GetSystemInfo()->NicknameID;
    pub::Controller::CommCompleteMessage msgData = { listenerID, systemRef, speakerID, lastTextID,
                                                     result };
    Server_ControllerDispatch(0, pub::Controller::Message::COMM_COMPLETE, &msgData);
}

// IObjAffect::RequestEvent with no CRequestCB. sessionID is not read. No controller message.
// Retail: 0x06cf08e0
void IServerImpl::RequestEvent(RequestEventType eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, bool noTimeout, unsigned int sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(objectID);
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->RequestEvent(eventType, &targetID, &secondID,
                                                 noTimeout, nullptr);
}

// IObjAffect::RequestCancel. sessionID is not read. No controller message.
// Retail: 0x06cf0930
void IServerImpl::RequestCancel(RequestEventType eventType, unsigned int objectID, unsigned int targetID,
                                unsigned long param4, unsigned int sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, objectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(objectID);
    if (obj == nullptr)
        return;
    static_cast<IObjAffect*>(obj)->RequestCancel(eventType, &targetID, (int)param4);
}

// Retail: 0x06cf0980
void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    static_cast<IObjAffect*>(obj)->ToggleItem(&info.EquipID, info.Activate,
                                           (int)playerID);
}

// Retail: 0x06cf09e0
void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    static_cast<IObjAffect*>(obj)->ToggleCruise(info.Activate, info.DisruptCruise,
                                           (int)playerID);
}

// Retail: 0x06cf0a40
void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    static_cast<IObjAffect*>(obj)->ToggleThrusters(info.Activate, (int)playerID);
}

// The ship id is read from the raw slot with no PlayerDB::IsValid; the SYSTEM out is
// tested, not the object. The controller message and SendCommonGoTradeLane are
// CStarSystem::NotifyGoTradelane's work.
// Retail: 0x06cf0a90
void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info)
{
    if (info.ObjectID != g_Players[playerID].ShipObjectID) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* sys = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, sys))
        return;
    if (sys == nullptr)
        return;
    AntiCheat::OnTradeLane(playerID, true);
    sys->NotifyGoTradelane(info.ObjectID, info.TradelaneRing1, info.TradelaneRing2,
                             info.MidLane, 0.0f);
}

// As GoTradelane, ending in CStarSystem::NotifyStopTradelane.
// Retail: 0x06cf0af0
void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2)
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

// The loop count is signed; missing targets are skipped.
// Retail: 0x06cf0b50
void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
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
    static_cast<IObjAffect*>(obj)->TractorAll(&info.TractorEquipID, targets,
                                           (int)playerID);
}

// A missing target is passed on as null.
// Retail: 0x06cf0c70
void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    IObjAffect* const affect = static_cast<IObjAffect*>(obj);
    if (info.SubObjID == SUBOBJ_ID_NONE)
    {
        IObjRW* const target = Server_LookupGameObject(info.TargetObjectID);
        affect->SetTarget(target, info.TargetSubObjID, (int)playerID);
        return;
    }
    IObjRW* const target = Server_LookupGameObject(info.TargetObjectID);
    affect->SetGunTarget(&info.SubObjID, target, info.TargetSubObjID,
                    (int)playerID);
}

// Ends any open trade before the ship attempts to jettison cargo.
// Retail: 0x06cf0d50
void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    g_Players[playerID].TerminateTrade();
    static_cast<IObjAffect*>(obj)->JettisonCargo(info.ItemID, (int)info.Count,
                                           (int)playerID);
}

// Ends any open trade before forwarding the requested hardpoints and aim position.
// A plain ship command is carried out only for the sender's own ship
// (PlayerDB::IsValidShipOwner) and ignored otherwise. The original acts on whatever object a
// client names.

// Retail: 0x06cf0dc0
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info)
{
    if (!g_Players.IsValidShipOwner(playerID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    g_Players[playerID].TerminateTrade();
    static_cast<IObjAffect*>(obj)->FireWeapons(info.Hardpoints.data(),
                                           (unsigned)info.Hardpoints.size(),
                                           &info.TargetPos, (int)playerID);
}

// Helpers local to this file.
namespace
{
    constexpr char WEAPON_GROUP_PREFIX[] = "wg = ";
    constexpr int WEAPON_GROUP_PREFIX_LENGTH = sizeof(WEAPON_GROUP_PREFIX) - 1;
    constexpr int WEAPON_GROUP_LINE_SIZE = 0x1f0; // includes newline and terminator
    constexpr int MAX_INT_DIGITS = 10;
    constexpr int ASCII_DELETE = 0x7f;

    // True when text has the shape of the weapon-group block a stock client sends
    // (WeaponGroups::SendToServer): zero or more lines
    // "wg = <int>, <hardpoint>\n", each at most 0x1ee characters before its '\n' (the client's own
    // 0x1f0-byte line buffer), then one empty line. A hardpoint name may hold any byte but the
    // control characters below 0x20 and 0x7f. Such a text puts only `wg` keys into the character
    // file.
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

// Keeps the previous groups unless the text matches the client's save format.
// Retail: 0x06cf0e40
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // The text is assigned with strlen of the whole buffer, with no bound from `size`. The
    // old groups stay unless the text has the stock shape. The original stores any text, and
    // the save writes it into the [Player] section as it is.
    (void)size;
    if (!Server_IsWeaponGroupText(reinterpret_cast<const char*>(data)))
        return;
    player->SetWeaponGroupName(reinterpret_cast<const char*>(data));
}

// A VisitedStateHeader, then VisitedStateEntry records merged into the visit map.
// Retail: 0x06cf0e90
void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int dataLen)
{
    if (!g_Players.IsValid(sessionID)) return;
    PlayerSlot* player = &g_Players[sessionID];

    // A block shorter than its count says is refused. The original reads the count and its
    // records without looking at dataLen.
    if (dataLen < (int)sizeof(VisitedStateHeader)) return;
    const VisitedStateHeader* const header = reinterpret_cast<const VisitedStateHeader*>(data);
    int count = header->Count;
    if (count < 0 ||
        count > (dataLen - (int)sizeof(VisitedStateHeader)) / (int)sizeof(VisitedStateEntry))
        return;
    const VisitedStateEntry* entry = reinterpret_cast<const VisitedStateEntry*>(header + 1);
    for (int i = 0; i < count; i++, ++entry)
    {
        // OR the flags into the visited MAP (PlayerData::VisitMap), not the pending queue
        // (see PlayerData.h).
        player->MergeVisitFlags(entry->ID, entry->VisitFlags);
    }
}

// Packs the request's cookie, positions and system ids into REQUEST_BEST_PATH. No test on
// `data`.
// Retail: 0x06cf0f00
void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int dataLen)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    // A block shorter than the client's request is refused. The original reads the fields
    // without looking at dataLen.
    if (dataLen < (int)sizeof(BestPathRequest)) return;

    const BestPathRequest* const request = reinterpret_cast<const BestPathRequest*>(data);
    pub::Controller::BestPathRequestMessage msgData;
    msgData.PlayerID = sessionID;
    msgData.ClientCookie = request->Header.ClientCookie;
    msgData.FromSystemID = request->From.SystemID;
    msgData.FromPosition = request->From.Position;
    msgData.ToPosition = request->To.Position;
    msgData.ToSystemID = request->To.SystemID;
    Server_ControllerDispatch(0, pub::Controller::Message::REQUEST_BEST_PATH, &msgData);
}

// Validates the player and sends REQUEST_PLAYER_STATS.
// Retail: 0x06cf0fa0
void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int dataLen)
{
    (void)data; (void)dataLen;
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    Server_ControllerDispatch(0, pub::Controller::Message::REQUEST_PLAYER_STATS, &sessionID);
}

// Unconditional.
// Retail: 0x06cf0ff0
void IServerImpl::PopUpDialog(unsigned int sessionID, PopUpButton button)
{
    pub::Controller::PopUpDialogMessage msgData = { sessionID, button };
    Server_ControllerDispatch(0, pub::Controller::Message::POP_UP_DIALOG, &msgData);
}

// The reply buffer is a count of the OTHER members followed by one GroupPositionEntry
// each, sent as FLPACKET_COMMON_REQUEST_GROUP_POSITIONS. The buffer is handed over:
// rpclocal's sender marks the packet as owning it. The request payload (data/size) is not
// read.
// Retail: 0x06cf1020
void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size)
{
    (void)data; (void)size;
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;

    CPlayerGroup* group = player->Group;
    if (!group)
    {
        // A bare 4-byte block holding 0, handed over as above.
        unsigned int* empty = static_cast<unsigned int*>(::operator new(sizeof(unsigned int)));
        *empty = 0;
        g_ClientInterface->SendCommonRequestGroupPositions(
            sessionID, reinterpret_cast<unsigned char*>(empty), sizeof(*empty));
        return;
    }

    unsigned int count = group->GetMemberCount();
    // Signed test.
    unsigned int others = ((int)count > 0) ? (count - 1) : count;
    unsigned int bufSize = others * sizeof(GroupPositionEntry) + sizeof(others);
    // Not initialised.
    unsigned char* buf = static_cast<unsigned char*>(::operator new(bufSize));
    *reinterpret_cast<unsigned int*>(buf) = others;

    GroupPositionEntry* entry = reinterpret_cast<GroupPositionEntry*>(buf + sizeof(others));
    for (int i = 0; i < (int)count; ++i)
    {
        unsigned int memberID = group->GetMember(i);
        if (memberID == sessionID) continue;
        // g_Players[memberID] is indexed directly, no logged-in test.
        PlayerSlot* member = &g_Players[memberID];
        entry->SystemID = member->SystemID;
        entry->RepVibe = (unsigned int)member->RepVibe;
        if (member->ShipObjectID != 0)
        {
            entry->BaseID = 0;
            CStarSystem* const memberSystem = SysDB_LookupSystem(entry->SystemID);
            CSrvGameObject* const memberShip =
                memberSystem->FindObject(member->ShipObjectID, OBJ_SHIP_MASK);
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
            // Only baseID is written; position stays as operator new left it.
            entry->BaseID = member->CurrentBase;
        }
        ++entry;
    }

    g_ClientInterface->SendCommonRequestGroupPositions(sessionID, buf, bufSize);
}

// Helpers local to this file.
namespace
{
// The widest text the save writer (Server_FormatMissionLogEntry) makes of an entry's header
// ("%u, %u": mad-lib id, node count) and of one node (", %u, %u, %u": value, tag, flags),
// and the line it writes into (the save writer's 0x1000-byte buffer).
const unsigned int LOG_ENTRY_HEADER_TEXT = 10 + 2 + 5;
const unsigned int LOG_NODE_TEXT = 2 + 10 + 2 + 5 + 2 + 3;
const unsigned int LOG_LINE_SIZE = 0x1000;
// The nesting Common's ExtractMissionLogData admits (FMT_STR_FLAT_MAX_DEPTH).
const unsigned int LOG_ENTRY_MAX_DEPTH = 16;
// A flattened node's tag and flags, ahead of its value.
const unsigned int LOG_NODE_HEADER_SIZE = offsetof(FmtValFlat, Value);

// Walks one flattened FmtStr (FmtStr::Flatten: an FmtStrFlat header, then per node the
// FmtValFlat tag and flags and a 4-byte value, the nav-marker block for TAG_NAV_MARKER, or for
// TAG_FMT_STR a nested flattened FmtStr) within size bytes.
// Returns the bytes it takes, or 0 when it does not fit, nests deeper than depth, holds a
// nav marker in multiplayer (the save writer would store its pointer), or would format to
// more than the save writer's line holds; text carries the formatted length.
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
        if (size - used < LOG_NODE_HEADER_SIZE)
            return 0;
        unsigned short const tag = reinterpret_cast<const FmtValFlat*>(data + used)->TypeTag;
        used += LOG_NODE_HEADER_SIZE;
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

// The player validation plus PlayerData::ApplyMissionLogUpdate on the mission log; no
// controller message. Op 0 clears the log; op 1 reads a signed count of entries and
// inserts each BEFORE begin() (push_front); any other op does nothing.
// Retail: 0x06cf11c0
void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int dataLen)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;

    // The request is refused when the header and the entries do not fit in dataLen, an entry
    // nests deeper than Common's reader admits, holds a nav marker in multiplayer, or would
    // not fit the save writer's line. The original reads them without looking at dataLen.
    if (dataLen < (int)sizeof(MissionLogDataHeader)) return;
    const MissionLogDataHeader* const header = reinterpret_cast<const MissionLogDataHeader*>(data);
    if (header->Type == MISSION_LOG_DATA_ONE_FMTSTR)
    {
        unsigned int left = (unsigned int)dataLen - sizeof(MissionLogDataHeader);
        unsigned char const* walk = data + sizeof(MissionLogDataHeader);
        for (int count = header->Count; count > 0; --count)
        {
            unsigned int text = 0;
            unsigned int const used =
                Server_MissionLogEntrySize(walk, left, text, LOG_ENTRY_MAX_DEPTH);
            if (used == 0) return;
            walk += used;
            left -= used;
        }
    }
    player->ApplyMissionLogUpdate(data, dataLen);
}

// Stores *data as the player's interface state. Nothing tests `data`.
// Retail: 0x06cf1210
void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int dataLen)
{
    if (!g_Players.IsValid(sessionID)) return;
    // A block shorter than the dword is refused. The original reads the dword without
    // looking at dataLen.
    if (dataLen < (int)sizeof(unsigned int)) return;
    g_Players[sessionID].SetInterfaceState(*reinterpret_cast<unsigned int*>(data));
}

// FLPACKET_COMMON_REQUEST_RANK_LEVEL with a 4-byte block holding the rank level in single
// player, else 0xffffffff. The block is handed over: rpclocal's sender marks the packet
// as owning it.
// Retail: 0x06cf1260
void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int dataLen)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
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

// Only the scanner's owner session is honoured; the original never reads the session.
// CARGO_SCANNED with a TWO-dword payload.
// Retail: 0x06cf12e0
void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID,
                     unsigned int sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, scannerID)) return;
    pub::Controller::CargoScannedMessage msgData = { scannerID, targetID };
    Server_ControllerDispatch(0, pub::Controller::Message::CARGO_SCANNED, &msgData);
}

// Only the item owner's session is honoured; the original has no session test. Trade is
// terminated only when UseItem returns 0.
// Retail: 0x06cf1310
void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID)
{
    if (!g_Players.IsValidShipOwner(sessionID, info.ObjectID)) return;
    CSrvGameObject* const obj = Server_LookupGameObject(info.ObjectID);
    if (obj == nullptr)
        return;
    if (obj->IsDestroyed())
        return;
    if (static_cast<IObjAffect*>(obj)->UseItem(info.ItemID, info.Count,
                                               (int)sessionID) != 0)
        return;
    g_Players[sessionID].TerminateTrade();
}

// Raw (unmasked) ship id compare. Turning invincibility on is honoured only for
// INVINCIBILITY_DOCKING (the ship is in some dockable solar's dock queue) or
// INVINCIBILITY_CAMERA.
// Retail: 0x06cf1380
void IServerImpl::SPRequestInvincibility(unsigned int shipID, bool invincible,
                                InvincibilityReason reason, unsigned int sessionID)
{
    PlayerSlot* player = PlayerDB_GetPlayer(sessionID);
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
        cmd.MaxHPLoss = 0.0f;
        if (reason == INVINCIBILITY_DOCKING)
        {
            CStarSystem* const system = SysDB_LookupSystem(player->SystemID);
            if (system == nullptr)
                return;
            bool queued = false;
            std::list<CSrvGameObject*> solars;
            system->CollectDockableSolars(solars, 0);
            for (std::list<CSrvGameObject*>::const_iterator it = solars.begin(); it != solars.end(); ++it)
            {
                if (static_cast<CSrvEqObj*>(*it)->IsShipQueued(shipID))
                {
                    queued = true;
                    break;
                }
            }
            if (!queued)
                return;
        }
        else if (reason != INVINCIBILITY_CAMERA)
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

// The behavior manager's OnEvent gets EVENT_SET_MANEUVER with the info. Every early out
// skips the single-player message as well.
// Retail: 0x06cf1540
void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info)
{
    if (!g_Players.IsValidShipOwner(sessionID, info.ShipFrom)) return;
    CSrvGameObject* obj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(info.ObjectID, obj, system)) return;
    if (obj == nullptr) return;
    CObject* const raw = obj->GetCObject();
    if (raw == nullptr) return;
    if (!IsObjectClass(raw, CObject::CLASS_EQ_OBJ)) return;
    IBehaviorManager* const manager =
        static_cast<CEqObj*>(raw)->GetBehaviorInterface();
    if (manager != nullptr)
    {
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_SET_MANEUVER;
        event.Data = const_cast<SetManeuverInfo*>(&info);
        manager->OnEvent(&event);
    }
    if (!SinglePlayer())
        return;
    pub::Controller::PlayerManeuverMessage msgData;
    msgData.PlayerID = sessionID;
    msgData.TargetID = info.ObjectID;
    msgData.BehaviorID = info.ManeuverID;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_MANEUVER, &msgData);
}

// rpclocal serializes baseID only, so the session is the second argument. In single player
// the ship lands at baseID. In multiplayer, where the stock client never sends this, it lands
// at the base of the dock queue that holds it once the ship is inside that port's docking
// sphere (CSrvEqObj::IsShipReadyToLand); before that the request is ignored and logged.
// Retail: 0x06cf15f0
void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID)
{
    if (SinglePlayer())
    {
        Server_LandPlayer(baseID, sessionID);
        return;
    }
    unsigned int const queuedBaseID = AntiCheat::QueuedDockBase(baseID, sessionID);
    if (queuedBaseID == 0) return;
    Server_LandPlayer(queuedBaseID, sessionID);
}

// The base is entered later, by the client's own BaseEnter after FLPACKET_SERVER_LAND.
void Server_LandPlayer(unsigned int baseID, unsigned int sessionID)
{
    // No validation of sessionID. A ship in transit between systems (no system) is not landed.
    PlayerData& slot = g_Players[sessionID];
    CSrvGameObject* shipObj = nullptr;
    CStarSystem* system = nullptr;
    if (!Server_FindObject(slot.ShipObjectID, shipObj, system)) return;
    if (system == nullptr)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: landing player %u during a jump; the player is not landed\n",
              __FILE__, __LINE__, sessionID);
        return;
    }

    Universe::IBase const* const base = Universe::GetBase(baseID);
    if (base == nullptr) return;

    // The land flag is always set.
    bool const land = true;
    system->QueueDock(shipObj, nullptr, &baseID, &land);

    // A base in the player's current system is landed by the next regular update.
    if (base->SystemID == slot.SystemID) return;

    // Otherwise update the ship's system right now with 0.2f: the dock queue is
    // processed, the LAND goes out and the player leaves that system.
    system->Update(DOCK_QUEUE_STEP_SECONDS);

    g_Players[sessionID].FlushPendingVisits();

    pub::Controller::SystemExitMessage leaveEvent;
    leaveEvent.SystemID = system->GetSystemInfo()->NicknameID;
    leaveEvent.ToSystemID = base->SystemID;
    leaveEvent.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &leaveEvent);

    g_Players[sessionID].SystemID = leaveEvent.ToSystemID;

    // Value-initialised: arrivalObjID and position are zero.
    pub::Controller::SystemEnterMessage enterEvent = pub::Controller::SystemEnterMessage();
    enterEvent.SystemID = leaveEvent.ToSystemID;
    enterEvent.OtherSystemID = system->GetSystemInfo()->NicknameID;
    enterEvent.PlayerID = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_ENTER, &enterEvent);
}

// Trade system. The offers are Common.dll's CPlayerTradeOffer (PlayerTradeOffer.h), used
// through its accessors.

// Only the TARGET is validated; a live offer on the source is terminated and execution
// falls through. Neither side's TradeRequestPartner is written here.
// Retail: 0x06cf1780
void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetID)
{
    PlayerSlot* const target = PlayerDB_GetPlayer(targetID);
    if (!target)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }
    if (target->TradeRequestPartner != sessionID)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }
    if (sessionID == targetID)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }

    PlayerSlot* const player = &g_Players[sessionID];            // raw
    if (player->TradeOffer != nullptr)
        TerminateTrade(sessionID, TRADE_END_INTERRUPTED); // falls through

    if (target->TradeOffer != nullptr)
    {
        g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, TRADE_END_PARTNER_BUSY);
        return;
    }

    CPlayerTradeOffer* const sourceOffer = new CPlayerTradeOffer();
    CPlayerTradeOffer* const targetOffer = new CPlayerTradeOffer();

    sourceOffer->SetSourcePlayerID(sessionID);
    sourceOffer->SetTargetPlayerID(targetID);
    sourceOffer->SetTargetOffer(targetOffer);
    targetOffer->SetSourcePlayerID(targetID);
    targetOffer->SetTargetPlayerID(sessionID);
    targetOffer->SetTargetOffer(sourceOffer);

    g_Players[sessionID].TradeOffer = sourceOffer;
    g_Players[targetID].TradeOffer = targetOffer;

    StopTradeRequest(targetID);

    g_ClientInterface->SendCommonPlayerTradeInitiateTrade(sessionID, g_Players[targetID].ShipObjectID);
    g_ClientInterface->SendCommonPlayerTradeInitiateTrade(targetID, g_Players[sessionID].ShipObjectID);
}

// The partner slot is indexed raw; the requester is always notified, offer or not.
// Retail: 0x06cf1990
void IServerImpl::TerminateTrade(unsigned int sessionID, TradeEndReason reason)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;

    CPlayerTradeOffer* const offer = player->TradeOffer;
    if (offer != nullptr)
    {
        unsigned int const partnerID = offer->GetTargetPlayerID();
        player->TradeOffer = nullptr;
        CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
        if (partnerID != 0 && partnerOffer != nullptr)
        {
            g_Players[partnerID].TradeOffer = nullptr;
            delete partnerOffer;
            g_ClientInterface->SendCommonPlayerTradeTerminateTrade(partnerID, reason);
        }
        delete offer;
    }

    g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, reason);
}

// Notify the partner immediately. Once both accept, check money as unsigned, match
// each offer against a copy of the giver's cargo and check both holds. Only then
// exchange cash and cargo and synchronise both ships.
// Retail: 0x06cf1a40
void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    CPlayerTradeOffer* const offer = player->TradeOffer;
    if (offer == nullptr) return;

    offer->SetAccepted(accepted);

    unsigned int const partnerID = offer->GetTargetPlayerID();
    PlayerSlot& own = g_Players[sessionID];
    PlayerSlot& partner = g_Players[partnerID];                                 // raw
    g_ClientInterface->SendCommonPlayerTradeAcceptTrade(partnerID, own.ShipObjectID, accepted);

    CPlayerTradeOffer* const partnerOffer = partner.TradeOffer;
    if (!partnerOffer->GetAccepted()) return;
    if (!offer->GetAccepted()) return;

    if (offer->GetMoneyOffered() > (unsigned long)own.GetCash())
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }
    if (partnerOffer->GetMoneyOffered() > (unsigned long)partner.GetCash())
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }

    CSrvGameObject* ownObj = nullptr;
    CSrvGameObject* partnerObj = nullptr;
    CStarSystem* lookupSystem = nullptr;
    if (!Server_FindObject(own.ShipObjectID, ownObj, lookupSystem))
        ownObj = nullptr;
    if (!Server_FindObject(partner.ShipObjectID, partnerObj, lookupSystem))
        partnerObj = nullptr;
    AntiCheat::MeasureTradeDistance(sessionID, ownObj, partnerObj);

    CBase* const ownBase = ownObj;
    CShip* const ownShip =
        (ownBase != nullptr) ? ObjectCast<CShip>(ownBase->Cobject(), CObject::CLASS_SHIP) : nullptr;
    CBase* const partnerBase = partnerObj;
    CShip* const partnerShip = (partnerBase != nullptr)
                                   ? ObjectCast<CShip>(partnerBase->Cobject(), CObject::CLASS_SHIP)
                                   : nullptr;

    std::list<EquipDesc> const& ownItems = offer->GetList().GetItems();
    std::list<EquipDesc> const& partnerItems = partnerOffer->GetList().GetItems();
    std::list<EquipDesc>::const_iterator it;

    EquipDescList ownCargo(own.GetEquipment());
    for (it = ownItems.begin(); it != ownItems.end(); ++it)
    {
        EquipDesc const* const hit = ownCargo.FindMatchingCargo(it->ArchID, it->Count, it->Health);
        if (hit == nullptr)
        {
            TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
            return;
        }
        ownCargo.RemoveEquipmentItem(hit->ID, it->Count);
    }

    EquipDescList partnerCargo(partner.GetEquipment());
    for (it = partnerItems.begin(); it != partnerItems.end(); ++it)
    {
        EquipDesc const* const hit = partnerCargo.FindMatchingCargo(it->ArchID, it->Count, it->Health);
        if (hit == nullptr)
        {
            TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
            return;
        }
        partnerCargo.RemoveEquipmentItem(hit->ID, it->Count);
    }

    // The x87 difference is taken in double: both operands are floats, so the
    // subtraction is exact before the truncation to int.
    int const ownOfferVolume = (int)offer->GetList().GetCargoSpaceOccupied();
    int const partnerOfferVolume = (int)partnerOffer->GetList().GetCargoSpaceOccupied();
    // The trade ends (reason 3, as for cargo that does not match) when a side has no hull or
    // no ship in space. The original reads both hulls and both ships without a test.
    Archetype::CShipArchetype* const ownShipArch = Archetype::GetShip(own.GetShipArchetype());
    if (ownShipArch == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }
    float const ownHold = (float)(int)ownShipArch->HoldSize;
    int const ownFree = (int)((double)ownHold -
                                         (double)own.GetEquipment().GetCargoSpaceOccupied())
                        - partnerOfferVolume + ownOfferVolume;
    Archetype::CShipArchetype* const partnerShipArch = Archetype::GetShip(partner.GetShipArchetype());
    if (partnerShipArch == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }
    float const partnerHold = (float)(int)partnerShipArch->HoldSize;
    int const partnerFree = (int)((double)partnerHold -
                                             (double)partner.GetEquipment().GetCargoSpaceOccupied())
                            - ownOfferVolume + partnerOfferVolume;
    if (ownFree < 0 || partnerFree < 0)
    {
        TerminateTrade(sessionID, TRADE_END_INSUFFICIENT_SPACE);
        return;
    }
    if (ownShip == nullptr || partnerShip == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_VALIDATION_FAILED);
        return;
    }

    own.AdjustCash((int)(partnerOffer->GetMoneyOffered() - offer->GetMoneyOffered()),
                    true);
    partner.AdjustCash((int)(offer->GetMoneyOffered() - partnerOffer->GetMoneyOffered()),
                        true);

    for (it = ownItems.begin(); it != ownItems.end(); ++it)
    {
        own.RemoveCargo(it->ArchID, it->Count, it->Health, true);
        partner.AddEquipment(it->ArchID, EquipDesc::CARGO_BAY_HP_NAME, it->Count,
                              it->Health, /*equipped*/false, /*bMission*/false,
                              /*bNotify*/true);
    }
    for (it = partnerItems.begin(); it != partnerItems.end(); ++it)
    {
        partner.RemoveCargo(it->ArchID, it->Count, it->Health, true);
        own.AddEquipment(it->ArchID, EquipDesc::CARGO_BAY_HP_NAME, it->Count,
                          it->Health, /*equipped*/false, /*bMission*/false,
                          /*bNotify*/true);
    }

    ownShip->SyncCargo(own.GetEquipment());
    partnerShip->SyncCargo(partner.GetEquipment());

    CSrvGameObject* scratchObj = nullptr;
    CStarSystem* shipSystem = nullptr;
    if (!Server_FindObject(ownShip->GetID(), scratchObj, shipSystem))
        shipSystem = nullptr;
    shipSystem->SendRemoteCargoUpdate(ownObj);
    shipSystem->SendRemoteCargoUpdate(partnerObj);

    TerminateTrade(sessionID, TRADE_END_COMPLETED);
}

// Any change clears both sides' Accepted and is echoed to both players.
// Retail: 0x06cf2010
void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    CPlayerTradeOffer* const offer = player->TradeOffer;
    if (offer == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }
    CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
    if (partnerOffer != nullptr)
        partnerOffer->SetAccepted(false);
    offer->SetMoneyOffered(money);
    offer->SetAccepted(false);
    g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
        sessionID, g_Players[sessionID].ShipObjectID, money);
    g_ClientInterface->SendCommonPlayerTradeSetTradeMoney(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, money);
}

// As SetTradeMoney. The AddEquipmentItem result is dropped.
// Retail: 0x06cf20e0
void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    CPlayerTradeOffer* const offer = player->TradeOffer;
    if (offer == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }
    CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
    if (partnerOffer != nullptr)
        partnerOffer->SetAccepted(false);
    offer->GetList().AddEquipmentItem(equip, ArchIsCombinable(equip.ArchID));
    offer->SetAccepted(false);
    g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
        sessionID, g_Players[sessionID].ShipObjectID, equip);
    g_ClientInterface->SendCommonPlayerTradeAddTradeEquip(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, equip);
}

// A missing stack still clears both acceptances and sends the deletion to both players.
// Retail: 0x06cf21c0
void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    CPlayerTradeOffer* const offer = player->TradeOffer;
    if (offer == nullptr)
    {
        TerminateTrade(sessionID, TRADE_END_INVALID_REQUEST);
        return;
    }
    CPlayerTradeOffer* const partnerOffer = offer->GetTargetOffer();
    if (partnerOffer != nullptr)
        partnerOffer->SetAccepted(false);
    EquipDescList& list = offer->GetList();
    EquipDesc const* const hit = list.FindMatchingCargo(equip.ArchID, equip.Count, equip.Health);
    if (hit != nullptr)
        list.RemoveEquipmentItem(hit->ID, equip.Count);
    offer->SetAccepted(false);
    g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
        sessionID, g_Players[sessionID].ShipObjectID, equip);
    g_ClientInterface->SendCommonPlayerTradeDelTradeEquip(
        offer->GetTargetPlayerID(), g_Players[sessionID].ShipObjectID, equip);
}

// A reciprocal request starts the trade. Otherwise record the request for the partner.
// Retail: 0x06cf22c0
void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetID)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    PlayerSlot* const target = PlayerDB_GetPlayer(targetID);
    if (!target) return;
    if (g_Players[sessionID].TradeOffer != nullptr) return;
    if (g_Players[targetID].TradeRequestPartner == sessionID)
    {
        InitiateTrade(sessionID, targetID);
        return;
    }
    g_Players[sessionID].SetTradeRequest(targetID);
}

// PlayerData::CancelTradeRequest with the partner-list unlink on.
// Retail: 0x06cf2350
void IServerImpl::StopTradeRequest(unsigned int sessionID)
{
    PlayerSlot* const player = PlayerDB_GetPlayer(sessionID);
    if (!player) return;
    g_ClientInterface->SendCommonPlayerTradeTerminateTrade(sessionID, TRADE_END_CANCELLED);
    g_Players[sessionID].CancelTradeRequest(true);
}

// Forwards to IClient::DumpPacketStats when the client interface is set.
// Retail: 0x06cf23b0
void IServerImpl::DumpPacketStats(const char* name)
{
    if (g_ClientInterface) g_ClientInterface->DumpPacketStats(name);
}

// A LAUNCH packet without a launch object tells the client, which places its own ship there;
// the server's copy moves with pub::SpaceObj::Relocate. The cheat checks expect the jump.
// Used by the chat command /teleport and the plugin interface (MovePlayer).
// Decomp-only: a move to another system (systemID not 0 and not the ship's system) waits for the
// client: SYSTEM_SWITCH_OUT names the system instead of a gate, and SystemSwitchOutComplete
// places the ship (CompletePendingSystemMove).
bool Server_MovePlayerShip(unsigned int playerID, Vector const& position, Matrix const* orientation,
                           unsigned int systemID)
{
    if (!g_Players.IsValid(playerID))
        return false;
    PlayerData& player = g_Players[playerID];
    unsigned int const shipID = player.ShipObjectID;
    CSrvGameObject* ship = nullptr;
    CStarSystem* system = nullptr;
    bool const inSpace = (shipID & FLIDMaker::ID_VALUE_MASK) != 0 &&
                         (player.CurrentBase & FLIDMaker::ID_VALUE_MASK) == 0 &&
                         Server_FindLiveObject(shipID, ship, system) && system != nullptr &&
                         system == SysDB_LookupSystem(player.SystemID) && ship->Cobj() != nullptr;
    if (!inSpace)
        return false;

    Matrix const rotation = orientation != nullptr ? *orientation : ship->Cobj()->GetOrientation();
    if (systemID != 0 && systemID != player.SystemID)
    {
        // Not while the ship leaves through a dock or gate, nor while another move waits; the
        // system must exist.
        if (static_cast<CSrvShip*>(ship)->DockedObjID != 0 ||
            FindPendingSystemMove(playerID) != nullptr || SysDB_LookupSystem(systemID) == nullptr)
        {
            return false;
        }
        s_PendingSystemMoves[playerID] = {shipID, systemID, position, rotation, GetTickCount64()};
        ServerSystemSwitchOutInfo switchOut;
        switchOut.ShipID = shipID;
        switchOut.GateID = systemID;
        g_ClientInterface->SendServerSystemSwitchOut(playerID, switchOut);
        return true;
    }
    ServerLaunchInfo launch;
    launch.ShipID = shipID;
    launch.LaunchObjID = 0;
    launch.LaunchPosIndex = (unsigned int)pub::AI::NO_DOCK_PORT;
    Server_MatrixToQuat(launch.Orientation, rotation);
    launch.Position = position;
    g_ClientInterface->SendServerLaunch(playerID, launch);
    pub::SpaceObj::Relocate(shipID, player.SystemID, position, rotation);
    AntiCheat::OnAdminTeleport(playerID, position);
    return true;
}
