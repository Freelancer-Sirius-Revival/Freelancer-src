// The wire codecs of the server packet types 0x01..0x1f, CHARACTERINFO last. Compiled into
// both RemoteClient.dll and RemoteServer.dll. Declared in ServerChannelCodecs01To1F.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ServerChannelCodecs.h"
#include "ServerChannelCodecs01To1F.h"
#include "Common/EquipDesc.h"
#include "Decomp/BitCast.h"
#include <cstring>
#include <new>
#include <string>

// ===== SERVER 0x01..0x1f =====
// Bodies compiled into both DLLs, the same in both.

void CConnectResponsePacket::Dump(std::ostream& out) const
{
    out << "   Client ID: " << Value << "\n";
}

void CLoginResponsePacket::Dump(std::ostream& out) const
{
    // The unsigned-character inserter is used, not a decimal integer.
    out << "   Result   : " << Value << "\n";
}

// The same as rpclocal's. The count is the low word of the list's size.
// Retail: 0x06bdb450 (RemoteServer), 0x06b3e780 (RemoteClient)
unsigned int CDAPDamageSpaceObj::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.Destroyed, sizeof(Damage.Destroyed))) return PACKET_ENCODE_OVERFLOW;             // raw byte
    if (!stream.Put(&Damage.Cause, sizeof(Damage.Cause))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Damage.InflictorID, sizeof(Damage.InflictorID))) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = (unsigned short)Damage.Entries.size();
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    for (std::list<DamageEntry>::const_iterator it = Damage.Entries.begin();
         it != Damage.Entries.end(); ++it)
    {
        if (!stream.Put(&it->SubObjID, sizeof(it->SubObjID))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char fate = (unsigned char)it->Fate;
        if (!stream.Put(&fate, sizeof(fate))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(it->HitPts)) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// The same as rpclocal's. The decoder appends to the list the constructor built; the count is
// only the (unsigned) loop bound. Each entry is read into a temporary (Fate byte zero-extended,
// float through x87) and only then linked in. Damage.Destroyed is stored raw, reproduced on
// purpose.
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
        if (!stream.Reserve(sizeof(entry.HitPts), PACKET_DECODE_OVERRUN)) return MarshalError;
        entry.HitPts = *reinterpret_cast<const float*>(MarshalPtr);
        stream.CommitReadPointer(sizeof(entry.HitPts));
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

// Position and Orientation are each one reservation followed by an integer dword copy.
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

// Prints Position only.
// Retail: 0x06bf3360 (RemoteServer), 0x06b5eb10 (RemoteClient)
void CServerLaunchPacket::Dump(std::ostream& out) const
{
    out << "   X: " << Position.x << "\n";
    out << "   Y: " << Position.y << "\n";
    out << "   Z: " << Position.z << "\n";
}

// The destination is cached before the store and the pointer committed after it.
// Retail: 0x06bf4aa0 (RemoteServer), 0x06b5fed0 (RemoteClient)
unsigned int CServerCharSelectVerifiedPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&RepInstance, sizeof(RepInstance))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(sizeof(Time), PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int cached = MarshalPtr;
    *reinterpret_cast<double*>(cached) = Time;
    MarshalPtr = cached + sizeof(Time);
    return stream.FinishEncodeSuccess(outLength);
}

// The double is read back as two integer dwords.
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

// 0x04 CREATESHIP.

// The block's members are built by RPCServerCreateObjectFields.
// Retail: 0x06be5340
CServerCreateShipPacket::CServerCreateShipPacket()
    : CDAPacket(FLPACKET_SERVER_CREATESHIP), UsingTradelane(0), Throttle(0.0f), OwnerPlayer(0),
      GroupNameID(0), ReputationRank(0), GroupID(0), NameASize(0), NameA(nullptr),
      NameBSize(0), NameB(nullptr), DisplayNameLength(0), DisplayName(nullptr),
      Affiliation(0), Attitude(0.0f), MarkedBy(0)
{
    Velocity = {0.0f, 0.0f, 0.0f};
    AngularVelocity = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06bf0c10
CServerCreateShipPacket::~CServerCreateShipPacket()
{
    // The original also cleared DisplayName after the delete, a store the destroyed packet
    // never read.
    if (DisplayName != nullptr) ::operator delete(DisplayName);
    if (NameB != nullptr) ::operator delete(NameB);
    if (NameA != nullptr) ::operator delete(NameA);
}

// In multiplayer, the owner flag selects a player display name or two formatted names.
// Retail: 0x06bf0da0 (RemoteServer), 0x06b3f9b0 (RemoteClient)
unsigned int CServerCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The return is discarded; the sticky error stops the next field.
    EncodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (UsingTradelane != 0) flags = CREATE_SHIP_FLAG_USING_TRADELANE;
    if (OwnerPlayer != 0) flags |= CREATE_SHIP_FLAG_OWNER_PLAYER;                                        // dword test
    if (MarkedBy != 0) flags |= CREATE_SHIP_FLAG_MARKED_BY;
    if (!stream.Put(&flags, sizeof(flags))) return PACKET_ENCODE_OVERFLOW;
    // One 12-byte check, then an integer copy.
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
            // The low byte of the length, then the characters (the shift doubles the length to
            // bytes; a multiply by sizeof(wchar_t) compiles differently).
            const unsigned char length = (unsigned char)DisplayNameLength;
            if (!stream.Put(&length, sizeof(length))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(DisplayName,
                    (unsigned int)DisplayNameLength << 1))
                return PACKET_ENCODE_OVERFLOW;
        }
    }
    else if (!SinglePlayer())
    {
        if (!stream.Put(&NameASize, sizeof(NameASize))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameA, NameASize)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&NameBSize, sizeof(NameBSize))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(NameB, NameBSize)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!SinglePlayer())
    {
        if (!stream.Put(&Affiliation, sizeof(Affiliation))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char attitudeByte = RPCServerQuantize127(&Attitude);
        if (!stream.Put(&attitudeByte, sizeof(attitudeByte))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

// Returns the stream error, or PACKET_NO_MEMORY when the display name allocation fails.
// Retail: 0x06bf12d0 (RemoteServer), 0x06b3fee0 (RemoteClient)
unsigned int CServerCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // The return is discarded; the sticky error stops the next field.
    DecodeCreateObject(stream, Object);
    unsigned char flags = 0;
    if (!stream.Get(&flags, sizeof(flags))) return MarshalError;
    // The bits only ever SET the bytes.
    if ((flags & CREATE_SHIP_FLAG_USING_TRADELANE) != 0) UsingTradelane = 1;
    if ((flags & CREATE_SHIP_FLAG_MARKED_BY) != 0) MarkedBy = 1;
    // One 12-byte check, then an integer copy.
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
            // Sign-extended: a length byte of 0x80 or more is negative.
            DisplayNameLength = (int)(signed char)length;
            const unsigned int bytes = (unsigned int)DisplayNameLength * sizeof(wchar_t);
            // The room is tested before allocating (a length byte of 0x80 or more gives a size
            // of 0xFFFFFF00 or more and fails).
            if (!RPCWireFits(*this, bytes)) MarshalError = PACKET_DECODE_OVERRUN;
            if (MarshalError != 0) return MarshalError;
            DisplayName = static_cast<wchar_t*>(
                ::operator new(bytes + sizeof(wchar_t), std::nothrow));
            if (DisplayName == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(DisplayName, bytes)) return MarshalError;
            DisplayName[DisplayNameLength] = L'\0';
        }
    }
    else if (!SinglePlayer())
    {
        // Both returns are discarded.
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

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x01..0x1f part 2 =====
// 0x03 CHARACTERINFO.

// Retail: 0x06bd4ed0
void RPCServerCostumeBlockFree(RPCServerCostumeBlock* block)
{
    if (block->IDs != nullptr) ::operator delete(block->IDs);
    ::operator delete(block);
}

RPCServerCharacterRecord::RPCServerCharacterRecord()
    : IsRestart(0), IsAutoSave(0), DescripStrID(0), TimestampLow(0), TimestampHigh(0),
      ShipArchetype(0), Money(0), SystemID(0), BaseID(0), LocationID(0),
      VoiceID(0), Rank(0), Field_0x24c(0), HullStatusBits(0), NumKills(0),
      NumMissionFailures(0), NumMissionSuccesses(0), EquipmentCount(0), ComCostume(nullptr), BaseCostume(nullptr)
{
    Name.Buffer[0] = '\0';
}

// ComCostume, then BaseCostume; the members follow in reverse declaration order.
RPCServerCharacterRecord::~RPCServerCharacterRecord()
{
    if (ComCostume != nullptr) RPCServerCostumeBlockFree(ComCostume);
    if (BaseCostume != nullptr) RPCServerCostumeBlockFree(BaseCostume);
}

// Retail: 0x06bdea60
CDAPCharacterInfo::~CDAPCharacterInfo()
{
    for (std::list<RPCServerCharacterRecord*>::iterator it = Records.begin();
         it != Records.end(); ++it)
    {
        if (*it != nullptr) delete *it;
    }
}

// Copy the body before the head, then the left and right hands. The block owns the accessory IDs.
RPCServerCostumeBlock* RPCServerCostumeBlock::FromCostume(const Costume& source)
{
    RPCServerCostumeBlock* block = static_cast<RPCServerCostumeBlock*>(
        ::operator new(sizeof(RPCServerCostumeBlock), std::nothrow));
    if (block == nullptr)
        return nullptr;
    // The original also zeroed Count and the four part ids here; the stores below overwrite
    // them before any read.
    block->IDs = nullptr;
    block->Body = source.PartIDs[COSTUME_BODY];
    block->Head = source.PartIDs[COSTUME_HEAD];
    block->LeftHand = source.PartIDs[COSTUME_LEFT_HAND];
    block->RightHand = source.PartIDs[COSTUME_RIGHT_HAND];
    // A count above the accessory slots is cut to COSTUME_ACCESSORY_CAPACITY, a negative count
    // gives none; with the address space exhausted the block carries no accessories.
    block->Count = (int)source.AccessoryCount;
    if (block->Count < 0)
        block->Count = 0;
    else if (block->Count > (int)COSTUME_ACCESSORY_CAPACITY)
        block->Count = (int)COSTUME_ACCESSORY_CAPACITY;
    if ((unsigned int)block->Count == 0)
        return block;
    block->IDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->Count * sizeof(*block->IDs), std::nothrow));
    if (block->IDs == nullptr)
    {
        block->Count = 0;
        return block;
    }
    const unsigned int* sourceIDs = &source.AccessoryIDs[0];
    for (unsigned int index = 0; index < (unsigned int)block->Count; ++index)
    {
        block->IDs[index] = sourceIDs[index];
    }
    return block;
}

// The copy is bounded by the destination's count; the decoder admits at most eight ids. With
// the address space exhausted *out is not written.
void RPCServerCostumeBlock::Copy(RPCServerCostumeBlock** out,
    const RPCServerCostumeBlock* source)
{
    if (source == nullptr) return;
    RPCServerCostumeBlock* block = static_cast<RPCServerCostumeBlock*>(
        ::operator new(sizeof(RPCServerCostumeBlock), std::nothrow));
    if (block == nullptr)
        return;
    // The original also zeroed Count and the four part ids here; the stores below overwrite
    // them before any read.
    block->IDs = nullptr;
    *out = block;
    block->Body = source->Body;
    block->Head = source->Head;
    block->RightHand = source->RightHand;
    block->LeftHand = source->LeftHand;
    block->Count = source->Count;
    if ((unsigned int)block->Count == 0)
        return;
    block->IDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->Count * sizeof(*block->IDs), std::nothrow));
    // With the address space exhausted the block carries no accessories.
    if (block->IDs == nullptr)
    {
        block->Count = 0;
        return;
    }
    for (unsigned int index = 0; index < (unsigned int)block->Count; ++index)
    {
        block->IDs[index] = source->IDs[index];
    }
}

// One wire record from one CharacterSet::CharacterInfo; EquipmentCount comes from the
// equipment list's size.
void RPCServerCharacterRecord::FillFromInfo(const CharacterSet::CharacterInfo* source)
{
    Name = source->ID;
    IsRestart = source->IsRestart;                     // raw byte
    IsAutoSave = source->IsAutoSave;                    // raw byte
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
    HullStatusBits = BitCast<unsigned int>(source->HullStatus);   // integer move
    NumKills = (unsigned int)source->NumKills;
    NumMissionFailures = (unsigned int)source->NumMissionFailures;
    NumMissionSuccesses = (unsigned int)source->NumMissionSuccesses;
    ComCostume = RPCServerCostumeBlock::FromCostume(source->ComCostume);
    BaseCostume = RPCServerCostumeBlock::FromCostume(source->BaseCostume);
    // One record per EquipDesc, no filter.
    for (std::list<EquipDesc>::const_iterator it = source->Equipment.begin();
         it != source->Equipment.end(); ++it)
    {
        // A record that cannot be made or linked (address space exhausted) is left out.
        RPCEquipWireRecord* equipRecord = RPCMakeEquipWireRecord(*it, HardpointRule::ALWAYS, true);
        if (equipRecord != nullptr && !Equipment.PushBack(equipRecord))
        {
            RPCFreeEquipWireRecord(equipRecord);
        }
    }
    // The second copy's postscript: EquipmentCount = low byte of the equipment list size, or 0.
    EquipmentCount = (Equipment.Records != nullptr)
        ? (unsigned char)Equipment.Records->size() : 0u;
    CollisionGroups = source->CollisionGroups;
}

// As HandleCharacterInfo does it: one CharacterSet::CharacterInfo from one wire record (the
// inverse of the sender's permutation).
void RPCServerCharacterRecord::FillInfo(CharacterSet::CharacterInfo* dest) const
{
    dest->ID = Name;
    dest->IsRestart = (IsRestart != 0) ? 1u : 0u;
    dest->IsAutoSave = (IsAutoSave != 0) ? 1u : 0u;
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
    std::memcpy(&dest->HullStatus, &HullStatusBits, sizeof(dest->HullStatus));
    dest->NumKills = (int)NumKills;
    dest->NumMissionFailures = (int)NumMissionFailures;
    dest->NumMissionSuccesses = (int)NumMissionSuccesses;
    // A missing block leaves the costume as constructed. Here the right hand precedes the left.
    const RPCServerCostumeBlock* blocks[2] = { ComCostume, BaseCostume };
    Costume* costumes[2] = { &dest->ComCostume, &dest->BaseCostume };
    for (int which = 0; which < 2; ++which)
    {
        const RPCServerCostumeBlock* block = blocks[which];
        if (block == nullptr) continue;
        Costume& out = *costumes[which];
        out.PartIDs[COSTUME_BODY] = block->Body;
        out.PartIDs[COSTUME_HEAD] = block->Head;
        out.PartIDs[COSTUME_RIGHT_HAND] = block->RightHand;
        out.PartIDs[COSTUME_LEFT_HAND] = block->LeftHand;
        out.AccessoryCount = (unsigned int)block->Count;
        unsigned int* outIDs = &out.AccessoryIDs[0];
        for (unsigned int index = 0; index < (unsigned int)block->Count; ++index)
        {
            outIDs[index] = block->IDs[index];
        }
    }
    // Only the handle's list header is tested. Each element is a default EquipDesc appended to
    // dest->Equipment, then the setters on the appended node.
    if (Equipment.Records != nullptr)
    {
        for (std::list<RPCEquipWireRecord*>::const_iterator it =
                 Equipment.Records->begin();
             it != Equipment.Records->end(); ++it)
        {
            dest->Equipment.Add(EquipDesc());
            RPCApplyEquipWireRecord(**it, dest->Equipment.Back(), HardpointRule::ALWAYS, true);
        }
    }
    dest->CollisionGroups = CollisionGroups;
}

// Append independent copies and count the equipment actually copied for each character.
// Skip a character if its record cannot be allocated.
// Retail: 0x06bdfb70
void CDAPCharacterInfo::CopyRecordsTo(std::list<RPCServerCharacterRecord*>& dest) const
{
    for (std::list<RPCServerCharacterRecord*>::const_iterator it = Records.begin();
         it != Records.end(); ++it)
    {
        const RPCServerCharacterRecord* from = *it;
        if (from == nullptr) continue;
        RPCServerCharacterRecord* to = new (std::nothrow) RPCServerCharacterRecord();
        // With the address space exhausted the record is left out.
        if (to == nullptr) continue;
        to->Name = from->Name;
        to->IsRestart = from->IsRestart;
        to->IsAutoSave = from->IsAutoSave;
        to->CharacterName = from->CharacterName;
        to->Description = from->Description;
        to->DescripStrID = from->DescripStrID;
        to->TimestampLow = from->TimestampLow;
        to->TimestampHigh = from->TimestampHigh;
        to->ShipArchetype = from->ShipArchetype;
        to->Money = from->Money;
        to->SystemID = from->SystemID;
        to->BaseID = from->BaseID;
        to->LocationID = from->LocationID;
        to->VoiceID = from->VoiceID;
        to->Rank = from->Rank;
        to->Field_0x24c = from->Field_0x24c;
        to->HullStatusBits = from->HullStatusBits;
        to->NumKills = from->NumKills;
        to->NumMissionFailures = from->NumMissionFailures;
        to->NumMissionSuccesses = from->NumMissionSuccesses;
        RPCServerCostumeBlock::Copy(&to->ComCostume, from->ComCostume);
        RPCServerCostumeBlock::Copy(&to->BaseCostume, from->BaseCostume);
        to->Equipment.AppendCopy(from->Equipment);
        // EquipmentCount = low byte of the copied list's size, or 0.
        to->EquipmentCount = (to->Equipment.Records != nullptr)
            ? (unsigned char)to->Equipment.Records->size() : 0u;
        to->CollisionGroups = from->CollisionGroups;
        dest.push_back(to);
    }
}

// Helpers local to this file.
namespace
{
    // For CharacterName and Description: the length word in characters, then the characters.
    // A run that does not fit fails the encode before the copy, so the caller can retry with a
    // larger buffer.
    bool RPCServerPutWideText(RPCWireStream& stream, const std::wstring& text)
    {
        const unsigned short length = (unsigned short)text.size();
        if (!stream.Put(&length, sizeof(length))) return false;
        const unsigned int bytes = (unsigned int)length * sizeof(wchar_t);
        if (!stream.Reserve(bytes, PACKET_ENCODE_OVERFLOW)) return false;
        stream.PutReserved(text.c_str(), bytes);
        return true;
    }

    // For ComCostume and BaseCostume.
    bool RPCServerPutIDBlock(RPCWireStream& stream, const RPCServerCostumeBlock* block)
    {
        const unsigned char present = (block != nullptr) ? 1u : 0u;
        if (!stream.Put(&present, sizeof(present))) return false;
        if (block == nullptr) return true;
        if (!stream.Put(&block->Body, sizeof(block->Body))) return false;
        if (!stream.Put(&block->Head, sizeof(block->Head))) return false;
        if (!stream.Put(&block->LeftHand, sizeof(block->LeftHand))) return false;
        if (!stream.Put(&block->RightHand, sizeof(block->RightHand))) return false;
        if (!stream.Put(&block->Count, sizeof(block->Count))) return false;
        // count dwords as one block, checked before the copy.
        return stream.PutBlock(block->IDs, (unsigned int)block->Count * sizeof(*block->IDs));
    }
} // namespace

// The character and equipment counts use one byte each. SaveFailureCount follows the entire list.
// Retail: 0x06be00e0 (RemoteServer), 0x06b41aa0 (RemoteClient)
unsigned int CDAPCharacterInfo::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    // The low byte of the list size.
    const unsigned char count = (unsigned char)Records.size();
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    // A zero count skips the walk; otherwise the whole ring is walked.
    if (count != 0)
    {
        for (std::list<RPCServerCharacterRecord*>::const_iterator it = Records.begin();
             it != Records.end(); ++it)
        {
            const RPCServerCharacterRecord* record = *it;
            if (record == nullptr) continue;
            // An unbounded strlen, truncated to a word.
            const unsigned short nameLength =
                (unsigned short)std::strlen(record->Name.Buffer);
            if (!stream.Put(&nameLength, sizeof(nameLength))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.PutBlock(record->Name.Buffer, nameLength)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->IsRestart, sizeof(record->IsRestart))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->IsAutoSave, sizeof(record->IsAutoSave))) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->CharacterName)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutWideText(stream, record->Description)) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->DescripStrID, sizeof(record->DescripStrID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->TimestampHigh, sizeof(record->TimestampHigh))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->TimestampLow, sizeof(record->TimestampLow))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->ShipArchetype, sizeof(record->ShipArchetype))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Money, sizeof(record->Money))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->SystemID, sizeof(record->SystemID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->BaseID, sizeof(record->BaseID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->LocationID, sizeof(record->LocationID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->VoiceID, sizeof(record->VoiceID))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Rank, sizeof(record->Rank))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->Field_0x24c, sizeof(record->Field_0x24c))) return PACKET_ENCODE_OVERFLOW;
            // The hull status crosses the x87 stack.
            if (!stream.PutFloat(*reinterpret_cast<const float*>(&record->HullStatusBits)))
                return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->NumKills, sizeof(record->NumKills))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->NumMissionFailures, sizeof(record->NumMissionFailures))) return PACKET_ENCODE_OVERFLOW;
            if (!stream.Put(&record->NumMissionSuccesses, sizeof(record->NumMissionSuccesses))) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->ComCostume)) return PACKET_ENCODE_OVERFLOW;
            if (!RPCServerPutIDBlock(stream, record->BaseCostume)) return PACKET_ENCODE_OVERFLOW;
            // The stored count byte, then the whole list.
            if (!stream.Put(&record->EquipmentCount, sizeof(record->EquipmentCount))) return PACKET_ENCODE_OVERFLOW;
            if (record->Equipment.Records != nullptr)
            {
                for (std::list<RPCEquipWireRecord*>::const_iterator item =
                         record->Equipment.Records->begin();
                     item != record->Equipment.Records->end(); ++item)
                {
                    const RPCEquipWireRecord* equipRecord = *item;
                    if (!stream.Put(&equipRecord->Count, sizeof(equipRecord->Count))) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutFloat(equipRecord->Health)) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->ArchID, sizeof(equipRecord->ArchID))) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->ID, sizeof(equipRecord->ID))) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->Equipped, sizeof(equipRecord->Equipped))) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->Mission, sizeof(equipRecord->Mission))) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.Put(&equipRecord->HardpointSize, sizeof(equipRecord->HardpointSize))) return PACKET_ENCODE_OVERFLOW;
                    if (!stream.PutBlock(equipRecord->Hardpoint, equipRecord->HardpointSize))
                        return PACKET_ENCODE_OVERFLOW;
                }
            }
            const unsigned int groupCount = (unsigned int)record->CollisionGroups.size();
            if (!stream.Put(&groupCount, sizeof(groupCount))) return PACKET_ENCODE_OVERFLOW;
            for (std::list<CollisionGroupDesc>::const_iterator group =
                     record->CollisionGroups.begin();
                 group != record->CollisionGroups.end(); ++group)
            {
                if (!stream.Put(&group->ID, sizeof(group->ID))) return PACKET_ENCODE_OVERFLOW;
                if (!stream.PutFloat(group->Health)) return PACKET_ENCODE_OVERFLOW;
            }
        }
    }
    if (!stream.Put(&SaveFailureCount, sizeof(SaveFailureCount))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

// Helpers local to this file.
namespace
{
    // For CharacterName and Description: append(count, ' '), then the characters are counted;
    // it stops when the run does not fit, and the caller returns the stream error.
    bool RPCServerGetWideText(RPCWireStream& stream, std::wstring& text)
    {
        unsigned short length = 0;
        if (!stream.Get(&length, sizeof(length))) return false;
        text.append((std::wstring::size_type)length, L' ');
        const unsigned int bytes = (unsigned int)length * sizeof(wchar_t);
        if (!stream.Reserve(bytes, PACKET_DECODE_OVERRUN)) return false;
        stream.GetUncounted(&text[0], bytes);
        return true;
    }

    // For ComCostume and BaseCostume. A failed block allocation returns PACKET_NO_MEMORY. The
    // array run is checked without moving the cursor before the allocation, and a null array
    // returns PACKET_NO_MEMORY.
    unsigned int RPCServerGetIDBlock(RPCWireStream& stream, CDAPacket& packet,
        RPCServerCostumeBlock*& out)
    {
        unsigned char present = 0;
        if (!stream.Get(&present, sizeof(present))) return packet.MarshalError;
        if (present == 0) return 0;
        RPCServerCostumeBlock* block = static_cast<RPCServerCostumeBlock*>(
            ::operator new(sizeof(RPCServerCostumeBlock), std::nothrow));
        if (block == nullptr) return PACKET_NO_MEMORY;
        block->IDs = nullptr;
        block->Count = 0;
        block->RightHand = 0;
        block->LeftHand = 0;
        block->Body = 0;
        block->Head = 0;
        out = block;
        if (!stream.Get(&block->Body, sizeof(block->Body))) return packet.MarshalError;
        if (!stream.Get(&block->Head, sizeof(block->Head))) return packet.MarshalError;
        if (!stream.Get(&block->LeftHand, sizeof(block->LeftHand))) return packet.MarshalError;
        if (!stream.Get(&block->RightHand, sizeof(block->RightHand))) return packet.MarshalError;
        if (!stream.Get(&block->Count, sizeof(block->Count))) return packet.MarshalError;
        // The receivers copy count ids into a block of count ids and into
        // Costume::AccessoryIDs[8], bounded by the count alone. Here a count above the eight
        // slots fails, which also keeps the byte count from wrapping.
        if ((unsigned int)block->Count > COSTUME_ACCESSORY_CAPACITY)
        {
            packet.MarshalError = PACKET_DECODE_OVERRUN;
            return packet.MarshalError;
        }
        if ((unsigned int)block->Count != 0) // unsigned
        {
            const unsigned int bytes = (unsigned int)block->Count * sizeof(*block->IDs);
            // The room is tested before allocating.
            if (!RPCWireFits(packet, bytes)) packet.MarshalError = PACKET_DECODE_OVERRUN;
            if (packet.MarshalError != 0) return packet.MarshalError;
            block->IDs = static_cast<unsigned int*>(::operator new(bytes, std::nothrow));
            if (block->IDs == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(block->IDs, bytes)) return packet.MarshalError;
        }
        return 0;
    }
} // namespace

// A failed read returns at once; the record being decoded and its equipment record are linked
// first, so the packet frees them.
// Retail: 0x06bdebe0 (RemoteServer), 0x06b40500 (RemoteClient)
unsigned int CDAPCharacterInfo::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char count = 0;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    // A word counter against the byte count.
    for (unsigned short index = 0; index < (unsigned short)count; ++index)
    {
        RPCServerCharacterRecord* record = new (std::nothrow) RPCServerCharacterRecord();
        // The record can be missing when memory is exhausted. Its bytes would stay unread, so
        // the packet fails, as for a missing costume or hardpoint block.
        if (record == nullptr) return PACKET_NO_MEMORY;
        // The record is linked first, so the packet frees it when a field fails.
        Records.push_back(record);
        unsigned short nameLength = 0;
        if (!stream.Get(&nameLength, sizeof(nameLength))) return MarshalError;
        // The length word is consumed and then bounded by the 512-byte name (error
        // PACKET_DECODE_NAME_TOO_LONG).
        if (nameLength >= sizeof(record->Name.Buffer)) return PACKET_DECODE_NAME_TOO_LONG;
        if (!stream.Get(record->Name.Buffer, nameLength)) return MarshalError;
        record->Name.Buffer[nameLength] = '\0';
        if (!stream.Get(&record->IsRestart, sizeof(record->IsRestart))) return MarshalError;
        if (!stream.Get(&record->IsAutoSave, sizeof(record->IsAutoSave))) return MarshalError;
        if (!RPCServerGetWideText(stream, record->CharacterName)) return MarshalError;
        if (!RPCServerGetWideText(stream, record->Description)) return MarshalError;
        if (!stream.Get(&record->DescripStrID, sizeof(record->DescripStrID))) return MarshalError;
        if (!stream.Get(&record->TimestampHigh, sizeof(record->TimestampHigh))) return MarshalError;
        if (!stream.Get(&record->TimestampLow, sizeof(record->TimestampLow))) return MarshalError;
        if (!stream.Get(&record->ShipArchetype, sizeof(record->ShipArchetype))) return MarshalError;
        if (!stream.Get(&record->Money, sizeof(record->Money))) return MarshalError;
        if (!stream.Get(&record->SystemID, sizeof(record->SystemID))) return MarshalError;
        if (!stream.Get(&record->BaseID, sizeof(record->BaseID))) return MarshalError;
        if (!stream.Get(&record->LocationID, sizeof(record->LocationID))) return MarshalError;
        if (!stream.Get(&record->VoiceID, sizeof(record->VoiceID))) return MarshalError;
        if (!stream.Get(&record->Rank, sizeof(record->Rank))) return MarshalError;
        if (!stream.Get(&record->Field_0x24c, sizeof(record->Field_0x24c))) return MarshalError;
        if (!stream.Get(&record->HullStatusBits, sizeof(record->HullStatusBits))) return MarshalError;     // integer move
        if (!stream.Get(&record->NumKills, sizeof(record->NumKills))) return MarshalError;
        if (!stream.Get(&record->NumMissionFailures, sizeof(record->NumMissionFailures))) return MarshalError;
        if (!stream.Get(&record->NumMissionSuccesses, sizeof(record->NumMissionSuccesses))) return MarshalError;
        unsigned int error = RPCServerGetIDBlock(stream, *this, record->ComCostume);
        if (error != 0) return error;
        error = RPCServerGetIDBlock(stream, *this, record->BaseCostume);
        if (error != 0) return error;
        if (!stream.Get(&record->EquipmentCount, sizeof(record->EquipmentCount))) return MarshalError;
        // Word counter against the stored byte, re-read each round.
        for (unsigned short item = 0; item < (unsigned short)record->EquipmentCount;
             ++item)
        {
            RPCEquipWireRecord* equipRecord = RPCNewEquipWireRecord();
            // The record can be missing when memory is exhausted. Its bytes would stay unread,
            // so the packet fails, as for a missing hardpoint block.
            if (equipRecord == nullptr) return PACKET_NO_MEMORY;
            // Linked first, so the packet frees it on a failure.
            // A record the list cannot take (address space exhausted) is freed and the packet
            // fails.
            if (!record->Equipment.PushBack(equipRecord))
            {
                ::operator delete(equipRecord);
                return PACKET_NO_MEMORY;
            }
            if (!stream.Get(&equipRecord->Count, sizeof(equipRecord->Count))) return MarshalError;
            if (!stream.Get(&equipRecord->Health, sizeof(equipRecord->Health))) return MarshalError;            // integer move
            if (!stream.Get(&equipRecord->ArchID, sizeof(equipRecord->ArchID))) return MarshalError;
            if (!stream.Get(&equipRecord->ID, sizeof(equipRecord->ID))) return MarshalError;
            if (!stream.Get(&equipRecord->Equipped, sizeof(equipRecord->Equipped))) return MarshalError;
            if (!stream.Get(&equipRecord->Mission, sizeof(equipRecord->Mission))) return MarshalError;
            if (!stream.Get(&equipRecord->HardpointSize, sizeof(equipRecord->HardpointSize))) return MarshalError;
            // The receivers intern the name for the life of the process, so a hardpoint block
            // above RPC_HARDPOINT_MAX_SIZE fails.
            if (equipRecord->HardpointSize > RPC_HARDPOINT_MAX_SIZE)
            {
                MarshalError = PACKET_DECODE_OVERRUN;
                return MarshalError;
            }
            // The room is tested before allocating.
            if (!RPCWireFits(*this, equipRecord->HardpointSize)) MarshalError = PACKET_DECODE_OVERRUN;
            if (MarshalError != 0) return MarshalError;
            equipRecord->Hardpoint = static_cast<char*>(::operator new(equipRecord->HardpointSize, std::nothrow));
            if (equipRecord->Hardpoint == nullptr) return PACKET_NO_MEMORY;
            if (!stream.Get(equipRecord->Hardpoint, equipRecord->HardpointSize)) return MarshalError;
            // AppendCopy and StringAlloc copy a hardpoint to its terminator, so a non-empty
            // hardpoint whose last byte is not 0 fails.
            if (equipRecord->HardpointSize != 0 && equipRecord->Hardpoint[equipRecord->HardpointSize - 1] != '\0')
            {
                MarshalError = PACKET_DECODE_OVERRUN;
                return MarshalError;
            }
        }
        unsigned int groupCount = 0;
        if (!stream.Get(&groupCount, sizeof(groupCount))) return MarshalError;
        for (unsigned int group = 0; group < groupCount; ++group)
        {
            // The node is linked first; its value is {count just read, leftover}. The low word is
            // then overwritten, so the pad keeps the count's high half.
            // The leftover is always overwritten by the Health read or the decode fails, so 0
            // here is exact.
            CollisionGroupDesc value;
            std::memcpy(&value, &groupCount, sizeof(groupCount));
            value.Health = 0.0f;
            record->CollisionGroups.push_back(value);
            CollisionGroupDesc& linked = record->CollisionGroups.back();
            if (!stream.Get(&linked.ID, sizeof(linked.ID))) return MarshalError;
            if (!stream.Get(&linked.Health, sizeof(linked.Health))) return MarshalError;        // integer move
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

// ===== end SERVER 0x01..0x1f part 2 =====
