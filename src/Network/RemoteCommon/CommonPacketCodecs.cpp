// The wire codecs of the COMMON channel's packet types (channel 1). Compiled into both
// RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "CommonPacketCodecs.h"
#include "Common/CmnMisc.h" // SinglePlayer selects one of the two FIREWEAPON formats.

#include <cfloat>
#include <cmath>

CUpdateObjectPacket::CUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT)
{
    Position = {0.0f, 0.0f, 0.0f};
    Orientation.w = 1.0f;
    Orientation.x = 0.0f;
    Orientation.y = 0.0f;
    Orientation.z = 0.0f;
}

CPlayerTradePacket::CPlayerTradePacket()
    : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE), Action(0), Reason(0), TargetPlayer(0), Money(0),
      Accepted(0), EquipArchID(0xffffffff), EquipCount(0), EquipHealth(0.0f) {}

// The action and direction determine whether the target contributes to the reported length.
// Retail: 0x06bfff80
unsigned int CPlayerTradePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned char actionByte = (unsigned char)Action;
    if (!stream.Put(&actionByte, sizeof(actionByte))) return PACKET_ENCODE_OVERFLOW;
    const bool isMPServer = IsMPServer();
    bool countTarget = isMPServer;
    bool needTarget = true;
    // The selector is the full dword, though only its low byte is sent.
    switch (Action)
    {
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        countTarget = true;
        break;
    case PLAYER_TRADE_TERMINATE_TRADE:
    {
        const unsigned char reasonByte = (unsigned char)Reason;
        if (!stream.Put(&reasonByte, sizeof(reasonByte))) return PACKET_ENCODE_OVERFLOW;
        needTarget = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.Put(&Money, sizeof(Money))) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.Put(&EquipArchID, sizeof(EquipArchID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&EquipCount, sizeof(EquipCount))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&EquipHealth, sizeof(EquipHealth))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&EquipID, sizeof(EquipID))) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.Put(&EquipArchID, sizeof(EquipArchID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&EquipCount, sizeof(EquipCount))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&EquipID, sizeof(EquipID))) return PACKET_ENCODE_OVERFLOW;
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
        if (!stream.Put(&Accepted, sizeof(Accepted))) return PACKET_ENCODE_OVERFLOW;
        break;
    default:
        needTarget = false;
        break;
    }
    if (needTarget)
    {
        // The target DWORD is counted only in this direction, but the sticky MarshalError is
        // tested on every path before it is written.
        if (countTarget) stream.Reserve(sizeof(TargetPlayer), PACKET_ENCODE_OVERFLOW);
        if (MarshalError != 0) return PACKET_ENCODE_OVERFLOW;
        stream.PutUncounted(&TargetPlayer, sizeof(TargetPlayer));
    }
    return stream.FinishEncodeSuccess(outLength);
}

// An acceptance updates the flag but leaves the target field unchanged.
unsigned int CPlayerTradePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    unsigned char actionByte;
    if (!stream.Get(&actionByte, sizeof(actionByte))) return MarshalError;
    Action = actionByte;
    const bool countDirectedTarget = !IsMPServer();
    bool countTarget = countDirectedTarget;
    bool needTarget = true;
    switch (Action)
    {
    case PLAYER_TRADE_INITIATE_TRADE:
    case PLAYER_TRADE_REQUEST_TRADE:
    case PLAYER_TRADE_STOP_TRADE_REQUEST:
        countTarget = true;
        break;
    case PLAYER_TRADE_TERMINATE_TRADE:
    {
        signed char reasonByte;
        if (!stream.Get(&reasonByte, sizeof(reasonByte))) return MarshalError;
        Reason = reasonByte;
        needTarget = false;
        break;
    }
    case PLAYER_TRADE_SET_TRADE_MONEY:
        if (!stream.Get(&Money, sizeof(Money))) return MarshalError;
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        if (!stream.Get(&EquipArchID, sizeof(EquipArchID))) return MarshalError;
        if (!stream.Get(&EquipCount, sizeof(EquipCount))) return MarshalError;
        if (!stream.Get(&EquipHealth, sizeof(EquipHealth))) return MarshalError;
        if (!stream.Get(&EquipID, sizeof(EquipID))) return MarshalError;
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        if (!stream.Get(&EquipArchID, sizeof(EquipArchID))) return MarshalError;
        if (!stream.Get(&EquipCount, sizeof(EquipCount))) return MarshalError;
        if (!stream.Get(&EquipID, sizeof(EquipID))) return MarshalError;
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
    {
        unsigned char acceptedFlag;
        if (!stream.Get(&acceptedFlag, sizeof(acceptedFlag))) return MarshalError;
        Accepted = (unsigned char)(acceptedFlag != 0);
        if (countDirectedTarget && !stream.Reserve(sizeof(TargetPlayer), PACKET_ENCODE_OVERFLOW))
            return MarshalError;
        // The decoder writes TargetPlayer into the input instead of reading it: the target stays
        // unchanged and the input advances. On the server (IsMPServer) nothing reserves the
        // dword, and the input only advances there (the original writes past the counted end).
        if (countDirectedTarget)
            stream.PutUncounted(&TargetPlayer, sizeof(TargetPlayer));
        else
            stream.CommitReadPointer(sizeof(TargetPlayer));
        needTarget = false;
        break;
    }
    default:
        needTarget = false;
        break;
    }
    if (needTarget)
    {
        if (countTarget && !stream.Reserve(sizeof(TargetPlayer), PACKET_DECODE_OVERRUN))
            return MarshalError;
        // Uncounted (PLAYER_TRADE_SET_TRADE_MONEY, PLAYER_TRADE_ADD_TRADE_EQUIP and
        // PLAYER_TRADE_DEL_TRADE_EQUIP on the server), the dword after the counted end is read
        // only when it lies inside the received bytes, else the target keeps its value.
        if (countTarget || MarshalCursor + sizeof(TargetPlayer) <= MarshalLimit)
            stream.GetUncounted(&TargetPlayer, sizeof(TargetPlayer));
        else
            stream.CommitReadPointer(sizeof(TargetPlayer));
    }
    return stream.Finish(outLength, false);
}

CChatMsgPacket::CChatMsgPacket()
    : CDAPacket(FLPACKET_COMMON_CHATMSG), TargetID(0), SenderID(0), DataSize(0), Data(nullptr) {}

CChatMsgPacket::~CChatMsgPacket()
{
    if (Data != nullptr) ::operator delete(Data);
}

// Retail: 0x06bfebd0
unsigned int CChatMsgPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, sizeof(DataSize))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(Data, DataSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, sizeof(TargetID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SenderID, sizeof(SenderID))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CChatMsgPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&DataSize, sizeof(DataSize))) return MarshalError;
    // The pointer is replaced unconditionally (leaking any previous one).
    const unsigned int result = RPCWireDecodeBlock(*this, stream, DataSize, Data);
    if (result != 0) return result;
    if (!stream.Get(&TargetID, sizeof(TargetID))) return MarshalError;
    if (!stream.Get(&SenderID, sizeof(SenderID))) return MarshalError;
    return stream.Finish(outLength, false);
}

CPopUpDialogPacket::CPopUpDialogPacket()
    : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG), TitleSize(0), TitleData(nullptr), TextSize(0), TextData(nullptr), Buttons(0) {}

CPopUpDialogPacket::~CPopUpDialogPacket()
{
    if (TextData != nullptr) ::operator delete(TextData);
    if (TitleData != nullptr) ::operator delete(TitleData);
}

// Retail: 0x06bfdde0
unsigned int CPopUpDialogPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&TitleSize, sizeof(TitleSize))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(TitleData, TitleSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextSize, sizeof(TextSize))) return PACKET_ENCODE_OVERFLOW;
    // TextSize is announced but TitleSize bytes are reserved and taken from the second block.
    // A text shorter than the title is followed by zeros instead of the bytes after the block.
    if (!stream.Reserve(TitleSize, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int textBytes = TextSize < TitleSize ? TextSize : TitleSize;
    stream.PutUncounted(TextData, textBytes);
    static const unsigned char ZERO_BYTE = 0;
    for (unsigned int index = textBytes; index < TitleSize; ++index)
        stream.PutUncounted(&ZERO_BYTE, sizeof(ZERO_BYTE));
    if (!stream.Put(&Buttons, sizeof(Buttons))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

CCommonBufferPacketBase::CCommonBufferPacketBase(unsigned int id,
    bool nullTerminate)
    : CDAPacket(id), Data(nullptr), OwnsData(false), m_NullTerminate(nullTerminate) {}

CCommonBufferPacketBase::~CCommonBufferPacketBase()
{
    if (OwnsData && Data != nullptr)
    {
        ::operator delete(Data);
    }
}

void CCommonBufferPacketBase::BorrowData(unsigned char* data, unsigned int size)
{
    Data = data;
    DataSize = size;
}

void CCommonBufferPacketBase::AdoptData(unsigned char* data, unsigned int size)
{
    Data = data;
    DataSize = size;
    OwnsData = true;
}

void CCommonBufferPacketBase::CopyData(const void* data, unsigned int size)
{
    Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
    // With the address space exhausted the packet keeps no data.
    if (Data == nullptr)
    {
        DataSize = 0;
        return;
    }
    std::memcpy(Data, data, size);
    DataSize = size;
    OwnsData = true;
}

// Always copy the bytes. Allocate only when the caller has supplied no destination.
void CCommonBufferPacketBase::CopyDataIfNull(const void* data, unsigned int size)
{
    if (Data == nullptr)
    {
        Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        OwnsData = true;
    }
    // With the address space exhausted the packet keeps no data.
    if (Data == nullptr)
    {
        DataSize = 0;
        return;
    }
    std::memcpy(Data, data, size);
    DataSize = size;
}

// Retail: 0x06bfd2d0
unsigned int CCommonBufferPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    // The same body for the eight COMMON buffer packets: the size is reread after the prefix
    // store and reserved unconditionally; failure returns PACKET_ENCODE_OVERFLOW without
    // rewriting the sticky MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, sizeof(DataSize))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(Data, DataSize)) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CCommonBufferPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&DataSize, sizeof(DataSize))) return MarshalError;
    // The room is tested without moving the cursor before the allocation.
    if (!RPCWireFits(*this, DataSize))
    {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    if (Data == nullptr)
    {
        // Only SET_WEAPON_GROUP reserves a terminator. The allocation follows the
        // payload bounds check above; an existing pointer is never resized.
        const unsigned int allocationSize = DataSize + (m_NullTerminate ? 1u : 0u);
        Data = static_cast<unsigned char*>(::operator new(allocationSize, std::nothrow));
        // PACKET_NO_MEMORY with MarshalError still zero and without changing ownership.
        if (Data == nullptr) return PACKET_NO_MEMORY;
        OwnsData = true;
    }
    if (!stream.Get(Data, DataSize)) return MarshalError;
    if (m_NullTerminate) Data[DataSize] = 0;
    return stream.Finish(outLength, false);
}

// Helpers local to this file.
namespace
{
const double FIRE_SMALL_LIMIT = 64.0;
const double FIRE_MEDIUM_LIMIT = 8192.0;
const float FIRE_SMALL_PRE_SCALE = 0.015625f;
const float FIRE_MEDIUM_PRE_SCALE = 0.0001220703125f;
const double FIRE_SMALL_SCALE = 127.0;
const double FIRE_MEDIUM_SCALE = 32767.0;
const double FIRE_SMALL_INVERSE = 64.0 / 127.0;
const double FIRE_MEDIUM_INVERSE = 8192.0 / 32767.0;
const double UPDATE_INVERSE_SCALE = 1.0 / 127.0;

// RPCFirePickTier's answer: the component's width bits at the x position (FIRE_WEAPON_X_SMALL,
// FIRE_WEAPON_X_MEDIUM, or FIRE_TIER_RAW for the raw float), shifted up to the y and z bits.
const unsigned char FIRE_TIER_RAW = 0;
const unsigned int FIRE_WEAPON_Y_SHIFT = 2;
const unsigned int FIRE_WEAPON_Z_SHIFT = 4;

unsigned char RPCUpdateQuantize(const float& value)
{
    return (unsigned char)(__int64)(value * FIRE_SMALL_SCALE);
}

void RPCUpdateExpand(signed char encoded, float& value)
{
    const int quantized = encoded;
    value = (float)(quantized * UPDATE_INVERSE_SCALE);
}

// The test sends equal, greater and unordered (NaN) on to the next tier; only strictly-less
// selects a tier. Z has only the small comparison.
unsigned char RPCFirePickTier(const float& value, bool hasMediumTier)
{
    const float magnitude = std::fabs(value);
    if (magnitude < FIRE_SMALL_LIMIT) return FIRE_WEAPON_X_SMALL;
    if (hasMediumTier && magnitude < FIRE_MEDIUM_LIMIT) return FIRE_WEAPON_X_MEDIUM;
    return FIRE_TIER_RAW;
}

// A float multiply followed by a double multiply, truncated. Tier selection bounds the finite result to +/-32767.
unsigned int RPCFireQuantize(const float& value, bool medium)
{
    const float preScale = medium ? FIRE_MEDIUM_PRE_SCALE : FIRE_SMALL_PRE_SCALE;
    const double scale = medium ? FIRE_MEDIUM_SCALE : FIRE_SMALL_SCALE;
    return (unsigned int)(__int64)((double)value * preScale * scale);
}

bool RPCFirePutComponent(RPCWireStream& stream, const float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit)
{
    if ((flags & smallBit) != 0)
    {
        const unsigned char quantized = (unsigned char)RPCFireQuantize(value, false);
        return stream.Put(&quantized, sizeof(quantized));
    }
    if ((flags & mediumBit) != 0)
    {
        const unsigned short quantized = (unsigned short)RPCFireQuantize(value, true);
        return stream.Put(&quantized, sizeof(quantized));
    }
    return stream.Put(&value, sizeof(value));
}

bool RPCFireGetComponent(RPCWireStream& stream, float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit)
{
    if ((flags & smallBit) != 0)
    {
        signed char encoded;
        if (!stream.Get(&encoded, sizeof(encoded))) return false;
        value = (float)(encoded * FIRE_SMALL_INVERSE);
        return true;
    }
    if ((flags & mediumBit) != 0)
    {
        short encoded;
        if (!stream.Get(&encoded, sizeof(encoded))) return false;
        value = (float)(encoded * FIRE_MEDIUM_INVERSE);
        return true;
    }
    return stream.Get(&value, sizeof(value));
}
} // namespace

// Position keeps its float bits. Orientation and throttle each use one signed byte per component.
// Retail: 0x06bfc0f0
unsigned int CUpdateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&State, sizeof(State))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&ObjectID, sizeof(ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&Position, sizeof(Position))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char x = RPCUpdateQuantize(Orientation.x);
    const unsigned char y = RPCUpdateQuantize(Orientation.y);
    const unsigned char z = RPCUpdateQuantize(Orientation.z);
    const unsigned char w = RPCUpdateQuantize(Orientation.w);
    if (!stream.Put(&x, sizeof(x))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&y, sizeof(y))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&z, sizeof(z))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&w, sizeof(w))) return PACKET_ENCODE_OVERFLOW;
    const unsigned char throttleByte = RPCUpdateQuantize(Throttle);
    if (!stream.Put(&throttleByte, sizeof(throttleByte))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&UpdateTime, sizeof(UpdateTime))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CUpdateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&State, sizeof(State))) return MarshalError;
    if (!stream.Get(&ObjectID, sizeof(ObjectID))) return MarshalError;
    if (!stream.Get(&Position, sizeof(Position))) return MarshalError;
    signed char x;
    signed char y;
    signed char z;
    signed char w;
    // All four bytes are read before the quaternion changes.
    if (!stream.Get(&x, sizeof(x))) return MarshalError;
    if (!stream.Get(&y, sizeof(y))) return MarshalError;
    if (!stream.Get(&z, sizeof(z))) return MarshalError;
    if (!stream.Get(&w, sizeof(w))) return MarshalError;
    RPCUpdateExpand(x, Orientation.x);
    RPCUpdateExpand(y, Orientation.y);
    RPCUpdateExpand(z, Orientation.z);
    RPCUpdateExpand(w, Orientation.w);
    signed char throttleByte;
    if (!stream.Get(&throttleByte, sizeof(throttleByte))) return MarshalError;
    RPCUpdateExpand(throttleByte, Throttle);
    if (!stream.Get(&UpdateTime, sizeof(UpdateTime))) return MarshalError;
    return stream.Finish(outLength, false);
}

// Read the title and text by their separate lengths, even though the encoder uses the title length twice.
unsigned int CPopUpDialogPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // Both helper results are ignored, including PACKET_NO_MEMORY.
    // A sticky marshal error still advances each later checked field's cursor.
    RPCWireDecodeOwnedBlock(*this, stream, TitleSize, TitleData);
    RPCWireDecodeOwnedBlock(*this, stream, TextSize, TextData);
    if (!stream.Get(&Buttons, sizeof(Buttons))) return MarshalError;
    return stream.Finish(outLength, false);
}

CFireWeaponPacket::CFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON), m_ObjectID(0)
{
    m_TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
}

// Single player sends the target as three floats. Multiplayer chooses a width per component.
// Retail: 0x06bfc670
unsigned int CFireWeaponPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (SinglePlayer())
    {
        if (!stream.Put(&m_TargetPos, sizeof(m_TargetPos))) return PACKET_ENCODE_OVERFLOW;
        const unsigned char count = (unsigned char)m_Hardpoints.size();
        if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    }
    else
    {
        unsigned char flags = RPCFirePickTier(m_TargetPos.x, true);
        flags |= (unsigned char)(RPCFirePickTier(m_TargetPos.y, true) << FIRE_WEAPON_Y_SHIFT);
        flags |= (unsigned char)(RPCFirePickTier(m_TargetPos.z, false) << FIRE_WEAPON_Z_SHIFT);
        if (m_Hardpoints.size() == 1) flags |= FIRE_WEAPON_ONE_HARDPOINT;
        if (!stream.Put(&flags, sizeof(flags))) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        if (!RPCFirePutComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM)) return PACKET_ENCODE_OVERFLOW;
        const unsigned char count = (unsigned char)m_Hardpoints.size();
        // The full-size one-element flag and this low-byte test differ at 257.
        if (count != 1 && !stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    }
    for (std::vector<unsigned short>::const_iterator it = m_Hardpoints.begin(); it != m_Hardpoints.end(); ++it)
    {
        if (!stream.Put(&*it, sizeof(*it))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CFireWeaponPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
    unsigned char count;
    if (SinglePlayer())
    {
        if (!stream.Get(&m_TargetPos, sizeof(m_TargetPos))) return MarshalError;
        if (!stream.Get(&count, sizeof(count))) return MarshalError;
    }
    else
    {
        unsigned char flags;
        if (!stream.Get(&flags, sizeof(flags))) return MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM)) return MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM)) return MarshalError;
        if (!RPCFireGetComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM)) return MarshalError;
        if ((flags & FIRE_WEAPON_ONE_HARDPOINT) != 0) count = 1;
        else if (!stream.Get(&count, sizeof(count))) return MarshalError;
    }
    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned short hardpoint;
        if (!stream.Get(&hardpoint, sizeof(hardpoint))) return MarshalError;
        m_Hardpoints.push_back(hardpoint);
    }
    return stream.Finish(outLength, false);
}

CTractorObjectsPacket::CTractorObjectsPacket()
    : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS), m_ObjectID(0), m_TractorEquipID(0) {}

// Retail: 0x06c00aa0
unsigned int CTractorObjectsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TractorEquipID, sizeof(m_TractorEquipID))) return PACKET_ENCODE_OVERFLOW;
    const unsigned short count = (unsigned short)m_TargetIDs.size();
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    // The count is truncated to a WORD but every element goes out.
    for (std::vector<unsigned int>::const_iterator it = m_TargetIDs.begin(); it != m_TargetIDs.end(); ++it)
    {
        if (!stream.Put(&*it, sizeof(*it))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CTractorObjectsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
    if (!stream.Get(&m_TractorEquipID, sizeof(m_TractorEquipID))) return MarshalError;
    unsigned short count;
    if (!stream.Get(&count, sizeof(count))) return MarshalError;
    for (unsigned int index = 0; index < count; ++index)
    {
        unsigned int targetID;
        if (!stream.Get(&targetID, sizeof(targetID))) return MarshalError;
        m_TargetIDs.push_back(targetID); // Decode appends to existing contents.
    }
    return stream.Finish(outLength, false);
}

CGoTradeLanePacket::CGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {}

// Retail: 0x06bff470
unsigned int CGoTradeLanePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TradelaneRing1, sizeof(m_TradelaneRing1))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_TradelaneRing2, sizeof(m_TradelaneRing2))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_MidLane, sizeof(m_MidLane))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CGoTradeLanePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
    if (!stream.Get(&m_TradelaneRing1, sizeof(m_TradelaneRing1))) return MarshalError;
    if (!stream.Get(&m_TradelaneRing2, sizeof(m_TradelaneRing2))) return MarshalError;
    if (!stream.Get(&m_MidLane, sizeof(m_MidLane))) return MarshalError;
    return stream.Finish(outLength, false);
}

CJettisonCargoPacket::CJettisonCargoPacket()
    : CDAPacket(FLPACKET_COMMON_JETTISONCARGO), m_ObjectID(0), m_ItemID(0), m_Count(0) {}

// Retail: 0x06c00820
unsigned int CJettisonCargoPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&m_ObjectID, sizeof(m_ObjectID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_ItemID, sizeof(m_ItemID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&m_Count, sizeof(m_Count))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CJettisonCargoPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&m_ObjectID, sizeof(m_ObjectID))) return MarshalError;
    if (!stream.Get(&m_ItemID, sizeof(m_ItemID))) return MarshalError;
    if (!stream.Get(&m_Count, sizeof(m_Count))) return MarshalError;
    return stream.Finish(outLength, false);
}
