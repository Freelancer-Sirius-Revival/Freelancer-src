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

// 0x21.
class CServerSystemSwitchOutPacket : public CFieldPacket<CServerSystemSwitchOutPacket, FLPACKET_SERVER_SYSTEM_SWITCH_OUT>
{
public:
    auto Fields() { return std::tie(ShipID, GateID); }
    WorldObjectID ShipID = NO_OBJECT_ID;
    WorldObjectID GateID = NO_OBJECT_ID; // the jump object the ship leaves through
};

// 0x27.
class CServerRequestCreateShipRespPacket : public CFieldPacket<CServerRequestCreateShipRespPacket, FLPACKET_SERVER_REQUESTCREATESHIPRESP>
{
public:
    auto Fields() { return std::tie(Success, ShipID); }
    // The result of IServerImpl::RequestCreateShip and the new ship's id.
    unsigned char Success = 0;
    WorldObjectID ShipID = NO_OBJECT_ID;
};

// 0x2a.
class CServerAdjustAttitudePacket : public CFieldPacket<CServerAdjustAttitudePacket, FLPACKET_SERVER_ADJUSTATTITUDE>
{
public:
    auto Fields() { return std::tie(VibeHandle, Attitude); }
    unsigned int VibeHandle = 0; // the vibe whose attitude towards the player changes
    float Attitude = 0.0f;       // the change, for Reputation::Vibe::AdjustAttitude
};

// 0x2f.
class CServerSetRemoveItemPacket : public CFieldPacket<CServerSetRemoveItemPacket, FLPACKET_SERVER_SETREMOVEITEM>
{
public:
    auto Fields() { return std::tie(ItemID, Count, RemoveResult); }
    unsigned int ItemID = 0;
    unsigned int Count = 0xffffffff;
    unsigned int RemoveResult = 0xffffffff;
};

// 0x30, 0x3e and 0x3f.
using CServerSetCashPacket = CScalarPacket<FLPACKET_SERVER_SETCASH, unsigned int>;
using CServerSetNumKillsPacket = CScalarPacket<FLPACKET_SERVER_SETNUMKILLS, unsigned int>;
using CServerSetMissionSuccessesPacket = CScalarPacket<FLPACKET_SERVER_SETMISSIONSUCCESSES, unsigned int>;

// 0x23.
using CSetShipArchPacket = CScalarPacket<FLPACKET_SERVER_SETSHIPARCH, GameArchetypeID>;

// 0x39.
class CServerScanNotifyPacket : public CFieldPacket<CServerScanNotifyPacket, FLPACKET_SERVER_SCANNOTIFY>
{
public:
    auto Fields() { return std::tie(ScannerID, GoodID); }
    WorldObjectID ScannerID = NO_OBJECT_ID;
    TradeGoodID GoodID = NO_GOOD_ID;
};

// 0x20 and 0x26.
using CServerGFMissionVendorAcceptancePacket = CServerBlobPacket<FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE>;
using CServerGFUpdateCharPacket = CServerBlobPacket<FLPACKET_SERVER_GFUPDATECHAR>;

// 0x22.
class CServerSystemSwitchInPacket : public CFieldPacket<CServerSystemSwitchInPacket, FLPACKET_SERVER_SYSTEM_SWITCH_IN>
{
public:
    auto Fields() { return std::tie(ShipID, JumpObjTypeBits, Position, Orientation); }
    WorldObjectID ShipID = NO_OBJECT_ID;
    unsigned int JumpObjTypeBits = 0;
    Vector Position = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
};

// 0x31.
class CServerExplodeAsteroidMinePacket : public CFieldPacket<CServerExplodeAsteroidMinePacket, FLPACKET_SERVER_EXPLODEASTEROIDMINE>
{
public:
    auto Fields() { return std::tie(MineID, Position); }
    // As in MineExplosion (IClientArgs.h); Position is the offset of the explosion from the mine.
    WorldObjectID MineID = NO_OBJECT_ID;
    Vector Position = {0.0f, 0.0f, 0.0f};
};

// 0x38.
class CServerItemTractoredPacket : public CFieldPacket<CServerItemTractoredPacket, FLPACKET_SERVER_ITEMTRACTORED>
{
public:
    auto Fields() { return std::tie(LootID, ShipID, TractorEquipID, UnitsTaken); }
    WorldObjectID LootID = NO_OBJECT_ID;
    WorldObjectID ShipID = NO_OBJECT_ID; // the ship that uses the tractor beam
    unsigned short TractorEquipID = 0;
    unsigned short UnitsTaken = 0;
};

// 0x2e. Wire: ArchID, ID, Count, Health, byte Equipped, byte Mission, AddResult, HardpointSize, then
// HardpointSize bytes.
class CServerSetAddItemPacket : public CDAPacket
{
public:
    CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Copies a name with its terminator; an empty name is ignored.
    void SetHardpoint(const char* source, unsigned int length);
    GameArchetypeID ArchID = NO_ARCHETYPE_ID;
    int Count = 0;
    unsigned int HardpointSize = 0; // with the terminator, 0 for an internal item
    unsigned int AddResult = 0; // result of EquipDescList::AddEquipmentItem
    unsigned int ID = 0;
    float Health = 0.0f;
    unsigned char Equipped = 0;
    unsigned char Mission = 0;
    std::unique_ptr<char[]> Hardpoint; // null for an internal item
};

// 0x32. Wire: dword, the size of Name, its bytes. The position and the camera mode of the request
// are not sent.
class CServerRequestSpaceScriptPacket : public CDAPacket
{
public:
    CServerRequestSpaceScriptPacket() : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    // Copies a name with its terminator; an empty name is ignored.
    void SetName(const char* source, unsigned int length);
    WorldObjectID ObjectID = NO_OBJECT_ID;
    std::vector<char> Name;  // with its terminator; empty without a name
};

// 0x33.
class CServerSetMissionObjectiveStatePacket : public CFieldPacket<CServerSetMissionObjectiveStatePacket, FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE>
{
public:
    auto Fields() { return std::tie(MissionID, ObjectiveIndex, State); }
    ContentControllerID MissionID = NO_CONTROLLER_ID;
    unsigned int ObjectiveIndex = 0; // sent as a dword, but only a byte is used
    unsigned short State = 0;
};

// 0x34. Wire: dword, dword, Text.
class CServerReplaceMissionObjectivePacket : public CDAPacket
{
public:
    CServerReplaceMissionObjectivePacket()
        : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    ContentControllerID MissionID = NO_CONTROLLER_ID;
    unsigned int ObjectiveIndex = 0; // sent as a dword, but only a byte is used
    RPCFlatText Text;
};

// One objective of 0x35.
struct RPCServerMissionObjectiveRecord
{
    unsigned char State = 0;
    RPCFlatText Text;
};

// 0x35. Wire: MissionID, Count, MissionType, Title, Description, then per record byte State and
// Text.
class CServerSetMissionObjectivesPacket : public CDAPacket
{
public:
    CServerSetMissionObjectivesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void PushObjective(RPCServerMissionObjectiveRecord&& record);
    // Null past the end.
    const RPCServerMissionObjectiveRecord* ObjectiveAt(unsigned int index) const;
    ContentControllerID MissionID = NO_CONTROLLER_ID;
    unsigned int MissionType = 0; // sent as a dword, but only a byte is used
    RPCFlatText Title;
    RPCFlatText Description;
    unsigned int Count = 0;
    std::list<RPCServerMissionObjectiveRecord> Objectives;
};

// 0x3c.
class CServerRepairObjectPacket : public CFieldPacket<CServerRepairObjectPacket, FLPACKET_SERVER_REPAIROBJECT>
{
public:
    auto Fields() { return std::tie(ObjectID, EquipID, Points); }
    void Dump(std::ostream& out) const override;
    WorldObjectID ObjectID = NO_OBJECT_ID;
    unsigned int EquipID = 0;
    int Points = 0;
};

// 0x2d. The fields are those of ServerCreateProjectileInfo (CreateInfo.h).
class CServerCreateCounterPacket : public CFieldPacket<CServerCreateCounterPacket, FLPACKET_SERVER_CREATECOUNTER>
{
public:
    auto Fields()
    {
        return std::tie(ArchetypeNickname, ObjID, OwnerPlayer, OwnerID, SubObjID, Orientation, Position,
                        Velocity, AngularVelocity);
    }
    GameArchetypeID ArchetypeNickname = NO_ARCHETYPE_ID;
    WorldObjectID ObjID = NO_OBJECT_ID;
    GameClientID OwnerPlayer = NO_CLIENT_ID;
    WorldObjectID OwnerID = NO_OBJECT_ID;
    unsigned short SubObjID = SUBOBJ_ID_NONE;
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
    Vector Position = {0.0f, 0.0f, 0.0f};
    Vector Velocity = {0.0f, 0.0f, 0.0f};
    Vector AngularVelocity = {0.0f, 0.0f, 0.0f};
};

// 0x37. Wire: u16 small id of ArchetypeNickname, OwnerID, u16 SubObjID, TargetID, u16
// TargetSubObjID, ObjID, Position, then x, y, z, w as signed bytes (times 127). The fields are those
// of ServerCreateGuidedInfo.
class CServerCreateGuidedPacket : public CDAPacket
{
public:
    CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    GameClientID OwnerPlayer = NO_CLIENT_ID; // not sent; 0 after Decode
    GameArchetypeID ArchetypeNickname = NO_ARCHETYPE_ID;
    WorldObjectID OwnerID = NO_OBJECT_ID;
    unsigned short SubObjID = 0;
    WorldObjectID TargetID = NO_OBJECT_ID;
    unsigned short TargetSubObjID = 0;
    WorldObjectID ObjID = NO_OBJECT_ID;
    Vector Position = {0.0f, 0.0f, 0.0f};
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
};

// The fields are those of ServerLootDesc (CreateInfo.h).
struct RPCServerLootRecord
{
    WorldObjectID LootID = NO_OBJECT_ID;
    GameArchetypeID ContentsNickname = NO_ARCHETYPE_ID; // sent as a small id (u16)
    float ContentsHitPts = 0.0f;
    unsigned short Units = 0;           // low word of ServerLootDesc::Units
    GameArchetypeID ContainerNickname = NO_ARCHETYPE_ID; // sent as a small id (u16)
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
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT), OwnerID(NO_OBJECT_ID), Kind(0) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void AddLoot(const RPCServerLootRecord& record);
    WorldObjectID OwnerID;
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
    CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    void Dump(std::ostream& out) const override;
    // Copies the terminator too.
    void SetDisplayName(const wchar_t* source, unsigned int length);
    RPCFlatText NameA;
    RPCFlatText NameB;
    float Attitude = 0.0f;
    std::list< ::Reputation::Relation> Relations;
    unsigned char Flags = 0;
    unsigned int Target = 0; // ServerSetReputationInfo::VibeHandle
    ReputationGroupID Affiliation = NO_AFFILIATION; // NO_AFFILIATION is not sent
    int DisplayNameLength = 0; // with the terminator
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
    CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    WorldObjectID ObjID = NO_OBJECT_ID;
    GameArchetypeID ArchetypeNickname = NO_ARCHETYPE_ID;
    WorldObjectID OwnerID = NO_OBJECT_ID;
    unsigned short SubObjID = 0;
    Quaternion Orientation = {1.0f, 0.0f, 0.0f, 0.0f};
    Vector Position = {0.0f, 0.0f, 0.0f};
    Vector Velocity = {0.0f, 0.0f, 0.0f};
    Vector AngularVelocity = {0.0f, 0.0f, 0.0f};
    GameClientID OwnerPlayer = NO_CLIENT_ID; // not sent; 0 after Decode
};

// 0x3d. Wire: ObjectID, byte Flag, then the equipment list.
class CServerRemoteObjectCargoUpdatePacket : public CServerEquipListPacketBase
{
public:
    CServerRemoteObjectCargoUpdatePacket()
        : CServerEquipListPacketBase(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), Flag(0), ObjectID(NO_OBJECT_ID) {}
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override;
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override;
    unsigned char Flag;
    WorldObjectID ObjectID;
};
