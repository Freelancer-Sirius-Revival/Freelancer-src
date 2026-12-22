// The wire stream of the two remote DLLs: RPCWireStream, which reads and writes the fields of a
// packet in its marshal buffer, the per-packet statistics it records, the stream helpers shared
// by the packets of the three channels (RPCWire*), and the packet templates of fixed scalar fields
// that every channel instantiates.
//
// Only scalar wire fields are copied; STL object representations never enter the stream.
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
#include <vector>

struct FmtStr;

// The per-packet statistics of the encoded and decoded packets, written to the factory's
// statistics file.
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
    // Both doubles start at zero; nothing writes them.
    double ExecTimeTotal = 0.0;
    double ExecTimeAvg = 0.0;
};

RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID);

// The packet header in front of every body: one word, the opcode's low twelve bits
// (RPC_HEADER_OPCODE_MASK, RPC/Packet.h) plus the channel's low byte shifted up by eight.
const unsigned int RPC_HEADER_SIZE = sizeof(unsigned short);
const unsigned int RPC_HEADER_CHANNEL_MASK = 0xff;
const unsigned int RPC_HEADER_CHANNEL_SHIFT = 8;
// The receivers read the opcode from the low byte of the header word.
const unsigned int RPC_HEADER_RECEIVED_OPCODE_MASK = 0xff;

// The Decode answer for a character name too long for its CharacterID buffer.
const unsigned int PACKET_DECODE_NAME_TOO_LONG = 0x4a;

// Encoded lengths include the header. Decoded lengths count only the body.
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
        // The body length is compared with the maximum plus the header size.
        if (length > stats.DecodedMaximum + RPC_HEADER_SIZE)
            stats.DecodedMaximum = length + RPC_HEADER_SIZE;
        stats.DecodedAverage = stats.DecodedBytes / stats.DecodedCount;
    }
}

class RPCWireStream
{
public:
    RPCWireStream(CDAPacket& packet, void* buffer, unsigned int capacity)
        : m_Packet(packet)
    {
        m_Packet.MarshalCursor = 0;
        m_Packet.MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(static_cast<unsigned char*>(buffer));
        m_Packet.MarshalError = 0;
    }

    // The encode entry, the same in every Encode: MarshalLimit is stored before *bufferHolder
    // is read, then the marshal buffer, MarshalCursor = 0 and MarshalError = 0. Decode uses the
    // constructor above.
    RPCWireStream(CDAPacket& packet, unsigned char** bufferHolder, unsigned int capacity)
        : m_Packet(packet)
    {
        m_Packet.MarshalLimit = capacity;
        m_Packet.SetMarshalBuffer(*bufferHolder);
        m_Packet.MarshalCursor = 0;
        m_Packet.MarshalError = 0;
    }

    // Writes the header with no capacity check: reads PacketID, takes the destination once,
    // writes the word, sets MarshalCursor to the header size and moves MarshalPtr past the word,
    // then clears MarshalError last. The transport supplies room for this fixed header before
    // it calls a codec.
    void PutHeader()
    {
        const unsigned short header = (unsigned short)(
            (m_Packet.PacketID & RPC_HEADER_OPCODE_MASK) |
            (((m_Packet.PacketID >> RPC_PACKET_CHANNEL_SHIFT) & RPC_HEADER_CHANNEL_MASK) << RPC_HEADER_CHANNEL_SHIFT));
        unsigned char* const destination = m_Packet.MarshalPtr;
        std::memcpy(destination, &header, sizeof(header));
        m_Packet.MarshalCursor = RPC_HEADER_SIZE;
        m_Packet.MarshalPtr = destination + RPC_HEADER_SIZE;
        m_Packet.MarshalError = 0;
    }

    // A field write: Advance, then take the destination once, copy, and move MarshalPtr past the
    // field. The cursor is never restored.
    bool Put(const void* value, unsigned int width)
    {
        if (!Advance(width, PACKET_ENCODE_OVERFLOW)) return false;
        unsigned char* const destination = m_Packet.MarshalPtr;
        if (width != 0) std::memcpy(destination, value, width);
        m_Packet.MarshalPtr = destination + width;
        return true;
    }

    // PLAYER_TRADE and POP_UP_DIALOG count bytes apart from the copy: Reserve counts, the uncounted
    // operations copy and move MarshalPtr.
    bool Reserve(unsigned int width, unsigned int error) { return Advance(width, error); }
    void PutUncounted(const void* value, unsigned int width)
    {
        if (width != 0) std::memcpy(m_Packet.MarshalBuffer(), value, width);
        m_Packet.MarshalPtr += width;
    }
    void GetUncounted(void* value, unsigned int width)
    {
        std::memcpy(value, m_Packet.MarshalBuffer(), width);
        m_Packet.MarshalPtr += width;
    }

    bool Get(void* value, unsigned int width)
    {
        if (!Advance(width, PACKET_DECODE_OVERRUN)) return false;
        if (width != 0) std::memcpy(value, m_Packet.MarshalBuffer(), width);
        m_Packet.MarshalPtr += width;
        return true;
    }

    void CommitReadPointer(unsigned int width) { m_Packet.MarshalPtr += width; }

    // Only successful packets publish their length and contribute to statistics.
    unsigned int Finish(unsigned int* outLength, bool encode)
    {
        if (m_Packet.MarshalError != 0) return m_Packet.MarshalError;
        *outLength = m_Packet.MarshalCursor;
        RPCWireRecord(m_Packet.PacketID, m_Packet.MarshalCursor, encode);
        return 0;
    }

    // The encode success tail: MarshalError = 0 unconditionally, then
    // *outLength = MarshalCursor, the statistics, and 0. Finish reads MarshalError only before
    // the outLength store, so an outLength that aliases MarshalError still records and returns 0.
    unsigned int FinishEncodeSuccess(unsigned int* outLength)
    {
        m_Packet.MarshalError = 0;
        return Finish(outLength, true);
    }

private:
    // Adds the width to the cursor and compares the sum with the limit; a sum that wraps past
    // 2^32 also fails. The cursor advances also on a failure.
    bool Advance(unsigned int width, unsigned int error)
    {
        const unsigned int cursor = m_Packet.MarshalCursor + width;
        if (cursor < width || cursor > m_Packet.MarshalLimit) m_Packet.MarshalError = error;
        m_Packet.MarshalCursor = cursor;
        return m_Packet.MarshalError == 0;
    }

    CDAPacket& m_Packet;
};

// The body test the RemoteClient decoders make before they allocate a block, without moving the
// cursor. The size is compared with the room left, so a size near 2^32 cannot wrap past the
// test. Callers have just read a field successfully, so the cursor is inside the block.
inline bool RPCWireFits(const CDAPacket& packet, unsigned int size)
{
    return packet.MarshalCursor <= packet.MarshalLimit &&
        size <= packet.MarshalLimit - packet.MarshalCursor;
}

// Stock hardpoint names are at most 30 characters (measured over every loadout, shiparch and
// equipment string of the stock DATA); the receivers intern each wire hardpoint for the life
// of the process (StringAlloc). The decoders fail a hardpoint block above this size.
const unsigned int RPC_HARDPOINT_MAX_SIZE = 0x100;

// Reads count elements into a new block. The room is tested before the allocation; a block that does not fit
// leaves data as it was. A failed allocation returns PACKET_NO_MEMORY with MarshalError at zero.
template<typename T>
inline unsigned int RPCWireDecodeBlock(CDAPacket& packet, RPCWireStream& stream,
    unsigned int count, std::unique_ptr<T[]>& data)
{
    if (count > UINT_MAX / sizeof(T) || !RPCWireFits(packet, count * sizeof(T)))
    {
        packet.MarshalError = PACKET_DECODE_OVERRUN;
        return packet.MarshalError;
    }
    data.reset(new (std::nothrow) T[count]);
    if (data == nullptr) return PACKET_NO_MEMORY;
    if (!stream.Get(data.get(), count * sizeof(T))) return packet.MarshalError;
    return 0;
}

// The same for a short array whose size the caller has bounded.
template<typename T>
inline unsigned int RPCWireDecodeArray(CDAPacket& packet, RPCWireStream& stream,
    unsigned int count, std::vector<T>& values)
{
    if (count > UINT_MAX / sizeof(T) || !RPCWireFits(packet, count * sizeof(T)))
    {
        packet.MarshalError = PACKET_DECODE_OVERRUN;
        return packet.MarshalError;
    }
    values.resize(count);
    if (!stream.Get(values.data(), count * sizeof(T))) return packet.MarshalError;
    return 0;
}

// Puts a copy of count elements into a new block. False when the block cannot be allocated
// (memory exhausted); data is then null.
template<typename T>
inline bool RPCWireCopyBlock(std::unique_ptr<T[]>& data, const void* source, unsigned int count)
{
    data.reset(new (std::nothrow) T[count]);
    if (data == nullptr) return false;
    if (count != 0) std::memcpy(data.get(), source, count * sizeof(T));
    return true;
}

// Reads a hardpoint name of size bytes, its terminator included. The receivers read the name as a C string, so a name
// whose last byte is not 0 fails.
unsigned int RPCWireDecodeHardpoint(CDAPacket& packet, RPCWireStream& stream,
    unsigned int size, std::unique_ptr<char[]>& hardpoint);

// The caller has already initialized stream for packet. These helpers never
// reset marshal state; error handling remains with each caller.
unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, RPCWireStream& stream,
    unsigned int& blockSize, std::unique_ptr<unsigned char[]>& data);
unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text);
// Puts the flattened text into a new block. False when the block cannot be allocated (memory
// exhausted); data is then null.
bool RPCFlattenFmtStr(const FmtStr& text, unsigned int& size, std::unique_ptr<unsigned char[]>& data);
// True when FmtStr::Unflatten reads only inside size bytes at data (FmtStrFlatSize); a null
// data is true (Unflatten reads nothing then).
bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size);
unsigned int RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups);
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, RPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups);

template<typename T>
inline unsigned int RPCWireEncodeScalar(CDAPacket& packet, const T& value,
    unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    if (!stream.Put(&value, sizeof(T))) return PACKET_ENCODE_OVERFLOW;
    return stream.FinishEncodeSuccess(outLength);
}

template<typename T>
inline unsigned int RPCWireDecodeScalar(CDAPacket& packet, T& value,
    const unsigned char* buffer, unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(packet, const_cast<unsigned char*>(buffer), size);
    stream.Get(&value, sizeof(T));
    return stream.Finish(outLength, false);
}

// The two remote DLLs instantiate these same native classes. Scalar payloads
// deliberately have no STL layout or packet-relative container representation.
template<unsigned int id, typename T, bool zeroInitialValue = true>
class CScalarPacket : public CDAPacket
{
public:
    CScalarPacket() : CDAPacket(id)
    {
        if (zeroInitialValue) Value = T();
    }
    // The sender's value.
    void Set(T value)
    {
        Value = value;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        return RPCWireEncodeScalar(*this, Value, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        return RPCWireDecodeScalar(*this, Value, buffer, size, outLength);
    }
    T Value;
};

// A field is counted and copied before the next one is tested. The pointer lists name scalar fields.
unsigned int RPCWireEncodeDwords(CDAPacket& packet, const unsigned int* const* fields,
    unsigned int fieldCount, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength);
unsigned int RPCWireDecodeDwords(CDAPacket& packet, unsigned int* const* fields,
    unsigned int fieldCount, const unsigned char* buffer, unsigned int size,
    unsigned int* outLength);

template<unsigned int id, bool zeroFields = false>
class CDwordPairPacket : public CDAPacket
{
public:
    CDwordPairPacket() : CDAPacket(id)
    {
        if (zeroFields) { First = 0; Second = 0; }
    }
    // The sender's values.
    void Set(unsigned int first, unsigned int second)
    {
        First = first;
        Second = second;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        const unsigned int* fields[2] = { &First, &Second };
        return RPCWireEncodeDwords(*this, fields, 2u, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        unsigned int* fields[2] = { &First, &Second };
        return RPCWireDecodeDwords(*this, fields, 2u, buffer, size, outLength);
    }
    // Fields appear in wire order. Their meaning depends on the packet ID.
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
    // The sender's values.
    void Set(unsigned int first, unsigned int second, unsigned int third)
    {
        First = first;
        Second = second;
        Third = third;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override
    {
        const unsigned int* fields[3] = { &First, &Second, &Third };
        return RPCWireEncodeDwords(*this, fields, 3u, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        unsigned int* fields[3] = { &First, &Second, &Third };
        return RPCWireDecodeDwords(*this, fields, 3u, buffer, size, outLength);
    }
    // Fields appear in wire order. Their meaning depends on the packet ID.
    unsigned int First;
    unsigned int Second;
    unsigned int Third;
};

template<unsigned int id>
class CDwordQuadPacket : public CDAPacket
{
public:
    CDwordQuadPacket() : CDAPacket(id) {}
    // The sender's values.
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
        const unsigned int* fields[4] = { &First, &Second, &Third, &Fourth };
        return RPCWireEncodeDwords(*this, fields, 4u, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
        unsigned int* outLength) override
    {
        unsigned int* fields[4] = { &First, &Second, &Third, &Fourth };
        return RPCWireDecodeDwords(*this, fields, 4u, buffer, size, outLength);
    }
    // Fields appear in wire order. Their meaning depends on the packet ID.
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
