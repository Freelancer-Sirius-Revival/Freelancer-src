// The per-DLL part of the packet base for the remote DLLs: Encode and Decode of the header-only
// packets, the factory instance and constructor, and the per-packet statistics with the
// factory's statistics file. Compiled into both RemoteClient.dll and RemoteServer.dll, each
// with its own instance and statistics. The shared part is PacketBase.cpp.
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
// Raw lazy cache: Shutdown does not clear it or add another owning reference.
CPacketFactory* s_RemotePacketFactory = nullptr;
// A distinct private global in each Remote DLL.
std::map<unsigned int, RPCWireStats> s_RemoteWireStats;
} // namespace

// The default implementation sends just the header for packets with no body.
// Retail: 0x06bebec0 (RemoteServer), 0x06b4e7b0 (RemoteClient)
unsigned int CDAPacket::Encode(unsigned char** bufferHolder, unsigned int capacity, unsigned int* outLength)
{
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    return stream.FinishEncodeSuccess(outLength);
}

unsigned int CDAPacket::Decode(const unsigned char* buffer, unsigned int size, unsigned int* outLength)
{
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    return stream.Finish(outLength, false);
}

// Access alone does not register any packet types or add a reference.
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
    // Inside construction: a throw unwinds the constructed m_Types map,
    // the refcounted base, then the new-expression's storage.
    RPCServerBuildHardpointDictionary();
}

// The first lookup of a packet ID creates its statistics record in this DLL.
RPCWireStats* RPCFindRemoteWireStats(unsigned int packetID)
{
    return &s_RemoteWireStats[packetID];
}

// Write one CSV row per packet type used in either direction, in packet ID order.
void CPacketFactory::DumpStats(const char* name) const
{
    FILE* file = std::fopen(name, "w");
    if (file == nullptr) return;
    std::fprintf(file, "Packet Name,In Count,In Max Size,In Avg Size,In Total Bytes,Exec Time Total,Exec Time Avg,Out Count,Out Max Size,Out Avg Size,Out Total Bytes\n\n");
    for (std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.begin();
        it != m_Types.end(); ++it)
    {
        RPCWireStats* stats = RPCFindRemoteWireStats(it->first);
        if (stats->EncodedCount == 0 && stats->DecodedCount == 0) continue;
        std::fprintf(file, "%s,", it->second->Name.c_str());
        std::fprintf(file, "%u,%u,%u,%u,%f,%f,", stats->DecodedCount,
            stats->DecodedMaximum, stats->DecodedAverage, stats->DecodedBytes,
            stats->ExecTimeTotal, stats->ExecTimeAvg);
        std::fprintf(file, "%u,%u,%u,%u", stats->EncodedCount,
            stats->EncodedMaximum, stats->EncodedAverage, stats->EncodedBytes);
        std::fprintf(file, "\n");
    }
    std::fclose(file);
}
