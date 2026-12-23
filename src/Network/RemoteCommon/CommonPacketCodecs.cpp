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
    stream.Put((unsigned char)Action);
    bool countTarget = IsMPServer();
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
        stream.Put((unsigned char)Reason);
        needTarget = false;
        break;
    case PLAYER_TRADE_SET_TRADE_MONEY:
        stream.Put(Money);
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        stream.Put(EquipArchID);
        stream.Put(EquipCount);
        stream.Put(EquipHealth);
        stream.Put(EquipID);
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        stream.Put(EquipArchID);
        stream.Put(EquipCount);
        stream.Put(EquipID);
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
        stream.Put(Accepted);
        break;
    default:
        needTarget = false;
        break;
    }
    if (needTarget)
    {
        if (countTarget) stream.Reserve(sizeof(TargetPlayer), PACKET_ENCODE_OVERFLOW);
        if (!stream.Failed()) stream.PutUncounted(&TargetPlayer, sizeof(TargetPlayer));
    }
    return stream.FinishEncode(outLength);
}

// An acceptance sets Accepted but leaves TargetPlayer unchanged.
unsigned int CPlayerTradePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    Action = stream.Read<unsigned char>();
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
        Reason = stream.Read<signed char>();
        needTarget = false;
        break;
    case PLAYER_TRADE_SET_TRADE_MONEY:
        stream.Get(Money);
        break;
    case PLAYER_TRADE_ADD_TRADE_EQUIP:
        stream.Get(EquipArchID);
        stream.Get(EquipCount);
        stream.Get(EquipHealth);
        stream.Get(EquipID);
        break;
    case PLAYER_TRADE_DEL_TRADE_EQUIP:
        stream.Get(EquipArchID);
        stream.Get(EquipCount);
        stream.Get(EquipID);
        break;
    case PLAYER_TRADE_ACCEPT_TRADE:
        Accepted = stream.Read<unsigned char>() != 0;
        // The target is skipped, not read. On the server it is not counted in the length, so the
        // input can move past the counted end here.
        if (countDirectedTarget) stream.Reserve(sizeof(TargetPlayer), PACKET_ENCODE_OVERFLOW);
        stream.Skip(sizeof(TargetPlayer));
        needTarget = false;
        break;
    default:
        needTarget = false;
        break;
    }
    if (needTarget)
    {
        if (countTarget) stream.Reserve(sizeof(TargetPlayer), PACKET_DECODE_OVERRUN);
        // On the server the target of SET_TRADE_MONEY, ADD_TRADE_EQUIP and DEL_TRADE_EQUIP is not
        // counted. It is read only when it lies inside the received bytes; otherwise TargetPlayer
        // keeps its value.
        if (countTarget ? !stream.Failed() : stream.Fits(sizeof(TargetPlayer)))
            stream.GetUncounted(&TargetPlayer, sizeof(TargetPlayer));
    }
    return stream.FinishDecode(outLength);
}

CChatMsgPacket::CChatMsgPacket()
    : CDAPacket(FLPACKET_COMMON_CHATMSG), TargetID(0), SenderID(0), DataSize(0) {}

// Retail: 0x06bfebd0
unsigned int CChatMsgPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(DataSize);
    stream.PutBytes(Data.get(), DataSize);
    stream.Put(TargetID);
    stream.Put(SenderID);
    return stream.FinishEncode(outLength);
}

unsigned int CChatMsgPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(DataSize);
    RPCWireDecodeBlock(stream, DataSize, Data);
    stream.Get(TargetID);
    stream.Get(SenderID);
    return stream.FinishDecode(outLength);
}

CPopUpDialogPacket::CPopUpDialogPacket()
    : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG), TitleSize(0), TextSize(0), Buttons(0) {}

// Retail: 0x06bfdde0
unsigned int CPopUpDialogPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(TitleSize);
    stream.PutBytes(TitleData.get(), TitleSize);
    stream.Put(TextSize);
    // TextSize goes out, but then only TitleSize bytes of the text. A text shorter than the title
    // is filled up with zeros.
    const unsigned int textBytes = TextSize < TitleSize ? TextSize : TitleSize;
    stream.PutBytes(TextData.get(), textBytes);
    for (unsigned int index = textBytes; index < TitleSize && !stream.Failed(); ++index)
        stream.Put((unsigned char)0);
    stream.Put(Buttons);
    return stream.FinishEncode(outLength);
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
    stream.Put(DataSize);
    stream.PutBytes(Data, DataSize);
    return stream.FinishEncode(outLength);
}

unsigned int CCommonBufferPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(DataSize);
    // Tested before the allocation.
    if (!stream.Fits(DataSize))
    {
        stream.Fail(PACKET_DECODE_OVERRUN);
        return stream.FinishDecode(outLength);
    }
    if (Data == nullptr)
    {
        // Only SET_WEAPON_GROUP adds a terminator. An existing buffer is not enlarged.
        const unsigned int allocationSize = DataSize + (m_NullTerminate ? 1u : 0u);
        Data = static_cast<unsigned char*>(::operator new(allocationSize, std::nothrow));
        if (Data == nullptr) return PACKET_NO_MEMORY;
        OwnsData = true;
    }
    stream.GetBytes(Data, DataSize);
    if (m_NullTerminate) Data[DataSize] = 0;
    return stream.FinishDecode(outLength);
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

// RPCFirePickTier gives the width bits of the x component (FIRE_WEAPON_X_SMALL,
// FIRE_WEAPON_X_MEDIUM, or FIRE_TIER_RAW for the raw float); the shifts move them to the y and z
// bits.
const unsigned char FIRE_TIER_RAW = 0;
const unsigned int FIRE_WEAPON_Y_SHIFT = 2;
const unsigned int FIRE_WEAPON_Z_SHIFT = 4;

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

void RPCFirePutComponent(RPCWireStream& stream, const float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit)
{
    if ((flags & smallBit) != 0)
        stream.Put((unsigned char)RPCFireQuantize(value, false));
    else if ((flags & mediumBit) != 0)
        stream.Put((unsigned short)RPCFireQuantize(value, true));
    else
        stream.Put(value);
}

void RPCFireGetComponent(RPCWireStream& stream, float& value,
    unsigned char flags, unsigned char smallBit, unsigned char mediumBit)
{
    if ((flags & smallBit) != 0)
        value = (float)(stream.Read<signed char>() * FIRE_SMALL_INVERSE);
    else if ((flags & mediumBit) != 0)
        value = (float)(stream.Read<short>() * FIRE_MEDIUM_INVERSE);
    else
        stream.Get(value);
}
} // namespace

// Position is sent as floats, orientation and throttle as one signed byte per component.
// Retail: 0x06bfc0f0
unsigned int CUpdateObjectPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(State);
    stream.Put(ObjectID);
    stream.Put(Position);
    RPCWirePutOrientation(stream, Orientation);
    RPCWirePutUnit(stream, Throttle);
    stream.Put(UpdateTime);
    return stream.FinishEncode(outLength);
}

unsigned int CUpdateObjectPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(State);
    stream.Get(ObjectID);
    stream.Get(Position);
    RPCWireGetOrientation(stream, Orientation);
    RPCWireGetUnit(stream, Throttle);
    stream.Get(UpdateTime);
    return stream.FinishDecode(outLength);
}

// Reads the title and the text by their own lengths, although Encode sends the text with the
// length of the title.
unsigned int CPopUpDialogPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    RPCWireDecodeOwnedBlock(stream, TitleSize, TitleData);
    RPCWireDecodeOwnedBlock(stream, TextSize, TextData);
    stream.Get(Buttons);
    return stream.FinishDecode(outLength);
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
    stream.Put(m_ObjectID);
    if (SinglePlayer())
    {
        stream.Put(m_TargetPos);
        stream.Put((unsigned char)m_Hardpoints.size());
    }
    else
    {
        unsigned char flags = RPCFirePickTier(m_TargetPos.x, true);
        flags |= (unsigned char)(RPCFirePickTier(m_TargetPos.y, true) << FIRE_WEAPON_Y_SHIFT);
        flags |= (unsigned char)(RPCFirePickTier(m_TargetPos.z, false) << FIRE_WEAPON_Z_SHIFT);
        if (m_Hardpoints.size() == 1) flags |= FIRE_WEAPON_ONE_HARDPOINT;
        stream.Put(flags);
        RPCFirePutComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM);
        RPCFirePutComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM);
        RPCFirePutComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM);
        const unsigned char count = (unsigned char)m_Hardpoints.size();
        // No count is sent for exactly one hardpoint. With 257 the count is left out too, but the
        // flag for one hardpoint is not set.
        if (count != 1) stream.Put(count);
    }
    for (unsigned short hardpoint : m_Hardpoints)
    {
        stream.Put(hardpoint);
    }
    return stream.FinishEncode(outLength);
}

unsigned int CFireWeaponPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(m_ObjectID);
    unsigned char count = 0;
    if (SinglePlayer())
    {
        stream.Get(m_TargetPos);
        stream.Get(count);
    }
    else
    {
        const unsigned char flags = stream.Read<unsigned char>();
        RPCFireGetComponent(stream, m_TargetPos.x, flags, FIRE_WEAPON_X_SMALL, FIRE_WEAPON_X_MEDIUM);
        RPCFireGetComponent(stream, m_TargetPos.y, flags, FIRE_WEAPON_Y_SMALL, FIRE_WEAPON_Y_MEDIUM);
        RPCFireGetComponent(stream, m_TargetPos.z, flags, FIRE_WEAPON_Z_SMALL, FIRE_WEAPON_Z_MEDIUM);
        if ((flags & FIRE_WEAPON_ONE_HARDPOINT) != 0) count = 1;
        else stream.Get(count);
    }
    for (unsigned int index = 0; index < count && !stream.Failed(); ++index)
    {
        m_Hardpoints.push_back(stream.Read<unsigned short>());
    }
    return stream.FinishDecode(outLength);
}

CTractorObjectsPacket::CTractorObjectsPacket()
    : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS), m_ObjectID(0), m_TractorEquipID(0) {}

// Retail: 0x06c00aa0
unsigned int CTractorObjectsPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(m_ObjectID);
    stream.Put(m_TractorEquipID);
    const unsigned short count = (unsigned short)m_TargetIDs.size();
    stream.Put(count);
    // The count is cut to 16 bits, but every id goes out.
    for (unsigned int targetID : m_TargetIDs)
    {
        stream.Put(targetID);
    }
    return stream.FinishEncode(outLength);
}

unsigned int CTractorObjectsPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(m_ObjectID);
    stream.Get(m_TractorEquipID);
    const unsigned short count = stream.Read<unsigned short>();
    for (unsigned int index = 0; index < count && !stream.Failed(); ++index)
    {
        m_TargetIDs.push_back(stream.Read<unsigned int>()); // existing ids stay
    }
    return stream.FinishDecode(outLength);
}

CGoTradeLanePacket::CGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {}

// Retail: 0x06bff470
unsigned int CGoTradeLanePacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(m_ObjectID);
    stream.Put(m_TradelaneRing1);
    stream.Put(m_TradelaneRing2);
    stream.Put(m_MidLane);
    return stream.FinishEncode(outLength);
}

unsigned int CGoTradeLanePacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(m_ObjectID);
    stream.Get(m_TradelaneRing1);
    stream.Get(m_TradelaneRing2);
    stream.Get(m_MidLane);
    return stream.FinishDecode(outLength);
}

CJettisonCargoPacket::CJettisonCargoPacket()
    : CDAPacket(FLPACKET_COMMON_JETTISONCARGO), m_ObjectID(0), m_ItemID(0), m_Count(0) {}

// Retail: 0x06c00820
unsigned int CJettisonCargoPacket::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    stream.Put(m_ObjectID);
    stream.Put(m_ItemID);
    stream.Put(m_Count);
    return stream.FinishEncode(outLength);
}

unsigned int CJettisonCargoPacket::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    stream.Get(m_ObjectID);
    stream.Get(m_ItemID);
    stream.Get(m_Count);
    return stream.FinishDecode(outLength);
}
