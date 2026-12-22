// The server packet classes with the ids 0x40..0x5b.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// 0x40. Value starts uninitialised.
using CServerSetMissionFailuresPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONFAILURES, unsigned int, false>;
// 0x43. Value starts uninitialised.
using CServerSetStoryCuePacket = CScalarPacket<FLPACKET_SERVER_SET_STORY_CUE, unsigned int, false>;
// 0x56.
using CServerSendNNMessagePacket = CScalarPacket<FLPACKET_SERVER_SENDNNMESSAGE, unsigned int, true>;
// 0x59. Value starts uninitialised.
using CServerPlaySoundEffectPacket = CScalarPacket<FLPACKET_SERVER_PLAY_SOUND_EFFECT, unsigned int, false>;
// 0x5a. Value starts uninitialised.
using CServerGFMissionVendorWhyEmptyPacket = CScalarPacket<FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, unsigned char, false>;
// 0x5b. Value starts uninitialised.
using CServerMissionSaveAPacket = CScalarPacket<FLPACKET_SERVER_MISSIONSAVEA, unsigned int, false>;
// 0x49.
using CSetHullStatusPacket = CScalarPacket<FLPACKET_SERVER_SETHULLSTATUS, float>;
// 0x4c.
using CServerRevertCameraPacket = CEmptyPacket<FLPACKET_SERVER_REVERT_CAMERA>;
// 0x58.
using CServerCancelMusicPacket = CEmptyPacket<FLPACKET_SERVER_CANCEL_MUSIC>;

// 0x41. The fields are those of ServerBurnFuseInfo. Wire: three dwords, word, two floats, byte.
class CServerBurnFusePacket : public CDAPacket
{
public:
    CServerBurnFusePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int SourceID;
    unsigned int ObjectID;
    unsigned int FuseID;
    unsigned short SubObjID;
    float AtT;
    float Lifetime;
    unsigned char Lit;
};

// 0x44. The fields start uninitialised. Wire: dword, three bytes.
class CServerRequestReturnedPacket : public CDAPacket
{
public:
    CServerRequestReturnedPacket() : CDAPacket(FLPACKET_SERVER_REQUEST_RETURNED) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;        // id of the ship that made the request
    unsigned char RequestType;    // the receiver zero-extends it
    unsigned char Response;       // the receiver sign-extends it
    unsigned char DockPort;     // the receiver sign-extends it
};

// 0x45. Type starts uninitialised. Wire: Type, TextSize, TextSize bytes of a flattened FmtStr.
class CServerSetMissionMessagePacket : public CDAPacket
{
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE), TextSize(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int TextSize;
    std::unique_ptr<unsigned char[]> TextData;
    unsigned int Type;            // MissionMessageType
};

// 0x46. The fields start uninitialised. Wire: dword, byte.
class CServerMarkObjPacket : public CDAPacket
{
public:
    CServerMarkObjPacket() : CDAPacket(FLPACKET_SERVER_MARKOBJ) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;
    unsigned char MarkType;       // low byte of a MarkObjMode
};

// 0x47. The fields start uninitialised. Wire: NotifType, byte Enable, Param. The receiver makes
// Enable 0 or 1.
class CServerCfgInterfaceNotificationPacket : public CDAPacket
{
public:
    CServerCfgInterfaceNotificationPacket() : CDAPacket(FLPACKET_SERVER_CFGINTERFACENOTIFICATION) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int NotifType;
    unsigned int Param;
    unsigned char Enable;
};

// 0x4a. Wire: dword, dword, word.
class CServerSetGuidedTargetPacket : public CDAPacket
{
public:
    CServerSetGuidedTargetPacket()
        : CDAPacket(FLPACKET_SERVER_SETGUIDEDTARGET), GuidedID(0), TargetID(0), TargetSubObjID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int GuidedID;
    unsigned int TargetID;
    unsigned short TargetSubObjID;
};

// 0x4b. Fov and Aspect start uninitialised. Wire: Position, Orientation, two floats.
class CServerSetCameraPacket : public CDAPacket
{
public:
    CServerSetCameraPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    Vector Position;
    Quaternion Orientation;
    float Fov;
    float Aspect;
};

// 0x51. Wire: dword, word, word.
class CServerUseItemPacket : public CDAPacket
{
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM), ObjectID(0), EquipID(0), Count(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;
    unsigned short EquipID;
    unsigned short Count;
};

// 0x53. Wire: dword, Offset.
class CServerFormationUpdatePacket : public CDAPacket
{
public:
    CServerFormationUpdatePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int LeaderID;
    Vector Offset;
};

// 0x55: one EquipDesc. Wire: dword, dword, word, word, float, byte.
class CServerObjectCargoUpdatePacket : public CDAPacket
{
public:
    CServerObjectCargoUpdatePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjectID;
    unsigned int ArchID;
    unsigned short EquipID;
    unsigned short Count;         // low word of EquipDesc::Count
    float Status;                 // EquipDesc::Health
    unsigned char Mission;
};

// 0x57. The fields start uninitialised. Wire: four dwords, byte, float.
class CServerSetMusicPacket : public CDAPacket
{
public:
    CServerSetMusicPacket() : CDAPacket(FLPACKET_SERVER_SET_MUSIC) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The fields of pub::Audio::Tryptich; NoLoop is its PlayOnce.
    unsigned int SpaceMusic;
    unsigned int DangerMusic;
    unsigned int BattleMusic;
    unsigned int OverrideMusic;
    unsigned char NoLoop;
    float Fade;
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
        : CDAPacket(FLPACKET_SERVER_PLAYERLIST), Kind(PLAYER_LIST_KIND_NONE), PlayerID(0), AlreadyPresent(0) {}
    void SetEntry(const wchar_t* name, unsigned int playerID);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // PLAYER_LIST_KIND_* (IClientArgs.h).
    unsigned int Kind;
    std::vector<wchar_t> Name;    // with its terminator; empty without a name
    unsigned int PlayerID;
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

// 0x4f. SenderID, ReceiverID, VoiceID, CaptionIDs, PermutationIDs and Duration start
// uninitialised.
// Wire: three dwords, byte ReceiverIsOwnShip; when that is not 0 the head and body ids, the
// accessory count as a byte and that many ids; then CaptionIDs, the signed byte count of TextIDs
// and that many dwords, the low word of PermutationIDs, and Duration as one byte.
class CServerSendCommPacket : public CDAPacket
{
public:
    CServerSendCommPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int VoiceID;
    Costume Body;
    unsigned int CaptionIDs;
    std::vector<unsigned int> TextIDs;
    unsigned int PermutationIDs;      // only the low word is sent
    float Duration;             // sent as one byte
    // Decides whether the costume is sent. The remote receiver passes false to the game.
    unsigned char ReceiverIsOwnShip;
};

// 0x54. Each sender sets one or two bits of Flags. Wire: Flags, then per set bit in this order:
// 0x08 ObjectID, 0x04 PlayerID, 0x01 GroupID, 0x02 MissionID and MissionSetBy, 0x10 Text (u16
// length, then the characters), 0x20 Affiliation, 0x40 the word Rank, 0x80 SystemID, 0x100 the
// byte IDCount, then every element of IDs.
class CServerMiscObjUpdatePacket : public CDAPacket
{
public:
    CServerMiscObjUpdatePacket();
    void SetObjectID(unsigned int value);
    void SetPlayerID(unsigned int value);
    void SetAffiliation(unsigned int value);
    void SetGroupID(unsigned int value);
    void SetMission(unsigned int missionID, unsigned int missionSetBy);
    void SetText(const std::wstring& source);
    void SetSystemID(unsigned int value);
    void SetRank(unsigned short value);
    void AddID(unsigned int id);
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned short Flags;         // MiscObjUpdateFlag
    unsigned int PlayerID;
    unsigned int ObjectID;
    unsigned short Rank;
    unsigned int SystemID;
    unsigned int GroupID;
    unsigned int MissionID;
    unsigned int MissionSetBy;
    std::wstring Text;            // the message of the day
    unsigned int Field_0x50;      // not used
    unsigned int Affiliation;
    std::vector<unsigned int> IDs; // the members of a formation
    unsigned char IDCount;        // low byte of the number of IDs
};

// 0x42. Affiliation and Attitude start uninitialised. Wire: the create-object block, the bytes
// Destructible and MarkedBy, and only in multiplayer Affiliation, Attitude as one byte (times
// 127) and the two flattened FmtStr names with their sizes.
class CServerCreateSolarPacket : public CDAPacket
{
public:
    CServerCreateSolarPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    RPCServerCreateObjectFields Object;
    unsigned char Destructible;
    unsigned char MarkedBy;
    unsigned int NameASize;       // flattened FmtStr, the first name of Reputation::Vibe::GetName
    std::unique_ptr<unsigned char[]> NameA;
    unsigned int NameBSize;       // flattened FmtStr, the second name
    std::unique_ptr<unsigned char[]> NameB;
    unsigned int Affiliation;     // Reputation::Vibe::GetAffiliation
    float Attitude;               // Reputation::Vibe::AttitudeTowards
};
