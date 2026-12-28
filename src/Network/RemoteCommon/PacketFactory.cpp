// The packet base of the remote DLLs: Encode and Decode of the header-only packets, the packet
// factory and the packet statistics. Compiled into both remote DLLs, each with
// its own instance and statistics. The shared part is PacketBase.cpp.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "RPC/Packet.h"
#include "RPCWireStream.h"
#include "ServerChannelCodecs.h"

#include <cstdio>
#include <map>
#include <new>

// Variables local to this file.
namespace
{
// Shutdown does not clear the pointer. It holds no reference.
CPacketFactory* s_RemotePacketFactory = nullptr;
std::map<unsigned int, RPCWireStats> s_RemoteWireStats;
} // namespace

// The default codec sends only the header.
// Retail: 0x06bebec0 (RemoteServer), 0x06b4e7b0 (RemoteClient)
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncode(outLength);
}

unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, buffer, size);
    return stream.FinishDecode(outLength);
}

// The first call creates the factory, without packet types. No reference is added for the caller.
// Retail: 0x06be12a0
CPacketFactory* RPCGetRemotePacketFactory()
{
    if (s_RemotePacketFactory == nullptr)
    {
        s_RemotePacketFactory = new (std::nothrow) CPacketFactory;
    }
    return s_RemotePacketFactory;
}

CPacketFactory::CPacketFactory()
{
    RPCServerBuildHardpointDictionary();
}

// Retail: 0x06d95f30 (rpclocal)
CPacketFactory::~CPacketFactory()
{
}

// Retail: 0x06d960a0 (rpclocal), 0x06be14f0 (RemoteServer), 0x06b3b220 (RemoteClient)
int CPacketFactory::RegisterType(unsigned int packetID, const char* name, PacketFactoryFn factory)
{
    const bool added = m_Types.insert({packetID, PacketTypeInfo{factory, name}}).second;
    return added ? 0 : PACKET_REGISTER_DUPLICATE;
}

// Helpers local to this file.
namespace
{
unsigned int MakePacketID(unsigned int channel, unsigned int opcode)
{
    return ((channel & RPC_PACKET_WORD_MASK) << RPC_PACKET_CHANNEL_SHIFT) | (opcode & RPC_PACKET_WORD_MASK);
}
} // namespace

const char* CPacketFactory::GetTypeName(unsigned int channel, unsigned int opcode) const
{
    const std::map<unsigned int, PacketTypeInfo>::const_iterator it = m_Types.find(MakePacketID(channel, opcode));
    return it != m_Types.end() ? it->second.Name.c_str() : nullptr;
}

// Retail: 0x06d96300 (rpclocal), 0x06be1750 (RemoteServer)
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket)
{
    if (outPacket == nullptr)
    {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    std::map<unsigned int, PacketTypeInfo>::const_iterator it = m_Types.find(MakePacketID(channel, opcode));
    if (it == m_Types.end())
    {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second.Factory(outPacket);
}

// Creates the record on the first use of a packet id.
RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID)
{
    return &s_RemoteWireStats[packetID];
}

// Writes one CSV row per packet type that was used, in packet id order.
void CPacketFactory::DumpStats(const char* name) const
{
    FILE* file = std::fopen(name, "w");
    if (file == nullptr) return;
    std::fprintf(file, "Packet Name,In Count,In Max Size,In Avg Size,In Total Bytes,Exec Time Total,Exec Time Avg,Out Count,Out Max Size,Out Avg Size,Out Total Bytes\n\n");
    for (auto const& [id, info] : m_Types)
    {
        RPCWireStats const* stats = RPCFindRemoteWireStats(id);
        if (stats->EncodedCount == 0 && stats->DecodedCount == 0) continue;
        std::fprintf(file, "%s,", info.Name.c_str());
        std::fprintf(file, "%u,%u,%u,%u,%f,%f,", stats->DecodedCount,
            stats->DecodedMaximum, stats->DecodedAverage, stats->DecodedBytes,
            stats->ExecTimeTotal, stats->ExecTimeAvg);
        std::fprintf(file, "%u,%u,%u,%u", stats->EncodedCount,
            stats->EncodedMaximum, stats->EncodedAverage, stats->EncodedBytes);
        std::fprintf(file, "\n");
    }
    std::fclose(file);
}
