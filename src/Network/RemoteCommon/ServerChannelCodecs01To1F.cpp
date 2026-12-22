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
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.Destroyed, sizeof(Damage.Destroyed))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.Cause, sizeof(Damage.Cause))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.InflictorID, sizeof(Damage.InflictorID))) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = (unsigned short)Damage.Entries.size();
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    for (const DamageEntry& entry : Damage.Entries)
    {
        if (!stream.Put(&entry.SubObjID, sizeof(entry.SubObjID))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char fate = (unsigned char)entry.Fate;
        if (!stream.Put(&fate, sizeof(fate))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&entry.HitPts, sizeof(entry.HitPts))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// Appends to Damage.Entries. Destroyed is not reduced to 0 or 1.
// Retail: 0x06bdb690 (RemoteServer), 0x06b3e9c0 (RemoteClient)
unsigned int CDAPDamageSpaceObj::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&Damage.Destroyed, sizeof(Damage.Destroyed))) return MarshalError;
    if (!stream.Get(&Damage.Cause, sizeof(Damage.Cause))) return MarshalError;
    if (!stream.Get(&Damage.InflictorID, sizeof(Damage.InflictorID))) return MarshalError;
    unsigned short count = 0;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    for (unsigned int index = 0; index < (unsigned int)count; ++index)
    {
        DamageEntry entry;
        if (!stream.Get(&entry.SubObjID, sizeof(entry.SubObjID))) return MarshalError;
        unsigned char fate = 0;
        if (!stream.Get(&fate, sizeof(fate))) return MarshalError;
        if (!stream.Get(&entry.HitPts, sizeof(entry.HitPts))) return MarshalError;
        entry.Fate = (DamageEntry::SubObjFate)(unsigned int)fate;
        Damage.Entries.push_back(entry);
        ++Damage.Count;
    }
    return stream.Finish(outLength, false);
}

// Retail: 0x06bf03e0 (RemoteServer), 0x06b5cf10 (RemoteClient)
unsigned int CServerDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&DestroyType, sizeof(DestroyType))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf0500 (RemoteServer), 0x06b5d030 (RemoteClient)
unsigned int CServerDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&DestroyType, sizeof(DestroyType))) return MarshalError;
    return stream.Finish(outLength, false);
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
    if (!stream.Put(&ShipID, sizeof(ShipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&LaunchObjID, sizeof(LaunchObjID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&LaunchPosIndex, sizeof(LaunchPosIndex))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, sizeof(Position))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Orientation, sizeof(Orientation))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf31c0 (RemoteServer), 0x06b5e970 (RemoteClient)
unsigned int CServerLaunchPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ShipID, sizeof(ShipID))) return MarshalError;
    if (!stream.Get(&LaunchObjID, sizeof(LaunchObjID))) return MarshalError;
    if (!stream.Get(&LaunchPosIndex, sizeof(LaunchPosIndex))) return MarshalError;
    if (!stream.Get(&Position, sizeof(Position))) return MarshalError;
    if (!stream.Get(&Orientation, sizeof(Orientation))) return MarshalError;
    return stream.Finish(outLength, false);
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
    if (!stream.Put(&RepInstance, sizeof(RepInstance))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Time, sizeof(Time))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf4bc0 (RemoteServer), 0x06b5fff0 (RemoteClient)
unsigned int CServerCharSelectVerifiedPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&RepInstance, sizeof(RepInstance))) return MarshalError;
    if (!stream.Get(&Time, sizeof(Time))) return MarshalError;
    return stream.Finish(outLength, false);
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
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Activate, sizeof(Activate))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ActivateParam, sizeof(ActivateParam))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf0280 (RemoteServer), 0x06b5cdb0 (RemoteClient)
unsigned int CServerActivateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&Activate, sizeof(Activate))) return MarshalError;
    if (!stream.Get(&ActivateParam, sizeof(ActivateParam))) return MarshalError;
    return stream.Finish(outLength, false);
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
    // A failure is reported by the next Put.
    EncodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (UsingTradelane != 0) flags = CREATE_SHIP_FLAG_USING_TRADELANE;
    if (OwnerPlayer != 0) flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;
    if (MarkedBy != 0) flags |= CREATE_SHIP_FLAG_MARKED_BY;
    if (!stream.Put(&flags, sizeof(flags))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Velocity, sizeof(Velocity))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char throttleByte = RPCServerQuantize127(&Throttle);
    if (!stream.Put(&throttleByte, sizeof(throttleByte))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&GroupNameID, sizeof(GroupNameID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ReputationRank, sizeof(ReputationRank))) return PACKET_ENCODE_OVERFLOW;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0)
    {
        const unsigned char owner = (unsigned char)OwnerPlayer;
        if (!stream.Put(&owner, sizeof(owner))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&GroupID, sizeof(GroupID))) return PACKET_ENCODE_OVERFLOW;
        if (!SinglePlayer())
        {
            // The low byte of the length, then all characters.
            const unsigned char length = (unsigned char)DisplayNameLength;
            if (!stream.Put(&length, sizeof(length))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(DisplayName.get(),
                    (unsigned int)DisplayNameLength << 1))
                return PACKET_ENCODE_OVERFLOW;
        }
    }
    else if (!SinglePlayer())
    {
        if (!stream.Put(&NameASize, sizeof(NameASize))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(NameA.get(), NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameBSize, sizeof(NameBSize))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(NameB.get(), NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer())
    {
        if (!stream.Put(&Affiliation, sizeof(Affiliation))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char attitudeByte = RPCServerQuantize127(&Attitude);
        if (!stream.Put(&attitudeByte, sizeof(attitudeByte))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bf12d0 (RemoteServer), 0x06b3fee0 (RemoteClient)
unsigned int CServerCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // A failure is reported by the next Get.
    DecodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (!stream.Get(&flags, sizeof(flags))) return MarshalError;
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) UsingTradelane = 1;
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) MarkedBy = 1;
    if (!stream.Get(&Velocity, sizeof(Velocity))) return MarshalError;
    unsigned char throttleByte = 0;
    if (!stream.Get(&throttleByte, sizeof(throttleByte))) return MarshalError;
    RPCServerExpand127(throttleByte, &Throttle);
    if (!stream.Get(&GroupNameID, sizeof(GroupNameID))) return MarshalError;
    if (!stream.Get(&ReputationRank, sizeof(ReputationRank))) return MarshalError;
    if ((flags & CREATE_SHIP_FLAG_OWNER_PLAYER) != 0)
    {
        unsigned char owner = 0;
        if (!stream.Get(&owner, sizeof(owner))) return MarshalError;
        OwnerPlayer = (unsigned int)owner;
        if (!stream.Get(&GroupID, sizeof(GroupID))) return MarshalError;
        if (!SinglePlayer())
        {
            unsigned char length = 0;
            if (!stream.Get(&length, sizeof(length))) return MarshalError;
            // A length byte of 0x80 or more becomes negative and fails the test below.
            DisplayNameLength = (int)(signed char)length;
            const unsigned int bytes = (unsigned int)DisplayNameLength * sizeof(wchar_t);
            // Tested before the allocation.
            if (!RPCWireFits(*this, bytes)) MarshalError = PACKET_DECODE_OVERRUN;
            if (MarshalError != 0) return MarshalError;
            DisplayName.reset(new (std::nothrow) wchar_t[(unsigned int)DisplayNameLength + 1]);
            if (DisplayName == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(DisplayName.get(), bytes)) return MarshalError;
            DisplayName[DisplayNameLength] = L'\0';
        }
    }
    else if (!SinglePlayer())
    {
        // A failure is reported by the next Get.
        RPCWireDecodeOwnedBlock(*this, stream, NameASize, NameA);
        RPCWireDecodeOwnedBlock(*this, stream, NameBSize, NameB);
    }
    if (!SinglePlayer())
    {
        if (!stream.Get(&Affiliation, sizeof(Affiliation))) return MarshalError;
        unsigned char attitudeByte = 0;
        if (!stream.Get(&attitudeByte, sizeof(attitudeByte))) return MarshalError;
        RPCServerExpand127(attitudeByte, &Attitude);
    }
    return stream.Finish(outLength, false);
}

RPCServerCharacterRecord::RPCServerCharacterRecord()
    : IsRestart(0), IsAutoSave(0), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
      ShipArchetype(0), Money(0), SystemID(0), BaseID(0), LocationID(0),
      VoiceID(0), Rank(0), Field_0x24c(0), HullStatus(0.0f), NumKills(0),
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
    bool RPCServerPutWideText(RPCWireStream& stream, const std::wstring& text)
    {
        const unsigned short length = (unsigned short)text.size();
        if (!stream.Put(&length, sizeof(length))) return false;
        return stream.Put(text.c_str(), (unsigned int)length * sizeof(wchar_t));
    }

    // Wire: a byte that says whether the costume follows, then the costume.
    bool RPCServerPutCostume(RPCWireStream& stream, const std::optional<RPCServerCostume>& costume)
    {
        const unsigned char present = costume.has_value() ? 1u : 0u;
        if (!stream.Put(&present, sizeof(present))) return false;
        if (!costume.has_value()) return true;
        if (!stream.Put(&costume->Body, sizeof(costume->Body))) return false;
        if (!stream.Put(&costume->Head, sizeof(costume->Head))) return false;
        if (!stream.Put(&costume->LeftHand, sizeof(costume->LeftHand))) return false;
        if (!stream.Put(&costume->RightHand, sizeof(costume->RightHand))) return false;
        if (!stream.Put(&costume->Count, sizeof(costume->Count))) return false;
        return stream.Put(costume->IDs, (unsigned int)costume->Count * sizeof(costume->IDs[0]));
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
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    // The count is cut to 8 bits, but every record goes out, unless the cut count is 0.
    if (count != 0)
    {
        for (const RPCServerCharacterRecord& record : Records)
        {
            const unsigned short nameLength =
                (unsigned short)std::strlen(record.Name.Buffer);
            if (!stream.Put(&nameLength, sizeof(nameLength))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(record.Name.Buffer, nameLength)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.IsRestart, sizeof(record.IsRestart))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.IsAutoSave, sizeof(record.IsAutoSave))) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record.CharacterName)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record.Description)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.DescripStrID, sizeof(record.DescripStrID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.TimestampHigh, sizeof(record.TimestampHigh))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.TimestampLow, sizeof(record.TimestampLow))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.ShipArchetype, sizeof(record.ShipArchetype))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.Money, sizeof(record.Money))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.SystemID, sizeof(record.SystemID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.BaseID, sizeof(record.BaseID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.LocationID, sizeof(record.LocationID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.VoiceID, sizeof(record.VoiceID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.Rank, sizeof(record.Rank))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.Field_0x24c, sizeof(record.Field_0x24c))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.HullStatus, sizeof(record.HullStatus))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.NumKills, sizeof(record.NumKills))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.NumMissionFailures, sizeof(record.NumMissionFailures))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record.NumMissionSuccesses, sizeof(record.NumMissionSuccesses))) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutCostume(stream, record.ComCostume)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutCostume(stream, record.BaseCostume)) return PACKET_ENCODE_OVERFLOW;
            // FillFromInfo takes at most CHARACTER_INFO_MAX_ITEMS items.
            const unsigned char equipmentCount = (unsigned char)record.Equipment.size();
            if (!stream.Put(&equipmentCount, sizeof(equipmentCount))) return PACKET_ENCODE_OVERFLOW;
            for (const RPCEquipWireRecord& equipRecord : record.Equipment)
            {
                if (!stream.Put(&equipRecord.Count, sizeof(equipRecord.Count))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&equipRecord.Health, sizeof(equipRecord.Health))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&equipRecord.ArchID, sizeof(equipRecord.ArchID))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&equipRecord.ID, sizeof(equipRecord.ID))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&equipRecord.Equipped, sizeof(equipRecord.Equipped))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&equipRecord.Mission, sizeof(equipRecord.Mission))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&equipRecord.HardpointSize, sizeof(equipRecord.HardpointSize))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(equipRecord.Hardpoint.get(), equipRecord.HardpointSize))
                    return PACKET_ENCODE_OVERFLOW;
            }
            const unsigned int groupCount = (unsigned int)record.CollisionGroups.size();
            if (!stream.Put(&groupCount, sizeof(groupCount))) return PACKET_ENCODE_OVERFLOW;
            for (const CollisionGroupDesc& group : record.CollisionGroups)
            {
                if (!stream.Put(&group.ID, sizeof(group.ID))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.Put(&group.Health, sizeof(group.Health))) return PACKET_ENCODE_OVERFLOW;
            }
        }
    }
    if (!stream.Put(&SaveFailureCount, sizeof(SaveFailureCount))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Helpers local to this file.
namespace
{
    // Appends to text. On false the caller returns the stream error.
    bool RPCServerGetWideText(RPCWireStream& stream, std::wstring& text)
    {
        unsigned short length = 0;
        if (!stream.Get(&length, sizeof(length))) return false;
        text.append((std::wstring::size_type)length, L' ');
        return stream.Get(&text[0], (unsigned int)length * sizeof(wchar_t));
    }

    unsigned int RPCServerGetCostume(RPCWireStream& stream, CDAPacket& packet,
        std::optional<RPCServerCostume>& out)
    {
        unsigned char present = 0;
        if (!stream.Get(&present, sizeof(present))) return packet.MarshalError;
        if (present == 0) return 0;
        RPCServerCostume& costume = out.emplace();
        if (!stream.Get(&costume.Body, sizeof(costume.Body))) return packet.MarshalError;
        if (!stream.Get(&costume.Head, sizeof(costume.Head))) return packet.MarshalError;
        if (!stream.Get(&costume.LeftHand, sizeof(costume.LeftHand))) return packet.MarshalError;
        if (!stream.Get(&costume.RightHand, sizeof(costume.RightHand))) return packet.MarshalError;
        unsigned int count = 0;
        if (!stream.Get(&count, sizeof(count))) return packet.MarshalError;
        // A count above the eight accessory slots is refused.
        if (count > COSTUME_ACCESSORY_CAPACITY)
        {
            packet.MarshalError = PACKET_DECODE_OVERRUN;
            return packet.MarshalError;
        }
        costume.Count = (int)count;
        if (!stream.Get(costume.IDs, count * sizeof(costume.IDs[0]))) return packet.MarshalError;
        return 0;
    }
} // namespace

// Retail: 0x06bdebe0 (RemoteServer), 0x06b40500 (RemoteClient)
unsigned int CDAPCharacterInfo::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char count = 0;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    for (unsigned short index = 0; index < (unsigned short)count; ++index)
    {
        RPCServerCharacterRecord& record = Records.emplace_back();
        unsigned short nameLength = 0;
        if (!stream.Get(&nameLength, sizeof(nameLength))) return MarshalError;
        // The name must fit Name with its terminator.
        if (nameLength >= sizeof(record.Name.Buffer)) return PACKET_DECODE_NAME_TOO_LONG;
        if (!stream.Get(record.Name.Buffer, nameLength)) return MarshalError;
        record.Name.Buffer[nameLength] = '\0';
        if (!stream.Get(&record.IsRestart, sizeof(record.IsRestart))) return MarshalError;
        if (!stream.Get(&record.IsAutoSave, sizeof(record.IsAutoSave))) return MarshalError;
        if (!RPCServerGetWideText(stream, record.CharacterName)) return MarshalError;
        if (!RPCServerGetWideText(stream, record.Description)) return MarshalError;
        if (!stream.Get(&record.DescripStrID, sizeof(record.DescripStrID))) return MarshalError;
        if (!stream.Get(&record.TimestampHigh, sizeof(record.TimestampHigh))) return MarshalError;
        if (!stream.Get(&record.TimestampLow, sizeof(record.TimestampLow))) return MarshalError;
        if (!stream.Get(&record.ShipArchetype, sizeof(record.ShipArchetype))) return MarshalError;
        if (!stream.Get(&record.Money, sizeof(record.Money))) return MarshalError;
        if (!stream.Get(&record.SystemID, sizeof(record.SystemID))) return MarshalError;
        if (!stream.Get(&record.BaseID, sizeof(record.BaseID))) return MarshalError;
        if (!stream.Get(&record.LocationID, sizeof(record.LocationID))) return MarshalError;
        if (!stream.Get(&record.VoiceID, sizeof(record.VoiceID))) return MarshalError;
        if (!stream.Get(&record.Rank, sizeof(record.Rank))) return MarshalError;
        if (!stream.Get(&record.Field_0x24c, sizeof(record.Field_0x24c))) return MarshalError;
        if (!stream.Get(&record.HullStatus, sizeof(record.HullStatus))) return MarshalError;
        if (!stream.Get(&record.NumKills, sizeof(record.NumKills))) return MarshalError;
        if (!stream.Get(&record.NumMissionFailures, sizeof(record.NumMissionFailures))) return MarshalError;
        if (!stream.Get(&record.NumMissionSuccesses, sizeof(record.NumMissionSuccesses))) return MarshalError;
        unsigned int error = RPCServerGetCostume(stream, *this, record.ComCostume);
        if (error != 0) return error;
        error = RPCServerGetCostume(stream, *this, record.BaseCostume);
        if (error != 0) return error;
        unsigned char equipmentCount = 0;
        if (!stream.Get(&equipmentCount, sizeof(equipmentCount))) return MarshalError;
        for (unsigned short item = 0; item < (unsigned short)equipmentCount; ++item)
        {
            RPCEquipWireRecord& equipRecord = record.Equipment.emplace_back();
            if (!stream.Get(&equipRecord.Count, sizeof(equipRecord.Count))) return MarshalError;
            if (!stream.Get(&equipRecord.Health, sizeof(equipRecord.Health))) return MarshalError;
            if (!stream.Get(&equipRecord.ArchID, sizeof(equipRecord.ArchID))) return MarshalError;
            if (!stream.Get(&equipRecord.ID, sizeof(equipRecord.ID))) return MarshalError;
            if (!stream.Get(&equipRecord.Equipped, sizeof(equipRecord.Equipped))) return MarshalError;
            if (!stream.Get(&equipRecord.Mission, sizeof(equipRecord.Mission))) return MarshalError;
            if (!stream.Get(&equipRecord.HardpointSize, sizeof(equipRecord.HardpointSize))) return MarshalError;
            error = RPCWireDecodeHardpoint(*this, stream, equipRecord.HardpointSize, equipRecord.Hardpoint);
            if (error != 0) return error;
        }
        unsigned int groupCount = 0;
        if (!stream.Get(&groupCount, sizeof(groupCount))) return MarshalError;
        for (unsigned int group = 0; group < groupCount; ++group)
        {
            CollisionGroupDesc value;
            value.ID = (unsigned short)groupCount;
            value.Pad02 = (unsigned short)(groupCount >> 16);
            value.Health = 0.0f;
            record.CollisionGroups.push_back(value);
            CollisionGroupDesc& linked = record.CollisionGroups.back();
            if (!stream.Get(&linked.ID, sizeof(linked.ID))) return MarshalError;
            if (!stream.Get(&linked.Health, sizeof(linked.Health))) return MarshalError;
        }
    }
    if (!stream.Get(&SaveFailureCount, sizeof(SaveFailureCount))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06bdea20 (RemoteServer), 0x06b40340 (RemoteClient)
void CDAPCharacterInfo::Dump(std::ostream& out) const
{
    if (Records.size() != 0)
    {
        out << "   Num Characters : " << (unsigned int)Records.size() << "\n";
    }
}
