// The server packet classes of ids 0x20..0x3f (defined in ServerChannelCodecs20To3F.cpp and
// EquipmentCodecs.cpp).
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// ===== SERVER 0x20..0x3f =====
// SERVER classes 0x20..0x3f, one class per id, compiled into both remote DLLs with the
// same bodies.

// --- equipment list: 0x24 SETEQUIPMENT, 0x25 SETCARGO ---

template<unsigned int packetTypeID>
class CServerEquipListPacket : public CServerEquipListPacketBase
{
public:
    CServerEquipListPacket() : CServerEquipListPacketBase(packetTypeID) {}
};

using CServerSetEquipmentPacket = CServerEquipListPacket<FLPACKET_SERVER_SETEQUIPMENT>;
using CServerSetCargoPacket = CServerEquipListPacket<FLPACKET_SERVER_SETCARGO>;

// 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT: two dwords, the constructor writes neither.
using CServerSystemSwitchOutPacket = CDwordPairPacket<FLPACKET_SERVER_SYSTEM_SWITCH_OUT>;

// 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP: the constructor writes no payload field.
// Wire: raw byte, dword.
class CServerRequestCreateShipRespPacket : public CDAPacket
{
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // IServerImpl::RequestCreateShip's result as a byte, and the new ship's id.
    unsigned char Success;
    unsigned int ShipID;
};

// 0x2a FLPACKET_SERVER_ADJUSTATTITUDE: the constructor writes no payload field. Wire: dword,
// float.
class CServerAdjustAttitudePacket : public CDAPacket
{
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int VibeHandle; // The vibe whose attitude towards the player changes.
    float Attitude;          // Adjustment passed to Reputation::Vibe::AdjustAttitude.
};

// 0x2f FLPACKET_SERVER_SETREMOVEITEM carries the item ID, count and removal result.
class CServerSetRemoveItemPacket : public CDwordTriplePacket<FLPACKET_SERVER_SETREMOVEITEM>
{
public:
    CServerSetRemoveItemPacket()
    {
        First = 0;
        Second = 0xffffffff;
        Third = 0xffffffff;
    }
};

// 0x30 SETCASH, 0x3e SETNUMKILLS, 0x3f SETMISSIONSUCCESSES: one dword the constructor
// leaves unset.
using CServerSetCashPacket = CScalarPacket<FLPACKET_SERVER_SETCASH, unsigned int, false>;
using CServerSetNumKillsPacket = CScalarPacket<FLPACKET_SERVER_SETNUMKILLS, unsigned int, false>;
using CServerSetMissionSuccessesPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, unsigned int, false>;

// 0x23 FLPACKET_SERVER_SETSHIPARCH: one dword the ctor zeroes.
using CSetShipArchPacket = CScalarPacket<FLPACKET_SERVER_SETSHIPARCH, unsigned int>;

// 0x39 FLPACKET_SERVER_SCANNOTIFY: two dwords, the constructor writes neither.
using CServerScanNotifyPacket = CDwordPairPacket<FLPACKET_SERVER_SCANNOTIFY>;

// 0x20 GFMISSIONVENDORACCEPTANCE and 0x26 GFUPDATECHAR: the same code as 0x1a
// GFSCRIPTBEHAVIOR in both DLLs; the constructors differ only in store order.
using CServerGFMissionVendorAcceptancePacket = CServerBlobPacket<FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE>;
using CServerGFUpdateCharPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATECHAR>;

// 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN. The constructor zeroes Position and seeds
// Orientation {w=1,0,0,0}; it leaves the two dwords. Wire: dword, dword, Position,
// Orientation. The IClient argument is PayloadServerSystemSwitchIn.
class CServerSystemSwitchInPacket : public CDAPacket
{
public:
    CServerSystemSwitchInPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ShipID; // object id
    unsigned int JumpObjTypeBits; // jump object type bits
    Vector Position;
    Quaternion Orientation;
};

// 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE. The constructor zeroes all four dwords. Wire:
// dword, then the Vector.
class CServerExplodeAsteroidMinePacket : public CDAPacket
{
public:
    CServerExplodeAsteroidMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The fields of MineExplosion (IClientArgs.h): the mine's id, then its explosion offset
    // (the direction scaled by CSrvMedMine's explosion offset).
    unsigned int MineID;
    Vector Position;
};

// 0x38 FLPACKET_SERVER_ITEMTRACTORED. The constructor zeroes every field. Wire: dword,
// dword, word, word. The IClient argument is PayloadServerItemTractored.
class CServerItemTractoredPacket : public CDAPacket
{
public:
    CServerItemTractoredPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int LootID;   // loot object id
    unsigned int ShipID;   // tractoring ship id
    unsigned short TractorEquipID; // tractor equipment id
    unsigned short UnitsTaken;
};

// 0x2e FLPACKET_SERVER_SETADDITEM. The constructor writes only HardpointSize = 0
// and Mission = 0. Wire: ArchID, ID, Count, Health, raw byte Equipped, raw byte Mission,
// AddResult, HardpointSize, then HardpointSize bytes only when it is non-zero.
class CServerSetAddItemPacket : public CDAPacket
{
public:
    CServerSetAddItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // A nonempty name is copied with its terminator.
    void SetHardpoint(const char* source, unsigned int length);
    unsigned int ArchID;         // EquipDesc::ArchID
    int Count;                   // EquipDesc::Count
    unsigned int HardpointSize;  // strlen + 1, 0 for an internal item
    unsigned int AddResult;     // IClient::SendServerSetAddItem's addResult
    unsigned int ID;             // EquipDesc::ID, zero-extended
    float Health;                // EquipDesc::Health
    unsigned char Equipped;     // EquipDesc::Equipped, raw byte
    unsigned char Mission;      // EquipDesc::Mission, raw byte
    std::unique_ptr<char[]> Hardpoint; // null for an internal item
};

// 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT. The constructor zeroes ObjectID. Wire:
// dword, the size of Name, then its bytes when it is not empty; the request's position and camera mode never cross the wire. The packet
// owns a copy of the name (the original's RemoteServer copies into the null Name and faults).
class CServerRequestSpaceScriptPacket : public CDAPacket
{
public:
    CServerRequestSpaceScriptPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Replace the previous name only for a nonempty source. The copy includes its terminator.
    void SetName(const char* source, unsigned int length);
    unsigned int ObjectID;   // object id
    std::vector<char> Name;  // with its terminator; empty without a name
};

// 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE: the constructor writes no payload field.
// Wire: dword, dword (the sender zero-extends a byte), word. The IClient argument is
// ServerMissionObjectiveStateInfo.
class CServerSetMissionObjectiveStatePacket : public CDAPacket
{
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int MissionID;
    unsigned int ObjectiveIndex;   // the argument's byte, zero-extended
    unsigned short State; // the argument's State as a word
};

// 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE. The constructor zeroes TextSize
// only. Wire: dword, dword (the sender
// zero-extends a byte), TextSize, TextSize bytes of a flattened FmtStr. The IClient
// argument is ServerReplaceMissionObjectiveInfo.
class CServerReplaceMissionObjectivePacket : public CDAPacket
{
public:
    CServerReplaceMissionObjectivePacket()
        : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), TextSize(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int MissionID;  // mission id
    unsigned int ObjectiveIndex;       // the argument's byte, zero-extended
    unsigned int TextSize;
    std::unique_ptr<unsigned char[]> TextData;  // the argument's Text flattened
};

// A flattened FmtStr: Title and Description of 0x35 SETMISSIONOBJECTIVES, NameA and NameB of
// 0x29 SETREPUTATION.
struct RPCServerFlatTextBlock
{
    unsigned int Size = 0;
    std::unique_ptr<unsigned char[]> Data;
};

// One objective of 0x35.
struct RPCServerMissionObjectiveRecord
{
    unsigned char State = 0;  // the entry's State, low byte
    unsigned int Size = 0;    // flattened FmtStr size
    std::unique_ptr<unsigned char[]> Data;  // the entry's Text flattened
};

// 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES. The constructor zeroes Count. Wire: MissionID,
// Count, MissionType, Title block, Description block, then, only when Count is non-zero,
// every list record as byte State, dword Size, Size bytes.
class CServerSetMissionObjectivesPacket : public CDAPacket
{
public:
    CServerSetMissionObjectivesPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Appends the record and increments Count.
    void PushObjective(RPCServerMissionObjectiveRecord&& record);
    // The index-th record, or null past the end.
    const RPCServerMissionObjectiveRecord* ObjectiveAt(unsigned int index) const;
    unsigned int MissionID;  // mission id
    unsigned int MissionType;       // the argument's byte, zero-extended
    RPCServerFlatTextBlock Title; // the argument's Title flattened
    RPCServerFlatTextBlock Description; // the argument's Description flattened
    unsigned int Count;
    std::list<RPCServerMissionObjectiveRecord> Objectives;
};

// 0x3c FLPACKET_SERVER_REPAIROBJECT. The constructor zeroes the three dwords. Wire: three
// dwords. One of the few classes with its own Dump.
class CServerRepairObjectPacket : public CDAPacket
{
public:
    CServerRepairObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    unsigned int ObjectID; // Dump label "Object ID"
    unsigned int EquipID;  // Dump label "Equip ID"; the sender zero-extends a word
    int Points;            // Dump label "Points", printed signed
};

// 0x2d FLPACKET_SERVER_CREATECOUNTER. The constructor zeroes every dword, seeds SubObjID
// with Common's SUBOBJ_ID_NONE and Orientation with {w=1,0,0,0}. Wire: four dwords, word,
// Orientation, three Vectors. The sender's argument is ServerCreateProjectileInfo (CreateInfo.h); each
// member takes its field of the same name.
class CServerCreateCounterPacket : public CDAPacket
{
public:
    CServerCreateCounterPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ArchetypeNickname;
    unsigned int ObjID;
    unsigned int OwnerPlayer;
    unsigned int OwnerID;
    unsigned short SubObjID;
    Quaternion Orientation;
    Vector Position;
    Vector Velocity;
    Vector AngularVelocity;
};

// 0x37 FLPACKET_SERVER_CREATEGUIDED. The constructor writes only Position = 0 and
// Orientation = {w=1,0,0,0}. Wire: u16 Archetype::LargeIDToSmallID(ArchetypeNickname),
// OwnerID, u16 SubObjID, TargetID, u16 TargetSubObjID, ObjID, Position (12 bytes), then x,
// y, z, w each as (s8)ftol(f * 127.0). OwnerPlayer never crosses the wire: the decoder
// zeroes it. The argument struct is ServerCreateGuidedInfo; each member takes its field
// of the same name.
class CServerCreateGuidedPacket : public CDAPacket
{
public:
    CServerCreateGuidedPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int OwnerPlayer;        // not on the wire
    unsigned int ArchetypeNickname;
    unsigned int OwnerID;
    unsigned short SubObjID;
    unsigned int TargetID;
    unsigned short TargetSubObjID;
    unsigned int ObjID;
    Vector Position;
    Quaternion Orientation;
};

// --- 0x28 CREATELOOT ---

// One loot record, the value of a std::list node. The sender fills it from a
// ServerLootDesc (CreateInfo.h), each member from the field of the same name;
// RemoteServer's receiver copies it back into one.
struct RPCServerLootRecord
{
    unsigned int LootID;
    unsigned int ContentsNickname;  // a small id (u16) on the wire
    float ContentsHitPts;
    unsigned short Units;           // the desc's low word
    unsigned int ContainerNickname; // a small id (u16) on the wire
    float HitPts;
    unsigned int NameOverride;
    Vector Position;
    Vector Velocity;
    Quaternion Orientation;         // x and y swapped by the sender
    unsigned char MarkedBy;
    unsigned char Temporary;
};

// 0x28 FLPACKET_SERVER_CREATELOOT. The constructor zeroes OwnerID and Kind and builds the
// list. Wire: OwnerID, byte Kind, byte list size, then per record LootID, u16 small id of
// ContentsNickname, ContentsHitPts, u16 Units, u16 small id of ContainerNickname, HitPts,
// NameOverride, Position, and only in single player Velocity and Orientation, then the two
// bytes. The std::list of records is this toolchain's, so sizeof differs from the original
// (not a cross-module type).
class CServerCreateLootPacket : public CDAPacket
{
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT), OwnerID(0), Kind(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Append a copy of record.
    void AddLoot(const RPCServerLootRecord& record);
    unsigned int OwnerID; // the request's OwnerID
    unsigned char Kind;   // the request's Kind, low byte
    std::list<RPCServerLootRecord> Loot;
};

// 0x29 FLPACKET_SERVER_SETREPUTATION, with its own Dump. The five presence masks are
// packet fields the constructor seeds with 1, 2, 4, 8 and 0x10. Encode recomputes Flags,
// then: Flags, Target, Affiliation when present, the display name (byte length, length * 2
// bytes) and the two flattened FmtStr blocks when present, then on a multiplayer server
// the Attitude float, otherwise the relation count (a byte or a word) and per relation
// Feeling, GroupID. The decoder reads Attitude when not in single player, the relations
// when in single player.
class CServerSetReputationPacket : public CDAPacket
{
public:
    CServerSetReputationPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    // The copy includes the terminator.
    void SetDisplayName(const wchar_t* source, unsigned int length);
    RPCServerFlatTextBlock NameA;  // the argument's NameA flattened
    RPCServerFlatTextBlock NameB;  // the argument's NameB flattened
    float Attitude;
    unsigned int MaskAffiliation;   // constructor 1
    unsigned int MaskNames;         // constructor 2
    unsigned int MaskDisplayName;   // constructor 4
    unsigned int MaskRelationsByte; // constructor 8
    unsigned int MaskRelationsWord; // constructor 0x10
    std::list< ::Reputation::Relation> Relations;
    unsigned char Flags;
    unsigned int Target;            // the argument's VibeHandle, Dump label "Target"
    unsigned int Affiliation;       // Dump label "Affiliation"; constructor -1
    int DisplayNameLength;          // wide characters, terminator included
    std::unique_ptr<wchar_t[]> DisplayName; // null without a display name
};

// 0x2b FLPACKET_SERVER_SETGROUPFEELINGS. Wire (encoder): the size of Name, its bytes when
// it is not empty, then, when the low word of the list size is non-zero, per relation
// Feeling, GroupID.
// The encoder never writes a count, but the decoder reads a u16 count after the name: the
// two sides disagree.
class CServerSetGroupFeelingsPacket : public CDAPacket
{
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Replace the previous name. The sender includes the terminator in size.
    void SetName(const char* source, unsigned int size);
    std::vector<char> Name;  // with its terminator
    std::list< ::Reputation::Relation> Relations;
};

// 0x2c FLPACKET_SERVER_CREATEMINE. The constructor zeroes every field and seeds
// Orientation {w=1,0,0,0}; unlike 0x2d it leaves SubObjID 0. Wire: ObjID, u16 small id of
// ArchetypeNickname, OwnerID, u16 SubObjID, Position, and only in single player
// Orientation, Velocity, AngularVelocity. OwnerPlayer never crosses
// the wire; the decoder zeroes it. The argument is ServerCreateProjectileInfo; each member
// takes its field of the same name.
class CServerCreateMinePacket : public CDAPacket
{
public:
    CServerCreateMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ObjID;
    unsigned int ArchetypeNickname;
    unsigned int OwnerID;
    unsigned short SubObjID;
    Quaternion Orientation;
    Vector Position;
    Vector Velocity;
    Vector AngularVelocity;
    unsigned int OwnerPlayer;        // not on the wire
};

// 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE. The constructor zeroes the handle, Flag and
// ObjectID. Wire: ObjectID, raw byte Flag, then the equipment list.
class CServerRemoteObjectCargoUpdatePacket : public CServerEquipListPacketBase
{
public:
    CServerRemoteObjectCargoUpdatePacket()
        : CServerEquipListPacketBase(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), Flag(0), ObjectID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned char Flag;    // IClient::SendServerRemoteObjectCargoUpdate flag, raw byte
    unsigned int ObjectID; // IClient::SendServerRemoteObjectCargoUpdate objectID
};

// ===== end SERVER 0x20..0x3f =====
