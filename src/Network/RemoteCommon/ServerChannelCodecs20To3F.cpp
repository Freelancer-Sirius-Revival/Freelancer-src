// The wire codecs of the server packet types 0x20..0x3f, compiled into both remote DLLs. The
// equipment lists are in EquipmentCodecs.cpp.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs20To3F.h"
#include <climits>
#include <new>
#include <utility>

// Retail: 0x06beef60 (RemoteServer), 0x06b5ba90 (RemoteClient)
unsigned int CServerRequestCreateShipRespPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Success);
    stream.Put(ShipID);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bef080 (RemoteServer), 0x06b5bbb0 (RemoteClient)
unsigned int CServerRequestCreateShipRespPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Success);
    stream.Get(ShipID);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf21b0 (RemoteServer), 0x06b5e230 (RemoteClient)
unsigned int CServerAdjustAttitudePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(VibeHandle);
    stream.Put(Attitude);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf22d0 (RemoteServer), 0x06b5e350 (RemoteClient)
unsigned int CServerAdjustAttitudePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(VibeHandle);
    stream.Get(Attitude);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be55d0 (RemoteServer), 0x06b4aab0 (RemoteClient)
CServerCreateCounterPacket::CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER)
{
    ArchetypeNickname = 0;
    ObjID = 0;
    OwnerPlayer = 0;
    OwnerID = 0;
    SubObjID = SUBOBJ_ID_NONE;
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06bf1c40 (RemoteServer), 0x06b5dcc0 (RemoteClient)
unsigned int CServerCreateCounterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ArchetypeNickname);
    stream.Put(ObjID);
    stream.Put(OwnerPlayer);
    stream.Put(OwnerID);
    stream.Put(SubObjID);
    stream.Put(Orientation);
    stream.Put(Position);
    stream.Put(Velocity);
    stream.Put(AngularVelocity);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf1f30 (RemoteServer), 0x06b5dfb0 (RemoteClient)
unsigned int CServerCreateCounterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ArchetypeNickname);
    stream.Get(ObjID);
    stream.Get(OwnerPlayer);
    stream.Get(OwnerID);
    stream.Get(SubObjID);
    stream.Get(Orientation);
    stream.Get(Position);
    stream.Get(Velocity);
    stream.Get(AngularVelocity);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be4f60 (RemoteServer), 0x06b4a460 (RemoteClient)
CServerCreateGuidedPacket::CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// Retail: 0x06bef7e0 (RemoteServer), 0x06b5c310 (RemoteClient)
unsigned int CServerCreateGuidedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(Archetype::LargeIDToSmallID(ArchetypeNickname));
    stream.Put(OwnerID);
    stream.Put(SubObjID);
    stream.Put(TargetID);
    stream.Put(TargetSubObjID);
    stream.Put(ObjID);
    stream.Put(Position);
    RPCWirePutOrientation(stream, Orientation);
    return stream.FinishEncode(outLength);
}

// OwnerPlayer is not sent.
// Retail: 0x06befb10 (RemoteServer), 0x06b5c640 (RemoteClient)
unsigned int CServerCreateGuidedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    OwnerPlayer = 0;
    ArchetypeNickname = Archetype::SmallIDToLargeID(stream.Read<unsigned short>());
    stream.Get(OwnerID);
    stream.Get(SubObjID);
    stream.Get(TargetID);
    stream.Get(TargetSubObjID);
    stream.Get(ObjID);
    stream.Get(Position);
    RPCWireGetOrientation(stream, Orientation);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be5290 (RemoteServer), 0x06b4a790 (RemoteClient)
CServerSystemSwitchInPacket::CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// Retail: 0x06bf08a0 (RemoteServer), 0x06b5d3d0 (RemoteClient)
unsigned int CServerSystemSwitchInPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ShipID);
    stream.Put(JumpObjTypeBits);
    stream.Put(Position);
    stream.Put(Orientation);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf0a70 (RemoteServer), 0x06b5d5a0 (RemoteClient)
unsigned int CServerSystemSwitchInPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ShipID);
    stream.Get(JumpObjTypeBits);
    stream.Get(Position);
    stream.Get(Orientation);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be56b0 (RemoteServer), 0x06b4ab90 (RemoteClient)
CServerExplodeAsteroidMinePacket::CServerExplodeAsteroidMinePacket()
    : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE)
{
    MineID = 0;
    std::memset(&Position, 0, sizeof(Position));
}

// Retail: 0x06bdb9a0 (RemoteServer), 0x06b42c90 (RemoteClient)
unsigned int CServerExplodeAsteroidMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(MineID);
    stream.Put(Position);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bdbaf0 (RemoteServer), 0x06b42de0 (RemoteClient)
unsigned int CServerExplodeAsteroidMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(MineID);
    stream.Get(Position);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be5010 (RemoteServer), 0x06b4a510 (RemoteClient)
CServerItemTractoredPacket::CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED)
{
    LootID = 0;
    ShipID = 0;
    TractorEquipID = 0;
    UnitsTaken = 0;
}

// Retail: 0x06befe50 (RemoteServer), 0x06b5c980 (RemoteClient)
unsigned int CServerItemTractoredPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(LootID);
    stream.Put(ShipID);
    stream.Put(TractorEquipID);
    stream.Put(UnitsTaken);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06beffd0 (RemoteServer), 0x06b5cb00 (RemoteClient)
unsigned int CServerItemTractoredPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(LootID);
    stream.Get(ShipID);
    stream.Get(TractorEquipID);
    stream.Get(UnitsTaken);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be4920 (RemoteServer), 0x06b49e60 (RemoteClient)
CServerSetAddItemPacket::CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM)
{
    HardpointSize = 0;
    Mission = 0;
}

// Retail: 0x06b3cd50
void CServerSetAddItemPacket::SetHardpoint(const char* source, unsigned int length)
{
    if (length == 0 || source == nullptr) return;
    const unsigned int size = length + 1;
    HardpointSize = RPCWireCopyBlock(Hardpoint, source, size) ? size : 0;
}

// Retail: 0x06bee740 (RemoteServer), 0x06b3c850 (RemoteClient)
unsigned int CServerSetAddItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ArchID);
    stream.Put(ID);
    stream.Put(Count);
    stream.Put(Health);
    stream.Put(Equipped);
    stream.Put(Mission);
    stream.Put(AddResult);
    stream.Put(HardpointSize);
    stream.PutBytes(Hardpoint.get(), HardpointSize);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bee9c0 (RemoteServer), 0x06b3cad0 (RemoteClient)
unsigned int CServerSetAddItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ArchID);
    stream.Get(ID);
    stream.Get(Count);
    stream.Get(Health);
    stream.Get(Equipped);
    stream.Get(Mission);
    stream.Get(AddResult);
    stream.Get(HardpointSize);
    if (HardpointSize != 0)
    {
        RPCWireDecodeHardpoint(stream, HardpointSize, Hardpoint);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be64b0 (RemoteServer), 0x06b4b990 (RemoteClient)
CServerRequestSpaceScriptPacket::CServerRequestSpaceScriptPacket()
    : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT)
{
    ObjectID = 0;
}

// An empty name leaves the previous name. Name gets the terminator too.
// Retail: 0x06b44240
void CServerRequestSpaceScriptPacket::SetName(const char* source, unsigned int length)
{
    if (length == 0 || source == nullptr) return;
    Name.assign(source, source + length + 1);
}

// Retail: 0x06bf4780 (RemoteServer), 0x06b43f20 (RemoteClient)
unsigned int CServerRequestSpaceScriptPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    const unsigned int nameSize = (unsigned int)Name.size();
    stream.Put(nameSize);
    stream.PutBytes(Name.data(), nameSize);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf48f0
unsigned int CServerRequestSpaceScriptPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    const unsigned int nameSize = stream.Read<unsigned int>();
    if (nameSize != 0)
    {
        // The name must fit the receiver's name record and end with 0.
        if (nameSize > REQUEST_SPACE_SCRIPT_NAME_SIZE)
            stream.Fail(PACKET_DECODE_OVERRUN);
        RPCWireDecodeArray(stream, nameSize, Name);
        if (!stream.Failed() && Name.back() != '\0')
            stream.Fail(PACKET_DECODE_OVERRUN);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf3410 (RemoteServer), 0x06b5ebc0 (RemoteClient)
unsigned int CServerSetMissionObjectiveStatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(MissionID);
    stream.Put(ObjectiveIndex);
    stream.Put(State);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf3560 (RemoteServer), 0x06b5ed10 (RemoteClient)
unsigned int CServerSetMissionObjectiveStatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(MissionID);
    stream.Get(ObjectiveIndex);
    stream.Get(State);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf3b70 (RemoteServer), 0x06b5f320 (RemoteClient)
unsigned int CServerReplaceMissionObjectivePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(MissionID);
    stream.Put(ObjectiveIndex);
    stream.Put(TextSize);
    stream.PutBytes(TextData.get(), TextSize);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf3cf0 (RemoteServer), 0x06b5f4a0 (RemoteClient)
unsigned int CServerReplaceMissionObjectivePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(MissionID);
    stream.Get(ObjectiveIndex);
    RPCWireDecodeOwnedBlock(stream, TextSize, TextData);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be63e0 (RemoteServer), 0x06b4b8c0 (RemoteClient)
CServerSetMissionObjectivesPacket::CServerSetMissionObjectivesPacket()
    : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES)
{
    Count = 0;
}

// Retail: 0x06b44e20
void CServerSetMissionObjectivesPacket::PushObjective(RPCServerMissionObjectiveRecord&& record)
{
    Objectives.push_back(std::move(record));
    ++Count;
}

// Retail: 0x06bdac30
const RPCServerMissionObjectiveRecord* CServerSetMissionObjectivesPacket::ObjectiveAt(
    unsigned int index) const
{
    unsigned int at = 0;
    for (const RPCServerMissionObjectiveRecord& record : Objectives)
    {
        if (at == index) return &record;
        ++at;
    }
    return nullptr;
}

// Records go out only when Count is not 0; then the whole list goes out, not Count records.
// Retail: 0x06bdac60 (RemoteServer), 0x06b44ea0 (RemoteClient)
unsigned int CServerSetMissionObjectivesPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(MissionID);
    stream.Put(Count);
    stream.Put(MissionType);
    stream.Put(Title.Size);
    stream.PutBytes(Title.Data.get(), Title.Size);
    stream.Put(Description.Size);
    stream.PutBytes(Description.Data.get(), Description.Size);
    if (Count != 0)
    {
        for (const RPCServerMissionObjectiveRecord& record : Objectives)
        {
            stream.Put(record.State);
            stream.Put(record.Size);
            stream.PutBytes(record.Data.get(), record.Size);
        }
    }
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bdafa0
unsigned int CServerSetMissionObjectivesPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(MissionID);
    stream.Get(Count);
    stream.Get(MissionType);
    RPCWireDecodeOwnedBlock(stream, Title.Size, Title.Data);
    RPCWireDecodeOwnedBlock(stream, Description.Size, Description.Data);
    for (unsigned int index = 0; index < Count && !stream.Failed(); ++index)
    {
        RPCServerMissionObjectiveRecord& record = Objectives.emplace_back();
        stream.Get(record.State);
        RPCWireDecodeOwnedBlock(stream, record.Size, record.Data);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be70d0 (RemoteServer), 0x06b4c4d0 (RemoteClient)
CServerRepairObjectPacket::CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT)
{
    ObjectID = 0;
    EquipID = 0;
    Points = 0;
}

// Retail: 0x06bf7b50 (RemoteServer), 0x06b61970 (RemoteClient)
unsigned int CServerRepairObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(EquipID);
    stream.Put(Points);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf7ca0 (RemoteServer), 0x06b61ac0 (RemoteClient)
unsigned int CServerRepairObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(EquipID);
    stream.Get(Points);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf7dd0 (RemoteServer), 0x06b61bf0 (RemoteClient)
void CServerRepairObjectPacket::Dump(std::ostream& out) const
{
    out << "   Object ID  : " << ObjectID << "\n";
    out << "   Equip ID   : " << EquipID << "\n";
    out << "   Points     : " << Points << "\n";
}

// Retail: 0x06b44b40
void CServerCreateLootPacket::AddLoot(const RPCServerLootRecord& record)
{
    Loot.push_back(record);
}

// The count is cut to 8 bits. When it is 0 no record goes out, otherwise all of them. Velocity
// and Orientation are sent only in single player.
// Retail: 0x06bddfd0 (RemoteServer), 0x06b442a0 (RemoteClient)
unsigned int CServerCreateLootPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(OwnerID);
    stream.Put(Kind);
    const unsigned char count = (unsigned char)Loot.size();
    stream.Put(count);
    if (count != 0)
    {
        for (const RPCServerLootRecord& record : Loot)
        {
            stream.Put(record.LootID);
            stream.Put(Archetype::LargeIDToSmallID(record.ContentsNickname));
            stream.Put(record.ContentsHitPts);
            stream.Put(record.Units);
            stream.Put(Archetype::LargeIDToSmallID(record.ContainerNickname));
            stream.Put(record.HitPts);
            stream.Put(record.NameOverride);
            stream.Put(record.Position);
            if (SinglePlayer())
            {
                stream.Put(record.Velocity);
                stream.Put(record.Orientation);
            }
            stream.Put(record.MarkedBy);
            stream.Put(record.Temporary);
        }
    }
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bde430 (RemoteServer), 0x06b44700 (RemoteClient)
unsigned int CServerCreateLootPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(OwnerID);
    stream.Get(Kind);
    const unsigned char count = stream.Read<unsigned char>();
    for (unsigned char index = 0; index < count && !stream.Failed(); ++index)
    {
        RPCServerLootRecord& record = Loot.emplace_back();
        stream.Get(record.LootID);
        record.ContentsNickname = Archetype::SmallIDToLargeID(stream.Read<unsigned short>());
        stream.Get(record.ContentsHitPts);
        stream.Get(record.Units);
        record.ContainerNickname = Archetype::SmallIDToLargeID(stream.Read<unsigned short>());
        stream.Get(record.HitPts);
        stream.Get(record.NameOverride);
        stream.Get(record.Position);
        if (SinglePlayer())
        {
            stream.Get(record.Velocity);
            stream.Get(record.Orientation);
        }
        stream.Get(record.MarkedBy);
        stream.Get(record.Temporary);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be5a50 (RemoteServer), 0x06b4af30 (RemoteClient)
CServerSetReputationPacket::CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION)
{
    Attitude = 0.0f;
    Flags = 0;
    Target = 0;
    Affiliation = NO_AFFILIATION;
    DisplayNameLength = 0;
}

// The length includes the terminator.
// Retail: 0x06b3f670
void CServerSetReputationPacket::SetDisplayName(const wchar_t* source, unsigned int length)
{
    if (source == nullptr || length == 0) return;
    const unsigned int count = length + 1;
    if (!RPCWireCopyBlock(DisplayName, source, count)) return;
    DisplayNameLength = (int)count;
}

// Helpers local to this file.
namespace
{
    // A flattened FmtStr starts with its string id; 0 is an empty text.
    bool HasText(const RPCServerFlatTextBlock& block)
    {
        unsigned int stringID;
        std::memcpy(&stringID, block.Data.get(), sizeof(stringID));
        return stringID != 0;
    }
} // namespace

// Flags is computed anew on every call. Only single player sends the display name, the names and
// the relations; NameA and NameB must not be null then. More than 255 relations need a count of
// two bytes.
// Retail: 0x06bdd5e0 (RemoteServer), 0x06b3ee10 (RemoteClient)
unsigned int CServerSetReputationPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    unsigned int relationCount = 0;
    Flags = 0;
    if (Affiliation != NO_AFFILIATION)
    {
        Flags |= SET_REPUTATION_MASK_AFFILIATION;
    }
    if (SinglePlayer())
    {
        if (DisplayNameLength != 0)
        {
            Flags |= SET_REPUTATION_MASK_DISPLAY_NAME;
        }
        if (HasText(NameA) || HasText(NameB))
        {
            Flags |= SET_REPUTATION_MASK_NAMES;
        }
        relationCount = (unsigned int)Relations.size();
        if (relationCount != 0)
        {
            if ((int)relationCount > UCHAR_MAX)
            {
                Flags |= SET_REPUTATION_MASK_RELATIONS_WORD;
            }
            else
            {
                Flags |= SET_REPUTATION_MASK_RELATIONS_BYTE;
            }
        }
    }
    stream.Put(Flags);
    stream.Put(Target);
    if ((Flags & SET_REPUTATION_MASK_AFFILIATION) != 0)
    {
        stream.Put(Affiliation);
    }
    if ((Flags & SET_REPUTATION_MASK_DISPLAY_NAME) != 0)
    {
        stream.Put((unsigned char)DisplayNameLength);
        stream.PutBytes(DisplayName.get(), (unsigned int)DisplayNameLength << 1);
    }
    if ((Flags & SET_REPUTATION_MASK_NAMES) != 0)
    {
        stream.Put(NameA.Size);
        stream.PutBytes(NameA.Data.get(), NameA.Size);
        stream.Put(NameB.Size);
        stream.PutBytes(NameB.Data.get(), NameB.Size);
    }
    if (IsMPServer())
    {
        stream.Put(Attitude);
    }
    else if (relationCount != 0)
    {
        if ((Flags & SET_REPUTATION_MASK_RELATIONS_WORD) != 0)
            stream.Put((unsigned short)relationCount);
        else
            stream.Put((unsigned char)relationCount);
        for (const Reputation::Relation& relation : Relations)
        {
            stream.Put(relation.Feeling);
            stream.Put(relation.GroupID);
        }
    }
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bdda60 (RemoteServer), 0x06b3f290 (RemoteClient)
unsigned int CServerSetReputationPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(Flags);
    stream.Get(Target);
    if ((Flags & SET_REPUTATION_MASK_AFFILIATION) != 0)
    {
        stream.Get(Affiliation);
    }
    else
    {
        Affiliation = NO_AFFILIATION;
    }
    if (SinglePlayer())
    {
        if ((Flags & SET_REPUTATION_MASK_DISPLAY_NAME) != 0)
        {
            DisplayNameLength = stream.Read<signed char>();
            RPCWireDecodeDisplayName(stream, (unsigned int)DisplayNameLength, DisplayName);
        }
        else
        {
            DisplayNameLength = 0;
        }
        unsigned int count = 0;
        const bool failedBeforeNames = stream.Failed();
        if ((Flags & SET_REPUTATION_MASK_NAMES) != 0)
        {
            RPCWireDecodeOwnedBlock(stream, NameA.Size, NameA.Data);
            RPCWireDecodeOwnedBlock(stream, NameB.Size, NameB.Data);
        }
        if ((Flags & SET_REPUTATION_MASK_RELATIONS_WORD) != 0)
            count = stream.Read<unsigned short>();
        else if ((Flags & SET_REPUTATION_MASK_RELATIONS_BYTE) != 0)
            count = stream.Read<unsigned char>();
        else if (!failedBeforeNames)
            // A failed name block fails the packet only when relations follow.
            MarshalError = 0;
        for (unsigned int index = 0; index < count && !stream.Failed(); ++index)
        {
            Reputation::Relation& relation = Relations.emplace_back();
            stream.Get(relation.Feeling);
            stream.Get(relation.GroupID);
        }
    }
    else
    {
        stream.Get(Attitude);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bddf70 (RemoteServer), 0x06b3f7c0 (RemoteClient)
void CServerSetReputationPacket::Dump(std::ostream& out) const
{
    out << "   Target     : " << Target << "\n";
    out << "   Affiliation: " << Affiliation << "\n";
}

// Retail: 0x06b43920
void CServerSetGroupFeelingsPacket::SetName(const char* source, unsigned int size)
{
    Name.assign(source, source + size);
}

// No count is written although Decode reads one (see the class).
// Retail: 0x06bdcfa0 (RemoteServer), 0x06b43960 (RemoteClient)
unsigned int CServerSetGroupFeelingsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int nameSize = (unsigned int)Name.size();
    stream.Put(nameSize);
    stream.PutBytes(Name.data(), nameSize);
    if ((unsigned short)Relations.size() > 0)
    {
        for (const Reputation::Relation& relation : Relations)
        {
            stream.Put(relation.Feeling);
            stream.Put(relation.GroupID);
        }
    }
    return stream.FinishEncode(outLength);
}

// Reads a u16 count before the relations, which Encode does not write.
// Retail: 0x06bdd150 (RemoteServer), 0x06b43b10 (RemoteClient)
unsigned int CServerSetGroupFeelingsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    const unsigned int nameSize = stream.Read<unsigned int>();
    // The receiver copies the name into the 16 characters of ServerSetGroupFeelingsInfo, so a
    // longer one is refused.
    if (nameSize > sizeof(ServerSetGroupFeelingsInfo::Name))
        stream.Fail(PACKET_DECODE_OVERRUN);
    if (nameSize > 0)
        RPCWireDecodeArray(stream, nameSize, Name);
    const unsigned short count = stream.Read<unsigned short>();
    for (unsigned short index = 0; index < count && !stream.Failed(); ++index)
    {
        Reputation::Relation& relation = Relations.emplace_back();
        stream.Get(relation.Feeling);
        stream.Get(relation.GroupID);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be5500 (RemoteServer), 0x06b4a9e0 (RemoteClient)
CServerCreateMinePacket::CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE)
{
    ObjID = 0;
    ArchetypeNickname = 0;
    OwnerID = 0;
    SubObjID = 0;
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
    Position = {0.0f, 0.0f, 0.0f};
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
    OwnerPlayer = 0;
}

// Orientation, Velocity and AngularVelocity are sent only in single player.
// Retail: 0x06bf16c0 (RemoteServer), 0x06b5d740 (RemoteClient)
unsigned int CServerCreateMinePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjID);
    stream.Put(Archetype::LargeIDToSmallID(ArchetypeNickname));
    stream.Put(OwnerID);
    stream.Put(SubObjID);
    stream.Put(Position);
    if (SinglePlayer())
    {
        stream.Put(Orientation);
        stream.Put(Velocity);
        stream.Put(AngularVelocity);
    }
    return stream.FinishEncode(outLength);
}

// OwnerPlayer is not sent.
// Retail: 0x06bf19c0 (RemoteServer), 0x06b5da40 (RemoteClient)
unsigned int CServerCreateMinePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjID);
    ArchetypeNickname = Archetype::SmallIDToLargeID(stream.Read<unsigned short>());
    stream.Get(OwnerID);
    stream.Get(SubObjID);
    stream.Get(Position);
    if (SinglePlayer())
    {
        stream.Get(Orientation);
        stream.Get(Velocity);
        stream.Get(AngularVelocity);
    }
    OwnerPlayer = 0;
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bda7f0 (RemoteServer), 0x06b454c0 (RemoteClient)
unsigned int CServerRemoteObjectCargoUpdatePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(Flag);
    EncodeEquipment(stream);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bda920 (RemoteServer), 0x06b455f0 (RemoteClient)
unsigned int CServerRemoteObjectCargoUpdatePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(Flag);
    DecodeEquipment(stream);
    return stream.FinishDecode(outLength);
}
