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
// Retail: Server.dll and Content.dll, no named records (each sender builds the words itself).

#pragma once

#include <cstdio>

#include "Common/FixedString.h"
#include "Common/IDTypes.h"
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
    UniverseBaseID BaseID;
    GameClientID PlayerID;
};

// CARGO_SCANNED: a player's ship has scanned the cargo of another ship.
struct CargoScannedMessage
{
    WorldObjectID ScannerID;
    WorldObjectID ScannedID;
};

// PLAYER_SAVE: a save file is being written. The receivers append their sections to it.
struct PlayerSaveMessage
{
    GameClientID PlayerID;
    FILE* File;
};

// PLAYER_LOAD: a save file has been read. CStory::OnLoad passes it on to the story mission.
struct PlayerLoadMessage
{
    GameClientID PlayerID;
    INIReader* Reader;
};

// PLAYER_LAUNCH: sent before the ship is created.
struct PlayerLaunchMessage
{
    GameClientID PlayerID;
    UniverseBaseID ExitedBaseID; // the base the player left; not read
};

// COMM_COMPLETE: a comm line has ended. The server sends the report of the client to every
// controller; Content's conversation manager sends its own lines to SpaceSupport.
struct CommCompleteMessage
{
    WorldObjectID ListenerID;   // the object spoken to
    StarSystemID SystemID;      // of the listener, else of the speaker
    WorldObjectID SpeakerID;
    unsigned int LastTextID;    // the last text of the line
    CommResult Result;          // SUCCESS from the conversation manager
};

// DOCK_CANCEL: a ship cancels its dock request.
struct DockCancelMessage
{
    WorldObjectID ShipID;
    WorldObjectID TargetID;
};

// DOCK_COMPLETE: a ship has reached its dock.
struct DockCompleteMessage
{
    WorldObjectID ShipID;
    WorldObjectID DockID;
    StarSystemID SystemID;
};

// DOCK_REQUEST: a ship asks for a dock.
struct DockRequestMessage
{
    WorldObjectID ShipID;
    WorldObjectID DockTargetID;
    StarSystemID SystemID;
    // The dock request does not time out. The sender clears the padding.
    bool NoTimeout;
};

// TRADELANE_REQUEST: a ship asks for a trade lane.
struct TradelaneRequestMessage
{
    WorldObjectID ShipID;
    WorldObjectID RingID;       // the ring it enters
    WorldObjectID EndRingID;    // the ring it travels to
    StarSystemID SystemID;
};

// TRADELANE_RELEASE, FORMATION_REQUEST, FORMATION_LEAVE: a request of a ship to a target (the
// ring, the leader) or its cancellation.
struct ShipRequestMessage
{
    WorldObjectID ShipID;
    WorldObjectID TargetID;
    StarSystemID SystemID;
};

// TRADELANE_ENTER, TRADELANE_EXIT: a ship has entered or left a trade lane.
struct TradelaneMessage
{
    WorldObjectID ShipID;
    WorldObjectID EntranceRingID;   // the ring where it entered
    WorldObjectID ExitRingID;       // the ring it travels to
    StarSystemID SystemID;
};

// GF_OBJ_SELECT: a player on a base has selected a bar character.
struct BarCharacterSelectMessage
{
    unsigned int CharacterID;
    GameClientID PlayerID;
};

// GF_GOOD_BUY: a player has bought a good. No controller reads it.
struct GoodBuyMessage
{
    UniverseBaseID BaseID;
    TradeGoodID GoodID;
    unsigned int Count;
    GameClientID PlayerID;
};

// GF_GOOD_SELL: a player has sold a good. No controller reads it.
struct GoodSellMessage
{
    UniverseBaseID BaseID;
    TradeGoodID GoodID;
    unsigned int Count;
    GameClientID PlayerID;
};

// GF_GOOD_VAPORIZED. No controller reads it.
struct GoodVaporizedMessage
{
    GameClientID PlayerID;
};

// HAIL: a player hails an object.
struct HailMessage
{
    WorldObjectID ShipID;       // of the player
    WorldObjectID TargetID;     // the hailed object
    StarSystemID SystemID;
};

// INTERFACE_ITEM_USED. No controller reads it.
struct InterfaceItemUsedMessage
{
    GameClientID PlayerID;
    unsigned int ItemID;
};

// RTC_DONE: the cut scene of a player has ended.
struct RTCDoneMessage
{
    GameClientID PlayerID;
    unsigned int RtcID;
};

// CARGO_JETTISONED: a ship has dropped cargo.
struct CargoJettisonedMessage
{
    WorldObjectID ShipID;
    unsigned short EquipID;     // of the cargo
    TradeGoodID GoodID;
    unsigned int Count;
};

// ABORT_MISSION: a player gives up the mission.
struct AbortMissionMessage
{
    GameClientID PlayerID;
    unsigned int MissionID;     // from the client; not read
};

// SHIP_LEFT_SYSTEM: a ship has left its system by a jump or through its dock.
struct ShipLeftSystemMessage
{
    WorldObjectID ShipID;
    // The jump gate; 0 for a dock.
    WorldObjectID GateID;
    StarSystemID SystemID;      // the system it left
};

// JUMP_IN_COMPLETE: a ship has ended its jump.
struct JumpInCompleteMessage
{
    StarSystemID SystemID;
    WorldObjectID ShipID;
};

// DOCK_EVENT: the entry of a ship in the dock queue is served.
struct DockEventMessage
{
    WorldObjectID ShipID;
    UniverseBaseID BaseID;      // the base of the entry
    WorldObjectID TargetID;     // the dock target; 0 when that object has a docking base
    bool Land;                  // the ship has landed and its docking ends; the padding is not set
};

// LOOT_SPAWNED: loot has been created.
struct LootSpawnedMessage
{
    WorldObjectID LootID;
    WorldObjectID SourceObjID;  // the object that dropped it
    TradeGoodID GoodID;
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
    GameClientID PlayerID;
};

// PHANTOM_ENTER, PHANTOM_EXIT: an object has entered or left a phantom (pub::Phantom).
struct PhantomMessage
{
    WorldObjectID ObjectID;
    void* Phantom;              // from pub::Phantom::Create
    StarSystemID SystemID;
};

// PLAYER_MANEUVER: the maneuver that the player picked in the HUD. Only in single player.
struct PlayerManeuverMessage
{
    GameClientID PlayerID;
    WorldObjectID TargetID;     // SetManeuverInfo::ObjectID
    unsigned int BehaviorID;    // SetManeuverInfo::ManeuverID
};

// POP_UP_DIALOG: the player has closed a pop-up dialog.
struct PopUpDialogMessage
{
    GameClientID PlayerID;
    unsigned int Buttons;       // the button pressed (PopUpButton)
};

// REQUEST_BEST_PATH: a player asks for a path. GameSupport answers with
// pub::Player::ReturnBestPath.
struct BestPathRequestMessage
{
    GameClientID PlayerID;
    unsigned int ClientCookie;  // from the client; returned in the header of the reply
    StarSystemID FromSystemID;
    Vector FromPosition;
    Vector ToPosition;
    StarSystemID ToSystemID;
};

// FREE_TERMINAL_REQUEST: the launch asks Content for a free terminal of a dock target that is not
// a docking ring.
struct FreeTerminalRequestMessage
{
    GameClientID PlayerID;
    WorldObjectID DockTargetID;
};

// SPACE_ENTER: a player's ship is in space after a launch.
struct SpaceEnterMessage
{
    StarSystemID SystemID;
    GameClientID PlayerID;
    WorldObjectID LaunchObjID;  // the object it was launched from
    int LaunchIndex;            // the launch position, -1 for none
};

// SPACE_EXIT: a player's ship has left space (destroyed, docked or removed).
struct SpaceExitMessage
{
    StarSystemID SystemID;
    GameClientID PlayerID;
};

// SYSTEM_EXIT: a player leaves a system by a jump, by landing on a base of another system or by
// leaving the game.
struct SystemExitMessage
{
    StarSystemID SystemID;      // the system the player leaves
    // 0 when the player leaves the game. The second system of Cnd_SystemExit.
    StarSystemID ToSystemID;
    GameClientID PlayerID;
};

// SYSTEM_ENTER: a player enters a system. Only a jump sets ArrivalObjID and Position; otherwise
// they are 0.
struct SystemEnterMessage
{
    StarSystemID SystemID;      // the system the player enters
    StarSystemID OtherSystemID; // the system the player left; 0 after the selection of a character
    GameClientID PlayerID;
    WorldObjectID ArrivalObjID;
    Vector Position;
};

// LAUNCH_COMPLETE: a ship has ended its launch.
struct LaunchCompleteMessage
{
    WorldObjectID BaseObjID;    // the object it was launched from
    WorldObjectID ShipID;
};

// LOCATION_ENTER, LOCATION_EXIT: a player enters or leaves a room of a base.
struct LocationMessage
{
    BaseRoomID LocationID;
    GameClientID PlayerID;
};

// COMBAT_STATE: a change in the target of an NPC ship or an armed solar, to all controllers.
// TargetID can be 0.
struct CombatStateMessage
{
    pub::AI::CContentCallback::CSNType Type;
    WorldObjectID ObjectID;
    WorldObjectID TargetID;
    StarSystemID SystemID;
};

// COMBAT_DRIFT (to SpaceSupport) and NPC_SYSTEM_EXIT (to the controller of the ship, with the
// system it leaves).
struct NpcShipSystemMessage
{
    WorldObjectID ShipID;
    StarSystemID SystemID;
};

// NPC_TURNED_HOSTILE (ObjectID has changed its attitude to OtherID) and SHIP_IN_SIGHTS (the NPC
// ship ObjectID has OtherID in its sights), both to SpaceSupport.
struct ObjectPairMessage
{
    WorldObjectID ObjectID;
    WorldObjectID OtherID;
    StarSystemID SystemID;
};

// FLEE_REQUEST: an NPC ship asks SpaceSupport for a place to flee to.
struct FleeRequestMessage
{
    WorldObjectID ShipID;
    pub::AI::CContentCallback::FleeReason Reason;
    StarSystemID SystemID;
};

// DAMAGE_REPUTATION: the reputation code has handled damage, to all controllers.
struct DamageReputationMessage
{
    bool Provoked;              // set at hostility 50 and for the damage causes 5 and 6, cleared at 25
    WorldObjectID AttackerID;
    WorldObjectID VictimID;     // the object or its parent solar
    StarSystemID SystemID;
};

// GUIDE_NOT_FOLLOWED: an NPC ship has played its fifth call for the player, who has not followed.
// Goes to the controller of the ship.
struct GuideNotFollowedMessage
{
    WorldObjectID ShipID;
    // The fail text of the first directive in the queue, 1 when it has none. The mission script
    // shows 0x5462 for 1.
    unsigned int FailTextID;
};

// LEAD_OBJECT: an NPC ship leads another object. Goes to the controller of the ship.
struct LeadObjectMessage
{
    WorldObjectID ShipID;       // the leading ship
    WorldObjectID WatchedID;    // the object that follows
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
    GameClientID PlayerID;
};

// RUMOR_HEARD: a bar character has told a rumor, to all controllers.
struct RumorHeardMessage
{
    GameClientID PlayerID;
    FixedString<32> Role;       // of the bar character
};

// NPC_SYSTEM_ENTER: never sent. The mission script makes it for Cnd_NPCSystemEnter when one of
// its ships arrives in a system. ArrivalObjID is used only for the player's ship and is set only
// after a change of the system.
struct NpcSystemEnterMessage
{
    WorldObjectID ShipID;
    StarSystemID SystemID;
    WorldObjectID ArrivalObjID;
};

// TETHER_OBJECT: the distance between an NPC ship and the object it watches, to the controller of
// the ship.
struct TetherObjectMessage
{
    WorldObjectID ShipID;
    WorldObjectID WatchedID;    // the object that is watched
};

} // namespace Controller
} // namespace pub
