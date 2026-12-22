// The payload records of channel 2 (FLPACKET_SERVER_*, server -> client): what the packet
// classes of PacketClassesInternal.h carry. A packet that carries its argument record itself has
// no record here (see IClientArgs.h and CreateInfo.h).
//
// Retail: rpclocal.dll.

#pragma once

#include "ContainersInternal.h"
#include "Server/IServerTypes.h"
#include "RPC/IClientArgs.h"
#include "Common/DamageList.h"
#include "Common/Costume.h"

#include <list>
#include <string>
#include <vector>

struct PayloadServerDword
{
    unsigned int Value;
};

struct PayloadServerByte
{
    unsigned char Value;
};

// Two ids; the arguments of the IClient method of the packet, in their order.
struct PayloadServerDwordPair
{
    unsigned int First;
    unsigned int Second;
};

struct PayloadServerBlob
{
    unsigned int Size;
    void* Buffer;        // owned by the packet
};

// GFUPDATEAMBIENTSCRIPT, which has the two fields the other way round.
struct PayloadServerBlobReversed
{
    void* Buffer;        // owned by the packet
    unsigned int Size;
};

struct PayloadServerSetHullStatus
{
    float HullStatus;
};

struct PayloadServerDestroyObject
{
    unsigned int ObjectID;
    unsigned char DestroyType;   // DestroyType (SpaceObjInfo.h)
};

struct PayloadServerRequestCreateShipResp
{
    unsigned char Success;
    unsigned int ShipID;
};

struct PayloadServerSetAddItem
{
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;     // with the terminator; 0 for internal equipment
    // The result of EquipDescList::AddEquipmentItem: 1 when added to an existing item, 0 for a
    // new one.
    unsigned int AddResult;
    unsigned int ID;
    float Health;
    unsigned char Equipped;
    unsigned char Mission;
    char* Hardpoint;                // owned by the packet; null for internal equipment
};

struct PayloadServerSetRemoveItem
{
    unsigned int ItemID;
    unsigned int Count;
    unsigned int RemoveResult;    // -1, 0 or 1
};

struct PayloadServerSetMissionObjectiveState
{
    unsigned int MissionID;
    unsigned int ObjectiveIndex;
    unsigned short State;
};

struct PayloadServerRepairObject
{
    unsigned int ObjectID;
    unsigned int EquipID;
    unsigned int Points;
};

struct PayloadServerRequestReturned
{
    unsigned int ShipID;
    unsigned char RequestType;
    signed char Response;
    signed char Extra;
};

struct PayloadServerMarkObj
{
    unsigned int ObjectID;
    unsigned char MarkType;         // MarkObjMode
};

struct PayloadServerSetGuidedTarget
{
    unsigned int GuidedID;
    unsigned int TargetID;
    unsigned short TargetSubObjID;
};

struct PayloadServerConnectResponse
{
    unsigned int ClientID;    // always LOCAL_CLIENT_ID
};

struct PayloadServerFormationUpdate
{
    unsigned int LeaderID;
    Vector Offset;
};

struct PayloadServerSetMusic
{
    unsigned int SpaceMusic;
    unsigned int DangerMusic;
    unsigned int BattleMusic;
    unsigned int OverrideMusic;
    unsigned char NoLoop;
    float Fade;
};

// PLAYERLIST. Kind says which of the three messages it is; only PLAYER_LIST_KIND_ENTRY has a
// name.
struct PayloadServerPlayerList
{
    unsigned int Kind;          // PLAYER_LIST_KIND_*
    wchar_t* Name;              // made with _wcsdup, freed by the packet
    unsigned int PlayerID;
    unsigned char AlreadyPresent;
};

// MISCOBJUPDATE. Flags says which fields are set (MISC_OBJ_UPDATE_FLAG_*); the client gets one
// call per flag, except that it does not test the flag of ObjectID. GroupID belongs to the player
// when the flag of PlayerID is set, otherwise to the object.
struct PayloadServerMiscObjUpdate
{
    unsigned short Flags;
    unsigned int PlayerID;
    unsigned int ObjectID;
    unsigned short Rank;
    unsigned int SystemID;
    unsigned int GroupID;
    unsigned int MissionID;
    unsigned int MissionSetBy;
    std::wstring Text;
    unsigned int Affiliation;          // -1 when not set
    std::vector<unsigned int> IDs;
    // The low byte of the number of ids.
    unsigned char IDCount;

    void SetText(const std::wstring& source);

    void AddID(unsigned int value);
};

struct PayloadServerDamageObject
{
    unsigned int ObjectID;
    DamageList Damage;
};

// CREATELOOT. The receiver exchanges X and Y of the orientation, as in Freelancer 1.1.

struct RPCLootWireRecord
{
    unsigned int LootID;
    unsigned int ContentsNickname;
    float ContentsHitPts;
    unsigned short Units;
    unsigned int ContainerNickname;
    float HitPts;
    unsigned int NameOverride;
    Vector Position;
    Vector Velocity;
    Quaternion Orientation;          // the receiver exchanges X and Y
    unsigned char MarkedBy;
    unsigned char Temporary;
};

struct PayloadServerCreateLoot
{
    unsigned int OwnerID;
    unsigned char Kind;       // the low byte of the argument's Kind
    std::vector<RPCLootWireRecord> Items;
};

// The values differ from those of RequestSpaceScriptCameraMode.
enum SpaceScriptCameraWire : unsigned char
{
    SPACE_SCRIPT_CAMERA_WIRE_IDENTITY = 0,
    SPACE_SCRIPT_CAMERA_WIRE_KEEP_TRANSFORM = 1,
};

struct PayloadServerRequestSpaceScript
{
    unsigned int ObjectID;
    unsigned int NameSize;          // with the terminator
    Vector Position;
    unsigned char CameraModeWire;       // SpaceScriptCameraWire
    char* Name;                     // owned by the packet
};

// SETREPUTATION. Attitude and Affiliation are sent in both modes, although a sender may have set
// only one of them.
struct PayloadServerSetReputation
{
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    float Attitude;
    // The masks of the flags; the constructor sets them and nothing changes them.
    unsigned int MaskAffiliation;
    unsigned int MaskNames;
    unsigned int MaskDisplayName;
    unsigned int MaskRelationsByte;
    unsigned int MaskRelationsWord;
    std::vector< ::Reputation::Relation> Relations;
    // Not used in single player.
    unsigned char Flags;
    unsigned int VibeHandle;
    unsigned int Affiliation;        // 0xffffffff when not set
    unsigned int DisplayNameLength; // in characters, with the terminator
    wchar_t* DisplayName;           // owned by the packet
};

struct PayloadServerSetGroupFeelings
{
    char* Name;                     // owned by the packet
    unsigned int NameSize;          // with the terminator
    std::vector< ::Reputation::Relation> Relations;
};

struct PayloadServerReplaceMissionObjective
{
    unsigned int MissionID;
    unsigned int ObjectiveIndex;
    unsigned int TextSize;
    void* TextBuffer;
};

struct PayloadServerSetMissionMessage
{
    unsigned int TextSize;
    void* TextBuffer;
    unsigned int Type;
};

struct RPCMissionObjectiveRecord
{
    unsigned char State;
    unsigned int TextSize;
    void* TextBuffer;               // owned by the packet
};

struct PayloadServerSetMissionObjectives
{
    unsigned int MissionID;
    unsigned int MissionType;
    unsigned int TextASize;
    void* TextABuffer;
    unsigned int TextBSize;
    void* TextBBuffer;
    std::vector<RPCMissionObjectiveRecord> Objectives;
};

// LOADHINT: a serialized CBaseHint.
struct PayloadServerLoadHint
{
    void* Buffer;                   // owned by the packet
    unsigned int Size;
    unsigned int Kind;              // LOAD_HINT_KIND_COSTUME or another kind, for which the client gets
                                    // null
};

// OBJECTCARGOUPDATE. The hardpoint and the mounted state are not sent.
struct PayloadServerObjectCargoUpdate
{
    unsigned int ObjectID;
    unsigned int ArchID;
    unsigned short EquipID;
    unsigned short Count;           // the low word of the count
    float Status;
    unsigned char Mission;
};

// SENDCOMM.
struct PayloadServerSendComm
{
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int VoiceID;
    Costume CommCostume;             // at most eight accessories
    unsigned int CaptionIDs;
    unsigned int* TextIDs;           // owned by the packet
    unsigned char TextCount;      // The low byte of the count. The receiver takes it as signed.
    unsigned int PermutationIDs;
    float Duration;
    unsigned char ReceiverIsOwnShip;       // not passed on by the receiver
};

struct PayloadServerRemoteObjectCargoUpdate
{
    RPCEquipWireList Equipment;     // without the equipped items
    // Server.dll always sends 1 and freelancer.exe does not read it.
    unsigned char Flag = 0;
    unsigned int ObjectID = 0;      // the ship
};

// CREATESOLAR. The names, Affiliation and Attitude are set only in multiplayer; the receiver then
// gives them to the reputation of the VibeGroupID.
struct PayloadServerCreateSolar
{
    RPCCreateObjectWire Header;
    unsigned char Destructible;
    unsigned char MarkedBy;
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int Affiliation;
    float Attitude;
};

// CREATESHIP. The names, Affiliation and Attitude are set only in multiplayer. A ship with a
// display name has no NameA and NameB. GroupNameID and GroupID are cut to a word, ReputationRank
// to a byte.
struct PayloadServerCreateShip
{
    RPCCreateObjectWire Header;
    unsigned char UsingTradelane;
    Vector Velocity;
    Vector AngularVelocity;
    float Throttle;               // -1 to 1
    // 0 for a ship without a player.
    unsigned int OwnerPlayer;
    unsigned short GroupNameID;
    unsigned char ReputationRank;
    unsigned short GroupID;
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int DisplayNameLength;
    wchar_t* DisplayName;           // owned by the packet
    unsigned int Affiliation;
    float Attitude;
    unsigned char MarkedBy;
};

struct PayloadServerCharacterInfo
{
    unsigned int SaveFailureCount;
    std::list<RPCCharacterInfoWireRecord> Records;
};
