// The argument structures of the IClient methods. A Payload* structure is also the wire format of
// its packet.
//
// Retail: rpclocal.dll.

#pragma once

#include "Common/Reputation.h"

// SETREPUTATION. The fields are the results of Reputation::Vibe::Get for VibeHandle.
// Rank is not sent. CharacterSelect sends the Attitude 0.
struct ServerSetReputationInfo
{
    int VibeHandle = NO_VIBE_ID;
    float Attitude = 0.0f;
    ReputationGroupID Affiliation = (ReputationGroupID)0;
    unsigned int Rank = 0;                             // not sent
    ::Reputation::Relation* Relations = nullptr;       // array of RelationCount elements
    unsigned char RelationCount = 0;
    FmtStr NameA;
    FmtStr NameB;
    wchar_t DisplayName[24] = L"";
};

// CHARSELECTVERIFIED. ServerTime is the server clock.
struct ServerCharSelectVerifiedInfo
{
    int VibeHandle;
    double ServerTime;
};

// ACTIVATEOBJECT.
struct PayloadServerActivateObject
{
    WorldObjectID ObjectID;
    unsigned char Activate;
    unsigned int ActivateParam;    // index into CObject::GetActivateState's vector
};

// SYSTEM_SWITCH_IN.
struct PayloadServerSystemSwitchIn
{
    WorldObjectID ShipID;
    unsigned int JumpObjTypeBits;     // CObject::GetTypeBits of the jump object, 0 without one
    Vector Position;
    Quaternion Orientation;
};

// ITEMTRACTORED.
struct PayloadServerItemTractored
{
    WorldObjectID LootID;
    WorldObjectID ShipID;    // the ship that uses the tractor beam
    unsigned short TractorEquipID;
    unsigned short UnitsTaken;   // low word of the count
};
static_assert(sizeof(PayloadServerItemTractored) == 0x0c, "ITEMTRACTORED payload 0x0c");

// USE_ITEM.
struct PayloadServerUseItem
{
    WorldObjectID ObjectID;
    unsigned short EquipID;
    unsigned short Count;   // low word of the count
};
static_assert(sizeof(PayloadServerUseItem) == 0x08, "USE_ITEM payload 0x08");

// LAUNCH. Position is the launch position without the rotated HpMount offset.
struct ServerLaunchInfo
{
    WorldObjectID ShipID;
    WorldObjectID LaunchObjID;    // the object launched from
    unsigned int LaunchPosIndex;  // index of its LaunchPos, -1 for none
    Quaternion Orientation;
    Vector Position;
};

// UPDATEOBJECT. The packet has the same fields in another order.
struct CommonUpdateObjectInfo
{
    WorldObjectID ObjectID;
    Quaternion Orientation;
    Vector Position;
    float Timestamp;
    float Throttle;
    unsigned char State;        // SPObjUpdateInfo::State (the ship's BehaviorIndex)
};

// SETDIRECTIVE. A directive uses only the fields of its kind:
//   Delay: DelaySeconds
//   Dock: the Dock* and Prox* fields
//   Follow: the Follow* fields
//   Goto: the Goto*, Spline* and Prox* fields
// The others have their default: DockPortIndex -1, GotoMode GOTO_KIND_NONE, everything else 0.

enum ServerDirectiveKind
{
    DIRECTIVE_KIND_CANCEL = 0,
    DIRECTIVE_KIND_DELAY = 1,
    DIRECTIVE_KIND_DOCK = 2,
    DIRECTIVE_KIND_FOLLOW = 3,
    DIRECTIVE_KIND_GOTO = 4,
    DIRECTIVE_KIND_IDLE = 5,
};

struct PayloadServerSetDirective
{
    unsigned int DirectiveKind;        // ServerDirectiveKind; not initialised
    // Always 0; the client does not read it.
    unsigned int UnusedZero;
    unsigned char DockApproachCleared;
    unsigned char Pad_0x09[3];      // not copied by the codecs
    float DelaySeconds;
    WorldObjectID DockObjectID;
    WorldObjectID DockSecondaryObjectID;
    int DockPortIndex;
    WorldObjectID ProxTargetID;
    float ProxNearDist;
    float ProxFarDist;
    WorldObjectID FollowTargetID;
    float FollowDistance;
    Vector FollowOffset;
    float FollowEngageRange;
    int GotoMode;                 // GotoKind
    Vector GotoDestination;
    WorldObjectID GotoTargetID;
    Vector SplineP1;
    Vector SplineP2;
    Vector SplineP0;
    Vector SplineP3;
    float GotoRange;
    float GotoSpeed;
    unsigned char GotoFlyThrough;
    // 1 for a goto directive; nothing reads it.
    unsigned char GotoUnusedFlag;
    unsigned char GotoCruise;
    unsigned char GotoNoCruise;
    unsigned char GotoDisableAvoidance;
    unsigned char Pad_0x91[3];      // not copied by the codecs
};
static_assert(offsetof(PayloadServerSetDirective, FollowOffset) == 0x30, "SETDIRECTIVE +0x30");
static_assert(offsetof(PayloadServerSetDirective, GotoDestination) == 0x44, "SETDIRECTIVE +0x44");
static_assert(offsetof(PayloadServerSetDirective, SplineP3) == 0x78, "SETDIRECTIVE +0x78");
static_assert(offsetof(PayloadServerSetDirective, GotoDisableAvoidance) == 0x90, "SETDIRECTIVE +0x90");
static_assert(sizeof(PayloadServerSetDirective) == 0x94, "SETDIRECTIVE payload 0x94");

// SET_MISSION_MESSAGE.
struct SetMissionMessageInfo
{
    FmtStr Text;
    unsigned int Type = 0;          // MissionMessageType
};
typedef SetMissionMessageInfo ServerSetMissionMessageInfo;

// REPLACEMISSIONOBJECTIVE. Text is the MissionObjective's Description.
struct ServerReplaceMissionObjectiveInfo
{
    ContentControllerID MissionID = NO_CONTROLLER_ID;
    FmtStr Text;
    unsigned int ObjectiveType = 0; // MissionObjective::Type; not sent
    unsigned char ObjectiveIndex = 0;
};

// SETMISSIONOBJECTIVESTATE.
struct ServerMissionObjectiveStateInfo
{
    ContentControllerID MissionID;
    unsigned char ObjectiveIndex;
    unsigned int State;    // sent as a word in multiplayer
};

// BURNFUSE. Lit is 1 to light the fuse and 0 to put it out.
struct ServerBurnFuseInfo
{
    WorldObjectID SourceID;
    WorldObjectID ObjectID;
    unsigned int FuseID;
    unsigned short SubObjID;
    float AtT;
    float Lifetime;
    unsigned char Lit;
};

// SETMISSIONOBJECTIVES. Entries has Count elements.
struct ServerMissionObjectiveEntry
{
    FmtStr Text;
    unsigned int State = 0;         // sent as a byte
};

struct ServerSetMissionObjectivesInfo
{
    ContentControllerID MissionID = NO_CONTROLLER_ID;
    ServerMissionObjectiveEntry* Entries = nullptr;
    unsigned int Count = 0;
    FmtStr Title;
    FmtStr Description;
    unsigned char MissionType = 0;
};

// The same record under the name of the Server.dll export.
struct MissionObjectives : ServerSetMissionObjectivesInfo
{
};

// REQUESTSPACESCRIPT. Position and CameraMode are sent only in single player.

enum RequestSpaceScriptCameraMode : unsigned int
{
    REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM = 1,   // keep the camera transform
    REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY = 2,        // identity orientation at the position
};
// With the terminator.
const unsigned int REQUEST_SPACE_SCRIPT_NAME_SIZE = 0x104;

struct ServerRequestSpaceScriptInfo
{
    WorldObjectID ObjectID;
    char Name[REQUEST_SPACE_SCRIPT_NAME_SIZE];
    Vector Position;
    unsigned int CameraMode; // RequestSpaceScriptCameraMode
};

// SETGROUPFEELINGS. Relations has RelationCount elements.
struct ServerSetGroupFeelingsInfo
{
    char Name[0x10];
    ::Reputation::Relation* Relations;
    unsigned char RelationCount;
};

// SYSTEM_SWITCH_OUT; also the wire format.
struct ServerSystemSwitchOutInfo
{
    WorldObjectID ShipID;
    WorldObjectID GateID;       // the jump object the ship leaves through
};
static_assert(sizeof(ServerSystemSwitchOutInfo) == 0x08, "SYSTEM_SWITCH_OUT argument struct 0x08");

// LAND; also the wire format.
struct ServerLandInfo
{
    WorldObjectID ShipID;
    WorldObjectID DockID;       // the object docked with
    UniverseBaseID BaseID;
};
static_assert(sizeof(ServerLandInfo) == 0x0c, "LAND argument struct 0x0c");

// DESTROYOBJECT.
struct ServerDestroyObjectInfo
{
    WorldObjectID ObjectID;
    // DestroyType (SpaceObjInfo.h); sent as a byte in multiplayer.
    unsigned int DestroyType;
};

// REPAIROBJECT. In multiplayer the packet carries EquipID as a dword.
struct ServerRepairObjectInfo
{
    WorldObjectID ObjectID;
    unsigned short EquipID;
    unsigned int Points;
};

// CFGINTERFACENOTIFICATION. In multiplayer the receiver makes Enable 0 or 1. The client ignores
// the notification.
struct PayloadServerCfgInterfaceNotification
{
    unsigned int NotifType;
    unsigned int Param;
    unsigned char Enable;
};

// SET_CAMERA.
struct PayloadServerSetCamera
{
    Vector Position;
    Quaternion Orient;
    float Fov;
    float Aspect;
};

// ADJUSTATTITUDE.
struct PayloadServerAdjustAttitude
{
    unsigned int VibeHandle;
    float Attitude;
};
static_assert(sizeof(PayloadServerAdjustAttitude) == 0x08, "ADJUSTATTITUDE payload 0x08");

// PLAYERLIST: the Kind of the packet, one per IClient::SendServerPlayerList* method.
const unsigned int PLAYER_LIST_KIND_CLEAR = 0;
const unsigned int PLAYER_LIST_KIND_ENTRY = 1;   // SendServerPlayerListAdd
const unsigned int PLAYER_LIST_KIND_DROP  = 2;   // SendServerPlayerListRemove
const unsigned int PLAYER_LIST_KIND_NONE  = 3;   // not set yet; receivers ignore it

// LOADHINT: the receivers build a hint only for this kind.
enum LoadHintKind : unsigned int
{
    LOAD_HINT_KIND_COSTUME = 1,
};

// EXPLODEASTEROIDMINE. Offset is the offset of the explosion from the mine.
struct MineExplosion
{
    WorldObjectID MineID;
    Vector Offset;
};
