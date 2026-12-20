// The payload records of channel 2 (FLPACKET_SERVER_*, server -> client): what the packet
// classes of PacketClasses.h carry behind their CDAPacket base. The senders fill them through
// the Fill overloads of PayloadChannel2.h; the deliver functions of PayloadChannel2.cpp read them.
//
// Retail: rpclocal.dll.

#pragma once

#include "Containers.h"
#include "Server/IServerTypes.h"
#include "RPC/IClientArgs.h"
#include "Common/DamageList.h"     // DamageList, the DAMAGEOBJECT payload member
#include "Common/Costume.h"

#include <list>
#include <string>
#include <vector>

// ===========================================================================
// Channel-2 payload structures (server -> client).
//
// Sender and receiver as for channel 1. Two conventions differ from channel 1:
//   1. For one family of types the literal 1 that replaces the session id is passed by
//      reference, because the method takes uint const&; those senders also dereference
//      their own first argument. Each codec notes which convention its type uses.
//   2. Five types (0x02, 0x06, 0x0a, 0x21, 0x22) deliver out of file-static storage instead of a
//      stack struct (not re-entrant).
// ===========================================================================

// --- shared shapes -------------------------------------------------------

// One dword written by value.
struct PayloadServerDword
{
    unsigned int Field_0x00;
};

// One byte.
struct PayloadServerByte
{
    unsigned char Field_0x00;
};

// Two dwords by value.
struct PayloadServerDwordPair
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
};

// A sized blob the packet owns, written by the blob writer (block in Buffer, length in
// Size); the destructor frees it.
struct PayloadServerBlob
{
    unsigned int Size;
    void* Buffer;        // owned by the packet
};

// The same blob, fields reversed, written by a second blob writer. Only
// GFUPDATEAMBIENTSCRIPT uses it; its receiver reads the reversed order.
struct PayloadServerBlobReversed
{
    void* Buffer;        // owned by the packet
    unsigned int Size;
};

// --- per-type shapes -----------------------------------------------------

// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS: IClient::SendServerSetHullStatus's argument.
struct PayloadServerSetHullStatus
{
    float HullStatus;
};

// ch2 0x06 FLPACKET_SERVER_DESTROYOBJECT.
// The receiver delivers through file statics, writing the second field as a zero-extended
// dword. ServerDestroyObjectInfo is in IClientArgs.h.
struct PayloadServerDestroyObject
{
    unsigned int ObjectID;
    unsigned char DestroyType;   // 0 vanish, 1 destroyed, 2 tractored in
};

// ch2 0x07 FLPACKET_SERVER_LAUNCH. The payload is the argument record ServerLaunchInfo
// (IClientArgs.h, built by Server.dll's IServerImpl::PlayerLaunch).

// ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT. The receiver delivers through file statics. The
// payload is the argument struct, so PayloadServerActivateObject is declared in
// IClientArgs.h.

// Three dwords, the view of the shared three-dword codec.
struct PayloadServerThreeDwords
{
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

// ch2 0x0b FLPACKET_SERVER_LAND. Three dwords, order preserved: the payload is
// ServerLandInfo (IClientArgs.h) as it stands.

// ch2 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT. The payload is ServerSystemSwitchOutInfo
// (IClientArgs.h) as it stands.

// ch2 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP. The IClient method takes three arguments.
struct PayloadServerRequestCreateShipResp
{
    unsigned char Success;   // 2nd argument, truncated to a byte
    unsigned int ShipID;    // 3rd argument
};

// ch2 0x2c FLPACKET_SERVER_CREATEMINE and 0x2d FLPACKET_SERVER_CREATECOUNTER. The payload is
// the argument record ServerCreateProjectileInfo (CreateInfo.h).

// ch2 0x2e FLPACKET_SERVER_SETADDITEM.
// The sender fans an EquipDesc out into scalars and, unless IsInternal(), copies the
// hardpoint string into a block the packet owns. The receiver rebuilds the EquipDesc with
// the setters and interns the hardpoint with StringAlloc before SetHardpoint.
struct PayloadServerSetAddItem
{
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;     // strlen(EquipDesc.Hardpoint) + 1, or 0
    // The method's 2nd argument: Server's AddEquipmentItem result, 1 when the item was merged
    // into an existing stack, 0 when it was appended.
    unsigned int AddResult;
    unsigned int ID;                // the EquipDesc's id, zero-extended from a word
    float Health;
    unsigned char Equipped;
    unsigned char Mission;
    char* Hardpoint;                // owned by the packet, nullptr when internal
};

// ch2 0x2f FLPACKET_SERVER_SETREMOVEITEM. The IClient method takes four arguments.
// Wire order is not argument order: the 3rd argument (a word) first, then the 4th, then
// the 2nd.
struct PayloadServerSetRemoveItem
{
    unsigned int ItemID;    // 3rd argument, zero-extended from a word
    unsigned int Count;    // 4th argument
    unsigned int RemoveResult;    // 2nd argument
};

// ch2 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE. The payload is the argument record
// MineExplosion (IClientArgs.h, built by CSrvMedMine::Update).

// ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE.
// Width asymmetry: the sender widens the objective index (a byte) to a dword and carries the
// state as a word; the receiver writes back a byte and a zero-extended dword.
struct PayloadServerSetMissionObjectiveState
{
    unsigned int MissionID;
    unsigned int ObjectiveIndex;    // zero-extended from a byte
    unsigned short State;  // a word
};

// ServerMissionObjectiveStateInfo is in IClientArgs.h (built by Server.dll's
// pub::Player::SetMissionObjectiveState).

// ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED:
// PayloadServerItemTractored is in IClientArgs.h (built by CStarSystem::TractorLoot).

// ch2 0x3c FLPACKET_SERVER_REPAIROBJECT.
// The middle field travels as a zero-extended dword and comes back as a word.
struct PayloadServerRepairObject
{
    unsigned int ObjectID;
    unsigned int EquipID;    // zero-extended from a word
    unsigned int Points;
};

// ServerRepairObjectInfo (the argument struct, also read by freelancer.exe /
// RemoteClient.dll) is in IClientArgs.h.

// ch2 0x41 FLPACKET_SERVER_BURNFUSE. The payload is the argument record ServerBurnFuseInfo
// (IClientArgs.h).

// ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED. The IClient method takes five arguments.
// The receiver zero-extends the first byte and sign-extends the other two.
struct PayloadServerRequestReturned
{
    unsigned int ShipID;    // 2nd argument
    unsigned char RequestType;   // 3rd argument, delivered zero-extended
    signed char Response;     // 4th argument, delivered sign-extended
    signed char Extra;     // 5th argument, delivered sign-extended
};

// A dword and a byte, the view of the shared dword-and-byte codec.
struct PayloadServerDwordByte
{
    unsigned int Field_0x00;
    unsigned char Field_0x04;
};

// ch2 0x46 FLPACKET_SERVER_MARKOBJ. The receiver zero-extends the byte into
// IClient::SendServerMarkObj's markType.
struct PayloadServerMarkObj
{
    unsigned int ObjectID;          // 2nd argument
    unsigned char MarkType;         // 3rd argument, truncated to a byte
};

// ch2 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION. The payload is the argument struct;
// PayloadServerCfgInterfaceNotification is in IClientArgs.h.

// ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET. The IClient method takes four arguments.
struct PayloadServerSetGuidedTarget
{
    unsigned int GuidedID;    // 2nd argument
    unsigned int TargetID;    // 3rd argument
    unsigned short TargetSubObjID;  // 4th argument, truncated to a word
};

// ch2 0x4b FLPACKET_SERVER_SET_CAMERA. The payload is the argument struct built by
// pub::Player::SetCamera; PayloadServerSetCamera is in IClientArgs.h.

// ch2 0x51 FLPACKET_SERVER_USE_ITEM:
// PayloadServerUseItem is in IClientArgs.h (built by CStarSystem::UseItem).

// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE.
// Not sent by an IClient method: the client pump sends it on its first run with a literal 1
// in the only field. Its receiver is the one channel-2 case without a leading 1: it passes
// ClientID alone.
struct PayloadServerConnectResponse
{
    unsigned int ClientID;    // always the literal 1
};

// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED. The payload is the argument record
// ServerCharSelectVerifiedInfo (IClientArgs.h); its Field_0x04 is not copied and is delivered
// as zero.

// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN. The receiver delivers through a file static.
// The payload is the argument struct; PayloadServerSystemSwitchIn is in IClientArgs.h.

// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE. The payload is the
// argument struct; PayloadServerAdjustAttitude is in IClientArgs.h.

// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
// The receiver reads the three dwords back as floats -- a Vector rebuilt on its stack and
// passed by address.
struct PayloadServerFormationUpdate
{
    unsigned int LeaderID;    // 2nd argument, delivered by value
    Vector Offset;              // the 3rd argument's first three floats
};

// ch2 0x57 FLPACKET_SERVER_SET_MUSIC.
// The sender serializes six of its seven arguments (not the session id). The receiver
// zero-extends the byte and passes the float by value.
struct PayloadServerSetMusic
{
    unsigned int SpaceMusic;
    unsigned int DangerMusic;
    unsigned int BattleMusic;
    unsigned int OverrideMusic;
    unsigned char NoLoop;   // delivered zero-extended
    float Fade;
};

// ===========================================================================
// The two multi-method channel-2 opcodes: like ch1 PLAYER_TRADE, the IClient method is
// picked by a field of the payload, not by the routing header.
// ===========================================================================

// ch2 0x52 FLPACKET_SERVER_PLAYERLIST.
//
// Discriminator: Kind, compared against 0, 1 and 2 by the receiver. The constructor seeds
// 3, which falls to the default branch and delivers nothing -- "no message", not a fourth
// kind.
//
//   kind 0: SendServerPlayerListClear, no payload at all.
//   kind 1: SendServerPlayerListAdd, (1, name, playerID, bool).
//   kind 2: SendServerPlayerListRemove, (1, playerID).
//
// Name is a wide string the packet owns, set by a setter that frees the old string,
// _wcsdup's the new one and stores PlayerID. kind 2 passes a null string, kind 0 two nulls,
// so only kind 1 carries one.
struct PayloadServerPlayerList
{
    unsigned int Kind;          // 0, 1 or 2; the constructor's 3 means "nothing to send"
    wchar_t* Name;              // malloc'd copy, freed by the packet
    unsigned int PlayerID;
    unsigned char AlreadyPresent;   // delivered as bool: nonzero is true
};

// The kind values (PLAYER_LIST_KIND_*) are public, in IClientArgs.h, because
// RemoteClient / RemoteServer encode and decode the same discriminator.

// MISCOBJUPDATE's two containers are the standard ones:
//   * Text is a wide string (std::wstring): the encoder doubles the character count, and the
//     decoder allocates len*2+2 and measures with wcslen.
//   * IDs is a std::vector<unsigned int>; AddID is its push_back.
// Both are members of CServerMiscObjUpdatePacket (PacketClasses.h), built by its
// constructor.

// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE.
//
// Discriminator: the Flags bitmask. The receiver tests it seven times in a fixed order and
// may fire more than one method from one packet; each sender sets the bits its fields need
// through nine one-line setters (OR the bit, one store):
//
//   0x0001 GroupID                    0x0010 Text
//   0x0002 MissionID, MissionSetBy    0x0020 Affiliation
//   0x0004 PlayerID                   0x0040 Rank
//   0x0008 ObjectID                   0x0080 SystemID
//   0x0100 an IDs push_back
//
// Bit 0x0008 is never tested by the receiver. The method for bit 0x0001 depends on bit
// 0x0004:
//
//   0x0009 -> the object-group method (1, objectID, groupID)
//   0x0005 -> the player-group method (1, playerID, groupID)
//
// Sender -> mask:
//   SendServerMiscObjUpdateObjectGroup  0x0009
//   SendServerMiscObjUpdateMission      0x0002
//   SendServerMiscObjUpdateMotd         0x0010 (a wide string)
//   SendServerMiscObjUpdateAffiliation  0x0028
//   SendServerMiscObjUpdateRank         0x0044 (the word is zero-extended)
//   SendServerMiscObjUpdatePlayerGroup  0x0005
//   SendServerMiscObjUpdateSystem       0x0084
//   SendServerMiscObjUpdateFormation    0x0100 (const std::vector<uint>&)
struct PayloadServerMiscObjUpdate
{
    unsigned short Flags;             // the sender sets one bit per field group
    unsigned int PlayerID;          // flag 0x0004
    unsigned int ObjectID;          // flag 0x0008
    unsigned short Rank;        // flag 0x0040
    unsigned int SystemID;          // flag 0x0080
    unsigned int GroupID;          // flag 0x0001
    unsigned int MissionID;          // flag 0x0002
    unsigned int MissionSetBy;          // flag 0x0002
    std::wstring Text;                // flag 0x0010

    unsigned int Field_0x30;          // starts zero, no sender ever writes it
    unsigned int Affiliation;          // flag 0x0020; the constructor seeds it with -1
    std::vector<unsigned int> IDs;    // flag 0x0100
    // Low byte of the IDs element count, stored by every push_back (0 when Begin is null).
    // The encoder writes it before the elements and the decoder uses it as the loop bound,
    // so a zero here drops the whole array on the wire.
    unsigned char IDCount;

    // Defined in PayloadChannel2.cpp.
    void SetText(const std::wstring& source);

    // Defined in PayloadChannel2.cpp.
    void AddID(unsigned int value);
};
// CServerMiscObjUpdatePacket holds it as a typed member.

// ===========================================================================
// ch2 0x05 FLPACKET_SERVER_DAMAGEOBJECT.
//
// The payload is { dword, a std::list, a four-field tail }: ObjectID, then the sender
// assigns its DamageList into Damage -- the three-phase std::list assignment, then a tail
// of one byte and three dwords. The receiver is the mirror.
//
// The tail is copied shallow both ways (never deep-copied or freed): four plain fields, not
// a std::vector, whatever its { byte, ptr, ptr, ptr } shape suggests.

// DamageList: a std::list of DamageEntry, then the Destroyed byte (hence the byte copy) and
// three dwords (Cause, InflictorID, InflictorOwner). The create-object header codec builds
// the default entry: SubObjID = SUBOBJ_ID_NONE stored as
// a word, HitPts = -1.0f (untouched), Fate = 0; its encoder ships SubObjID as a word, then
// Fate, then HitPts.

// ch2 0x05 DAMAGEOBJECT holds the real Common.dll DamageList (DamageList.h). The packet
// constructor builds it in place behind ObjectID; the sender assigns into it and the
// receiver assigns it into a stack DamageList. The packet class (PacketClasses.h) holds
// this struct as a typed member.
struct PayloadServerDamageObject
{
    unsigned int ObjectID;        // the 2nd argument, by value
    DamageList Damage;
};

// ===========================================================================
// ch2 0x28 FLPACKET_SERVER_CREATELOOT.
//
// The payload is { dword, byte, the loot records }. Both sides hold an array of records on
// the caller's side.
//
// See docs/re/packet_format_quirks.md: the sender stores the record's orientation as it is,
// and the receiver puts its X into Y and its Y into X, so X and Y trade places across the
// trip. The other fields come back as they went.

// The caller's record is Server.dll's ServerLootDesc (CreateInfo.h), default-constructed on
// the receiving side. Its Units moves as a word.

// The record as it travels.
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
    Quaternion Orientation;          // the receiver swaps X and Y
    unsigned char MarkedBy;
    unsigned char Temporary;
};

struct PayloadServerCreateLoot
{
    unsigned int OwnerID;
    unsigned char Kind;       // the low byte of the argument's Kind
    std::vector<RPCLootWireRecord> Items;
};

// The argument struct is Server.dll's ServerCreateLootRequest (CreateInfo.h). The
// receiver stores the payload byte back as a dword into Kind (four bytes wide, only its low
// byte ships), zeroes the two bytes after it, and both sides read the record count as a
// byte.

// ===========================================================================
// ch2 0x37 FLPACKET_SERVER_CREATEGUIDED. The payload is the argument record
// ServerCreateGuidedInfo (CreateInfo.h), built by Server.dll. The literal 1 travels by
// reference.

// ===========================================================================
// ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT.
//
// The literal 1 travels by value here, unlike its neighbours.
//
// The argument's name goes through a block writer (operator new(len+1) into Name, len+1
// into NameSize); the receiver copies it back into the argument's fixed name field,
// stopping on NUL.
//
// The packet uses a different numbering from RequestSpaceScriptCameraMode.
enum SpaceScriptCameraWire : unsigned char
{
    SPACE_SCRIPT_CAMERA_WIRE_IDENTITY = 0,
    SPACE_SCRIPT_CAMERA_WIRE_KEEP_TRANSFORM = 1,
};

struct PayloadServerRequestSpaceScript
{
    unsigned int ObjectID;
    unsigned int NameSize;          // strlen(name) + 1
    Vector Position;                // the argument record's three position bit fields
    unsigned char CameraModeWire;       // SpaceScriptCameraWire
    char* Name;                     // owned by the packet
};

// The argument record (ServerRequestSpaceScriptInfo) and REQUEST_SPACE_SCRIPT_NAME_SIZE are
// in IClientArgs.h; Server.dll builds the record and freelancer.exe reads it.

// ===========================================================================
// ch2 0x4e FLPACKET_SERVER_SETDIRECTIVE.
//
// The payload is the IClient method's argument struct verbatim (the receiver copies the whole
// struct). Built by pub::AI::SubmitDirective; PayloadServerSetDirective is in IClientArgs.h.

// ===========================================================================
// The flattened-FmtStr family: ch2 0x29, 0x2b (no FmtStr, but the same relation list),
// 0x34, 0x35 and 0x45.
//
// Four FmtStr functions of Common.dll are used, all declared in FmtStr.h:
// FmtStr::Flatten, FmtStr::Unflatten, the destructor and FmtStr::Val::GetFlattenedSize.
//
// Senders that do not call GetFlattenedSize inline it (0x34, 0x45, 0x35 and ch1 0x1b):
// tag 0x4e -> 0x17, tag 0x21 -> the recursive walk plus 3, anything else -> 7 -- the same
// as FmtStr::Val::GetFlattenedSize in FmtStr.cpp. Per-FmtStr base is 6: the mad-lib id
// dword plus the ushort node count.

// The element the reputation types carry is Common.dll's Reputation::Relation {GroupID,
// Feeling}. Server.dll allocates the array of Reputation::GroupCount() relations and fills it
// through Reputation::Vibe::Get; the packet holds a copy of the array.

// ===========================================================================
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION.
//
// The receiver calls the same IClient method: a straight relay, the argument struct
// identical on both sides.
// ===========================================================================
struct PayloadServerSetReputation
{
    unsigned int NameASize;         // flattened size of the argument's NameA
    void* NameABuffer;
    unsigned int NameBSize;         // flattened size of the argument's NameB
    void* NameBBuffer;
    float Attitude;                 // starts 0
    // The next five are the codec's presence-flag constants, not payload fields: the
    // constructor seeds 1, 2, 4, 8, 0x10, and the wire encoder and decoder read these
    // values to test against Flags.
    unsigned int MaskAffiliation;        // the constructor seeds 1
    unsigned int MaskNames;        // the constructor seeds 2
    unsigned int MaskDisplayName;        // the constructor seeds 4
    unsigned int MaskRelationsByte;        // the constructor seeds 8
    unsigned int MaskRelationsWord;        // the constructor seeds 0x10
    std::vector< ::Reputation::Relation> Relations;
    // The presence mask; it starts clear, the encoder rebuilds it.
    unsigned char Flags;
    unsigned int VibeHandle;
    unsigned int Affiliation;        // the constructor seeds 0xffffffff
    unsigned int DisplayNameLength; // wcslen(the argument's DisplayName) + 1, in wchar_t
    wchar_t* DisplayName;           // operator new((len+1)*4)
};

// The argument struct (ServerSetReputationInfo, IClientArgs.h) is built on the stack by
// Server.dll's two call sites, whose trailing wide name is 0x30 bytes in both frames.
//
// The single-player branch never fills Attitude and the other never
// fills Affiliation / Rank (each sets only what Reputation::Vibe::Get or ::AttitudeTowards
// returns), yet the sender serializes VibeHandle, Attitude and Affiliation regardless. Rank
// is never serialized.

// ===========================================================================
// ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS.
//
// The receiver calls the same IClient method, a straight relay. The name travels as a
// narrow string; the relations are carried as in SETREPUTATION.
// ===========================================================================
struct PayloadServerSetGroupFeelings
{
    char* Name;                     // operator new(strlen+1) + strncpy
    unsigned int NameSize;          // strlen(name) + 1
    std::vector< ::Reputation::Relation> Relations;
};

// ServerSetGroupFeelingsInfo (the IClient method's argument) is in IClientArgs.h.

// ===========================================================================
// ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE.
//
// The receiver calls the same IClient method. The packet destructor frees TextBuffer and
// nothing else.
// ===========================================================================
struct PayloadServerReplaceMissionObjective
{
    unsigned int MissionID;
    unsigned int ObjectiveIndex;    // zero-extended from the argument's index byte
    unsigned int TextSize;
    void* TextBuffer;
};

// ServerReplaceMissionObjectiveInfo is in IClientArgs.h (built by
// pub::Player::ReplaceMissionObjective).

// ===========================================================================
// ch2 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE.
//
// The receiver calls the same IClient method. The packet destructor frees TextBuffer.
// ===========================================================================
struct PayloadServerSetMissionMessage
{
    unsigned int TextSize;
    void* TextBuffer;
    unsigned int Type;
};

// ServerSetMissionMessageInfo == SetMissionMessageInfo is in IClientArgs.h (built by
// DisplayMissionMessage).

// ===========================================================================
// ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES.
//
// The receiver calls the same IClient method. Two top-level FmtStrs plus one record per
// objective, holding one more flattened FmtStr and a state byte.
// ===========================================================================
struct RPCMissionObjectiveRecord
{
    unsigned char State;
    unsigned int TextSize;
    void* TextBuffer;               // freed by the packet destructor
};

struct PayloadServerSetMissionObjectives
{
    unsigned int MissionID;
    unsigned int MissionType;        // zero-extended from the argument's type byte
    unsigned int TextASize;         // flattened size of the first FmtStr
    void* TextABuffer;
    unsigned int TextBSize;         // flattened size of the second FmtStr
    void* TextBBuffer;
    std::vector<RPCMissionObjectiveRecord> Objectives;
};

// ServerMissionObjectiveEntry / ServerSetMissionObjectivesInfo (the IClient method's
// argument) are in IClientArgs.h (built by CPlayerGroup::DelMember / SetMissionObjectives,
// pub::Player::SetMissionObjectives).

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT.
//
// The hint is a CCostumeHint (BaseProperties.h, derived from CBaseHint). rpclocal's own
// vtable thunks Serialize / UnSerialize / CleanUp to CCostumeHint's, in the order
// BaseProperties.h declares.
//
// Sender: Serialize into a stack pointer, a block writer copies the bytes into a
// packet-owned block, Kind takes CBaseHint::Kind, CleanUp releases the serializer's buffer.
//
// Receiver: only kind == 1 builds a hint (operator new, constructor, vtable swap,
// UnSerialize); the method is called with the literal 1 by reference, then the deleting
// destructor. kind != 1 still calls the method, with a null hint. The vtable swap is
// CRPCLocalCostumeHint in PayloadChannel2.cpp.
struct PayloadServerLoadHint
{
    void* Buffer;                   // operator new(size) + the copy
    unsigned int Size;
    unsigned int Kind;              // CBaseHint::Kind
};

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE.
//
// The receiver builds an EquipDesc with Common's constructor and its SetID, SetArchID,
// SetCount, SetStatus, MakeInternal and SetEquipped.
//
// The sender reads the EquipDesc's id, archetype, count (truncated to a word), health and
// mission flag. The session id is by reference on both sides.
//
// The hardpoint and equipped never travel: the receiver uses MakeInternal() and
// SetEquipped(false).
struct PayloadServerObjectCargoUpdate
{
    unsigned int ObjectID;          // the sender's 2nd dword argument
    unsigned int ArchID;
    unsigned short EquipID;
    unsigned short Count;           // word-truncated
    float Status;
    unsigned char Mission;
};

// ===========================================================================
// ch2 0x4f FLPACKET_SERVER_SENDCOMM.
//
// The sender's arguments after the client id, in order: senderID, receiverID, voiceID, the
// by-value Costume (CommCostume), captionIDs, textIDs, textCount, permutationIDs, duration
// and receiverIsOwnShip. The receiver reads every field back except ReceiverIsOwnShip, for
// which it passes 0.
//
// On the wire:
//   * TextCount is a byte on the wire though the sender takes an int, and the reader
//     sign-extends it: a count of 0x80..0xff arrives negative at the method.
//   * ReceiverIsOwnShip is never read by the delivery path, but the wire codec
//     pair uses it as the discriminator for the costume block: when it is zero the encoder
//     skips CommCostume and the decoder zeroes it. The constructor defaults it to 1.
struct PayloadServerSendComm
{
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int VoiceID;
    Costume CommCostume;             // at most eight accessories (the sender clamps the count)
    unsigned int CaptionIDs;
    unsigned int* TextIDs;           // operator new(textCount << 2), copied from textIDs
    unsigned char TextCount;      // the low byte of textCount
    unsigned int PermutationIDs;
    float Duration;
    unsigned char ReceiverIsOwnShip;       // 0 or 1 from the sender's bool; never read back
};

// ===========================================================================
// The payloads built from the containers of Containers.h
// ===========================================================================

// ch2 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE. The SETEQUIPMENT, SETCARGO, REQEQUIPMENT
// and REQCARGO payloads are the list alone.
struct PayloadServerRemoteObjectCargoUpdate
{
    RPCEquipWireList Equipment;     // the cargo without the equipped items
    // IClient::SendServerRemoteObjectCargoUpdate's flag: Server.dll always passes 1 and
    // freelancer.exe's handler never reads it; its meaning is not known.
    unsigned char Flag = 0;
    unsigned int ObjectID = 0;      // the ship whose cargo is synced
};

// ---------------------------------------------------------------------------
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR
//
// Destructible and MarkedBy travel in both modes. Only multiplayer sends the names and
// reputation. In single player the receiver ignores the unset Affiliation and Attitude.
//
//   GetAffiliation(VibeGroupID, Affiliation, false)
//   AttitudeTowards(VibeGroupID, the record's attitude target, Attitude)
//   GetName(VibeGroupID, nameA, nameB, &wide)  -- the wide name is DISCARDED here,
//            unlike CREATESHIP which ships it
//   then    the NameA pair = Flatten(nameA), the NameB pair = Flatten(nameB)
//
// and the receiver runs the exact inverse: Unflatten into nameA and nameB, then
// EnsureExists, SetName(VibeGroupID, nameA, nameB, 0), SetAffiliation(VibeGroupID,
// Affiliation, false) and SetAttitudeTowardsPlayer(VibeGroupID, Attitude).
// ---------------------------------------------------------------------------
struct PayloadServerCreateSolar
{
    RPCCreateObjectWire Header;
    unsigned char Destructible;
    unsigned char MarkedBy;
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int Affiliation;       // Reputation::Vibe::GetAffiliation out
    float Attitude;                 // Reputation::Vibe::AttitudeTowards out
};

// ---------------------------------------------------------------------------
// ch2 0x04 FLPACKET_SERVER_CREATESHIP.
//
// Same shape as CREATESOLAR with a longer tail, and one extra branch: GetName's fourth
// out-parameter is a wide display name, and when it comes back non-empty (wcslen) the sender
// ships THAT (DisplayNameLength, and DisplayName by operator new + wcscpy) and leaves both
// flattened FmtStr slots zero. The receiver unflattens both regardless and passes the
// wide pointer as SetName's fourth argument, so an empty pair plus a name, or a name pair
// plus a null, are the two legal states.
//
// Three fields are NARROWED on the way out and zero-extended back on the way in; the high
// halves never travel:
//   GroupNameID    <- WORD  CShipCreateInfo::GroupNameID
//   ReputationRank <- BYTE  CShipCreateInfo::ReputationRank
//   GroupID        <- WORD  CShipCreateInfo::GroupID
// ---------------------------------------------------------------------------
struct PayloadServerCreateShip
{
    RPCCreateObjectWire Header;
    unsigned char UsingTradelane;
    Vector Velocity;
    Vector AngularVelocity;
    float Throttle;               // [-1,+1]
    // OwnerPlayer is the wire's own discriminator as well as a value: the encoder sets flag
    // bit 0x04 from `ownerPlayer != 0` and only then ships its LOW BYTE plus groupID --
    // and the display name instead of the two FmtStrs.
    unsigned int OwnerPlayer;
    unsigned short GroupNameID;      // <- LOW WORD of the record's GroupNameID
    unsigned char ReputationRank;       // <- LOW BYTE of the record's ReputationRank
    unsigned short GroupID;      // <- LOW WORD of the record's GroupID
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int DisplayNameLength; // wcslen, written but never read back
    wchar_t* DisplayName;           // operator new((len*2)+2) + wcscpy
    unsigned int Affiliation;
    float Attitude;
    unsigned char MarkedBy;
};

// The caller-side record is CShipCreateInfo (src/include/Server/CreateInfo.h). The three
// fields the wire narrows are DWORDS in the record -- the receiver writes all four bytes of
// each.

// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO: the sender's save failure count and one wire record
// per character (RPCCharacterInfoWireRecord, Containers.h). The receiver is
// IServerImpl::HandleCharacterInfo.
struct PayloadServerCharacterInfo
{
    unsigned int SaveFailureCount;                // <- the sender's argument struct
    std::list<RPCCharacterInfoWireRecord> Records;
};
