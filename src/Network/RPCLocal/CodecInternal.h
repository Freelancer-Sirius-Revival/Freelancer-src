// The codec tables of the three channels and what they are built from: the deliver function
// types, the table entries and their adapters, the table declarations and lookups, the
// server-bound dispatcher, and the block helpers the Fill functions use.
//
// Retail: rpclocal.dll.

#pragma once

#include "TransportInternal.h"

#include <cstring>
#include <new>

// Each payload is written by the sender (the IClient proxy method, which allocates the packet
// through CPacketFactory::Allocate and writes behind the CDAPacket base) and read by
// the receiver (the matching case of RPCHandleIncomingPacket, which rebuilds the argument
// struct and calls one method of the real IClient or chat client).
//
// The sender passes its typed parameters to the packet's Fill function: PayloadChannel1Internal.h for
// channel 1 (both directions), PayloadChannel2Internal.h for channel 2, PayloadChannel3Internal.h for
// channel 3.
//
// The payload records are in PayloadChannel1RecordsInternal.h, PayloadChannel2RecordsInternal.h and
// PayloadChannel3RecordsInternal.h.
//
// CONNECTRESPONSE carries the client id in its payload.

class IClient;

// The client id of every client-bound call: the one local player.
const unsigned int LOCAL_CLIENT_ID = 1;
class IChatClient;

// ===========================================================================
// Codec table entry
// ===========================================================================

// Rebuilds the argument list out of the payload and makes the one call of its HandlePacket
// case. Returns false when the packet cannot be delivered.
typedef bool (*RPCDeliverFn)(const CDAPacket* packet, IClient* client, IChatClient* chatClient);

// A client-bound codec of channel 1 or 2: its senders fill the packet through the Fill
// functions of PayloadChannel1Internal.h or PayloadChannel2Internal.h, so the table holds only the deliver.
struct RPCClientBoundCodec
{
    unsigned short Opcode;
    RPCDeliverFn Deliver;
};

// The deliver of a channel-1 or channel-2 packet; nullptr for a channel/opcode with no codec.
RPCDeliverFn RPCFindClientBoundDeliver(unsigned int channel, unsigned int opcode);

// ===========================================================================
// Codec-table adapters. A codec that serves one packet class takes that class (or the one
// base its classes share); the table holds it through these, which supply the generic
// RPCDeliverFn / RPCServerBoundDeliverFn signature. The packet factory built the
// class registered for the entry's (channel, opcode) (RPCPacketFactory<T>,
// RPC/Packet.h), so the downcast is exact.
// ===========================================================================
template<typename FnType>
struct RPCCodecPacket;

template<typename PacketType, typename... ArgsType>
struct RPCCodecPacket<bool (*)(PacketType&, ArgsType...)>
{
    typedef PacketType Type;
};

// MSVC deduces an `auto` template argument naming a function as a function reference.
template<typename PacketType, typename... ArgsType>
struct RPCCodecPacket<bool (&)(PacketType&, ArgsType...)>
{
    typedef PacketType Type;
};

template<auto deliver>
bool RPCDeliverAs(const CDAPacket* packet, IClient* client, IChatClient* chatClient)
{
    typedef typename RPCCodecPacket<decltype(deliver)>::Type PacketType;
    return deliver(*static_cast<PacketType*>(packet), client, chatClient);
}

// Bare operator new(N) -- a size of 0 included -- and a copy of the bytes; the packet owns
// the block. The writers that test `size == 0 || src == 0` first have that test in their
// callers.
inline void* RPCCopyBlock(const void* source, unsigned int size)
{
    void* block = ::operator new(size);
    std::memcpy(block, source, size);
    return block;
}

// strlen. text must not be null.
inline unsigned int RPCStringLength(const char* text)
{
    unsigned int length = 0;
    while (text[length] != '\0')
    {
        ++length;
    }
    return length;
}

// ===========================================================================
// Client-bound codec tables (channels 1 and 2)
// ===========================================================================

// The 21 client-bound channel-1 codecs live in src/Network/RPCLocal/PayloadChannel1.cpp; the
// server-bound ones are declared with the channel-3 table below.
extern const RPCClientBoundCodec COMMON_PACKET_CODECS[];
extern const unsigned int COMMON_PACKET_CODEC_COUNT;

// The channel-2 codecs live in PayloadChannel2.cpp.
extern const RPCClientBoundCodec SERVER_PACKET_CODECS[];
extern const unsigned int SERVER_PACKET_CODEC_COUNT;

// ===========================================================================
// Server-bound codec tables (channels 1 and 3). The deliver side calls the real IServer inside
// Server.dll, not IClient, so it has its own signature.
// ===========================================================================
struct IServer;
class IChatServer;

// Rebuilds the argument list out of the payload and makes the single IServer call of the
// dispatcher's matching case. sessionID is the dispatcher's own argument, which stands in
// wherever the session id was dropped.
typedef bool (*RPCServerBoundDeliverFn)(const CDAPacket* packet, IServer* server, unsigned int sessionID);

// Passes the concrete packet and the session supplied by the pump to the server handler.
template<auto deliver>
bool RPCDeliverToServerAs(const CDAPacket* packet, IServer* server, unsigned int sessionID)
{
    typedef typename RPCCodecPacket<decltype(deliver)>::Type PacketType;
    return deliver(*static_cast<PacketType*>(packet), server, sessionID);
}

// The senders fill these packets through the Fill overloads of PayloadChannel3Internal.h; the table
// holds only the receiving side.
struct RPCServerBoundCodec
{
    unsigned short Opcode;
    RPCServerBoundDeliverFn Deliver;
};

// The channel-3 codecs live in src/Network/RPCLocal/PayloadChannel3.cpp.
extern const RPCServerBoundCodec CLIENT_PACKET_CODECS[];
extern const unsigned int CLIENT_PACKET_CODEC_COUNT;

// The server-bound channel-1 codecs live in src/Network/RPCLocal/PayloadChannel1.cpp.
extern const RPCServerBoundCodec COMMON_SERVER_BOUND_CODECS[];
extern const unsigned int COMMON_SERVER_BOUND_CODEC_COUNT;

// The server-bound codec of a channel-1 or channel-3 packet; nullptr for any other channel and
// for an opcode with no codec (on channel 3 only 0x0a GFREQUESTSHIPINFO).
const RPCServerBoundCodec* RPCFindServerBoundCodec(unsigned int channel, unsigned int opcode);

// The client-side dispatcher for channels 1 and 3.
// Returns true when the packet was routed into a real IServer method.
bool RPCDispatchToServer(CDAPacket* packet, unsigned int sessionID);

// Bodies of the exported non-virtual members IServerImpl::HandleCharacterInfo
// (ch2 0x03) and IServerImpl::HandleDamageObject (ch2 0x05).
// clientID is the value both pass as the IClient slot's first argument. Defined in
// PayloadChannel2.cpp beside their codecs.
bool RPCHandleCharacterInfo(const CDAPacket* packet, IClient* client, unsigned int clientID);
bool RPCHandleDamageObject(const CDAPacket* packet, IClient* client, unsigned int clientID);
