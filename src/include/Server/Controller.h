// pub::Controller: priorities, messages and creation of the controllers that Content.dll and
// other DLLs provide.
//
// Retail: Server.dll, namespace pub::Controller.

#pragma once

#include <cstdint>
#include <cstdio>
#include <list>
#include "Exports.h"
#include "ControllerMessages.h"

class CContentNpcShip;
class INIReader;
struct TradeResponseMessage;  // IServerImpl.cpp
// GameObjectEvents.h
struct DeathFuseLitMessage;
struct EquipDropLootMessage;
struct LootAcquiredMessage;
struct ObjectDamagedMessage;
struct ObjectDestroyedMessage;

namespace pub
{
namespace Controller
{

// The `DLL` rows of [Initial * DLLs] name the priority. Controllers get broadcasts in this order,
// HIGHEST first.
// retail: PRIORITY
enum Priority { HIGHEST = 0, ABOVE_NORMAL = 1, NORMAL = 2, BELOW_NORMAL = 3, LOWEST = 4 };

// The messages of IDLL::HandleMessage. 0x00 to 0x41 come from Server.dll, to all controllers unless
// noted; 0x1000 to 0x1011 come from Content.dll. Each line gives the sender and the mission
// condition that the message can fire, MessageRecord below the record. Nothing sends 0x0e, 0x0f and
// 0x34.
enum class Message : int
{
    PLAYER_WORTH_CHANGED     = 0x00, // PlayerData cash / cargo / equipment setters
    BASE_ENTER               = 0x01, // IServerImpl::BaseEnter
    BASE_EXIT                = 0x02, // IServerImpl::BaseExit
    CARGO_SCANNED            = 0x03, // IServerImpl::SPScanCargo (Cnd_CargoScanned)
    PLAYER_SAVE              = 0x04, // player save writer
    PLAYER_LOAD              = 0x05, // character load; Content Story
    PLAYER_LAUNCH            = 0x06, // IServerImpl::PlayerLaunch (Cnd_PlayerLaunch)
    PLAYER_LOGIN             = 0x07, // IServerImpl::Login (result 3), character select
    PLAYER_LOGOUT            = 0x08, // PlayerDB logout / character switch
    GROUP_MEMBER_LEFT        = 0x09, // CPlayerGroup::DelMember
    GROUP_MEMBER_JOINED      = 0x0a, // CPlayerGroup::AddMember
    COMM_COMPLETE            = 0x0b, // IServerImpl::CommComplete; Content Gcs (Cnd_CommComplete)
    CONTROLLER_DESTROYED     = 0x0c, // pub::Controller::Destroy
    OBJECT_DAMAGED           = 0x0d, // damage paths (Cnd_HealthDec, Cnd_ProjHit)
    DOCK_CANCEL              = 0x10, // Ship request cancel, type 0
    DOCK_COMPLETE            = 0x11, // CStarSystem::CompleteDock
    DOCK_REQUEST             = 0x12, // Ship request, type 0
    EQUIP_DROP_LOOT          = 0x13, // equipment about to drop as loot
    TRADELANE_REQUEST        = 0x14, // Ship request, type 2
    TRADELANE_RELEASE        = 0x15, // Ship request cancel, type 2
    TRADELANE_ENTER          = 0x16, // CStarSystem::NotifyGoTradelane (Cnd_TLEntered)
    TRADELANE_EXIT           = 0x17, // CStarSystem::NotifyStopTradelane (Cnd_TLExited)
    LOOT_ACQUIRED            = 0x18, // CStarSystem::TractorLoot (Cnd_LootAcquired)
    FORMATION_REQUEST        = 0x19, // Ship request, type 1
    FORMATION_LEAVE          = 0x1a, // Ship request cancel, type 1
    GF_OBJ_SELECT            = 0x1b, // IServerImpl::GFObjSelect (Cnd_CharSelect)
    GF_GOOD_BUY              = 0x1c, // IServerImpl::GFGoodBuy
    GF_GOOD_SELL             = 0x1d, // IServerImpl::GFGoodSell
    GF_GOOD_VAPORIZED        = 0x1e, // IServerImpl::GFGoodVaporized
    HAIL                     = 0x1f, // IServerImpl::Hail
    HEARTBEAT                = 0x20, // controller heartbeat walk, which calls HandleMessage directly
    INTERFACE_ITEM_USED      = 0x21, // IServerImpl::InterfaceItemUsed
    RTC_DONE                 = 0x22, // IServerImpl::RTCDone (Cnd_RTCDone)
    CARGO_JETTISONED         = 0x23, // Ship jettison request
    ABORT_MISSION            = 0x24, // IServerImpl::AbortMission
    // IServerImpl::SystemSwitchOutComplete, Server_UpdateSpace (dock exit). SpaceSupport destroys
    // the ship when it belongs to its system; MissionObject takes it as the jump of the ship.
    SHIP_LEFT_SYSTEM         = 0x25,
    JUMP_IN_COMPLETE         = 0x26, // Ship (Cnd_JumpInComplete)
    // The dock queue of the star system. SpaceSupport ends the docking when Land is set.
    DOCK_EVENT               = 0x27,
    LAUNCH_COMPLETE          = 0x28, // Ship (Cnd_LaunchComplete)
    LOCATION_ENTER           = 0x29, // IServerImpl::LocationEnter (Cnd_LocEnter)
    LOCATION_EXIT            = 0x2a, // IServerImpl::LocationExit (Cnd_LocExit)
    LOOT_SPAWNED             = 0x2b, // CStarSystem::CreateLoot
    MISSION_RESPONSE         = 0x2c, // IServerImpl::MissionResponse; Content (Cnd_MsnResponse)
    PHANTOM_ENTER            = 0x2d, // phantom pump
    PHANTOM_EXIT             = 0x2e, // phantom pump
    PLAYER_MANEUVER          = 0x2f, // IServerImpl::SetManeuver in single player (Cnd_PlayerManeuver)
    POP_UP_DIALOG            = 0x30, // IServerImpl::PopUpDialog (Cnd_PopUpDialog)
    REQUEST_BEST_PATH        = 0x31, // IServerImpl::RequestBestPath
    FREE_TERMINAL_REQUEST    = 0x32, // launch position search
    REQUEST_PLAYER_STATS     = 0x33, // IServerImpl::RequestPlayerStats
    PLAYER_SHIP_ARCH_SET     = 0x35, // PlayerData ship arch setter
    SPACE_ENTER              = 0x36, // IServerImpl::PlayerLaunch (Cnd_SpaceEnter)
    SPACE_EXIT               = 0x37, // CStarSystem::OnObjectDestroyed for the player's ship (Cnd_SpaceExit)
    DEATH_FUSE_LIT           = 0x38, // death fuse
    OBJECT_DESTROYED         = 0x39, // EqObj / Loot destroy, destroy in transit (Cnd_Destroyed)
    SYSTEM_EXIT              = 0x3a, // a jump, a landing in another system, leaving the game (Cnd_SystemExit)
    SYSTEM_ENTER             = 0x3b, // character select, a jump, a landing in another system (Cnd_SystemEnter)
    SYSTEM_LOADED            = 0x3c, // StarSystem load
    SYSTEM_UNLOADED          = 0x3d, // StarSystem shutdown / last player out
    TIMER_EXPIRED            = 0x3e, // pub::SetTimer expiry (to the timer's own controller)
    TRADE_RESPONSE           = 0x3f, // IServerImpl::TradeResponse
    LOAD_GAME                = 0x40, // server state load
    SAVE_GAME                = 0x41, // server state save
    MISSION_START            = 0x1000, // Content Story (to the story mission)
    COMBAT_STATE             = 0x1001, // Content CombatStateNotification
    COMBAT_DRIFT             = 0x1002, // Content CombatDriftEvent
    NPC_TURNED_HOSTILE       = 0x1003, // Content attitude sweep
    FLEE_REQUEST             = 0x1004, // Content RequestFleeDestination
    DAMAGE_REPUTATION        = 0x1005, // Content combat reputation
    GUIDE_NOT_FOLLOWED       = 0x1006, // Content NPC ship, fifth call-back comm line played
    JUMPGATE_ACT             = 0x1007, // Content dock terminal apply (Cnd_JumpgateAct)
    LEAD_OBJECT              = 0x1008, // Content LeadObjectEvent
    FORMATION_LEADER_CHANGED = 0x1009, // Content SpaceSupport
    NPC_SYSTEM_EXIT          = 0x100a, // Content NPC ship system change (Cnd_NPCSystemExit)
    PLAYER_MISSION_CHANGED   = 0x100b, // Content player state
    ENCOUNTER_LAUNCHED       = 0x100c, // Content (Cnd_EncLaunched)
    RUMOR_HEARD              = 0x100d, // Content BaseSupport (Cnd_RumorHeard)
    SHIP_IN_SIGHTS           = 0x100e, // Content ShipInSightsEvent
    NPC_SYSTEM_ENTER         = 0x100f, // never sent: a mission-trigger event made by Content (Cnd_NPCSystemEnter)
    NPC_SHIP_CREATED         = 0x1010, // Content
    TETHER_OBJECT            = 0x1011, // Content TetherObjectEvent, also a mission-trigger tick (Cnd_TetherBroke)
};

struct TimerExpired { unsigned int TimerID; unsigned int UserData; };

// The record of each message; ControllerMessages.h and GameObjectEvents.h describe the records. The
// receivers can change a record that is not const. MISSION_START has no record.
template <Message MESSAGE>
struct MessageRecord;

template <> struct MessageRecord<Message::PLAYER_WORTH_CHANGED>     { using Type = GameClientID const; };
template <> struct MessageRecord<Message::BASE_ENTER>               { using Type = BaseMessage const; };
template <> struct MessageRecord<Message::BASE_EXIT>                { using Type = BaseMessage const; };
template <> struct MessageRecord<Message::CARGO_SCANNED>            { using Type = CargoScannedMessage const; };
template <> struct MessageRecord<Message::PLAYER_SAVE>              { using Type = PlayerSaveMessage const; };
template <> struct MessageRecord<Message::PLAYER_LOAD>              { using Type = PlayerLoadMessage const; };
template <> struct MessageRecord<Message::PLAYER_LAUNCH>            { using Type = PlayerLaunchMessage const; };
template <> struct MessageRecord<Message::PLAYER_LOGIN>             { using Type = GameClientID const; };
template <> struct MessageRecord<Message::PLAYER_LOGOUT>            { using Type = GameClientID const; };
template <> struct MessageRecord<Message::GROUP_MEMBER_LEFT>        { using Type = GameClientID const; };
template <> struct MessageRecord<Message::GROUP_MEMBER_JOINED>      { using Type = GameClientID const; };
template <> struct MessageRecord<Message::COMM_COMPLETE>            { using Type = CommCompleteMessage const; };
template <> struct MessageRecord<Message::CONTROLLER_DESTROYED>     { using Type = ContentControllerID const; };
template <> struct MessageRecord<Message::OBJECT_DAMAGED>           { using Type = ObjectDamagedMessage const; };
template <> struct MessageRecord<Message::DOCK_CANCEL>              { using Type = DockCancelMessage const; };
template <> struct MessageRecord<Message::DOCK_COMPLETE>            { using Type = DockCompleteMessage const; };
template <> struct MessageRecord<Message::DOCK_REQUEST>             { using Type = DockRequestMessage const; };
template <> struct MessageRecord<Message::EQUIP_DROP_LOOT>          { using Type = EquipDropLootMessage; };
template <> struct MessageRecord<Message::TRADELANE_REQUEST>        { using Type = TradelaneRequestMessage const; };
template <> struct MessageRecord<Message::TRADELANE_RELEASE>        { using Type = ShipRequestMessage const; };
template <> struct MessageRecord<Message::TRADELANE_ENTER>          { using Type = TradelaneMessage const; };
template <> struct MessageRecord<Message::TRADELANE_EXIT>           { using Type = TradelaneMessage const; };
template <> struct MessageRecord<Message::LOOT_ACQUIRED>            { using Type = LootAcquiredMessage const; };
template <> struct MessageRecord<Message::FORMATION_REQUEST>        { using Type = ShipRequestMessage const; };
template <> struct MessageRecord<Message::FORMATION_LEAVE>          { using Type = ShipRequestMessage const; };
template <> struct MessageRecord<Message::GF_OBJ_SELECT>            { using Type = BarCharacterSelectMessage const; };
template <> struct MessageRecord<Message::GF_GOOD_BUY>              { using Type = GoodBuyMessage const; };
template <> struct MessageRecord<Message::GF_GOOD_SELL>             { using Type = GoodSellMessage const; };
template <> struct MessageRecord<Message::GF_GOOD_VAPORIZED>        { using Type = GoodVaporizedMessage const; };
template <> struct MessageRecord<Message::HAIL>                     { using Type = HailMessage const; };
template <> struct MessageRecord<Message::HEARTBEAT>                { using Type = float const; };  // the elapsed seconds
template <> struct MessageRecord<Message::INTERFACE_ITEM_USED>      { using Type = InterfaceItemUsedMessage const; };
template <> struct MessageRecord<Message::RTC_DONE>                 { using Type = RTCDoneMessage const; };
template <> struct MessageRecord<Message::CARGO_JETTISONED>         { using Type = CargoJettisonedMessage const; };
template <> struct MessageRecord<Message::ABORT_MISSION>            { using Type = AbortMissionMessage const; };
template <> struct MessageRecord<Message::SHIP_LEFT_SYSTEM>         { using Type = ShipLeftSystemMessage const; };
template <> struct MessageRecord<Message::JUMP_IN_COMPLETE>         { using Type = JumpInCompleteMessage const; };
template <> struct MessageRecord<Message::DOCK_EVENT>               { using Type = DockEventMessage const; };
template <> struct MessageRecord<Message::LAUNCH_COMPLETE>          { using Type = LaunchCompleteMessage const; };
template <> struct MessageRecord<Message::LOCATION_ENTER>           { using Type = LocationMessage const; };
template <> struct MessageRecord<Message::LOCATION_EXIT>            { using Type = LocationMessage const; };
template <> struct MessageRecord<Message::LOOT_SPAWNED>             { using Type = LootSpawnedMessage const; };
template <> struct MessageRecord<Message::MISSION_RESPONSE>         { using Type = MissionResponseMessage const; };
template <> struct MessageRecord<Message::PHANTOM_ENTER>            { using Type = PhantomMessage const; };
template <> struct MessageRecord<Message::PHANTOM_EXIT>             { using Type = PhantomMessage const; };
template <> struct MessageRecord<Message::PLAYER_MANEUVER>          { using Type = PlayerManeuverMessage const; };
template <> struct MessageRecord<Message::POP_UP_DIALOG>            { using Type = PopUpDialogMessage const; };
template <> struct MessageRecord<Message::REQUEST_BEST_PATH>        { using Type = BestPathRequestMessage const; };
template <> struct MessageRecord<Message::FREE_TERMINAL_REQUEST>    { using Type = FreeTerminalRequestMessage const; };
template <> struct MessageRecord<Message::REQUEST_PLAYER_STATS>     { using Type = GameClientID const; };
template <> struct MessageRecord<Message::PLAYER_SHIP_ARCH_SET>     { using Type = GameClientID const; };
template <> struct MessageRecord<Message::SPACE_ENTER>              { using Type = SpaceEnterMessage const; };
template <> struct MessageRecord<Message::SPACE_EXIT>               { using Type = SpaceExitMessage const; };
template <> struct MessageRecord<Message::DEATH_FUSE_LIT>           { using Type = DeathFuseLitMessage; };
template <> struct MessageRecord<Message::OBJECT_DESTROYED>         { using Type = ObjectDestroyedMessage; };
template <> struct MessageRecord<Message::SYSTEM_EXIT>              { using Type = SystemExitMessage const; };
template <> struct MessageRecord<Message::SYSTEM_ENTER>             { using Type = SystemEnterMessage const; };
template <> struct MessageRecord<Message::SYSTEM_LOADED>            { using Type = StarSystemID const; };
template <> struct MessageRecord<Message::SYSTEM_UNLOADED>          { using Type = StarSystemID const; };
template <> struct MessageRecord<Message::TIMER_EXPIRED>            { using Type = TimerExpired const; };
template <> struct MessageRecord<Message::TRADE_RESPONSE>           { using Type = TradeResponseMessage const; };
template <> struct MessageRecord<Message::LOAD_GAME>                { using Type = INIReader; };
template <> struct MessageRecord<Message::SAVE_GAME>                { using Type = FILE; };
template <> struct MessageRecord<Message::COMBAT_STATE>             { using Type = CombatStateMessage const; };
template <> struct MessageRecord<Message::COMBAT_DRIFT>             { using Type = NpcShipSystemMessage const; };
template <> struct MessageRecord<Message::NPC_TURNED_HOSTILE>       { using Type = ObjectPairMessage const; };
template <> struct MessageRecord<Message::FLEE_REQUEST>             { using Type = FleeRequestMessage const; };
template <> struct MessageRecord<Message::DAMAGE_REPUTATION>        { using Type = DamageReputationMessage const; };
template <> struct MessageRecord<Message::GUIDE_NOT_FOLLOWED>       { using Type = GuideNotFollowedMessage const; };
template <> struct MessageRecord<Message::JUMPGATE_ACT>             { using Type = WorldObjectID const; };  // the dock target
template <> struct MessageRecord<Message::LEAD_OBJECT>              { using Type = LeadObjectMessage const; };
template <> struct MessageRecord<Message::FORMATION_LEADER_CHANGED> { using Type = FormationLeaderChangedMessage const; };
template <> struct MessageRecord<Message::NPC_SYSTEM_EXIT>          { using Type = NpcShipSystemMessage const; };
template <> struct MessageRecord<Message::PLAYER_MISSION_CHANGED>   { using Type = PlayerMissionChangedMessage const; };
template <> struct MessageRecord<Message::ENCOUNTER_LAUNCHED>       { using Type = std::list<unsigned int> const; };  // the encounters
template <> struct MessageRecord<Message::RUMOR_HEARD>              { using Type = RumorHeardMessage const; };
template <> struct MessageRecord<Message::SHIP_IN_SIGHTS>           { using Type = ObjectPairMessage const; };
template <> struct MessageRecord<Message::NPC_SYSTEM_ENTER>         { using Type = NpcSystemEnterMessage const; };
template <> struct MessageRecord<Message::NPC_SHIP_CREATED>         { using Type = CContentNpcShip* const; };
template <> struct MessageRecord<Message::TETHER_OBJECT>            { using Type = TetherObjectMessage const; };

// Content's StoryLauncher creates the story with a CStoryCreateParms. The server passes the
// object on unread.
struct CCreateParms { virtual ~CCreateParms() = default; };  // retail: CreateParms
struct CStoryCreateParms final : CCreateParms { GameClientID PlayerID = NO_CLIENT_ID; };

// Returns NO_CONTROLLER_ID on a failure. During a broadcast the controller joins the list
// afterwards.
SERVER_API ContentControllerID __cdecl Create(const char* dllPath, const char* instanceName, const CCreateParms* parms, Priority priority);
// Sends CONTROLLER_DESTROYED at once; the controller is released at the next heartbeat pass.
SERVER_API void __cdecl Destroy(ContentControllerID controllerID);
// Every negative interval turns the heartbeat off.
constexpr float HEARTBEAT_OFF = -1.0f;
// In seconds. The first heartbeat comes at a random point of the interval.
SERVER_API int __cdecl SetHeartbeatInterval(const ContentControllerID& controllerID, float interval);
// Calls the receiver directly. NO_CONTROLLER_ID means all controllers, in the order of their
// priority.
SERVER_API int __cdecl _SendMessage(const ContentControllerID& controllerID, Message msgID, const void* msgData);

// Sends a message with its record to a controller. As in _SendMessage, NO_CONTROLLER_ID means all
// controllers. Returns 0, or PUB_RESULT_NOT_FOUND for an unknown controller.
template <Message MESSAGE>
int SendTo(ContentControllerID controllerID, typename MessageRecord<MESSAGE>::Type& record)
{
    return _SendMessage(controllerID, MESSAGE, &record);
}

// Sends a message with its record to all controllers.
template <Message MESSAGE>
void SendToAll(typename MessageRecord<MESSAGE>::Type& record)
{
    SendTo<MESSAGE>(NO_CONTROLLER_ID, record);
}

// The record of a message that HandleMessage has received.
template <Message MESSAGE>
typename MessageRecord<MESSAGE>::Type& ReadMessage(void const* messageParms)
{
    return *static_cast<typename MessageRecord<MESSAGE>::Type*>(const_cast<void*>(messageParms));
}

// What the offer id of IServer::MissionResponse and MISSION_RESPONSE stands for.
enum MissionOfferKind : unsigned
{
    MISSION_OFFER_CONTROLLER   = 0, // a mission controller: the offer of a story script or a bar mission
                                    // just created
    MISSION_OFFER_BAR_CHARACTER = 1, // a bar character
    MISSION_OFFER_VENDOR       = 2, // an offer of the mission vendor
};

} // namespace Controller

// Sends TIMER_EXPIRED with a copy of timer to the controller after timeout seconds.
SERVER_API int __cdecl SetTimer(const ContentControllerID& controllerID, const Controller::TimerExpired& timer, float timeout);

} // namespace pub
