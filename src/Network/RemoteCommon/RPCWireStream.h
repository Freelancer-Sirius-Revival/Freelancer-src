// The wire stream of the two remote DLLs: RPCWireStream reads and writes the fields of a packet
// in its marshal buffer and records the packet statistics. Also here are the helpers for the
// packets of the three channels (RPCWire*) and the packet templates of fixed scalar fields.
//
// Retail: RemoteClient.dll and remoteserver.dll.

#pragma once

#include "RPC/Packet.h"
#include "Common/Archetype.h"
#include <climits>
#include <cstring>
#include <list>
#include <memory>
#include <new>
#include <type_traits>
#include <vector>

struct FmtStr;

// Written to the factory's statistics file.
struct RPCWireStats
{
    unsigned int EncodedCount = 0;
    unsigned int DecodedCount = 0;
    unsigned int EncodedAverage = 0;
    unsigned int DecodedAverage = 0;
    unsigned int EncodedMaximum = 0;
    unsigned int DecodedMaximum = 0;
    unsigned int EncodedBytes = 0;
    unsigned int DecodedBytes = 0;
    // Never written.
    double ExecTimeTotal = 0.0;
    double ExecTimeAvg = 0.0;
};

RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID);

// One word is in front of every body: the opcode's low twelve bits (RPC_HEADER_OPCODE_MASK,
// RPC/Packet.h) plus the channel's low byte shifted up by eight.
const unsigned int RPC_HEADER_SIZE = sizeof(unsigned short);
const unsigned int RPC_HEADER_CHANNEL_MASK = 0xff;
const unsigned int RPC_HEADER_CHANNEL_SHIFT = 8;
// The receivers read the opcode from the low byte of the header word.
const unsigned int RPC_HEADER_RECEIVED_OPCODE_MASK = 0xff;

// A character name is too long for its CharacterID buffer.
const unsigned int PACKET_DECODE_NAME_TOO_LONG = 0x4a;

// Encoded lengths include the header, decoded lengths do not.
inline void RPCWireRecord(unsigned int packetID, unsigned int length, bool encode)
{
    RPCWireStats& stats = *RPCFindRemoteWireStats(packetID);
    if (encode)
    {
        ++stats.EncodedCount;
        stats.EncodedBytes += length;
        if (length > stats.EncodedMaximum) stats.EncodedMaximum = length;
        stats.EncodedAverage = stats.EncodedBytes / stats.EncodedCount;
    }
    else
    {
        ++stats.DecodedCount;
        stats.DecodedBytes += length + RPC_HEADER_SIZE;
        if (length > stats.DecodedMaximum + RPC_HEADER_SIZE)
            stats.DecodedMaximum = length + RPC_HEADER_SIZE;
        stats.DecodedAverage = stats.DecodedBytes / stats.DecodedCount;
    }
}

// Reads or writes the fields of one packet. After an error every further Put and Get does nothing
// and Finish returns the first error, so a codec lists its fields without a test for each. A loop
// over a received count must end when Failed is true.
class RPCWireStream
{
public:
    // For Decode.
    RPCWireStream(CDAPacket& packet, const unsigned char* buffer, unsigned int size)
        : m_Packet(packet)
    {
        m_Packet.MarshalCursor = 0;
        m_Packet.MarshalLimit = size;
        m_Packet.SetMarshalBuffer(const_cast<unsigned char*>(buffer));
        m_Packet.MarshalError = 0;
    }

    // For Encode.
    RPCWireStream(CDAPacket& packet, unsigned char** bufferHolder, unsigned int capacity)
        : RPCWireStream(packet, *bufferHolder, capacity) {}

    // The caller must have room for the header; it is not tested.
    void PutHeader()
    {
        const unsigned short header = (unsigned short)(
            (m_Packet.PacketID & RPC_HEADER_OPCODE_MASK) |
            (((m_Packet.PacketID >> RPC_PACKET_CHANNEL_SHIFT) & RPC_HEADER_CHANNEL_MASK) << RPC_HEADER_CHANNEL_SHIFT));
        unsigned char* const destination = m_Packet.MarshalPtr;
        std::memcpy(destination, &header, sizeof(header));
        m_Packet.MarshalCursor = RPC_HEADER_SIZE;
        m_Packet.MarshalPtr = destination + RPC_HEADER_SIZE;
    }

    // Writes sizeof(T) bytes: the type of the value is the format of the field.
    template<typename T>
    void Put(const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
        PutBytes(&value, sizeof(T));
    }

    void PutBytes(const void* data, unsigned int size)
    {
        if (Reserve(size, PACKET_ENCODE_OVERFLOW))
            PutUncounted(data, size);
    }

    // After an error value stays as it is.
    template<typename T>
    void Get(T& value)
    {
        static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
        GetBytes(&value, sizeof(T));
    }

    // Returns 0 after an error.
    template<typename T>
    T Read()
    {
        T value{};
        Get(value);
        return value;
    }

    void GetBytes(void* data, unsigned int size)
    {
        if (Reserve(size, PACKET_DECODE_OVERRUN))
            GetUncounted(data, size);
    }

    // PLAYER_TRADE and POP_UP_DIALOG count bytes apart from the copy: Reserve counts, the
    // Uncounted functions and Skip move in the buffer. Reserve returns false after an error, also
    // an earlier one. The count moves even then, and one that wraps past 2^32 is an error.
    bool Reserve(unsigned int size, unsigned int error)
    {
        const unsigned int cursor = m_Packet.MarshalCursor + size;
        if (cursor < size || cursor > m_Packet.MarshalLimit) Fail(error);
        m_Packet.MarshalCursor = cursor;
        return !Failed();
    }
    void PutUncounted(const void* data, unsigned int size)
    {
        if (size != 0) std::memcpy(m_Packet.MarshalBuffer(), data, size);
        m_Packet.MarshalPtr += size;
    }
    void GetUncounted(void* data, unsigned int size)
    {
        if (size != 0) std::memcpy(data, m_Packet.MarshalBuffer(), size);
        m_Packet.MarshalPtr += size;
    }
    void Skip(unsigned int size) { m_Packet.MarshalPtr += size; }

    // Only the first error counts.
    void Fail(unsigned int error)
    {
        if (m_Packet.MarshalError == 0) m_Packet.MarshalError = error;
    }
    bool Failed() const { return m_Packet.MarshalError != 0; }

    // True when size more bytes are in the received block. The comparison with the room left
    // cannot wrap for a size near 2^32.
    bool Fits(unsigned int size) const
    {
        return !Failed() && size <= m_Packet.MarshalLimit - m_Packet.MarshalCursor;
    }

    // Return 0 or the first error. Only a successful packet sets *outLength and counts in the
    // statistics.
    unsigned int FinishEncode(unsigned int* outLength) { return Finish(outLength, true); }
    unsigned int FinishDecode(unsigned int* outLength) { return Finish(outLength, false); }

private:
    unsigned int Finish(unsigned int* outLength, bool encode)
    {
        if (Failed()) return m_Packet.MarshalError;
        *outLength = m_Packet.MarshalCursor;
        RPCWireRecord(m_Packet.PacketID, m_Packet.MarshalCursor, encode);
        return 0;
    }

    CDAPacket& m_Packet;
};

// The decoders refuse a longer hardpoint name. Stock names have at most 30 characters; the
// receivers keep each name for the life of the process (StringAlloc).
const unsigned int RPC_HARDPOINT_MAX_SIZE = 0x100;

// Reads count elements into a new block. The room is tested before the allocation; without room or
// memory data has no new content.
template<typename T>
inline void RPCWireDecodeBlock(RPCWireStream& stream, unsigned int count, std::unique_ptr<T[]>& data)
{
    if (count > UINT_MAX / sizeof(T) || !stream.Fits(count * sizeof(T)))
    {
        stream.Fail(PACKET_DECODE_OVERRUN);
        return;
    }
    data.reset(new (std::nothrow) T[count]);
    if (data == nullptr)
    {
        stream.Fail(PACKET_NO_MEMORY);
        return;
    }
    stream.GetBytes(data.get(), count * sizeof(T));
}

// As RPCWireDecodeBlock. The caller must bound count.
template<typename T>
inline void RPCWireDecodeArray(RPCWireStream& stream, unsigned int count, std::vector<T>& values)
{
    if (count > UINT_MAX / sizeof(T) || !stream.Fits(count * sizeof(T)))
    {
        stream.Fail(PACKET_DECODE_OVERRUN);
        return;
    }
    values.resize(count);
    stream.GetBytes(values.data(), count * sizeof(T));
}

// Reads length characters into a new block and adds a terminator.
inline void RPCWireDecodeDisplayName(RPCWireStream& stream, unsigned int length,
    std::unique_ptr<wchar_t[]>& name)
{
    const unsigned int size = length * sizeof(wchar_t);
    // Tested before the allocation.
    if (!stream.Fits(size))
    {
        stream.Fail(PACKET_DECODE_OVERRUN);
        return;
    }
    name.reset(new (std::nothrow) wchar_t[length + 1]);
    if (name == nullptr)
    {
        stream.Fail(PACKET_NO_MEMORY);
        return;
    }
    stream.GetBytes(name.get(), size);
    name[length] = L'\0';
}

// False without memory; data is then null.
template<typename T>
inline bool RPCWireCopyBlock(std::unique_ptr<T[]>& data, const void* source, unsigned int count)
{
    data.reset(new (std::nothrow) T[count]);
    if (data == nullptr) return false;
    if (count != 0) std::memcpy(data.get(), source, count * sizeof(T));
    return true;
}

// size includes the terminator. The receivers read the name as a C string, so a name whose last
// byte is not 0 fails.
void RPCWireDecodeHardpoint(RPCWireStream& stream, unsigned int size,
    std::unique_ptr<char[]>& hardpoint);

// Reads the size and the block.
void RPCWireDecodeOwnedBlock(RPCWireStream& stream, unsigned int& blockSize,
    std::unique_ptr<unsigned char[]>& data);

// A FmtStr in the flat form of FmtStr::Flatten.
struct RPCFlatText
{
    unsigned int Size = 0;
    std::unique_ptr<unsigned char[]> Data; // null before Set and when the packet carries no text

    // False without memory; the packet must then not be sent.
    bool Set(const FmtStr& text);
    // False when Data is too short for its content. FmtStr::Unflatten does not test the size, so a
    // receiver drops a packet whose text does not fit. True without Data.
    bool Fits() const;
    // An empty text without Data or with a Size of 0.
    void Get(FmtStr& outText) const;
};

// Wire: Size, then Size bytes.
void RPCWirePutText(RPCWireStream& stream, const RPCFlatText& text);
void RPCWireGetText(RPCWireStream& stream, RPCFlatText& text);

// A value from -1 to 1 as a signed byte: times 127, truncated.
void RPCWirePutUnit(RPCWireStream& stream, float value);
void RPCWireGetUnit(RPCWireStream& stream, float& value);
// x, y, z and w as one such byte each.
void RPCWirePutOrientation(RPCWireStream& stream, const Quaternion& orientation);
void RPCWireGetOrientation(RPCWireStream& stream, Quaternion& orientation);

void RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups);
void RPCWireDecodeCollisionGroups(RPCWireStream& stream, std::list<CollisionGroupDesc>& groups);

template<unsigned int id, typename T, bool zeroInitialValue = true>
class CScalarPacket : public CDAPacket
{
public:
    CScalarPacket() : CDAPacket(id)
    {
        if (zeroInitialValue) Value = T();
    }
    void Set(T value)
    {
        Value = value;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        stream.Put(Value);
        return stream.FinishEncode(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, buffer, size);
        stream.Get(Value);
        return stream.FinishDecode(outLength);
    }
    T Value;
};

template<unsigned int id, bool zeroFields = false>
class CDwordPairPacket : public CDAPacket
{
public:
    CDwordPairPacket() : CDAPacket(id)
    {
        if (zeroFields) { First = 0; Second = 0; }
    }
    void Set(unsigned int first, unsigned int second)
    {
        First = first;
        Second = second;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        stream.Put(First);
        stream.Put(Second);
        return stream.FinishEncode(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, buffer, size);
        stream.Get(First);
        stream.Get(Second);
        return stream.FinishDecode(outLength);
    }
    // In wire order. The meaning depends on the packet id.
    unsigned int First;
    unsigned int Second;
};

template<unsigned int id, bool zeroFields = false>
class CDwordTriplePacket : public CDAPacket
{
public:
    CDwordTriplePacket() : CDAPacket(id)
    {
        if (zeroFields) { First = 0; Second = 0; Third = 0; }
    }
    void Set(unsigned int first, unsigned int second, unsigned int third)
    {
        First = first;
        Second = second;
        Third = third;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        stream.Put(First);
        stream.Put(Second);
        stream.Put(Third);
        return stream.FinishEncode(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, buffer, size);
        stream.Get(First);
        stream.Get(Second);
        stream.Get(Third);
        return stream.FinishDecode(outLength);
    }
    // In wire order. The meaning depends on the packet id.
    unsigned int First;
    unsigned int Second;
    unsigned int Third;
};

template<unsigned int id>
class CDwordQuadPacket : public CDAPacket
{
public:
    CDwordQuadPacket() : CDAPacket(id) {}
    void Set(unsigned int first, unsigned int second, unsigned int third, unsigned int fourth)
    {
        First = first;
        Second = second;
        Third = third;
        Fourth = fourth;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        stream.Put(First);
        stream.Put(Second);
        stream.Put(Third);
        stream.Put(Fourth);
        return stream.FinishEncode(outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        RPCWireStream stream(*this, buffer, size);
        stream.Get(First);
        stream.Get(Second);
        stream.Get(Third);
        stream.Get(Fourth);
        return stream.FinishDecode(outLength);
    }
    // In wire order. The meaning depends on the packet id.
    unsigned int First;
    unsigned int Second;
    unsigned int Third;
    unsigned int Fourth;
};

template<unsigned int id>
class CEmptyPacket : public CDAPacket
{
public:
    CEmptyPacket() : CDAPacket(id) {}
};
