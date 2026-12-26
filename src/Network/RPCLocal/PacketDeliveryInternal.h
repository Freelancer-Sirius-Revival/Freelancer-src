// How rpclocal hands a received packet to its receiver: the function of each channel and direction,
// and the Deliver functions that several packets share.
//
// The sender passes its arguments to the packet's Fill function (PacketClassesInternal.h,
// PayloadChannel<n>Internal.h); the Deliver function of the packet calls one method of the receiver
// with them.
//
// Retail: rpclocal.dll.

#pragma once

#include "TransportInternal.h"
#include "../RemoteCommon/PacketHandlerTable.h"
#include "RPC/IClient.h"

struct IServer;

// The packets to the client: channel 1 (PayloadChannel1.cpp) and channel 2 (PayloadChannel2.cpp). A
// packet without a Deliver function is ignored. The caller releases the packet.
void DispatchCommonToClient(const CDAPacket* packet, IClient* client, IChatClient* chatClient);
void DispatchServerToClient(const CDAPacket* packet, IClient* client, IChatClient* chatClient);

// The packets of channel 1 to the server (PayloadChannel1.cpp). sessionID is used wherever the packet
// does not carry the session.
void DispatchCommonToServer(const CDAPacket* packet, IServer* server, GameClientID sessionID);

// Hands a packet of channel 1 or 3 to the server (PayloadChannel3.cpp). The caller releases the packet.
void RPCDispatchToServer(const CDAPacket* packet, GameClientID sessionID);

// The packets that carry the argument of their method itself.
template<typename PacketType, auto Method>
void DeliverRecord(const PacketType& packet, IClient* client, IChatClient*)
{
    (client->*Method)(LOCAL_CLIENT_ID, packet.Wire);
}

// The bytes of a packet with one byte block (a vector or a string). The methods of the receivers have
// a parameter that is not const, but only read.
template<typename BlockType>
unsigned char* BlockBytes(const BlockType& block)
{
    return const_cast<unsigned char*>(reinterpret_cast<const unsigned char*>(block.data()));
}

template<typename PacketType, auto Method>
void DeliverBytes(const PacketType& packet, IClient* client, IChatClient*)
{
    (client->*Method)(LOCAL_CLIENT_ID, BlockBytes(packet.Wire), (unsigned int)packet.Wire.size());
}

// The packets that carry the argument of a method of IServer that takes the session first.
template<typename PacketType, auto Method>
void DeliverRecordToServer(const PacketType& packet, IServer* server, GameClientID sessionID)
{
    (server->*Method)(sessionID, packet.Wire);
}
