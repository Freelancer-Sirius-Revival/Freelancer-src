// The wire codecs of the server packet types 0x01..0x1f, compiled into both remote DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs01To1F.h"
#include "Common/EquipDesc.h"
#include "Decomp/BitCast.h"
#include <algorithm>
#include <cstring>
#include <new>
#include <string>
#include <vector>

void CConnectResponsePacket::Dump(std::ostream& out) const
{
    out << "   Client ID: " << Value << "\n";
}

void CLoginResponsePacket::Dump(std::ostream& out) const
{
    // Prints a character, not a number.
    out << "   Result   : " << Value << "\n";
}

// The count is the low word of the list's size.
// Retail: 0x06bdb450 (RemoteServer), 0x06b3e780 (RemoteClient)
unsigned int CDAPDamageSpaceObj::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(Damage.Destroyed);
    stream.Put(Damage.Cause);
    stream.Put(Damage.InflictorID);
    stream.Put((unsigned short)Damage.Entries.size());
    for (const DamageEntry& entry : Damage.Entries)
    {
        stream.Put(entry.SubObjID);
        stream.Put((unsigned char)entry.Fate);
        stream.Put(entry.HitPts);
    }
    return stream.FinishEncode(outLength);
}

// Appends to Damage.Entries. Destroyed is not reduced to 0 or 1.
// Retail: 0x06bdb690 (RemoteServer), 0x06b3e9c0 (RemoteClient)
unsigned int CDAPDamageSpaceObj::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(Damage.Destroyed);
    stream.Get(Damage.Cause);
    stream.Get(Damage.InflictorID);
    const unsigned short count = stream.Read<unsigned short>();
    for (unsigned int index = 0; index < count && !stream.Failed(); ++index)
    {
        DamageEntry& entry = Damage.Entries.emplace_back();
        ++Damage.Count;
        stream.Get(entry.SubObjID);
        entry.Fate = (DamageEntry::SubObjFate)stream.Read<unsigned char>();
        stream.Get(entry.HitPts);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf03e0 (RemoteServer), 0x06b5cf10 (RemoteClient)
unsigned int CServerDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(DestroyType);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf0500 (RemoteServer), 0x06b5d030 (RemoteClient)
unsigned int CServerDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(DestroyType);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be5e00 (RemoteServer), 0x06b4b2e0 (RemoteClient)
CServerLaunchPacket::CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

// Retail: 0x06bf2fc0 (RemoteServer), 0x06b5e770 (RemoteClient)
unsigned int CServerLaunchPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ShipID);
    stream.Put(LaunchObjID);
    stream.Put(LaunchPosIndex);
    stream.Put(Position);
    stream.Put(Orientation);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf31c0 (RemoteServer), 0x06b5e970 (RemoteClient)
unsigned int CServerLaunchPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ShipID);
    stream.Get(LaunchObjID);
    stream.Get(LaunchPosIndex);
    stream.Get(Position);
    stream.Get(Orientation);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf3360 (RemoteServer), 0x06b5eb10 (RemoteClient)
void CServerLaunchPacket::Dump(std::ostream& out) const
{
    out << "   X: " << Position.x << "\n";
    out << "   Y: " << Position.y << "\n";
    out << "   Z: " << Position.z << "\n";
}

// Retail: 0x06bf4aa0 (RemoteServer), 0x06b5fed0 (RemoteClient)
unsigned int CServerCharSelectVerifiedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(RepInstance);
    stream.Put(Time);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf4bc0 (RemoteServer), 0x06b5fff0 (RemoteClient)
unsigned int CServerCharSelectVerifiedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(RepInstance);
    stream.Get(Time);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf4cd0 (RemoteServer), 0x06b60100 (RemoteClient)
void CServerCharSelectVerifiedPacket::Dump(std::ostream& out) const
{
    out << "   RepInstance: " << RepInstance << " time: " << Time << "\n";
}

// Retail: 0x06bf0130 (RemoteServer), 0x06b5cc60 (RemoteClient)
unsigned int CServerActivateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(Activate);
    stream.Put(ActivateParam);
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf0280 (RemoteServer), 0x06b5cdb0 (RemoteClient)
unsigned int CServerActivateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(Activate);
    stream.Get(ActivateParam);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06be5340
CServerCreateShipPacket::CServerCreateShipPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESHIP), UsingTradelane(0), Throttle(0.0f), OwnerPlayer(0),
      GroupNameID(0), ReputationRank(0), GroupID(0), NameASize(0),
      NameBSize(0), DisplayNameLength(0), Affiliation(0), Attitude(0.0f), MarkedBy(0)
{
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
}

// In multiplayer a player's ship carries its display name, any other ship two formatted names.
// Retail: 0x06bf0da0 (RemoteServer), 0x06b3f9b0 (RemoteClient)
unsigned int CServerCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    EncodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (UsingTradelane != 0) flags = CREATE_SHIP_FLAG_USING_TRADELANE;
    if (OwnerPlayer != 0) flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;
    if (MarkedBy != 0) flags |= CREATE_SHIP_FLAG_MARKED_BY;
    stream.Put(flags);
    stream.Put(Velocity);
    RPCWirePutUnit(stream, Throttle);
    stream.Put(GroupNameID);
    stream.Put(ReputationRank);
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0)
    {
        stream.Put((unsigned char)OwnerPlayer);
        stream.Put(GroupID);
        if (!SinglePlayer())
        {
            // The low byte of the length, then all characters.
            stream.Put((unsigned char)DisplayNameLength);
            stream.PutBytes(DisplayName.get(), (unsigned int)DisplayNameLength << 1);
        }
    }
    else if (!SinglePlayer())
    {
        stream.Put(NameASize);
        stream.PutBytes(NameA.get(), NameASize);
        stream.Put(NameBSize);
        stream.PutBytes(NameB.get(), NameBSize);
    }
    if (!SinglePlayer())
    {
        stream.Put(Affiliation);
        RPCWirePutUnit(stream, Attitude);
    }
    return stream.FinishEncode(outLength);
}

// Retail: 0x06bf12d0 (RemoteServer), 0x06b3fee0 (RemoteClient)
unsigned int CServerCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    DecodeCreateObject(stream, Object);
    const unsigned char flags = stream.Read<unsigned char>();
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) UsingTradelane = 1;
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) MarkedBy = 1;
    stream.Get(Velocity);
    RPCWireGetUnit(stream, Throttle);
    stream.Get(GroupNameID);
    stream.Get(ReputationRank);
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0)
    {
        OwnerPlayer = stream.Read<unsigned char>();
        stream.Get(GroupID);
        if (!SinglePlayer())
        {
            // A length byte of 0x80 or more becomes negative and is refused.
            DisplayNameLength = stream.Read<signed char>();
            RPCWireDecodeDisplayName(stream, (unsigned int)DisplayNameLength, DisplayName);
        }
    }
    else if (!SinglePlayer())
    {
        RPCWireDecodeOwnedBlock(stream, NameASize, NameA);
        RPCWireDecodeOwnedBlock(stream, NameBSize, NameB);
    }
    if (!SinglePlayer())
    {
        stream.Get(Affiliation);
        RPCWireGetUnit(stream, Attitude);
    }
    return stream.FinishDecode(outLength);
}

RPCServerCharacterRecord::RPCServerCharacterRecord()
    : IsRestart(0), IsAutoSave(0), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
      ShipArchetype(0), Money(0), SystemID(0), BaseID(0), LocationID(0),
      VoiceID(0), Rank(0), UnusedZero(0), HullStatus(0.0f), NumKills(0),
      NumMissionFailures(0), NumMissionSuccesses(0)
{
    Name.Buffer[0] = '\0';
}

// Helpers local to this file.
namespace
{
    // A count outside the accessory slots is limited, a negative one to 0.
    RPCServerCostume ToRecordCostume(const Costume& source)
    {
        RPCServerCostume costume;
        costume.Head = source.PartIDs[COSTUME_HEAD];
        costume.Body = source.PartIDs[COSTUME_BODY];
        costume.LeftHand = source.PartIDs[COSTUME_LEFT_HAND];
        costume.RightHand = source.PartIDs[COSTUME_RIGHT_HAND];
        costume.Count = (int)source.AccessoryCount;
        if (costume.Count < 0)
            costume.Count = 0;
        else if (costume.Count > (int)COSTUME_ACCESSORY_CAPACITY)
            costume.Count = (int)COSTUME_ACCESSORY_CAPACITY;
        for (int index = 0; index < costume.Count; ++index)
        {
            costume.IDs[index] = source.AccessoryIDs[index];
        }
        return costume;
    }

    // Without a costume dest stays unchanged.
    void FromRecordCostume(Costume& dest, const std::optional<RPCServerCostume>& costume)
    {
        if (!costume.has_value())
        {
            return;
        }
        dest.PartIDs[COSTUME_HEAD] = costume->Head;
        dest.PartIDs[COSTUME_BODY] = costume->Body;
        dest.PartIDs[COSTUME_LEFT_HAND] = costume->LeftHand;
        dest.PartIDs[COSTUME_RIGHT_HAND] = costume->RightHand;
        dest.AccessoryCount = (unsigned int)costume->Count;
        for (int index = 0; index < costume->Count; ++index)
        {
            dest.AccessoryIDs[index] = costume->IDs[index];
        }
    }
} // namespace

void RPCServerCharacterRecord::FillFromInfo(const CharacterSet::CharacterInfo* source)
{
    Name = source->ID;
    IsRestart = source->IsRestart;
    IsAutoSave = source->IsAutoSave;
    CharacterName = source->Name;
    Description = source->Description;
    DescripStrID = source->DescripStrID;
    TimestampLow = source->TimestampLow;
    TimestampHigh = source->TimestampHigh;
    ShipArchetype = source->ShipArchetype;
    Money = (unsigned int)source->Money;
    SystemID = source->SystemID;
    VoiceID = source->VoiceID;
    Rank = source->Rank;
    BaseID = source->BaseID;
    LocationID = source->LocationID;
    BitCopy(HullStatus, source->HullStatus);
    NumKills = (unsigned int)source->NumKills;
    NumMissionFailures = (unsigned int)source->NumMissionFailures;
    NumMissionSuccesses = (unsigned int)source->NumMissionSuccesses;
    ComCostume = ToRecordCostume(source->ComCostume);
    BaseCostume = ToRecordCostume(source->BaseCostume);
    std::vector<const EquipDesc*> items;
    for (const EquipDesc& item : source->Equipment)
    {
        items.push_back(&item);
    }
    if (items.size() > CHARACTER_INFO_MAX_ITEMS)
    {
        // Only cargo is left out as long as the mounted items fit.
        std::stable_partition(items.begin(), items.end(),
            [](const EquipDesc* item) { return item->Equipped; });
        items.resize(CHARACTER_INFO_MAX_ITEMS);
    }
    for (const EquipDesc* item : items)
    {
        Equipment.push_back(RPCMakeEquipWireRecord(*item, HardpointRule::ALWAYS, true));
    }
    CollisionGroups = source->CollisionGroups;
}

void RPCServerCharacterRecord::FillInfo(CharacterSet::CharacterInfo* dest) const
{
    dest->ID = Name;
    dest->IsRestart = IsRestart != 0;
    dest->IsAutoSave = IsAutoSave != 0;
    dest->Name = CharacterName;
    dest->Description = Description;
    dest->DescripStrID = DescripStrID;
    dest->TimestampLow = TimestampLow;
    dest->TimestampHigh = TimestampHigh;
    dest->ShipArchetype = ShipArchetype;
    dest->Money = (int)Money;
    dest->VoiceID = VoiceID;
    dest->Rank = Rank;
    dest->BaseID = BaseID;
    dest->LocationID = LocationID;
    dest->SystemID = SystemID;
    BitCopy(dest->HullStatus, HullStatus);
    dest->NumKills = (int)NumKills;
    dest->NumMissionFailures = (int)NumMissionFailures;
    dest->NumMissionSuccesses = (int)NumMissionSuccesses;
    FromRecordCostume(dest->ComCostume, ComCostume);
    FromRecordCostume(dest->BaseCostume, BaseCostume);
    for (const RPCEquipWireRecord& record : Equipment)
    {
        dest->Equipment.Add(EquipDesc());
        RPCApplyEquipWireRecord(record, dest->Equipment.Back(), true);
    }
    dest->CollisionGroups = CollisionGroups;
}

// Helpers local to this file.
namespace
{
    // Wire: length word in characters, then the characters. A text that does not fit fails before
    // the copy, so the caller can try again with a larger buffer.
    void RPCServerPutWideText(RPCWireStream& stream, const std::wstring& text)
    {
        const unsigned short length = (unsigned short)text.size();
        stream.Put(length);
        stream.PutBytes(text.c_str(), length * sizeof(wchar_t));
    }

    // Wire: a byte that says whether the costume follows, then the costume.
    void RPCServerPutCostume(RPCWireStream& stream, const std::optional<RPCServerCostume>& costume)
    {
        stream.Put((unsigned char)costume.has_value());
        if (!costume.has_value()) return;
        stream.Put(costume->Body);
        stream.Put(costume->Head);
        stream.Put(costume->LeftHand);
        stream.Put(costume->RightHand);
        stream.Put(costume->Count);
        stream.PutBytes(costume->IDs, (unsigned int)costume->Count * sizeof(costume->IDs[0]));
    }
} // namespace

// The numbers of characters and equipment items are one byte each. SaveFailureCount follows the
// whole list.
// Retail: 0x06be00e0 (RemoteServer), 0x06b41aa0 (RemoteClient)
unsigned int CDAPCharacterInfo::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned char count = (unsigned char)Records.size();
    stream.Put(count);
    // The count is cut to 8 bits, but every record goes out, unless the cut count is 0.
    if (count != 0)
    {
        for (const RPCServerCharacterRecord& record : Records)
        {
            const unsigned short nameLength =
                (unsigned short)std::strlen(record.Name.Buffer);
            stream.Put(nameLength);
            stream.PutBytes(record.Name.Buffer, nameLength);
            stream.Put(record.IsRestart);
            stream.Put(record.IsAutoSave);
            RPCServerPutWideText(stream, record.CharacterName);
            RPCServerPutWideText(stream, record.Description);
            stream.Put(record.DescripStrID);
            stream.Put(record.TimestampHigh);
            stream.Put(record.TimestampLow);
            stream.Put(record.ShipArchetype);
            stream.Put(record.Money);
            stream.Put(record.SystemID);
            stream.Put(record.BaseID);
            stream.Put(record.LocationID);
            stream.Put(record.VoiceID);
            stream.Put(record.Rank);
            stream.Put(record.UnusedZero);
            stream.Put(record.HullStatus);
            stream.Put(record.NumKills);
            stream.Put(record.NumMissionFailures);
            stream.Put(record.NumMissionSuccesses);
            RPCServerPutCostume(stream, record.ComCostume);
            RPCServerPutCostume(stream, record.BaseCostume);
            // FillFromInfo takes at most CHARACTER_INFO_MAX_ITEMS items.
            stream.Put((unsigned char)record.Equipment.size());
            for (const RPCEquipWireRecord& equipRecord : record.Equipment)
            {
                stream.Put(equipRecord.Count);
                stream.Put(equipRecord.Health);
                stream.Put(equipRecord.ArchID);
                stream.Put(equipRecord.ID);
                stream.Put(equipRecord.Equipped);
                stream.Put(equipRecord.Mission);
                stream.Put(equipRecord.HardpointSize);
                stream.PutBytes(equipRecord.Hardpoint.get(), equipRecord.HardpointSize);
            }
            stream.Put((unsigned int)record.CollisionGroups.size());
            for (const CollisionGroupDesc& group : record.CollisionGroups)
            {
                stream.Put(group.ID);
                stream.Put(group.Health);
            }
        }
    }
    stream.Put(SaveFailureCount);
    return stream.FinishEncode(outLength);
}

// Helpers local to this file.
namespace
{
    void RPCServerGetWideText(RPCWireStream& stream, std::wstring& text)
    {
        const unsigned short length = stream.Read<unsigned short>();
        text.assign(length, L' ');
        stream.GetBytes(text.data(), length * sizeof(wchar_t));
    }

    void RPCServerGetCostume(RPCWireStream& stream, std::optional<RPCServerCostume>& outCostume)
    {
        if (stream.Read<unsigned char>() == 0) return;
        RPCServerCostume& costume = outCostume.emplace();
        stream.Get(costume.Body);
        stream.Get(costume.Head);
        stream.Get(costume.LeftHand);
        stream.Get(costume.RightHand);
        const unsigned int count = stream.Read<unsigned int>();
        // A count above the eight accessory slots is refused.
        if (count > COSTUME_ACCESSORY_CAPACITY)
        {
            stream.Fail(PACKET_DECODE_OVERRUN);
            return;
        }
        costume.Count = (int)count;
        stream.GetBytes(costume.IDs, count * sizeof(costume.IDs[0]));
    }
} // namespace

// Retail: 0x06bdebe0 (RemoteServer), 0x06b40500 (RemoteClient)
unsigned int CDAPCharacterInfo::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    const unsigned char count = stream.Read<unsigned char>();
    for (unsigned short index = 0; index < count && !stream.Failed(); ++index)
    {
        RPCServerCharacterRecord& record = Records.emplace_back();
        const unsigned short nameLength = stream.Read<unsigned short>();
        // The name must fit Name with its terminator.
        if (nameLength >= sizeof(record.Name.Buffer))
        {
            stream.Fail(PACKET_DECODE_NAME_TOO_LONG);
            break;
        }
        stream.GetBytes(record.Name.Buffer, nameLength);
        record.Name.Buffer[nameLength] = '\0';
        stream.Get(record.IsRestart);
        stream.Get(record.IsAutoSave);
        RPCServerGetWideText(stream, record.CharacterName);
        RPCServerGetWideText(stream, record.Description);
        stream.Get(record.DescripStrID);
        stream.Get(record.TimestampHigh);
        stream.Get(record.TimestampLow);
        stream.Get(record.ShipArchetype);
        stream.Get(record.Money);
        stream.Get(record.SystemID);
        stream.Get(record.BaseID);
        stream.Get(record.LocationID);
        stream.Get(record.VoiceID);
        stream.Get(record.Rank);
        stream.Get(record.UnusedZero);
        stream.Get(record.HullStatus);
        stream.Get(record.NumKills);
        stream.Get(record.NumMissionFailures);
        stream.Get(record.NumMissionSuccesses);
        RPCServerGetCostume(stream, record.ComCostume);
        RPCServerGetCostume(stream, record.BaseCostume);
        const unsigned char equipmentCount = stream.Read<unsigned char>();
        for (unsigned short item = 0; item < equipmentCount && !stream.Failed(); ++item)
        {
            RPCEquipWireRecord& equipRecord = record.Equipment.emplace_back();
            stream.Get(equipRecord.Count);
            stream.Get(equipRecord.Health);
            stream.Get(equipRecord.ArchID);
            stream.Get(equipRecord.ID);
            stream.Get(equipRecord.Equipped);
            stream.Get(equipRecord.Mission);
            stream.Get(equipRecord.HardpointSize);
            RPCWireDecodeHardpoint(stream, equipRecord.HardpointSize, equipRecord.Hardpoint);
        }
        const unsigned int groupCount = stream.Read<unsigned int>();
        for (unsigned int index = 0; index < groupCount && !stream.Failed(); ++index)
        {
            CollisionGroupDesc& group = record.CollisionGroups.emplace_back();
            stream.Get(group.ID);
            stream.Get(group.Health);
        }
    }
    stream.Get(SaveFailureCount);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bdea20 (RemoteServer), 0x06b40340 (RemoteClient)
void CDAPCharacterInfo::Dump(std::ostream& out) const
{
    if (Records.size() != 0)
    {
        out << "   Num Characters : " << (unsigned int)Records.size() << "\n";
    }
}
