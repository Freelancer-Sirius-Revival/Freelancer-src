// The server packet classes with the ids 0x20..0x3f.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "ServerChannelCodecs.h"

// 0x24 and 0x25.

template<unsigned int packetTypeID>
class CServerEquipListPacket : public CServerEquipListPacketBase
{
public:
    CServerEquipListPacket() : CServerEquipListPacketBase(packetTypeID) {}
};

using CServerSetEquipmentPacket = CServerEquipListPacket<FLPACKET_SERVER_SETEQUIPMENT>;
using CServerSetCargoPacket = CServerEquipListPacket<FLPACKET_SERVER_SETCARGO>;

// 0x21. Both dwords start uninitialised.
using CServerSystemSwitchOutPacket = CDwordPairPacket<FLPACKET_SERVER_SYSTEM_SWITCH_OUT>;

// 0x27. The fields start uninitialised. Wire: byte, dword.
class CServerRequestCreateShipRespPacket : public CDAPacket
{
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // The result of IServerImpl::RequestCreateShip and the new ship's id.
    unsigned char Success;
    unsigned int ShipID;
};

// 0x2a. The fields start uninitialised. Wire: dword, float.
class CServerAdjustAttitudePacket : public CDAPacket
{
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int VibeHandle; // the vibe whose attitude towards the player changes
    float Attitude;          // the change, for Reputation::Vibe::AdjustAttitude
};

// 0x2f: the item id, the count and the result of the removal.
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

// 0x30, 0x3e and 0x3f. Value starts uninitialised.
using CServerSetCashPacket = CScalarPacket<FLPACKET_SERVER_SETCASH, unsigned int, false>;
using CServerSetNumKillsPacket = CScalarPacket<FLPACKET_SERVER_SETNUMKILLS, unsigned int, false>;
using CServerSetMissionSuccessesPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, unsigned int, false>;

// 0x23.
using CSetShipArchPacket = CScalarPacket<FLPACKET_SERVER_SETSHIPARCH, unsigned int>;

// 0x39. Both dwords start uninitialised.
using CServerScanNotifyPacket = CDwordPairPacket<FLPACKET_SERVER_SCANNOTIFY>;

// 0x20 and 0x26.
using CServerGFMissionVendorAcceptancePacket = CServerBlobPacket<FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE>;
using CServerGFUpdateCharPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATECHAR>;

// 0x22. The two dwords start uninitialised. Wire: dword, dword, Position, Orientation.
class CServerSystemSwitchInPacket : public CDAPacket
{
public:
    CServerSystemSwitchInPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int ShipID;
    unsigned int JumpObjTypeBits;
    Vector Position;
    Quaternion Orientation;
};

// 0x31. Wire: dword, Vector.
class CServerExplodeAsteroidMinePacket : public CDAPacket
{
public:
    CServerExplodeAsteroidMinePacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // As in MineExplosion (IClientArgs.h); Position is the offset of the explosion from the mine.
    unsigned int MineID;
    Vector Position;
};

// 0x38. Wire: dword, dword, word, word.
class CServerItemTractoredPacket : public CDAPacket
{
public:
    CServerItemTractoredPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int LootID;
    unsigned int ShipID;   // the ship that uses the tractor beam
    unsigned short TractorEquipID;
    unsigned short UnitsTaken;
};

// 0x2e. Only HardpointSize and Mission are initialised. Wire: ArchID, ID, Count, Health, byte
// Equipped, byte Mission, AddResult, HardpointSize, then HardpointSize bytes.
class CServerSetAddItemPacket : public CDAPacket
{
public:
    CServerSetAddItemPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Copies a name with its terminator; an empty name is ignored.
    void SetHardpoint(const char* source, unsigned int length);
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;  // with the terminator, 0 for an internal item
    unsigned int AddResult;     // result of EquipDescList::AddEquipmentItem
    unsigned int ID;
    float Health;
    unsigned char Equipped;
    unsigned char Mission;
    std::unique_ptr<char[]> Hardpoint; // null for an internal item
};

// 0x32. Wire: dword, the size of Name, its bytes. The position and the camera mode of the request
// are not sent.
class CServerRequestSpaceScriptPacket : public CDAPacket
{
public:
    CServerRequestSpaceScriptPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Copies a name with its terminator; an empty name is ignored.
    void SetName(const char* source, unsigned int length);
    unsigned int ObjectID;
    std::vector<char> Name;  // with its terminator; empty without a name
};

// 0x33. The fields start uninitialised. Wire: dword, dword, word.
class CServerSetMissionObjectiveStatePacket : public CDAPacket
{
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int MissionID;
    unsigned int ObjectiveIndex;   // sent as a dword, but only a byte is used
    unsigned short State;
};

// 0x34. Wire: dword, dword, TextSize, TextSize bytes of a flattened FmtStr.
class CServerReplaceMissionObjectivePacket : public CDAPacket
{
public:
    CServerReplaceMissionObjectivePacket()
        : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), TextSize(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int MissionID;
    unsigned int ObjectiveIndex;       // sent as a dword, but only a byte is used
    unsigned int TextSize;
    std::unique_ptr<unsigned char[]> TextData;
};

// A flattened FmtStr.
struct RPCServerFlatTextBlock
{
    unsigned int Size = 0;
    std::unique_ptr<unsigned char[]> Data;
};

// One objective of 0x35.
struct RPCServerMissionObjectiveRecord
{
    unsigned char State = 0;
    unsigned int Size = 0;
    std::unique_ptr<unsigned char[]> Data;  // a flattened FmtStr
};

// 0x35. Wire: MissionID, Count, MissionType, the title block, the description block, then per
// record byte State, dword Size, Size bytes.
class CServerSetMissionObjectivesPacket : public CDAPacket
{
public:
    CServerSetMissionObjectivesPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void PushObjective(RPCServerMissionObjectiveRecord&& record);
    // Null past the end.
    const RPCServerMissionObjectiveRecord* ObjectiveAt(unsigned int index) const;
    unsigned int MissionID;
    unsigned int MissionType;       // sent as a dword, but only a byte is used
    RPCServerFlatTextBlock Title;
    RPCServerFlatTextBlock Description;
    unsigned int Count;
    std::list<RPCServerMissionObjectiveRecord> Objectives;
};

// 0x3c. Wire: three dwords.
class CServerRepairObjectPacket : public CDAPacket
{
public:
    CServerRepairObjectPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    unsigned int ObjectID;
    unsigned int EquipID;
    int Points;
};

// 0x2d. Wire: four dwords, word, Orientation, three Vectors. The fields are those of
// ServerCreateProjectileInfo (CreateInfo.h).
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

// 0x37. Only Position and Orientation are initialised. Wire: u16 small id of ArchetypeNickname,
// OwnerID, u16 SubObjID, TargetID, u16 TargetSubObjID, ObjID, Position, then x, y, z, w as signed
// bytes (times 127). The fields are those of ServerCreateGuidedInfo.
class CServerCreateGuidedPacket : public CDAPacket
{
public:
    CServerCreateGuidedPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned int OwnerPlayer;        // not sent; 0 after Decode
    unsigned int ArchetypeNickname;
    unsigned int OwnerID;
    unsigned short SubObjID;
    unsigned int TargetID;
    unsigned short TargetSubObjID;
    unsigned int ObjID;
    Vector Position;
    Quaternion Orientation;
};

// The fields are those of ServerLootDesc (CreateInfo.h).
struct RPCServerLootRecord
{
    unsigned int LootID = 0;
    unsigned int ContentsNickname = 0;  // sent as a small id (u16)
    float ContentsHitPts = 0.0f;
    unsigned short Units = 0;           // low word of ServerLootDesc::Units
    unsigned int ContainerNickname = 0; // sent as a small id (u16)
    float HitPts = 0.0f;
    unsigned int NameOverride = 0;
    // Velocity and Orientation keep these values in multiplayer.
    Vector Position = {0.0f, 0.0f, 0.0f};
    Vector Velocity = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f}; // w first; the sender swaps x and y
    unsigned char MarkedBy = 0;
    unsigned char Temporary = 0;
};

// 0x28. Wire: OwnerID, byte Kind, byte count, then per record LootID, u16 small id of
// ContentsNickname, ContentsHitPts, u16 Units, u16 small id of ContainerNickname, HitPts,
// NameOverride, Position, only in single player Velocity and Orientation, then the bytes MarkedBy
// and Temporary.
class CServerCreateLootPacket : public CDAPacket
{
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT), OwnerID(0), Kind(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void AddLoot(const RPCServerLootRecord& record);
    unsigned int OwnerID;
    unsigned char Kind;   // low byte of the request's Kind
    std::list<RPCServerLootRecord> Loot;
};

// 0x29. Wire: Flags, Target, Affiliation when present, the display name (byte length, then length
// * 2 bytes) and the two flattened FmtStr blocks when present; then in multiplayer the float
// Attitude, in single player the relation count (a byte or a word) and per relation Feeling and
// GroupID.
class CServerSetReputationPacket : public CDAPacket
{
public:
    CServerSetReputationPacket();
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    // Copies the terminator too.
    void SetDisplayName(const wchar_t* source, unsigned int length);
    RPCServerFlatTextBlock NameA;
    RPCServerFlatTextBlock NameB;
    float Attitude;
    std::list< ::Reputation::Relation> Relations;
    unsigned char Flags;
    unsigned int Target;            // ServerSetReputationInfo::VibeHandle
    unsigned int Affiliation;       // NO_AFFILIATION is not sent
    int DisplayNameLength;          // with the terminator
    std::unique_ptr<wchar_t[]> DisplayName; // null without a display name
};

// 0x2b. Wire: the size of Name, its bytes, then per relation Feeling and GroupID. Encode writes
// no relation count, but Decode reads a u16 count after the name: the two do not match.
class CServerSetGroupFeelingsPacket : public CDAPacket
{
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // size must include the terminator.
    void SetName(const char* source, unsigned int size);
    std::vector<char> Name;  // with its terminator
    std::list< ::Reputation::Relation> Relations;
};

// 0x2c. Wire: ObjID, u16 small id of ArchetypeNickname, OwnerID, u16 SubObjID, Position, and only
// in single player Orientation, Velocity, AngularVelocity. The fields are those of
// ServerCreateProjectileInfo.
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
    unsigned int OwnerPlayer;        // not sent; 0 after Decode
};

// 0x3d. Wire: ObjectID, byte Flag, then the equipment list.
class CServerRemoteObjectCargoUpdatePacket : public CServerEquipListPacketBase
{
public:
    CServerRemoteObjectCargoUpdatePacket()
        : CServerEquipListPacketBase(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), Flag(0), ObjectID(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned char Flag;
    unsigned int ObjectID;
};
