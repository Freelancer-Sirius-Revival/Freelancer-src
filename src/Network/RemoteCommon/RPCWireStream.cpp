// The wire stream's out-of-line helpers shared by the packets of the three channels.
// Compiled into both RemoteClient.dll and RemoteServer.dll.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPCWireStream.h"
#include "Common/FmtStr.h"

// Retail: 0x06b347e0
unsigned int RPCGetFlattenedFmtStrSize(const FmtStr& text)
{
    unsigned int size = sizeof(FmtStrFlat);
    for (const FmtStr::Val* node = text.GetHead(); node != nullptr; node = node->Next)
    {
        size += node->GetFlattenedSize();
    }
    return size;
}

bool RPCFlattenFmtStr(const FmtStr& text, unsigned int& size, std::unique_ptr<unsigned char[]>& data)
{
    size = RPCGetFlattenedFmtStrSize(text);
    data.reset(new (std::nothrow) unsigned char[size]);
    if (data == nullptr)
    {
        return false;
    }
    text.Flatten(data.get(), size);
    return true;
}

bool RPCFlatFmtStrFits(const unsigned char* data, unsigned int size)
{
    return data == nullptr || FmtStrFlatSize(data, size) != 0;
}

// A zero count ends the list. Any other 16-bit count sends every entry in the source list.
// Retail: 0x06bda4e0 (RemoteServer), 0x06b3a180 (RemoteClient)
unsigned int RPCWireEncodeCollisionGroups(RPCWireStream& stream,
    const std::list<CollisionGroupDesc>& groups)
{
    const unsigned short count = (unsigned short)groups.size();
    if (!stream.Put(&count, sizeof(count))) return PACKET_ENCODE_OVERFLOW;
    if (count == 0)
        return 0;
    for (std::list<CollisionGroupDesc>::const_iterator it = groups.begin();
        it != groups.end(); ++it)
    {
        if (!stream.Put(&it->ID, sizeof(it->ID))) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&it->Health, sizeof(it->Health))) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// Clears the list before it reads the count.
// Retail: 0x06bda590 (RemoteServer), 0x06b3a230 (RemoteClient)
unsigned int RPCWireDecodeCollisionGroups(CDAPacket& packet, RPCWireStream& stream,
    std::list<CollisionGroupDesc>& groups)
{
    groups.clear();
    unsigned short count;
    if (!stream.Get(&count, sizeof(count))) return packet.MarshalError;
    for (unsigned int index = 0; index < count; ++index)
    {
        // The node is appended value-initialized before the bounds check.
        groups.emplace_back();
        CollisionGroupDesc& group = groups.back();
        if (!stream.Get(&group.ID, sizeof(group.ID))) return packet.MarshalError;
        if (!stream.Get(&group.Health, sizeof(group.Health))) return packet.MarshalError;
    }
    return 0;
}

unsigned int RPCWireEncodeDwords(CDAPacket& packet, const unsigned int* const* fields,
    unsigned int fieldCount, unsigned char** bufferHolder, unsigned int capacity,
    unsigned int* outLength)
{
    // Shared by the encoders of the packets made of DWORD fields.
    RPCWireStream stream(packet, bufferHolder, capacity);
    stream.PutHeader();
    for (unsigned int index = 0; index < fieldCount; ++index)
    {
        if (!stream.Put(fields[index], sizeof(*fields[index]))) return PACKET_ENCODE_OVERFLOW;
    }
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int RPCWireDecodeDwords(CDAPacket& packet, unsigned int* const* fields,
    unsigned int fieldCount, const unsigned char* buffer, unsigned int size,
    unsigned int* outLength)
{
    RPCWireStream stream(packet, const_cast<unsigned char*>(buffer), size);
    for (unsigned int index = 0; index < fieldCount; ++index)
    {
        if (!stream.Get(fields[index], sizeof(*fields[index]))) return packet.MarshalError;
    }
    return stream.Finish(outLength, false);
}

// Allocation failure leaves the body unread.
// Retail: 0x06bec240 (RemoteServer), 0x06b4eb30 (RemoteClient)
unsigned int RPCWireDecodeOwnedBlock(CDAPacket& packet, RPCWireStream& stream,
    unsigned int& blockSize, std::unique_ptr<unsigned char[]>& data)
{
    if (!stream.Get(&blockSize, sizeof(blockSize))) return packet.MarshalError;
    const unsigned int result = RPCWireDecodeBlock(packet, stream, blockSize, data);
    if (result == PACKET_NO_MEMORY) blockSize = 0;
    return result;
}

unsigned int RPCWireDecodeHardpoint(CDAPacket& packet, RPCWireStream& stream,
    unsigned int size, std::unique_ptr<char[]>& hardpoint)
{
    if (size > RPC_HARDPOINT_MAX_SIZE)
    {
        packet.MarshalError = PACKET_DECODE_OVERRUN;
        return packet.MarshalError;
    }
    const unsigned int result = RPCWireDecodeBlock(packet, stream, size, hardpoint);
    if (result != 0) return result;
    if (size != 0 && hardpoint[size - 1] != '\0')
    {
        packet.MarshalError = PACKET_DECODE_OVERRUN;
        return packet.MarshalError;
    }
    return 0;
}
