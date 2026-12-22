// The payloads of the controller messages (pub::Controller::Message in Controller.h, which also
// names the senders).
//
// Other places: ObjectDamagedMessage, EquipDropLootMessage, LootAcquiredMessage,
// DeathFuseLitMessage and ObjectDestroyedMessage are in GameObjectEvents.h, TimerExpired is in
// Controller.h and TradeResponseMessage in IServerImpl.cpp.
//
// Without a record: PLAYER_WORTH_CHANGED, PLAYER_LOGIN, PLAYER_LOGOUT, GROUP_MEMBER_LEFT,
// GROUP_MEMBER_JOINED, CONTROLLER_DESTROYED, REQUEST_PLAYER_STATS, PLAYER_SHIP_ARCH_SET,
// SYSTEM_LOADED and SYSTEM_UNLOADED pass the address of an id, HEARTBEAT that of a float;
// LOAD_GAME passes an INIReader and SAVE_GAME a FILE. MISSION_START has no payload.
//
// A member with an unknown meaning is called Field_0x...
//
// Retail: Server.dll and Content.dll, no named records (each sender builds the words itself).

#pragma once

#include <cstdio>

#include "Common/FixedString.h"
#include "Common/PubAI.h"
#include "Math/Math3D.h"

class CContentShipBase;
class INIReader;
enum class CommResult : int;  // IServerTypes.h

namespace pub
{
namespace Controller
{

enum MissionOfferKind : unsigned;  // Controller.h

// BASE_ENTER, BASE_EXIT: a player lands on a base or leaves it.
struct BaseMessage
{
    unsigned int BaseID;
    unsigned int PlayerID;
};

// CARGO_SCANNED: a player's ship has scanned the cargo of another ship.
struct CargoScannedMessage
{
    unsigned int ScannerID;
    unsigned int ScannedID;
};

// PLAYER_SAVE: a save file is being written. The receivers append their sections to it.
struct PlayerSaveMessage
{
    unsigned int PlayerID;
    FILE* File;
};

// PLAYER_LOAD: a save file has been read. CStory::OnLoad passes it on to the story mission.
struct PlayerLoadMessage
{
    unsigned int PlayerID;
    INIReader* Reader;
};

// PLAYER_LAUNCH: sent before the ship is created.
struct PlayerLaunchMessage
{
    unsigned int PlayerID;
    unsigned int ExitedBaseID;  // the base the player left; not read
};

// COMM_COMPLETE: a comm line has ended. The server sends the report of the client to every
// controller; Content's conversation manager sends its own lines to SpaceSupport.
struct CommCompleteMessage
{
    unsigned int ListenerID;    // the object spoken to
    unsigned int SystemID;      // of the listener, else of the speaker
    unsigned int SpeakerID;
    unsigned int LastTextID;    // the last text of the line
    CommResult Result;          // SUCCESS from the conversation manager
};

// DOCK_CANCEL: a ship cancels its dock request.
struct DockCancelMessage
{
    unsigned int ShipID;
    unsigned int TargetID;
    // The third argument of RequestCancel; 0 and not read.
    unsigned int Field_0x08;
};

// DOCK_COMPLETE: a ship has reached its dock.
struct DockCompleteMessage
{
    unsigned int ShipID;
    unsigned int DockID;
    unsigned int SystemID;
};

// DOCK_REQUEST: a ship asks for a dock.
struct DockRequestMessage
{
    unsigned int ShipID;
    unsigned int DockTargetID;
    unsigned int SystemID;
    // The dock request does not time out. The sender clears the padding.
    bool NoTimeout;
};

// TRADELANE_REQUEST: a ship asks for a trade lane.
struct TradelaneRequestMessage
{
    unsigned int ShipID;
    unsigned int RingID;        // the ring it enters
    unsigned int EndRingID;     // the ring it travels to
    unsigned int SystemID;
};

// TRADELANE_RELEASE, FORMATION_REQUEST, FORMATION_LEAVE: a request of a ship to a target (the
// ring, the leader) or its cancellation.
struct ShipRequestMessage
{
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SystemID;
};

// TRADELANE_ENTER, TRADELANE_EXIT: a ship has entered or left a trade lane.
struct TradelaneMessage
{
    unsigned int ShipID;
    unsigned int EntranceRingID;    // the ring where it entered
    unsigned int ExitRingID;        // the ring it travels to
    unsigned int SystemID;
};

// GF_OBJ_SELECT: a player on a base has selected a bar character.
struct BarCharacterSelectMessage
{
    unsigned int CharacterID;
    unsigned int PlayerID;
};

// GF_GOOD_BUY: a player has bought a good. No controller reads it.
struct GoodBuyMessage
{
    unsigned int BaseID;
    unsigned int Field_0x04;    // GFGoodBuyInfo::Field_0x04; 0 from the client
    unsigned int GoodID;
    unsigned int Count;
    unsigned int PlayerID;
};

// GF_GOOD_SELL: a player has sold a good. No controller reads it.
struct GoodSellMessage
{
    unsigned int BaseID;
    unsigned int GoodID;
    unsigned int Count;
    unsigned int PlayerID;
};

// GF_GOOD_VAPORIZED: the contents of GFGoodVaporizedInfo and the player. No controller reads it.
struct GoodVaporizedMessage
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int PlayerID;
};

// HAIL: a player hails an object.
struct HailMessage
{
    unsigned int ShipID;        // of the player
    unsigned int TargetID;      // the hailed object
    unsigned int SystemID;
};

// INTERFACE_ITEM_USED. No controller reads it.
struct InterfaceItemUsedMessage
{
    unsigned int PlayerID;
    unsigned int ItemID;
};

// RTC_DONE: the cut scene of a player has ended.
struct RTCDoneMessage
{
    unsigned int PlayerID;
    unsigned int RtcID;
};

// CARGO_JETTISONED: a ship has dropped cargo.
struct CargoJettisonedMessage
{
    unsigned int ShipID;
    unsigned short EquipID;     // of the cargo
    unsigned short Field_0x06;  // 0
    unsigned int GoodID;
    unsigned int Count;
};

// ABORT_MISSION: a player gives up the mission.
struct AbortMissionMessage
{
    unsigned int PlayerID;
    unsigned int MissionID;     // from the client; not read
};

// SHIP_LEFT_SYSTEM: a ship has left its system by a jump or through its dock.
struct ShipLeftSystemMessage
{
    unsigned int ShipID;
    // The jump gate; 0 for a dock.
    unsigned int GateID;
    unsigned int SystemID;      // the system it left
};

// JUMP_IN_COMPLETE: a ship has ended its jump.
struct JumpInCompleteMessage
{
    unsigned int SystemID;
    unsigned int ShipID;
};

// DOCK_EVENT: the entry of a ship in the dock queue is served.
struct DockEventMessage
{
    unsigned int ShipID;
    unsigned int BaseID;        // the base of the entry
    unsigned int TargetID;      // the dock target; 0 when that object has a docking base
    bool Land;                  // the ship has landed and its docking ends; the padding is not set
};

// LOOT_SPAWNED: loot has been created.
struct LootSpawnedMessage
{
    unsigned int LootID;
    unsigned int SourceObjID;   // the object that dropped it
    unsigned int GoodID;
    int Count;
};

// MISSION_RESPONSE: a player has answered a mission offer. Bar characters of Content send an
// acceptance to the mission they have just created; BaseSupport passes on the answer to a vendor
// offer.
struct MissionResponseMessage
{
    unsigned int OfferID;       // its meaning depends on Kind
    MissionOfferKind Kind;
    bool Accepted;
    unsigned int PlayerID;
};

// PHANTOM_ENTER, PHANTOM_EXIT: an object has entered or left a phantom (pub::Phantom).
struct PhantomMessage
{
    unsigned int ObjectID;
    void* Phantom;              // from pub::Phantom::Create
    unsigned int SystemID;
};

// PLAYER_MANEUVER: the maneuver that the player picked in the HUD. Only in single player.
struct PlayerManeuverMessage
{
    unsigned int PlayerID;
    unsigned int TargetID;      // SetManeuverInfo::ObjectID
    unsigned int BehaviorID;    // SetManeuverInfo::ManeuverID
};

// POP_UP_DIALOG: the player has closed a pop-up dialog.
struct PopUpDialogMessage
{
    unsigned int PlayerID;
    unsigned int Buttons;       // the button pressed (PopUpButton)
};

// REQUEST_BEST_PATH: a player asks for a path. GameSupport answers with
// pub::Player::ReturnBestPath.
struct BestPathRequestMessage
{
    unsigned int PlayerID;
    unsigned int ClientCookie;  // from the client; returned in the header of the reply
    unsigned int FromSystemID;
    Vector FromPosition;
    Vector ToPosition;
    unsigned int ToSystemID;
};

// FREE_TERMINAL_REQUEST: the launch asks Content for a free terminal of a dock target that is not
// a docking ring.
struct FreeTerminalRequestMessage
{
    unsigned int PlayerID;
    unsigned int DockTargetID;
};

// SPACE_ENTER: a player's ship is in space after a launch.
struct SpaceEnterMessage
{
    unsigned int SystemID;
    unsigned int PlayerID;
    unsigned int LaunchObjID;   // the object it was launched from
    int LaunchIndex;            // the launch position, -1 for none
};

// SPACE_EXIT: a player's ship has left space (destroyed, docked or removed).
struct SpaceExitMessage
{
    unsigned int SystemID;
    unsigned int PlayerID;
};

// SYSTEM_EXIT: a player leaves a system by a jump, by landing on a base of another system or by
// leaving the game.
struct SystemExitMessage
{
    unsigned int SystemID;      // the system the player leaves
    // 0 when the player leaves the game. The second system of Cnd_SystemExit.
    unsigned int ToSystemID;
    unsigned int PlayerID;
};

// SYSTEM_ENTER: a player enters a system. Only a jump sets ArrivalObjID and Position; otherwise
// they are 0.
struct SystemEnterMessage
{
    unsigned int SystemID;      // the system the player enters
    unsigned int OtherSystemID; // the system the player left; 0 after the selection of a character
    unsigned int PlayerID;
    unsigned int ArrivalObjID;
    Vector Position;
};

// LAUNCH_COMPLETE: a ship has ended its launch.
struct LaunchCompleteMessage
{
    unsigned int BaseObjID;     // the object it was launched from
    unsigned int ShipID;
};

// LOCATION_ENTER, LOCATION_EXIT: a player enters or leaves a room of a base.
struct LocationMessage
{
    unsigned int LocationID;
    unsigned int PlayerID;
};

// COMBAT_STATE: a change in the target of an NPC ship or an armed solar, to all controllers.
// TargetID can be 0.
struct CombatStateMessage
{
    pub::AI::CContentCallback::CSNType Type;
    unsigned int ObjectID;
    unsigned int TargetID;
    unsigned int SystemID;
};

// COMBAT_DRIFT (to SpaceSupport) and NPC_SYSTEM_EXIT (to the controller of the ship, with the
// system it leaves).
struct NpcShipSystemMessage
{
    unsigned int ShipID;
    unsigned int SystemID;
};

// NPC_TURNED_HOSTILE (ObjectID has changed its attitude to OtherID) and SHIP_IN_SIGHTS (the NPC
// ship ObjectID has OtherID in its sights), both to SpaceSupport.
struct ObjectPairMessage
{
    unsigned int ObjectID;
    unsigned int OtherID;
    unsigned int SystemID;
};

// FLEE_REQUEST: an NPC ship asks SpaceSupport for a place to flee to.
struct FleeRequestMessage
{
    unsigned int ShipID;
    pub::AI::CContentCallback::FleeReason Reason;
    unsigned int SystemID;
};

// DAMAGE_REPUTATION: the reputation code has handled damage, to all controllers.
struct DamageReputationMessage
{
    bool Provoked;              // set at hostility 50 and for the damage causes 5 and 6, cleared at 25
    unsigned int AttackerID;
    unsigned int VictimID;      // the object or its parent solar
    unsigned int SystemID;
};

// GUIDE_NOT_FOLLOWED: an NPC ship has played its fifth call for the player, who has not followed.
// Goes to the controller of the ship.
struct GuideNotFollowedMessage
{
    unsigned int ShipID;
    // The fail text of the first directive in the queue, 1 when it has none. The mission script
    // shows 0x5462 for 1.
    unsigned int FailTextID;
};

// LEAD_OBJECT: an NPC ship leads another object. Goes to the controller of the ship.
struct LeadObjectMessage
{
    unsigned int ShipID;        // the leading ship
    unsigned int WatchedID;     // the object that follows
    pub::AI::CContentCallback::LeadProgressType Progress;
    float Value;                // the value of CContentCallback::LeadObjectEvent
    Vector Position;
};

// FORMATION_LEADER_CHANGED: SpaceSupport has chosen a new leader for a formation, to all
// controllers.
struct FormationLeaderChangedMessage
{
    CContentShipBase* NewLeader;
    CContentShipBase* OldLeader;
};

// PLAYER_MISSION_CHANGED: a player has joined or left a mission or has it from the save file, to
// all controllers.
struct PlayerMissionChangedMessage
{
    unsigned int MissionControllerID;   // 0 for no mission
    unsigned int PlayerID;
};

// RUMOR_HEARD: a bar character has told a rumor, to all controllers.
struct RumorHeardMessage
{
    unsigned int PlayerID;
    FixedString<32> Role;       // of the bar character
};

// NPC_SYSTEM_ENTER: never sent. The mission script makes it for Cnd_NPCSystemEnter when one of
// its ships arrives in a system. ArrivalObjID is used only for the player's ship and is set only
// after a change of the system.
struct NpcSystemEnterMessage
{
    unsigned int ShipID;
    unsigned int SystemID;
    unsigned int ArrivalObjID;
};

// TETHER_OBJECT: the distance between an NPC ship and the object it watches, to the controller of
// the ship.
struct TetherObjectMessage
{
    unsigned int ShipID;
    unsigned int WatchedID;     // the object that is watched
    unsigned int Field_0x08;    // 0; not read
};

} // namespace Controller
} // namespace pub
