// The wire codecs of the CLIENT channel's packet types (channel 3). Compiled into both
// RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "ClientPacketCodecs.h"
#include "Common/CmnMisc.h"
#include "Decomp/BitCast.h"

#include <climits>
#include <cwchar>
#include <ostream>

// Constants local to this file.
namespace
{
// TRADE_RESPONSE's second field: the 32-bit value of the sender's data pointer.
constexpr unsigned int TRADE_RESPONSE_POINTER_FIELD_SIZE = 4;
// The largest element counts whose byte count does not wrap.
constexpr unsigned int WIDE_COUNT_MAX = UINT_MAX / sizeof(wchar_t);
constexpr unsigned int DWORD_COUNT_MAX = UINT_MAX / sizeof(unsigned int);
// The wide strings of CREATE_NEW_CHARACTER: a character count before the characters.
constexpr unsigned int WIDE_STRING_LENGTH_SIZE = sizeof(unsigned short);
// The characters CreateCharacterInfo::Name holds, its terminator included.
constexpr unsigned int CHARACTER_NAME_CAPACITY =
    sizeof(CreateCharacterInfo::Name) / sizeof(CreateCharacterInfo::Name[0]);
} // namespace

CSaveGamePacket::CSaveGamePacket()
    : CDAPacket(FLPACKET_CLIENT_SAVEGAME), Description(nullptr), DescriptionCount(0)
{
    // CharacterID also initializes its unused tail. Description and its count start at zero.
}

CSaveGamePacket::~CSaveGamePacket()
{
    if (Description != nullptr) ::operator delete(Description);
}

void CSaveGamePacket::CopyDescription(const wchar_t* source, unsigned int count)
{
    if (count == 0 || source == nullptr) return;
    const unsigned int byteCount = count * sizeof(wchar_t);
    Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
    // With the address space exhausted the packet keeps no description.
    if (Description == nullptr) return;
    if (byteCount != 0) std::memcpy(Description, source, byteCount);
    DescriptionCount = count;
}

// The save request carries only the description. Its count includes the terminating wide zero.
// Retail: 0x06be3920
unsigned int CSaveGamePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DescriptionCount, sizeof(DescriptionCount))) return PACKET_ENCODE_OVERFLOW;
    if (DescriptionCount != 0)
    {
        const unsigned int byteCount = DescriptionCount * sizeof(wchar_t);
        if (!stream.Reserve(byteCount, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(Description, byteCount);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CSaveGamePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int count;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    DescriptionCount = count;
    if (DescriptionCount != 0)
    {
        // A count of 0x80000000 or more would wrap the doubled byte count, which would then pass
        // the room test with a short block, so such a count fails.
        if (DescriptionCount > WIDE_COUNT_MAX)
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        const unsigned int byteCount = DescriptionCount * sizeof(wchar_t);
        // The room is tested without moving the cursor, and a failed allocation returns
        // PACKET_NO_MEMORY.
        if (!RPCWireFits(*this, byteCount))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Description = static_cast<wchar_t*>(::operator new(byteCount, std::nothrow));
        if (Description == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Description, byteCount)) return MarshalError;
    }
    return stream.Finish(outLength, false);
}

CTradeResponsePacket::CTradeResponsePacket()
    : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE), DataSize(0), Data(nullptr) {}

// Retail: 0x06be35f0
CTradeResponsePacket::~CTradeResponsePacket()
{
    // The original also cleared Data after the delete, a store the destroyed packet never read.
    ::operator delete(Data);
}

void CTradeResponsePacket::CopyData(const unsigned char* source, unsigned int size)
{
    Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    // With the address space exhausted the packet keeps no data.
    if (Data == nullptr)
    {
        DataSize = 0;
        return;
    }
    if (size != 0) std::memcpy(Data, source, size);
    DataSize = size;
}

// Retail: 0x06be3660
unsigned int CTradeResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, sizeof(DataSize))) return PACKET_ENCODE_OVERFLOW;
    // The pointer value itself goes out, not the bytes it points to.
    if (!stream.Put(&Data, TRADE_RESPONSE_POINTER_FIELD_SIZE)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTradeResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // DataSize bytes are read into a fresh block, although Encode sends only the pointer.
    unsigned int count;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    DataSize = count;
    if (!RPCWireFits(*this, DataSize))
    {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    Data = static_cast<unsigned char*>(::operator new(DataSize, std::nothrow));
    if (Data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(Data, DataSize)) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c02750
unsigned int CMissionResponsePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&OfferID, sizeof(OfferID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&OfferKind, sizeof(OfferKind))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Accepted, sizeof(Accepted))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMissionResponsePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned int wireOfferID;
    if (!stream.Get(&wireOfferID, sizeof(wireOfferID))) return MarshalError;
    OfferID = wireOfferID;
    unsigned long wireOfferKind;
    if (!stream.Get(&wireOfferKind, sizeof(wireOfferKind))) return MarshalError;
    OfferKind = wireOfferKind;
    if (!stream.Get(&Accepted, sizeof(Accepted))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace
{
template<typename T>
bool RPCWireGetThenStore(RPCWireStream& stream, T& field)
{
    T value;
    if (!stream.Get(&value, sizeof(T))) return false;
    field = value;
    return true;
}

bool RPCWireGetVector(CDAPacket& packet, RPCWireStream& stream, Vector& value)
{
    if (!stream.Reserve(RPC_WIRE_VECTOR_SIZE, PACKET_DECODE_OVERRUN)) return false;
    // Integer moves, no x87.
    std::memcpy(&value.x, packet.MarshalBuffer(), sizeof(value.x));
    std::memcpy(&value.y, packet.MarshalBuffer() + sizeof(value.x), sizeof(value.y));
    std::memcpy(&value.z, packet.MarshalBuffer() + sizeof(value.x) + sizeof(value.y),
        sizeof(value.z));
    stream.CommitReadPointer(RPC_WIRE_VECTOR_SIZE);
    return true;
}
} // namespace

// Retail: 0x06c078c0
unsigned int CRequestCollisionGroupsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    // A nonzero helper result is returned unchanged.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = RPCWireEncodeCollisionGroups(stream, Groups);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCollisionGroupsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = RPCWireDecodeCollisionGroups(*this, stream, Groups);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

CDebugCreateShipPacket::CDebugCreateShipPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP), Field_0x14{0.0f, 0.0f, 0.0f},
      Field_0x20{0.0f, 0.0f, 0.0f}, Orientation{1.0f, 0.0f, 0.0f, 0.0f},
      Field_0x3c(0), WideData(nullptr), WideCount(0), DataA(nullptr), DataSizeA(0),
      DataB(nullptr), DataSizeB(0), Field_0x50(0), Field_0x54(0), Field_0x58(0),
      Field_0x5c(0), ArrayCount(0), ArrayData(nullptr) {}

CDebugCreateShipPacket::~CDebugCreateShipPacket()
{
    if (WideData != nullptr) ::operator delete(WideData);
    if (DataA != nullptr) ::operator delete(DataA);
    if (DataB != nullptr) ::operator delete(DataB);
    if (ArrayData != nullptr) ::operator delete(ArrayData);
}

// Retail: 0x06c05c80
unsigned int CDebugCreateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, sizeof(Field_0x00))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x04, sizeof(Field_0x04))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x08, sizeof(Field_0x08))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, sizeof(Field_0x0c))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x10, sizeof(Field_0x10))) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Field_0x14)) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Field_0x20)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Reserve(RPC_WIRE_QUATERNION_SIZE, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    // W/X/Y/Z as integer DWORDs.
    unsigned int quaternionBits[4];
    quaternionBits[0] = BitCast<unsigned int>(Orientation.w);
    quaternionBits[1] = BitCast<unsigned int>(Orientation.x);
    quaternionBits[2] = BitCast<unsigned int>(Orientation.y);
    quaternionBits[3] = BitCast<unsigned int>(Orientation.z);
    stream.PutReserved(quaternionBits, sizeof(quaternionBits));
    if (!stream.Put(&Field_0x3c, sizeof(Field_0x3c))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&WideCount, sizeof(WideCount))) return PACKET_ENCODE_OVERFLOW;
    if (WideCount != 0)
    {
        const unsigned int width = WideCount * sizeof(wchar_t);
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        // The unsigned multiply may wrap to zero; nothing is copied then.
        stream.PutReserved(WideData, width);
    }
    if (!stream.Put(&DataSizeA, sizeof(DataSizeA))) return PACKET_ENCODE_OVERFLOW;
    if (DataSizeA != 0)
    {
        if (!stream.PutBlock(DataA, DataSizeA)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&DataSizeB, sizeof(DataSizeB))) return PACKET_ENCODE_OVERFLOW;
    if (DataSizeB != 0)
    {
        if (!stream.PutBlock(DataB, DataSizeB)) return PACKET_ENCODE_OVERFLOW;
    }
    if (!stream.Put(&Field_0x50, sizeof(Field_0x50))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x54, sizeof(Field_0x54))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x58, sizeof(Field_0x58))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x5c, sizeof(Field_0x5c))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ArrayCount, sizeof(ArrayCount))) return PACKET_ENCODE_OVERFLOW;
    if (ArrayCount != 0)
    {
        const unsigned int width = ArrayCount * sizeof(unsigned int);
        if (!stream.Reserve(width, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
        stream.PutReserved(ArrayData, width);
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugCreateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x04)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x08)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x0c)) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x10)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x14)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Field_0x20)) return MarshalError;
    if (!stream.Reserve(RPC_WIRE_QUATERNION_SIZE, PACKET_DECODE_OVERRUN)) return MarshalError;
    std::memcpy(&Orientation.w, MarshalBuffer(), sizeof(Orientation.w));
    std::memcpy(&Orientation.x, MarshalBuffer() + sizeof(float), sizeof(Orientation.x));
    std::memcpy(&Orientation.y, MarshalBuffer() + 2 * sizeof(float), sizeof(Orientation.y));
    std::memcpy(&Orientation.z, MarshalBuffer() + 3 * sizeof(float), sizeof(Orientation.z));
    stream.CommitReadPointer(RPC_WIRE_QUATERNION_SIZE);
    if (!RPCWireGetThenStore(stream, Field_0x3c)) return MarshalError;
    if (!RPCWireGetThenStore(stream, WideCount)) return MarshalError;
    if (WideCount != 0)
    {
        // A count of 0x80000000 or more would wrap the doubled byte count, which would then pass
        // the room test with a short block, so such a count fails.
        if (WideCount > WIDE_COUNT_MAX)
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        const unsigned int width = WideCount * sizeof(wchar_t);
        // The room is tested without moving the cursor before the allocation.
        if (!RPCWireFits(*this, width))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        WideData = static_cast<wchar_t*>(::operator new(width, std::nothrow));
        // The block can be missing when memory is exhausted; the packet then fails.
        if (WideData == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Reserve(width, PACKET_DECODE_OVERRUN)) return MarshalError;
        if (width != 0) std::memcpy(WideData, MarshalBuffer(), width);
        stream.CommitReadPointer(width);
    }
    if (!RPCWireGetThenStore(stream, DataSizeA)) return MarshalError;
    if (DataSizeA != 0)
    {
        if (!RPCWireFits(*this, DataSizeA))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        DataA = static_cast<unsigned char*>(::operator new(DataSizeA, std::nothrow));
        // The block can be missing when memory is exhausted; the packet then fails.
        if (DataA == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Reserve(DataSizeA, PACKET_DECODE_OVERRUN)) return MarshalError;
        std::memcpy(DataA, MarshalBuffer(), DataSizeA);
        stream.CommitReadPointer(DataSizeA);
    }
    if (!RPCWireGetThenStore(stream, DataSizeB)) return MarshalError;
    if (DataSizeB != 0)
    {
        if (!RPCWireFits(*this, DataSizeB))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        DataB = static_cast<unsigned char*>(::operator new(DataSizeB, std::nothrow));
        // The block can be missing when memory is exhausted; the packet then fails.
        if (DataB == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Reserve(DataSizeB, PACKET_DECODE_OVERRUN)) return MarshalError;
        std::memcpy(DataB, MarshalBuffer(), DataSizeB);
        stream.CommitReadPointer(DataSizeB);
    }
    // The fields alternate between store before pointer move and pointer move before store.
    if (!stream.Get(&Field_0x50, sizeof(Field_0x50))) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x54)) return MarshalError;
    if (!stream.Get(&Field_0x58, sizeof(Field_0x58))) return MarshalError;
    if (!RPCWireGetThenStore(stream, Field_0x5c)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ArrayCount)) return MarshalError;
    if (ArrayCount != 0)
    {
        // A count of 0x40000000 or more would wrap the byte count the same way, so such a count
        // fails.
        if (ArrayCount > DWORD_COUNT_MAX)
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        const unsigned int width = ArrayCount * sizeof(unsigned int);
        if (!RPCWireFits(*this, width))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        ArrayData = static_cast<unsigned int*>(::operator new(width, std::nothrow));
        // The block can be missing when memory is exhausted; the packet then fails.
        if (ArrayData == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Reserve(width, PACKET_DECODE_OVERRUN)) return MarshalError;
        if (width != 0) std::memcpy(ArrayData, MarshalBuffer(), width);
        stream.CommitReadPointer(width);
    }
    return stream.Finish(outLength, false);
}

CDebugLoadSystemPacket::CDebugLoadSystemPacket()
    : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM), Data(nullptr), DataSize(0) {}

CDebugLoadSystemPacket::~CDebugLoadSystemPacket()
{
    if (Data != nullptr) ::operator delete(Data);
}

// Retail: 0x06c06800
unsigned int CDebugLoadSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, sizeof(DataSize))) return PACKET_ENCODE_OVERFLOW;
    // The size is reread after the prefix store and the body is reserved unconditionally (a
    // zero size copies nothing).
    if (!stream.Reserve(DataSize, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    stream.PutReserved(Data, DataSize);
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugLoadSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, DataSize)) return MarshalError;
    if (DataSize != 0)
    {
        // The room is tested before the allocation, and a failed allocation fails the packet.
        if (!RPCWireFits(*this, DataSize))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Data = static_cast<char*>(::operator new(DataSize, std::nothrow));
        if (Data == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Reserve(DataSize, PACKET_DECODE_OVERRUN)) return MarshalError;
        std::memcpy(Data, MarshalBuffer(), DataSize);
        stream.CommitReadPointer(DataSize);
    }
    return stream.Finish(outLength, false);
}

// Retail: 0x06c06e90
unsigned int CDebugDestroyObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, sizeof(Field_0x00))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x04, sizeof(Field_0x04))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugDestroyObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, Field_0x00)) return MarshalError;
    if (!stream.Get(&Field_0x04, sizeof(Field_0x04))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c07360
unsigned int CDebugConsolePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    // The command is a fixed 128-byte block.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, sizeof(Field_0x00))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(Command, sizeof(Command))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugConsolePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, sizeof(Field_0x00))) return MarshalError;
    if (!stream.Get(Command, sizeof(Command))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c070c0
unsigned int CDebugRelocateShipPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&Field_0x00, sizeof(Field_0x00))) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Position)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugRelocateShipPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&Field_0x00, sizeof(Field_0x00))) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Position)) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c06b10
unsigned int CDebugFreeSystemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDebugFreeSystemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

CMunitionCollisionPacket::CMunitionCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION), ProjectileArchID(0), AttackerID(0), ObjectID(0),
      SubObjID(SUBOBJ_ID_NONE), HitPosition{0.0f, 0.0f, 0.0f} {}

CObjectCollisionPacket::CObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION), SourceID(0), SourceSubObjID(0), TargetID(0),
      TargetSubObjID(0), Damage(0.0f) {}

CBadlandsObjectCollisionPacket::CBadlandsObjectCollisionPacket()
    : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), BadLandsObjID(0), SubObjID(0), ObjectID(0) {}

CMineAsteroidPacket::CMineAsteroidPacket()
    : CDAPacket(FLPACKET_CLIENT_MINEASTEROID), Position{0.0f, 0.0f, 0.0f} {}

CSetManeuverPacket::CSetManeuverPacket()
    : CDAPacket(FLPACKET_CLIENT_SETMANEUVER), ShipFrom(0), ObjectID(0), ManeuverID(0) {}

CRequestEventPacket::CRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {}
CRequestCancelPacket::CRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {}

// Retail: 0x06c01820
unsigned int CMunitionCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ProjectileArchID, sizeof(ProjectileArchID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&AttackerID, sizeof(AttackerID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, sizeof(SubObjID))) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, HitPosition)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMunitionCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, ProjectileArchID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, AttackerID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ObjectID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SubObjID)) return MarshalError;
    if (!RPCWireGetVector(*this, stream, HitPosition)) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c01e40
unsigned int CObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&TargetID, sizeof(TargetID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetSubObjID, sizeof(TargetSubObjID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SourceID, sizeof(SourceID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SourceSubObjID, sizeof(SourceSubObjID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Damage)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, TargetID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetSubObjID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SourceID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SourceSubObjID)) return MarshalError;
    if (!stream.Get(&Damage, sizeof(Damage))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c02190
unsigned int CMineAsteroidPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&SystemID, sizeof(SystemID))) return PACKET_ENCODE_OVERFLOW;
    if (!RPCWirePutVector(stream, Position)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&LootID, sizeof(LootID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SecondaryLoot, sizeof(SecondaryLoot))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Quantity, sizeof(Quantity))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CMineAsteroidPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&SystemID, sizeof(SystemID))) return MarshalError;
    if (!RPCWireGetVector(*this, stream, Position)) return MarshalError;
    if (!RPCWireGetThenStore(stream, LootID)) return MarshalError;
    if (!stream.Get(&SecondaryLoot, sizeof(SecondaryLoot))) return MarshalError;
    if (!stream.Get(&Quantity, sizeof(Quantity))) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CSetManeuverPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    const unsigned int* fields[3] = { &ShipFrom, &ObjectID, &ManeuverID };
    return RPCWireEncodeDwords(*this, fields, 3, bufferHolder, capacity, outLength);
}

unsigned int CSetManeuverPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    unsigned int* fields[3] = { &ShipFrom, &ObjectID, &ManeuverID };
    return RPCWireDecodeDwords(*this, fields, 3, buffer, size, outLength);
}

// Retail: 0x06bf2440
unsigned int CRequestEventPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&EventType, sizeof(EventType))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, sizeof(ShipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, sizeof(TargetID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SecondID, sizeof(SecondID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Flag, sizeof(Flag))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestEventPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, EventType)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ShipID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SecondID)) return MarshalError;
    if (!stream.Get(&Flag, sizeof(Flag))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06bf2760
unsigned int CRequestCancelPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&EventType, sizeof(EventType))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ShipID, sizeof(ShipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, sizeof(TargetID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Field_0x0c, sizeof(Field_0x0c))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestCancelPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, EventType)) return MarshalError;
    if (!RPCWireGetThenStore(stream, ShipID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, TargetID)) return MarshalError;
    if (!stream.Get(&Field_0x0c, sizeof(Field_0x0c))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c01bc0
unsigned int CBadlandsObjectCollisionPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SubObjID, sizeof(SubObjID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&BadLandsObjID, sizeof(BadLandsObjID))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CBadlandsObjectCollisionPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!RPCWireGetThenStore(stream, ObjectID)) return MarshalError;
    if (!RPCWireGetThenStore(stream, SubObjID)) return MarshalError;
    if (!stream.Get(&BadLandsObjID, sizeof(BadLandsObjID))) return MarshalError;
    return stream.Finish(outLength, false);
}

unsigned int CRequestInvincibilityPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ShipID, sizeof(ShipID))) return MarshalError;
    if (!stream.Get(&Reason, sizeof(Reason))) return MarshalError;
    if (!stream.Get(&Invincible, sizeof(Invincible))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c081e0
unsigned int CRequestInvincibilityPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ShipID, sizeof(ShipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Reason, sizeof(Reason))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Invincible, sizeof(Invincible))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestUseItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&ItemID, sizeof(ItemID))) return MarshalError;
    if (!stream.Get(&Count, sizeof(Count))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c07f00
unsigned int CRequestUseItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ItemID, sizeof(ItemID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, sizeof(Count))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CRequestRemoveItemPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&EquipID, sizeof(EquipID))) return MarshalError;
    if (!stream.Get(&Count, sizeof(Count))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Retail: 0x06c01400
unsigned int CRequestRemoveItemPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    // Failure returns PACKET_ENCODE_OVERFLOW without rewriting the sticky MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&EquipID, sizeof(EquipID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, sizeof(Count))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

CRequestInvincibilityPacket::CRequestInvincibilityPacket()
    : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY), ShipID(0), Reason(0), Invincible(0) {}

CRequestUseItemPacket::CRequestUseItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM), ObjectID(0), ItemID(0), Count(0) {}

CRequestRemoveItemPacket::CRequestRemoveItemPacket()
    : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM), EquipID(0), Count(-1) {}

CItemChangePacketBase::CItemChangePacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID), Count(0), Health(0.0f), Mounted(0),
      HardpointSize(0), Hardpoint(nullptr) {}

CItemChangePacketBase::~CItemChangePacketBase()
{
    if (Hardpoint != nullptr) ::operator delete(Hardpoint);
}

void CItemChangePacketBase::CopyHardpoint(const void* data, unsigned int size)
{
    if (size == 0 || data == nullptr)
        return;
    // An existing pointer is replaced without being freed.
    Hardpoint = static_cast<char*>(::operator new(size, std::nothrow));
    // With the address space exhausted the packet keeps no hardpoint.
    if (Hardpoint == nullptr)
    {
        HardpointSize = 0;
        return;
    }
    std::memcpy(Hardpoint, data, size);
    HardpointSize = size;
}

// The encoder of REQADDITEM; REQMODIFYITEM's has the same body.
// The first field selects an archetype when adding an item and an equipment ID when modifying one.
// Retail: 0x06be2d50
unsigned int CItemChangePacketBase::EncodeFields(const unsigned int& selector,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&selector, sizeof(selector))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Count, sizeof(Count))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutFloat(Health)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Mounted, sizeof(Mounted))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&HardpointSize, sizeof(HardpointSize))) return PACKET_ENCODE_OVERFLOW;
    if (HardpointSize != 0 && !stream.PutBlock(Hardpoint, HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CItemChangePacketBase::DecodeFields(unsigned int& selector,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&selector, sizeof(selector))) return MarshalError;
    if (!stream.Get(&Count, sizeof(Count))) return MarshalError;
    if (!stream.Get(&Health, sizeof(Health))) return MarshalError;
    if (!stream.Get(&Mounted, sizeof(Mounted))) return MarshalError;
    if (!stream.Get(&HardpointSize, sizeof(HardpointSize))) return MarshalError;
    if (HardpointSize != 0)
    {
        // Server.dll interns the name (StringAlloc), so a hardpoint block above
        // RPC_HARDPOINT_MAX_SIZE fails.
        if (HardpointSize > RPC_HARDPOINT_MAX_SIZE)
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        // The room is tested without moving the body cursor, and a failed allocation returns
        // PACKET_NO_MEMORY.
        if (!RPCWireFits(*this, HardpointSize))
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        Hardpoint = static_cast<char*>(::operator new(HardpointSize, std::nothrow));
        if (Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(Hardpoint, HardpointSize)) return MarshalError;
        // Server.dll's ReqAddItem / ReqModifyItem StringAlloc the block as a C string, so one
        // whose last byte is not 0 is refused.
        if (Hardpoint[HardpointSize - 1] != '\0')
        {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return stream.Finish(outLength, false);
}

CClientInfoRequestPacketBase::CClientInfoRequestPacketBase(unsigned int packetTypeID)
    : CDAPacket(packetTypeID) {}

// The encoder of REQUESTBASEINFO; REQUESTLOCATIONINFO's has the same body.
// Retail: 0x06c03190
unsigned int CClientInfoRequestPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&ID, sizeof(ID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Full, sizeof(Full))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientInfoRequestPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&ID, sizeof(ID))) return MarshalError;
    if (!stream.Get(&Full, sizeof(Full))) return MarshalError;
    return stream.Finish(outLength, false);
}

void CRequestLaunchPacket::Dump(std::ostream& out) const
{
    out << "   Object ID: " << Value << "\n";
}

CCreateNewCharacterPacket::CCreateNewCharacterPacket()
    : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR)
{
    // The name starts empty: a name of length 0 on the wire never writes it before the
    // dispatcher copies it with wcscpy.
    Name[0] = L'\0';
}

CCharacterIDPacketBase::CCharacterIDPacketBase(unsigned int id)
    : CDAPacket(id)
{
    // CharacterID also initializes the unused tail, which the strlen-based wire body never
    // reaches.
    CharID.Buffer[0] = '\0';
}

// The encoder of SELECTCHARACTER; DESTROYCHAR's has the same body.
// Retail: 0x06c03f80
unsigned int CCharacterIDPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned short length = (unsigned short)(
        std::strlen(CharID.Buffer));
    if (!stream.Put(&length, sizeof(length))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.PutBlock(CharID.Buffer, length)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCharacterIDPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned short length;
    if (!stream.Get(&length, sizeof(length))) return MarshalError;
    // An explicit error; the prefix pointer has moved already, MarshalError remains zero and
    // the body length is not reserved.
    if (length >= sizeof(CharID.Buffer)) return PACKET_DECODE_NAME_TOO_LONG;
    if (!stream.Get(CharID.Buffer, length)) return MarshalError;
    CharID.Buffer[length] = '\0';
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace
{
    // These string helpers return an error without writing MarshalError. Their
    // strict capacity comparison and delayed pointer commit differ from scalar IO.
    unsigned int RPCEncodeWideString(CDAPacket& packet, const wchar_t* value)
    {
        unsigned char* destination = packet.MarshalBuffer();
        packet.MarshalCursor += WIDE_STRING_LENGTH_SIZE;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_ENCODE_OVERFLOW;
        const unsigned short length = (unsigned short)std::wcslen(value);
        std::memcpy(destination, &length, sizeof(length));
        const unsigned int byteCount = (unsigned int)length * sizeof(wchar_t);
        packet.MarshalCursor += byteCount;
        destination += sizeof(length);
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_ENCODE_OVERFLOW;
        std::memcpy(destination, value, byteCount);
        packet.SetMarshalBuffer(destination + byteCount);
        return 0;
    }

    // The caller owns a nonempty result. An empty string advances the count alone.
    unsigned int RPCDecodeWideString(CDAPacket& packet, wchar_t** value)
    {
        unsigned char* source = packet.MarshalBuffer();
        packet.MarshalCursor += WIDE_STRING_LENGTH_SIZE;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_DECODE_OVERRUN;
        unsigned short length;
        std::memcpy(&length, source, sizeof(length));
        source += sizeof(length);
        const unsigned int byteCount = (unsigned int)length * sizeof(wchar_t);
        packet.MarshalCursor += byteCount;
        if (packet.MarshalCursor >= packet.MarshalLimit) return PACKET_DECODE_OVERRUN;
        *value = nullptr;
        // A zero-length value leaves the input pointer untouched.
        if (length == 0)
            return 0;
        *value = static_cast<wchar_t*>(::operator new(byteCount + sizeof(wchar_t), std::nothrow));
        if (*value == nullptr) return PACKET_NO_MEMORY;
        std::memcpy(*value, source, byteCount);
        (*value)[length] = L'\0';
        packet.SetMarshalBuffer(source + byteCount);
        return 0;
    }
} // namespace

// Retail: 0x06c038b0
unsigned int CCreateNewCharacterPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (RPCEncodeWideString(*this, Name) != 0) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&FactionID, sizeof(FactionID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&BaseID, sizeof(BaseID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&PackageID, sizeof(PackageID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&PilotID, sizeof(PilotID))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCreateNewCharacterPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    wchar_t* decodedName;
    if (RPCDecodeWideString(*this, &decodedName) != 0) return PACKET_DECODE_OVERRUN;
    if (decodedName != nullptr)
    {
        // At most CreateCharacterInfo::Name's characters, the last one 0.
        std::wcsncpy(Name, decodedName, CHARACTER_NAME_CAPACITY);
        Name[CHARACTER_NAME_CAPACITY - 1] = L'\0';
        ::operator delete(decodedName);
    }
    if (!stream.Get(&FactionID, sizeof(FactionID))) return MarshalError;
    if (!stream.Get(&BaseID, sizeof(BaseID))) return MarshalError;
    if (!stream.Get(&PackageID, sizeof(PackageID))) return MarshalError;
    if (!stream.Get(&PilotID, sizeof(PilotID))) return MarshalError;
    return stream.Finish(outLength, false);
}

void CCharacterIDPacketBase::Dump(std::ostream& out) const
{
    out << "   Character: " << CharID.Buffer << "\n";
}

void CCreateNewCharacterPacket::Dump(std::ostream& out) const
{
    // The name's address goes out via operator<<(const void*), not its text.
    out << "   Name: " << static_cast<const void*>(Name)
        << "   Fac: " << FactionID << "   Base: " << BaseID
        << "   Pkg: " << PackageID << "   Pilot: " << PilotID << "\n";
}

// The constructor leaves both string buffers and the creation byte uninitialized.
CClientLoginPacket::CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {}

// Retail: 0x06c04260
unsigned int CClientLoginPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&CreateFlag, sizeof(CreateFlag))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char accountLength = (unsigned char)std::wcslen(AccountName);
    const unsigned char passwordLength = (unsigned char)std::wcslen(Password);
    if (!stream.Put(&accountLength, sizeof(accountLength))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&passwordLength, sizeof(passwordLength))) return PACKET_ENCODE_OVERFLOW;
    if (accountLength != 0)
    {
        // The lowercasing precedes the account-buffer capacity check.
        _wcslwr(AccountName);
        if (!stream.PutBlock(AccountName, (unsigned int)accountLength * sizeof(wchar_t)))
            return PACKET_ENCODE_OVERFLOW;
    }
    if (passwordLength != 0)
    {
        if (!stream.PutBlock(Password, (unsigned int)passwordLength * sizeof(wchar_t)))
            return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CClientLoginPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Clears the two strings and CreateFlag.
    std::memset(AccountName, 0, sizeof(AccountName));
    std::memset(Password, 0, sizeof(Password));
    CreateFlag = 0;
    if (!stream.Get(&CreateFlag, sizeof(CreateFlag))) return MarshalError;
    unsigned char accountLength;
    unsigned char passwordLength;
    if (!stream.Get(&accountLength, sizeof(accountLength))) return MarshalError;
    if (!stream.Get(&passwordLength, sizeof(passwordLength))) return MarshalError;
    if (accountLength != 0)
    {
        if (!stream.Get(AccountName, (unsigned int)accountLength * sizeof(wchar_t))) return MarshalError;
        AccountName[accountLength] = L'\0';
    }
    if (passwordLength != 0)
    {
        if (!stream.Get(Password, (unsigned int)passwordLength * sizeof(wchar_t))) return MarshalError;
        Password[passwordLength] = L'\0';
    }
    return stream.Finish(outLength, false);
}

void CClientLoginPacket::Dump(std::ostream& out) const
{
    out << "   Account: " << static_cast<const void*>(AccountName) << "\n";
}
