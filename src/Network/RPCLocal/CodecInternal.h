// The codec tables of the three channels and what they are built from: the deliver function
// types, the table entries and their adapters, the table declarations and lookups, the
// server-bound dispatcher, and the block helpers the Fill functions use.
//
// Retail: rpclocal.dll.

#pragma once

#include "TransportInternal.h"
#include "RPC/IClient.h"

#include <cstring>
#include <new>

// The sender passes its arguments to the packet's Fill function (PacketClassesInternal.h,
// PayloadChannel<n>Internal.h); the Deliver function of the packet calls one method of the receiver
// with them.

// Makes the one call for the packet. A packet that cannot be delivered makes no call.
typedef void (*RPCDeliverFn)(const CDAPacket* packet, IClient* client, IChatClient* chatClient);

struct RPCClientBoundCodec
{
    unsigned short Opcode;
    RPCDeliverFn Deliver;
};

// nullptr for a channel or opcode without a codec.
RPCDeliverFn RPCFindClientBoundDeliver(unsigned int channel, unsigned int opcode);

// Adapters for the tables: a codec takes its concrete packet class, the table holds the generic
// signature. A packet's id belongs to exactly one class, so the downcast is safe.
template<typename FnType>
struct RPCCodecPacket;

template<typename PacketType, typename... ArgsType>
struct RPCCodecPacket<void (*)(PacketType&, ArgsType...)>
{
    typedef PacketType Type;
};

template<typename PacketType, typename... ArgsType>
struct RPCCodecPacket<void (&)(PacketType&, ArgsType...)>
{
    typedef PacketType Type;
};

template<auto deliver>
void RPCDeliverAs(const CDAPacket* packet, IClient* client, IChatClient* chatClient)
{
    typedef typename RPCCodecPacket<decltype(deliver)>::Type PacketType;
    deliver(*static_cast<PacketType*>(packet), client, chatClient);
}

// The packets that carry the argument of their method itself.
template<typename PacketType, auto Method>
void DeliverRecord(const PacketType& packet, IClient* client, IChatClient*)
{
    (client->*Method)(LOCAL_CLIENT_ID, packet.Wire);
}

// The packets with one byte block.
template<typename PacketType, auto Method>
void DeliverBuffer(const PacketType& packet, IClient* client, IChatClient*)
{
    (client->*Method)(LOCAL_CLIENT_ID, static_cast<unsigned char*>(packet.Wire.Buffer), packet.Wire.Size);
}

// A copy of the bytes in a block that the packet owns, also for a size of 0.
inline void* RPCCopyBlock(const void* source, unsigned int size)
{
    void* block = ::operator new(size);
    std::memcpy(block, source, size);
    return block;
}

// text must not be null.
inline unsigned int RPCStringLength(const char* text)
{
    unsigned int length = 0;
    while (text[length] != '\0')
    {
        ++length;
    }
    return length;
}

// PayloadChannel1.cpp
extern const RPCClientBoundCodec COMMON_PACKET_CODECS[];
extern const unsigned int COMMON_PACKET_CODEC_COUNT;

// PayloadChannel2.cpp
extern const RPCClientBoundCodec SERVER_PACKET_CODECS[];
extern const unsigned int SERVER_PACKET_CODEC_COUNT;

// The server-bound codecs of channels 1 and 3 call the IServer of Server.dll.
struct IServer;
class IChatServer;

// sessionID is used wherever the packet does not carry the session.
typedef void (*RPCServerBoundDeliverFn)(const CDAPacket* packet, IServer* server, unsigned int sessionID);

template<auto deliver>
void RPCDeliverToServerAs(const CDAPacket* packet, IServer* server, unsigned int sessionID)
{
    typedef typename RPCCodecPacket<decltype(deliver)>::Type PacketType;
    deliver(*static_cast<PacketType*>(packet), server, sessionID);
}

// The packets that carry the argument of a method of IServer that takes the session first.
template<typename PacketType, auto Method>
void DeliverRecordToServer(const PacketType& packet, IServer* server, unsigned int sessionID)
{
    (server->*Method)(sessionID, packet.Wire);
}

struct RPCServerBoundCodec
{
    unsigned short Opcode;
    RPCServerBoundDeliverFn Deliver;
};

// PayloadChannel3.cpp
extern const RPCServerBoundCodec CLIENT_PACKET_CODECS[];
extern const unsigned int CLIENT_PACKET_CODEC_COUNT;

// PayloadChannel1.cpp
extern const RPCServerBoundCodec COMMON_SERVER_BOUND_CODECS[];
extern const unsigned int COMMON_SERVER_BOUND_CODEC_COUNT;

// nullptr for any other channel and for an opcode without a codec.
const RPCServerBoundCodec* RPCFindServerBoundCodec(unsigned int channel, unsigned int opcode);

// Hands a packet of channel 1 or 3 to the server. The caller releases the packet.
void RPCDispatchToServer(CDAPacket* packet, unsigned int sessionID);

// The bodies of IServerImpl::HandleCharacterInfo and HandleDamageObject.
class CDAPCharacterInfo;
class CDAPDamageSpaceObj;
bool RPCHandleCharacterInfo(const CDAPCharacterInfo* packet, IClient* client, unsigned int clientID);
bool RPCHandleDamageObject(const CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID);
