// The rpclocal RPC transport foundation: the packet routing, the packet-type registry and the
// connection queues that carry packets between freelancer.exe and Server.dll (implemented in
// Transport.cpp).
//
// Retail: rpclocal.dll.

#pragma once

#include <windows.h>
#include <cstdio>
#include <deque>
#include <iosfwd>
#include <map>
#include <string>

class CDAPacket;
class IClient;
class IChatClient;
struct IServer;
class IChatServer;

// CRPCRefObject, CDAPacket, PacketFactoryFn, the factory / registry return codes,
// PacketTypeInfo and CPacketFactory are shared with remoteserver.dll (its
// IServerImpl allocates packets the same way) and live in src/include/RPC/Packet.h.
#include "RPC/Packet.h"

// See docs/re/rpclocal.md. rpclocal.dll is a bidirectional proxy, not a wrapper:
//   * freelancer.exe asks it for IServer  -> IServerImpl copies each call into a
//     CDAPacket (channel 1 or 3) and pushes it through PushToServer;
//   * Server.dll asks it for IClient      -> the IClient proxy copies each call into a
//     CDAPacket (channel 1 or 2) and hands it to its packet send.
// The queues pass packet pointers directly. Encode and Decode are unused here.
// IServerImpl::Update drains the client-bound queue and RPCHandleIncomingPacket
// re-dispatches each packet into the real IClient inside freelancer.exe or the chat client
// (LocalSession::RealClient and RealChatClient).
//
// Routing header: CDAPacket's PacketID.
//   Channel = header >> 16 ; Opcode = header & 0xfff ; the payload follows the CDAPacket base.

// Builds one MSVCP60 std::list embedded in a packet, as eight constructors do inline (e.g.
// CHARACTERINFO's): allocator byte, operator new(8 + sizeof(T)) sentinel linked to itself,
// size 0, head = sentinel. CREATESHIP and CREATESOLAR reach the same result through
// COMMON.DLL's std::list<CollisionGroupDesc>::list and DamageList::DamageList. Nothing is
// tested. The allocator byte is stored as 0; nothing reads it.
// listHeader is the packet's list member (an MSVCP60 std::list header).
void RPCPacketBuildListSentinel(void* listHeader, unsigned int nodeSize);

// Tears down one list built by RPCPacketBuildListSentinel, as every packet
// destructor does (e.g. CREATELOOT's): unlink and free each node, then the
// sentinel; head = 0, size = 0. Node values are not touched; a destructor that owns them
// frees them first.
void RPCPacketDestroyEmbeddedList(void* listHeader);

// The session's packet factory. Returns it when there is one (use count not incremented),
// otherwise builds and stores a new one (null when it cannot be allocated).
// IServerImpl::Shutdown releases it and clears the session.
CPacketFactory* RPCGetPacketFactory();

// The three registrators (PacketRegistry.cpp), 162 entries in total. Each returns 4 when
// packetFactory is null, 0 otherwise.
int RPCRegisterCommonPackets(CPacketFactory* packetFactory);
int RPCRegisterServerPackets(CPacketFactory* packetFactory);
int RPCRegisterClientPackets(CPacketFactory* packetFactory);

// ===========================================================================
// RPCConnection -- the connection and its two packet queues.
//
// The server-bound queue is drained by the client pump, the client-bound queue by
// IServerImpl::Update. A queue holds the packet pointers in order; CDAPacket's Field_0x08 is
// not used as a link. Push and pop take no lock.
// ===========================================================================
class RPCConnection
{
public:
    // Deletes the packets still queued, the client-bound queue first.
    ~RPCConnection();

    void PushServerBound(CDAPacket* packet);
    // Null when the queue is empty.
    CDAPacket* PopServerBound();
    void PushClientBound(CDAPacket* packet);
    // Null when the queue is empty.
    CDAPacket* PopClientBound();

private:
    std::deque<CDAPacket*> m_ServerBound;
    std::deque<CDAPacket*> m_ClientBound;
};

// ===========================================================================
// LocalSession -- the state IServerImpl and the IClient proxy share
// ===========================================================================
struct LocalSession
{
    // Made by IServerImpl::Connect (RPCCreateConnection), freed by IServerImpl::Shutdown.
    RPCConnection* Connection = nullptr;
    // Made by the first RPCGetPacketFactory, released by IServerImpl::Shutdown.
    CPacketFactory* Factory = nullptr;
    // Set by IServerImpl::Connect when it makes the connection; cleared by DisConnect, Shutdown
    // and the IClient proxy's DisconnectClient. Read by the client pump.
    bool Connected = false;
    // Set by the client pump the first time it runs while connected, cleared by
    // DisconnectClient.
    bool PumpStarted = false;
    // Set together with PumpStarted, cleared only by Shutdown. Until then the IClient proxy
    // drops the packets it sends.
    bool ClientAttached = false;
    // Server.dll's interfaces, set by IServerImpl::Startup once Server.dll's Startup succeeded.
    // Read by RPCDispatchToServer.
    IServer* RealServer = nullptr;
    IChatServer* RealChatServer = nullptr;
    // The client interfaces inside freelancer.exe, set by the IClient proxy's Startup before it
    // calls the real client's Startup.
    IClient* RealClient = nullptr;
    IChatClient* RealChatClient = nullptr;
    // The caller's module path, saved by IServerImpl::Startup. The IClient proxy's Startup loads
    // this module to reach the real client.
    char CallerModulePath[MAX_PATH] = {};
};

LocalSession& RPCSession();

// Deletes the connection (and the packets still queued) and resets every field of the
// session. IServerImpl::Shutdown calls it after releasing the packet factory.
void RPCEndSession();

// Returns the session's connection, creating it when there is none (null when it cannot be
// allocated).
RPCConnection* RPCCreateConnection();

// ===========================================================================
// Incoming dispatch -- IServerImpl::HandlePacket
// ===========================================================================
// Returns true when the packet was routed into a real IClient / IChatClient method.
bool RPCHandleIncomingPacket(CDAPacket* packet);

// ===========================================================================
// The IClient proxy rpclocal exports.
// ===========================================================================
IClient* RPCGetClientProxy();
IChatClient* RPCGetChatClientProxy();
// The IClient proxy's Update: the client-side pump IServerImpl::Update runs.
void RPCClientPump();

