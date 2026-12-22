// The wire codecs of the COMMON channel's packet types (channel 1), compiled into both remote
// DLLs.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "CommonPacketCodecs.h"
#include "Common/CmnMisc.h" // SinglePlayer selects one of the two FIREWEAPON formats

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

// Action and direction decide whether the target counts in the reported length.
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
    // Action is tested as a whole, but only its low byte is sent.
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
        if (countTarget) stream.Reserve(sizeof(TargetPlayer), PACKET_ENCODE_OVERFLOW);
        if (MarshalError != 0) return PACKET_ENCODE_OVERFLOW;
        stream.PutUncounted(&TargetPlayer, sizeof(TargetPlayer));
    }
    return stream.FinishEncodeSuccess(outLength);
}

// An acceptance sets Accepted but leaves TargetPlayer unchanged.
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
        // The target is skipped, not read. On the server it is not counted in the length, so the
        // input can move past the counted end here.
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
        // On the server the target of SET_TRADE_MONEY, ADD_TRADE_EQUIP and DEL_TRADE_EQUIP is not
        // counted. It is read only when it lies inside the received bytes; otherwise TargetPlayer
        // keeps its value.
        if (countTarget || MarshalCursor + sizeof(TargetPlayer) <= MarshalLimit)
            stream.GetUncounted(&TargetPlayer, sizeof(TargetPlayer));
        else
            stream.CommitReadPointer(sizeof(TargetPlayer));
    }
    return stream.Finish(outLength, false);
}

CChatMsgPacket::CChatMsgPacket()
    : CDAPacket(FLPACKET_COMMON_CHATMSG), TargetID(0), SenderID(0), DataSize(0) {}

// Retail: 0x06bfebd0
unsigned int CChatMsgPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&DataSize, sizeof(DataSize))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(Data.get(), DataSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TargetID, sizeof(TargetID))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&SenderID, sizeof(SenderID))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CChatMsgPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    if (!stream.Get(&DataSize, sizeof(DataSize))) return MarshalError;
    const unsigned int result = RPCWireDecodeBlock(*this, stream, DataSize, Data);
    if (result != 0) return result;
    if (!stream.Get(&TargetID, sizeof(TargetID))) return MarshalError;
    if (!stream.Get(&SenderID, sizeof(SenderID))) return MarshalError;
    return stream.Finish(outLength, false);
}

CPopUpDialogPacket::CPopUpDialogPacket()
    : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG), TitleSize(0), TextSize(0), Buttons(0) {}

// Retail: 0x06bfdde0
unsigned int CPopUpDialogPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&TitleSize, sizeof(TitleSize))) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(TitleData.get(), TitleSize)) return PACKET_ENCODE_OVERFLOW;
    if (!stream.Put(&TextSize, sizeof(TextSize))) return PACKET_ENCODE_OVERFLOW;
    // TextSize goes out, but then only TitleSize bytes of the text. A text shorter than the title
    // is filled up with zeros.
    if (!stream.Reserve(TitleSize, PACKET_ENCODE_OVERFLOW)) return PACKET_ENCODE_OVERFLOW;
    const unsigned int textBytes = TextSize < TitleSize ? TextSize : TitleSize;
    stream.PutUncounted(TextData.get(), textBytes);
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
    if (Data == nullptr)
    {
        DataSize = 0;
        return;
    }
    std::memcpy(Data, data, size);
    DataSize = size;
    OwnsData = true;
}

// Retail: 0x06bfd2d0
unsigned int CCommonBufferPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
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
    // Tested before the allocation.
    if (!RPCWireFits(*this, DataSize))
    {
        MarshalError = PACKET_DECODE_OVERRUN;
        return MarshalError;
    }
    if (Data == nullptr)
    {
        // Only SET_WEAPON_GROUP adds a terminator. An existing buffer is not enlarged.
        const unsigned int allocationSize = DataSize + (m_NullTerminate ? 1u : 0u);
        Data = static_cast<unsigned char*>(::operator new(allocationSize, std::nothrow));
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

// RPCFirePickTier gives the width bits of the x component (FIRE_WEAPON_X_SMALL,
// FIRE_WEAPON_X_MEDIUM, or FIRE_TIER_RAW for the raw float); the shifts move them to the y and z
// bits.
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

// A value equal to a limit, or NaN, goes on to the next width. The z component has no medium
// width.
unsigned char RPCFirePickTier(const float& value, bool hasMediumTier)
{
    const float magnitude = std::fabs(value);
    if (magnitude < FIRE_SMALL_LIMIT) return FIRE_WEAPON_X_SMALL;
    if (hasMediumTier && magnitude < FIRE_MEDIUM_LIMIT) return FIRE_WEAPON_X_MEDIUM;
    return FIRE_TIER_RAW;
}

// The order of the two multiplications decides the bytes in the packet.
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

// Position is sent as floats, orientation and throttle as one signed byte per component.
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

// Reads the title and the text by their own lengths, although Encode sends the text with the
// length of the title.
unsigned int CPopUpDialogPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    // A failed block sets the sticky MarshalError, so the next read reports it. PACKET_NO_MEMORY
    // is lost.
    RPCWireDecodeOwnedBlock(*this, stream, TitleSize, TitleData);
    RPCWireDecodeOwnedBlock(*this, stream, TextSize, TextData);
    if (!stream.Get(&Buttons, sizeof(Buttons))) return MarshalError;
    return stream.Finish(outLength, false);
}

CFireWeaponPacket::CFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON), m_ObjectID(0)
{
    m_TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX};
}

// Single player sends the target as three floats, multiplayer chooses a width per component.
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
        // No count is sent for exactly one hardpoint. With 257 the count is left out too, but the
        // flag for one hardpoint is not set.
        if (count != 1 && !stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    }
    for (unsigned short hardpoint : m_Hardpoints)
    {
        if (!stream.Put(&hardpoint, sizeof(hardpoint))) return PACKET_ENCODE_OVERFLOW;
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
    // The count is cut to 16 bits, but every id goes out.
    for (unsigned int targetID : m_TargetIDs)
    {
        if (!stream.Put(&targetID, sizeof(targetID))) return PACKET_ENCODE_OVERFLOW;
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
        m_TargetIDs.push_back(targetID); // existing ids stay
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
