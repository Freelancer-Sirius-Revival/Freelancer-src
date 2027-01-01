// The server packet classes with the ids 0x40..0x5b.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// 0x40.
using CServerSetMissionFailuresPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONFAILURES, unsigned int>;
// 0x43.
using CServerSetStoryCuePacket = CScalarPacket<FLPACKET_SERVER_SET_STORY_CUE, unsigned int>;
// 0x56.
using CServerSendNNMessagePacket = CScalarPacket<FLPACKET_SERVER_SENDNNMESSAGE, VoiceLineID>;
// 0x59.
using CServerPlaySoundEffectPacket = CScalarPacket<FLPACKET_SERVER_PLAY_SOUND_EFFECT, unsigned int>;
// 0x5a.
using CServerGFMissionVendorWhyEmptyPacket = CScalarPacket<FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, unsigned char>;
// 0x5b.
using CServerMissionSaveAPacket = CScalarPacket<FLPACKET_SERVER_MISSIONSAVEA, unsigned int>;
// 0x49.
using CSetHullStatusPacket = CScalarPacket<FLPACKET_SERVER_SETHULLSTATUS, float>;
// 0x4c.
using CServerRevertCameraPacket = CEmptyPacket<FLPACKET_SERVER_REVERT_CAMERA>;
// 0x58.
using CServerCancelMusicPacket = CEmptyPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

// 0x41. The fields are those of ServerBurnFuseInfo.
class CServerBurnFusePacket : public CFieldPacket<CServerBurnFusePacket, FLPACKET_SERVER_BURNFUSE>
{
public:
    auto Fields() { return std::tie(SourceID, ObjectID, FuseID, SubObjID, AtT, Lifetime, Lit); }
    WorldObjectID SourceID = NO_OBJECT_ID;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned int FuseID = 0;
    unsigned short SubObjID = SUBOBJ_ID_NONE;
    float AtT = 0.0f;
    float Lifetime = -1.0f;
    unsigned char Lit = 0;
};

// 0x44.
class CServerRequestReturnedPacket : public CFieldPacket<CServerRequestReturnedPacket, FLPACKET_SERVER_REQUEST_RETURNED>
{
public:
    auto Fields() { return std::tie(ObjectID, RequestType, Response, DockPort); }
    WorldObjectID ObjectID = NO_OBJECT_ID; // the ship that made the request
    unsigned char RequestType = 0;         // the receiver zero-extends it
    unsigned char Response = 0;            // the receiver sign-extends it
    unsigned char DockPort = 0;            // the receiver sign-extends it
};

// 0x45. Wire: Type, Text.
class CServerSetMissionMessagePacket : public CDAPacket
{
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    RPCFlatText Text;
    unsigned int Type = 0; // MissionMessageType
};

// 0x46.
class CServerMarkObjPacket : public CFieldPacket<CServerMarkObjPacket, FLPACKET_SERVER_MARKOBJ>
{
public:
    auto Fields() { return std::tie(ObjectID, MarkType); }
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned char MarkType = 0; // low byte of a MarkObjMode
};

// 0x47. The receiver makes Enable 0 or 1.
class CServerCfgInterfaceNotificationPacket : public CFieldPacket<CServerCfgInterfaceNotificationPacket, FLPACKET_SERVER_CFGINTERFACENOTIFICATION>
{
public:
    auto Fields() { return std::tie(NotifType, Enable, Param); }
    unsigned int NotifType = 0;
    unsigned int Param = 0;
    unsigned char Enable = 0;
};

// 0x4a.
class CServerSetGuidedTargetPacket : public CFieldPacket<CServerSetGuidedTargetPacket, FLPACKET_SERVER_SETGUIDEDTARGET>
{
public:
    auto Fields() { return std::tie(GuidedID, TargetID, TargetSubObjID); }
    WorldObjectID GuidedID = NO_OBJECT_ID;
    WorldObjectID TargetID = NO_OBJECT_ID;
    unsigned short TargetSubObjID = 0;
};

// 0x4b.
class CServerSetCameraPacket : public CFieldPacket<CServerSetCameraPacket, FLPACKET_SERVER_SET_CAMERA>
{
public:
    auto Fields() { return std::tie(Position, Orientation, Fov, Aspect); }
    Vector Position = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
    float Fov = 0.0f;
    float Aspect = 0.0f;
};

// 0x51.
class CServerUseItemPacket : public CFieldPacket<CServerUseItemPacket, FLPACKET_SERVER_USE_ITEM>
{
public:
    auto Fields() { return std::tie(ObjectID, EquipID, Count); }
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned short EquipID = 0;
    unsigned short Count = 0;
};

// 0x53.
class CServerFormationUpdatePacket : public CFieldPacket<CServerFormationUpdatePacket, FLPACKET_SERVER_FORMATION_UPDATE>
{
public:
    auto Fields() { return std::tie(LeaderID, Offset); }
    WorldObjectID LeaderID = NO_OBJECT_ID;
    Vector Offset = {0.0f, 0.0f, 0.0f};
};

// 0x55: one EquipDesc.
class CServerObjectCargoUpdatePacket : public CFieldPacket<CServerObjectCargoUpdatePacket, FLPACKET_SERVER_OBJECTCARGOUPDATE>
{
public:
    auto Fields() { return std::tie(ObjectID, ArchID, EquipID, Count, Health, Mission); }
    WorldObjectID ObjectID = NO_OBJECT_ID;
    GameArchetypeID ArchID = NO_ARCHETYPE_ID;
    unsigned short EquipID = 0;
    unsigned short Count = 1; // low word of EquipDesc::Count
    float Health = 1.0f;
    unsigned char Mission = 0;
};

// 0x57.
class CServerSetMusicPacket : public CFieldPacket<CServerSetMusicPacket, FLPACKET_SERVER_SET_MUSIC>
{
public:
    auto Fields() { return std::tie(SpaceMusic, DangerMusic, BattleMusic, OverrideMusic, NoLoop, Fade); }
    // The fields of pub::Audio::Tryptich; NoLoop is its PlayOnce.
    unsigned int SpaceMusic = 0;
    unsigned int DangerMusic = 0;
    unsigned int BattleMusic = 0;
    unsigned int OverrideMusic = 0;
    unsigned char NoLoop = 0;
    float Fade = 0.0f;
};

// 0x4d: one serialized CBaseHint. Wire: Size, Kind, Size bytes.
class CServerLoadHintPacket : public CDAPacket
{
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT), Size(0), Kind(0) {}
    void SetData(const unsigned char* data, unsigned int size);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    std::unique_ptr<unsigned char[]> Data;
    unsigned int Size;
    unsigned int Kind;            // LoadHintKind
};

// 0x4e. Wire: the whole PayloadServerSetDirective. The contents of its padding bytes are
// undefined.
class CServerSetDirectivePacket : public CDAPacket
{
public:
    CServerSetDirectivePacket();
    void SetDirective(const PayloadServerSetDirective& source);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    PayloadServerSetDirective Directive;
};

// 0x52. The receiver ignores PLAYER_LIST_KIND_NONE. Wire: Kind, PlayerID, byte AlreadyPresent, a
// byte count of characters (with the terminator, 0 for no name), then the characters.
class CServerPlayerListPacket : public CDAPacket
{
public:
    CServerPlayerListPacket()
        : CDAPacket(FLPACKET_SERVER_PLAYERLIST), Kind(PLAYER_LIST_KIND_NONE), PlayerID(NO_CLIENT_ID), AlreadyPresent(0) {}
    void SetEntry(const wchar_t* name, GameClientID playerID);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // PLAYER_LIST_KIND_* (IClientArgs.h).
    unsigned int Kind;
    std::vector<wchar_t> Name;    // with its terminator; empty without a name
    GameClientID PlayerID;
    // 1 when the server lists a present player to a newcomer, 0 when it announces the newcomer.
    unsigned char AlreadyPresent;
};

// 0x48. Wire: u16 count, then per group u16 ID and float Health.
class CServerSetCollisionGroupsPacket : public CDAPacket
{
public:
    CServerSetCollisionGroupsPacket() : CDAPacket(FLPACKET_SERVER_SETCOLLISIONGROUPS) {}
    void SetGroups(const std::list<CollisionGroupDesc>& source);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    std::list<CollisionGroupDesc> Groups;
};

// The number of text ids in the game's comm record.
constexpr int RPC_COMM_TEXT_ID_SLOTS = 16;

// 0x4f. Wire: three dwords, byte ReceiverIsOwnShip; when that is not 0 the head and body ids, the
// accessory count as a byte and that many ids; then CaptionIDs, the signed byte count of TextIDs
// and that many dwords, the low word of PermutationIDs, and Duration as one byte.
class CServerSendCommPacket : public CDAPacket
{
public:
    CServerSendCommPacket() : CDAPacket(FLPACKET_SERVER_SENDCOMM) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    WorldObjectID SenderID = NO_OBJECT_ID;
    WorldObjectID ReceiverID = NO_OBJECT_ID;
    VoiceProfileID VoiceID = NO_VOICE_ID;
    Costume Body = {};
    unsigned int CaptionIDs = 0;
    std::vector<VoiceLineID> TextIDs;
    unsigned int PermutationIDs = 0; // only the low word is sent
    float Duration = 0.0f; // sent as one byte
    // Decides whether the costume is sent. The remote receiver passes false to the game.
    unsigned char ReceiverIsOwnShip = 1;
};

// 0x54. Each sender sets one or two bits of Flags. Wire: Flags, then per set bit in this order:
// 0x08 ObjectID, 0x04 PlayerID, 0x01 GroupID, 0x02 MissionID and MissionSetBy, 0x10 Text (u16
// length, then the characters), 0x20 Affiliation, 0x40 the word Rank, 0x80 TerritoryStrid, 0x100 the
// byte IDCount, then every element of IDs.
class CServerMiscObjUpdatePacket : public CDAPacket
{
public:
    CServerMiscObjUpdatePacket() : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE) {}
    void SetObjectID(WorldObjectID value);
    void SetPlayerID(GameClientID value);
    void SetAffiliation(ReputationGroupID value);
    void SetGroupID(PlayerGroupID value);
    void SetMission(ContentControllerID missionID, GameClientID missionSetBy);
    void SetText(const std::wstring& source);
    void SetTerritoryStrid(int value);
    void SetRank(unsigned short value);
    void AddID(WorldObjectID id);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned short Flags = 0; // MiscObjUpdateFlag
    GameClientID PlayerID = NO_CLIENT_ID;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned short Rank = 0;
    int TerritoryStrid = 0;  // the original has the system id here
    PlayerGroupID GroupID = NO_PLAYER_GROUP_ID;
    ContentControllerID MissionID = NO_CONTROLLER_ID;
    GameClientID MissionSetBy = NO_CLIENT_ID;
    std::wstring Text;            // the message of the day
    ReputationGroupID Affiliation = NO_AFFILIATION;
    std::vector<WorldObjectID> IDs;  // the members of a formation
    unsigned char IDCount = 0; // low byte of the number of IDs
};

// 0x42. Wire: the create-object block, the bytes Destructible and MarkedBy, and only in multiplayer
// Affiliation, Attitude as one byte (times 127) and the two flattened FmtStr names with their sizes.
class CServerCreateSolarPacket : public CDAPacket
{
public:
    CServerCreateSolarPacket() : CDAPacket(FLPACKET_SERVER_CREATESOLAR) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    RPCServerCreateObjectFields Object;
    unsigned char Destructible = 0;
    unsigned char MarkedBy = 0;
    RPCFlatText NameA;            // the two names of Reputation::Vibe::GetName
    RPCFlatText NameB;
    ReputationGroupID Affiliation = NO_AFFILIATION; // Reputation::Vibe::GetAffiliation
    float Attitude = 0.0f; // Reputation::Vibe::AttitudeTowards
};
