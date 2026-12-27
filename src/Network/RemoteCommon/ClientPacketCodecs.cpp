// The wire codecs of the CLIENT channel's packet types (channel 3), compiled into both remote
// DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ClientPacketCodecs.h"
#include "Common/CmnMisc.h"

#include <cwchar>
#include <ostream>
#include <string>

// Constants local to this file.
namespace
{
// The second field of TRADE_RESPONSE is the 32-bit value of the sender's data pointer.
constexpr unsigned int TRADE_RESPONSE_POINTER_FIELD_SIZE = 4;
// A character count goes before the characters of a wide string.
constexpr unsigned int WIDE_STRING_LENGTH_SIZE = sizeof(unsigned short);
// With the terminator.
constexpr unsigned int CHARACTER_NAME_CAPACITY =
    sizeof(CreateCharacterInfo::Name) / sizeof(CreateCharacterInfo::Name[0]);
} // namespace

CSaveGamePacket::CSaveGamePacket()
    : CDAPacket(FLPACKET_CLIENT_SAVEGAME), DescriptionCount(0)
{
}

void CSaveGamePacket::CopyDescription(const wchar_t* source, unsigned int count)
{
    if (count == 0 || source == nullptr) return;
    if (!RPCWireCopyBlock(Description, source, count)) return;
    DescriptionCount = count;
}

// DescriptionCount includes the terminator.
// Retail: 0x06be3920
unsigned int CSaveGamePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(DescriptionCount);
    if (DescriptionCount != 0)
    {
        stream.PutBytes(Description.get(), DescriptionCount * sizeof(wchar_t));
    }
    return stream.FinishEncode(outLength);
}

unsigned int CSaveGamePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(DescriptionCount);
    if (DescriptionCount != 0)
    {
        RPCWireDecodeBlock(stream, DescriptionCount, Description);
    }
    return stream.FinishDecode(outLength);
}

CTradeResponsePacket::CTradeResponsePacket()
    : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE), DataSize(0) {}

void CTradeResponsePacket::CopyData(const unsigned char* source, unsigned int size)
{
    DataSize = RPCWireCopyBlock(Data, source, size) ? size : 0;
}

// Retail: 0x06be3660
unsigned int CTradeResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(DataSize);
    // The pointer value goes out, not the bytes it points to.
    const unsigned char* const address = Data.get();
    stream.PutBytes(&address, TRADE_RESPONSE_POINTER_FIELD_SIZE);
    return stream.FinishEncode(outLength);
}

unsigned int CTradeResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    // DataSize bytes are read, although Encode sends only the pointer.
    stream.Get(DataSize);
    RPCWireDecodeBlock(stream, DataSize, Data);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c02750
unsigned int CMissionResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(OfferID);
    stream.Put(OfferKind);
    stream.Put(Accepted);
    return stream.FinishEncode(outLength);
}

unsigned int CMissionResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(OfferID);
    stream.Get(OfferKind);
    stream.Get(Accepted);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c078c0
unsigned int CRequestCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    RPCWireEncodeCollisionGroups(stream, Groups);
    return stream.FinishEncode(outLength);
}

unsigned int CRequestCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    RPCWireDecodeCollisionGroups(stream, Groups);
    return stream.FinishDecode(outLength);
}

CDebugCreateShipPacket::CDebugCreateShipPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP), UnusedVector1{0.0f, 0.0f, 0.0f},
      UnusedVector2{0.0f, 0.0f, 0.0f}, Orientation{1.0f, 0.0f, 0.0f, 0.0f},
      UnusedValue6(0), WideCount(0), DataSizeA(0), DataSizeB(0), CostumeHead(0), CostumeBody(0),
      CostumeLeftHand(0), CostumeRightHand(0), CostumeAccessoryCount(0) {}

// Retail: 0x06c05c80
unsigned int CDebugCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(UnusedValue1);
    stream.Put(UnusedValue2);
    stream.Put(UnusedValue3);
    stream.Put(UnusedValue4);
    stream.Put(UnusedValue5);
    stream.Put(UnusedVector1);
    stream.Put(UnusedVector2);
    stream.Put(Orientation);
    stream.Put(UnusedValue6);
    stream.Put(WideCount);
    if (WideCount != 0)
    {
        stream.PutBytes(WideData.get(), WideCount * sizeof(wchar_t));
    }
    stream.Put(DataSizeA);
    if (DataSizeA != 0)
    {
        stream.PutBytes(DataA.get(), DataSizeA);
    }
    stream.Put(DataSizeB);
    if (DataSizeB != 0)
    {
        stream.PutBytes(DataB.get(), DataSizeB);
    }
    stream.Put(CostumeHead);
    stream.Put(CostumeBody);
    stream.Put(CostumeLeftHand);
    stream.Put(CostumeRightHand);
    stream.Put(CostumeAccessoryCount);
    if (CostumeAccessoryCount != 0)
    {
        stream.PutBytes(CostumeAccessories.get(), CostumeAccessoryCount * sizeof(unsigned int));
    }
    return stream.FinishEncode(outLength);
}

unsigned int CDebugCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(UnusedValue1);
    stream.Get(UnusedValue2);
    stream.Get(UnusedValue3);
    stream.Get(UnusedValue4);
    stream.Get(UnusedValue5);
    stream.Get(UnusedVector1);
    stream.Get(UnusedVector2);
    stream.Get(Orientation);
    stream.Get(UnusedValue6);
    stream.Get(WideCount);
    if (WideCount != 0)
    {
        RPCWireDecodeBlock(stream, WideCount, WideData);
    }
    stream.Get(DataSizeA);
    if (DataSizeA != 0)
    {
        RPCWireDecodeBlock(stream, DataSizeA, DataA);
    }
    stream.Get(DataSizeB);
    if (DataSizeB != 0)
    {
        RPCWireDecodeBlock(stream, DataSizeB, DataB);
    }
    stream.Get(CostumeHead);
    stream.Get(CostumeBody);
    stream.Get(CostumeLeftHand);
    stream.Get(CostumeRightHand);
    stream.Get(CostumeAccessoryCount);
    if (CostumeAccessoryCount != 0)
    {
        RPCWireDecodeBlock(stream, CostumeAccessoryCount, CostumeAccessories);
    }
    return stream.FinishDecode(outLength);
}

CDebugLoadSystemPacket::CDebugLoadSystemPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM), DataSize(0) {}

// Retail: 0x06c06800
unsigned int CDebugLoadSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(DataSize);
    stream.PutBytes(Data.get(), DataSize);
    return stream.FinishEncode(outLength);
}

unsigned int CDebugLoadSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(DataSize);
    if (DataSize != 0)
    {
        RPCWireDecodeBlock(stream, DataSize, Data);
    }
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c06e90
unsigned int CDebugDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(UnusedDword);
    stream.Put(UnusedWord);
    return stream.FinishEncode(outLength);
}

unsigned int CDebugDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(UnusedDword);
    stream.Get(UnusedWord);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c07360
unsigned int CDebugConsolePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(UnusedZero);
    stream.Put(Command);
    return stream.FinishEncode(outLength);
}

unsigned int CDebugConsolePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(UnusedZero);
    stream.Get(Command);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c070c0
unsigned int CDebugRelocateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(UnusedValue);
    stream.Put(Position);
    return stream.FinishEncode(outLength);
}

unsigned int CDebugRelocateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(UnusedValue);
    stream.Get(Position);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c06b10
unsigned int CDebugFreeSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncode(outLength);
}

unsigned int CDebugFreeSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    return stream.FinishDecode(outLength);
}

CMunitionCollisionPacket::CMunitionCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION), ProjectileArchID(NO_ARCHETYPE_ID), AttackerID(NO_OBJECT_ID), ObjectID(NO_OBJECT_ID),
      SubObjID(SUBOBJ_ID_NONE), HitPosition{0.0f, 0.0f, 0.0f} {}

CObjectCollisionPacket::CObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION), SourceID(NO_OBJECT_ID), SourceSubObjID(0), TargetID(NO_OBJECT_ID),
      TargetSubObjID(0), Damage(0.0f) {}

CBadlandsObjectCollisionPacket::CBadlandsObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), BadLandsObjID(NO_OBJECT_ID), SubObjID(0), ObjectID(NO_OBJECT_ID) {}

CMineAsteroidPacket::CMineAsteroidPacket()
    : CDAPacket(FLPACKET_CLIENT_MINEASTEROID), Position{0.0f, 0.0f, 0.0f} {}

CSetManeuverPacket::CSetManeuverPacket()
    : CDAPacket(FLPACKET_CLIENT_SETMANEUVER), ShipFrom(NO_OBJECT_ID), ObjectID(NO_OBJECT_ID), ManeuverID(0) {}

CRequestEventPacket::CRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {}
CRequestCancelPacket::CRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {}

// Retail: 0x06c01820
unsigned int CMunitionCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ProjectileArchID);
    stream.Put(AttackerID);
    stream.Put(ObjectID);
    stream.Put(SubObjID);
    stream.Put(HitPosition);
    return stream.FinishEncode(outLength);
}

unsigned int CMunitionCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ProjectileArchID);
    stream.Get(AttackerID);
    stream.Get(ObjectID);
    stream.Get(SubObjID);
    stream.Get(HitPosition);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c01e40
unsigned int CObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(TargetID);
    stream.Put(TargetSubObjID);
    stream.Put(SourceID);
    stream.Put(SourceSubObjID);
    stream.Put(Damage);
    return stream.FinishEncode(outLength);
}

unsigned int CObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(TargetID);
    stream.Get(TargetSubObjID);
    stream.Get(SourceID);
    stream.Get(SourceSubObjID);
    stream.Get(Damage);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c02190
unsigned int CMineAsteroidPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(SystemID);
    stream.Put(Position);
    stream.Put(LootID);
    stream.Put(SecondaryLoot);
    stream.Put(Quantity);
    return stream.FinishEncode(outLength);
}

unsigned int CMineAsteroidPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(SystemID);
    stream.Get(Position);
    stream.Get(LootID);
    stream.Get(SecondaryLoot);
    stream.Get(Quantity);
    return stream.FinishDecode(outLength);
}

unsigned int CSetManeuverPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ShipFrom);
    stream.Put(ObjectID);
    stream.Put(ManeuverID);
    return stream.FinishEncode(outLength);
}

unsigned int CSetManeuverPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ShipFrom);
    stream.Get(ObjectID);
    stream.Get(ManeuverID);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf2440
unsigned int CRequestEventPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(EventType);
    stream.Put(ShipID);
    stream.Put(TargetID);
    stream.Put(SecondID);
    stream.Put(Flag);
    return stream.FinishEncode(outLength);
}

unsigned int CRequestEventPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(EventType);
    stream.Get(ShipID);
    stream.Get(TargetID);
    stream.Get(SecondID);
    stream.Get(Flag);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06bf2760
unsigned int CRequestCancelPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(EventType);
    stream.Put(ShipID);
    stream.Put(TargetID);
    stream.Put(UnusedValue);
    return stream.FinishEncode(outLength);
}

unsigned int CRequestCancelPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(EventType);
    stream.Get(ShipID);
    stream.Get(TargetID);
    stream.Get(UnusedValue);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c01bc0
unsigned int CBadlandsObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(SubObjID);
    stream.Put(BadLandsObjID);
    return stream.FinishEncode(outLength);
}

unsigned int CBadlandsObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(SubObjID);
    stream.Get(BadLandsObjID);
    return stream.FinishDecode(outLength);
}

unsigned int CRequestInvincibilityPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ShipID);
    stream.Get(Reason);
    stream.Get(Invincible);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c081e0
unsigned int CRequestInvincibilityPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ShipID);
    stream.Put(Reason);
    stream.Put(Invincible);
    return stream.FinishEncode(outLength);
}

unsigned int CRequestUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ObjectID);
    stream.Get(ItemID);
    stream.Get(Count);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c07f00
unsigned int CRequestUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ObjectID);
    stream.Put(ItemID);
    stream.Put(Count);
    return stream.FinishEncode(outLength);
}

unsigned int CRequestRemoveItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(EquipID);
    stream.Get(Count);
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c01400
unsigned int CRequestRemoveItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(EquipID);
    stream.Put(Count);
    return stream.FinishEncode(outLength);
}

CRequestInvincibilityPacket::CRequestInvincibilityPacket()
    : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY), ShipID(NO_OBJECT_ID), Reason(0), Invincible(0) {}

CRequestUseItemPacket::CRequestUseItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM), ObjectID(NO_OBJECT_ID), ItemID(0), Count(0) {}

CRequestRemoveItemPacket::CRequestRemoveItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM), EquipID(0), Count(-1) {}

CItemChangePacketBase::CItemChangePacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID), Count(0), Health(0.0f), Mounted(0),
      HardpointSize(0) {}

void CItemChangePacketBase::CopyHardpoint(const char* data, unsigned int size)
{
    if (size == 0 || data == nullptr)
        return;
    HardpointSize = RPCWireCopyBlock(Hardpoint, data, size) ? size : 0;
}

// Wire: selector (the archetype for REQADDITEM, the equipment id for REQMODIFYITEM), count,
// health, mounted, then the hardpoint with its size.
// Retail: 0x06be2d50
unsigned int CItemChangePacketBase::EncodeFields(const unsigned int& selector,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(selector);
    stream.Put(Count);
    stream.Put(Health);
    stream.Put(Mounted);
    stream.Put(HardpointSize);
    stream.PutBytes(Hardpoint.get(), HardpointSize);
    return stream.FinishEncode(outLength);
}

unsigned int CItemChangePacketBase::DecodeFields(unsigned int& selector,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(selector);
    stream.Get(Count);
    stream.Get(Health);
    stream.Get(Mounted);
    stream.Get(HardpointSize);
    if (HardpointSize != 0)
        RPCWireDecodeHardpoint(stream, HardpointSize, Hardpoint);
    return stream.FinishDecode(outLength);
}

CClientInfoRequestPacketBase::CClientInfoRequestPacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID) {}

// Retail: 0x06c03190
unsigned int CClientInfoRequestPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(ID);
    stream.Put(Full);
    return stream.FinishEncode(outLength);
}

unsigned int CClientInfoRequestPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(ID);
    stream.Get(Full);
    return stream.FinishDecode(outLength);
}

void CRequestLaunchPacket::Dump(std::ostream& out) const
{
    out << "   Object ID: " << (unsigned int)Value << "\n";
}

CCreateNewCharacterPacket::CCreateNewCharacterPacket()
    : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR)
{
    // Decode leaves a name of length 0 unwritten.
    Name[0] = L'\0';
}

CCharacterIDPacketBase::CCharacterIDPacketBase(unsigned int id)
    : CDAPacket(id)
{
    CharID.Buffer[0] = '\0';
}

// Retail: 0x06c03f80
unsigned int CCharacterIDPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short length = (unsigned short)std::strlen(CharID.Buffer);
    stream.Put(length);
    stream.PutBytes(CharID.Buffer, length);
    return stream.FinishEncode(outLength);
}

unsigned int CCharacterIDPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    const unsigned short length = stream.Read<unsigned short>();
    // The name must fit CharID with its terminator.
    if (length >= sizeof(CharID.Buffer))
    {
        stream.Fail(PACKET_DECODE_NAME_TOO_LONG);
        return stream.FinishDecode(outLength);
    }
    stream.GetBytes(CharID.Buffer, length);
    CharID.Buffer[length] = '\0';
    return stream.FinishDecode(outLength);
}

// Retail: 0x06c038b0
unsigned int CCreateNewCharacterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short length = (unsigned short)std::wcslen(Name);
    stream.Put(length);
    stream.PutBytes(Name, length * sizeof(wchar_t));
    stream.Put(FactionID);
    stream.Put(BaseID);
    stream.Put(PackageID);
    stream.Put(PilotID);
    return stream.FinishEncode(outLength);
}

unsigned int CCreateNewCharacterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    const unsigned short length = stream.Read<unsigned short>();
    if (length != 0)
    {
        std::wstring decodedName(length, L'\0');
        stream.GetBytes(decodedName.data(), length * sizeof(wchar_t));
        // A longer name is cut.
        std::wcsncpy(Name, decodedName.c_str(), CHARACTER_NAME_CAPACITY);
        Name[CHARACTER_NAME_CAPACITY - 1] = L'\0';
    }
    else
    {
        // Without a name the four ids are read from the count on.
        MarshalPtr -= sizeof(length);
    }
    stream.Get(FactionID);
    stream.Get(BaseID);
    stream.Get(PackageID);
    stream.Get(PilotID);
    return stream.FinishDecode(outLength);
}

void CCharacterIDPacketBase::Dump(std::ostream& out) const
{
    out << "   Character: " << CharID.Buffer << "\n";
}

void CCreateNewCharacterPacket::Dump(std::ostream& out) const
{
    // Prints the address of the name, not its text.
    out << "   Name: " << static_cast<const void*>(Name)
        << "   Fac: " << FactionID << "   Base: " << (unsigned int)BaseID
        << "   Pkg: " << PackageID << "   Pilot: " << PilotID << "\n";
}

// AccountName, Password and CreateFlag stay uninitialised.
CClientLoginPacket::CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}

// Retail: 0x06c04260
unsigned int CClientLoginPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(CreateFlag);
    const unsigned char accountLength = (unsigned char)std::wcslen(AccountName);
    const unsigned char passwordLength = (unsigned char)std::wcslen(Password);
    stream.Put(accountLength);
    stream.Put(passwordLength);
    if (accountLength != 0)
    {
        _wcslwr(AccountName);
        stream.PutBytes(AccountName, accountLength * sizeof(wchar_t));
    }
    stream.PutBytes(Password, passwordLength * sizeof(wchar_t));
    return stream.FinishEncode(outLength);
}

unsigned int CClientLoginPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    std::memset(AccountName, 0, sizeof(AccountName));
    std::memset(Password, 0, sizeof(Password));
    stream.Get(CreateFlag);
    const unsigned char accountLength = stream.Read<unsigned char>();
    const unsigned char passwordLength = stream.Read<unsigned char>();
    stream.GetBytes(AccountName, accountLength * sizeof(wchar_t));
    stream.GetBytes(Password, passwordLength * sizeof(wchar_t));
    return stream.FinishDecode(outLength);
}

void CClientLoginPacket::Dump(std::ostream& out) const
{
    out << "   Account: " << static_cast<const void*>(AccountName) << "\n";
}
