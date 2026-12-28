// The payload records of channel 2 (FLPACKET_SERVER_*, server -> client): what the packet
// classes of PacketClassesInternal.h carry. A packet that carries its argument record itself has
// no record here (see IClientArgs.h and CreateInfo.h).
//
// Retail: rpclocal.dll.

#pragma once

#include "ContainersInternal.h"
#include "Server/CharacterSet.h"
#include "Server/IServerTypes.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Common/DamageList.h"
#include "Common/Costume.h"

#include <list>
#include <string>
#include <vector>

// Two ids; the arguments of the IClient method of the packet, in their order.
struct PayloadServerDwordPair
{
    unsigned int First;
    unsigned int Second;
};

struct PayloadServerRequestCreateShipResp
{
    unsigned char Success;
    WorldObjectID ShipID;
};

struct PayloadServerSetAddItem
{
    // The result of EquipDescList::AddEquipmentItem: 1 when added to an existing item, 0 for a
    // new one.
    int AddResult;
    RPCEquipWireRecord Item;
};

struct PayloadServerSetRemoveItem
{
    int RemoveResult;    // -1, 0 or 1
    unsigned short ItemID;
    int Count;
};

struct PayloadServerRequestReturned
{
    WorldObjectID ShipID;
    unsigned char RequestType;
    signed char Response;
    signed char Extra;
};

struct PayloadServerMarkObj
{
    WorldObjectID ObjectID;
    MarkObjMode MarkType;
};

struct PayloadServerSetGuidedTarget
{
    WorldObjectID GuidedID;
    WorldObjectID TargetID;
    unsigned short TargetSubObjID;
};

struct PayloadServerFormationUpdate
{
    WorldObjectID LeaderID;
    Vector Offset;
};

struct PayloadServerSetMusic
{
    unsigned int SpaceMusic;
    unsigned int DangerMusic;
    unsigned int BattleMusic;
    unsigned int OverrideMusic;
    bool PlayOnce;
    float Fade;
};

// PLAYERLIST. Kind says which of the three messages it is; only PLAYER_LIST_KIND_ENTRY has a
// name.
struct PayloadServerPlayerList
{
    unsigned int Kind;          // PLAYER_LIST_KIND_*
    std::wstring Name;
    GameClientID PlayerID;
    bool AlreadyPresent;
};

// MISCOBJUPDATE. Flags says which fields are set (MISC_OBJ_UPDATE_FLAG_*); the client gets one
// call per flag, except that it does not test the flag of ObjectID. GroupID belongs to the player
// when the flag of PlayerID is set, otherwise to the object.
struct PayloadServerMiscObjUpdate
{
    unsigned short Flags;
    GameClientID PlayerID;
    WorldObjectID ObjectID;
    unsigned short Rank;
    StarSystemID SystemID;
    PlayerGroupID GroupID;
    ContentControllerID MissionID;
    GameClientID MissionSetBy;
    std::wstring Text;
    ReputationGroupID Affiliation = NO_AFFILIATION;
    std::vector<WorldObjectID> IDs;
};

struct PayloadServerDamageObject
{
    WorldObjectID ObjectID;
    DamageList Damage;
};

// CREATELOOT.
struct PayloadServerCreateLoot
{
    WorldObjectID OwnerID;
    LootCreateKind Kind;
    std::vector<ServerLootDesc> Items;
};

// SETREPUTATION. NameA and NameB are flat FmtStrs (RPCFlattenFmtStr). Attitude and Affiliation are
// sent in both modes, although a sender may have set only one of them. Rank is not sent.
struct PayloadServerSetReputation
{
    std::vector<unsigned char> NameA;
    std::vector<unsigned char> NameB;
    std::wstring DisplayName;
    int VibeHandle;
    float Attitude;
    ReputationGroupID Affiliation;   // 0xffffffff when not set
    std::vector< ::Reputation::Relation> Relations;
};

struct PayloadServerSetGroupFeelings
{
    std::string Name;
    std::vector< ::Reputation::Relation> Relations;
};

// The texts of the following three packets are flat FmtStrs (RPCFlattenFmtStr).

struct PayloadServerReplaceMissionObjective
{
    ContentControllerID MissionID;
    unsigned char ObjectiveIndex;
    std::vector<unsigned char> Text;
};

struct PayloadServerSetMissionMessage
{
    std::vector<unsigned char> Text;
    unsigned int Type;
};

struct RPCMissionObjectiveRecord
{
    unsigned char State;
    std::vector<unsigned char> Text;
};

struct PayloadServerSetMissionObjectives
{
    ContentControllerID MissionID;
    unsigned char MissionType;
    std::vector<unsigned char> Title;
    std::vector<unsigned char> Description;
    std::vector<RPCMissionObjectiveRecord> Objectives;
};

// LOADHINT: a serialized CBaseHint.
struct PayloadServerLoadHint
{
    std::vector<unsigned char> Data;
    unsigned int Kind;              // LOAD_HINT_KIND_COSTUME or another kind, for which the client gets
                                    // null
};

// OBJECTCARGOUPDATE. The hardpoint and the mounted state are not sent.
struct PayloadServerObjectCargoUpdate
{
    WorldObjectID ObjectID;
    GameArchetypeID ArchID;
    unsigned short EquipID;
    unsigned short Count;           // the low word of the count
    float Health;
    bool Mission;
};

// SENDCOMM.
struct PayloadServerSendComm
{
    WorldObjectID SenderID;
    WorldObjectID ReceiverID;
    VoiceProfileID VoiceID;
    Costume CommCostume;
    unsigned int CaptionIDs;
    std::vector<VoiceLineID> TextIDs;
    unsigned char TextCount;      // The low byte of the count. The receiver takes it as signed.
    unsigned int PermutationIDs;
    float Duration;
};

struct PayloadServerRemoteObjectCargoUpdate
{
    RPCEquipWireList Equipment;     // without the equipped items
    // Server.dll always sends 1 and freelancer.exe does not read it.
    unsigned char Flag = 0;
    WorldObjectID ObjectID = NO_OBJECT_ID;  // the ship
};

// CREATESOLAR. The names, Affiliation and Attitude are set only in multiplayer; the receiver then
// gives them to the reputation of the VibeHandle.
struct PayloadServerCreateSolar
{
    RPCCreateObjectWire Header;
    unsigned char Destructible;
    unsigned char MarkedBy;
    std::vector<unsigned char> NameA;     // a flat FmtStr, like NameB
    std::vector<unsigned char> NameB;
    ReputationGroupID Affiliation;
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
    GameClientID OwnerPlayer;
    unsigned short GroupNameID;
    unsigned char ReputationRank;
    unsigned short GroupID;
    std::vector<unsigned char> NameA;     // a flat FmtStr, like NameB
    std::vector<unsigned char> NameB;
    std::wstring DisplayName;
    ReputationGroupID Affiliation;
    float Attitude;
    unsigned char MarkedBy;
};

struct PayloadServerCharacterInfo
{
    unsigned int SaveFailureCount;
    std::vector<CharacterSet::CharacterInfo> Records;
};
