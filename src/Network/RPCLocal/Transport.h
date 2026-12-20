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
// re-dispatches each packet into the real IClient inside freelancer.exe (g_RealClient) or
// the chat client (g_RealChatClient).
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

// The packet factory singleton. Returns the cached object when there is one (use count not
// incremented), otherwise builds and publishes a new one (null included). Nothing ever clears
// the cache, so after IServerImpl::Shutdown releases the
// object the cache dangles; harmless because freelancer.exe FreeLibrary()s the module right
// after Shutdown (ShutdownServerConnection and FreeServerModule in
// src/Freelancer/Client/Network/ServerConnect.cpp).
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
// Module-wide transport state
// ===========================================================================
// The connection. Three pointers to the same singleton:
//   RPCCreateConnection's own cache          -> g_RPCConnection (here)
//   the server-side pointer (IServerImpl)    -> s_ServerConnection (IServerImpl.cpp)
//   the client-side pointer (IClient proxy)  -> s_ClientConnection (LocalClientProxy.cpp)
// IServerImpl::Shutdown frees the object and clears only
// s_ServerConnection, so a second Connect in the same load would get the freed pointer back.
// freelancer.exe never does that: it FreeLibrary()s the module right after Shutdown
// (ShutdownServerConnection, FreeServerModule; src/Freelancer/Client/Network/ServerConnect.cpp).
extern RPCConnection* g_RPCConnection;
// The packet-type registry is not a module global: IServerImpl and the IClient proxy each
// hold it as a member, filled from RPCGetPacketFactory().
// The real client interfaces inside freelancer.exe.
extern IClient* g_RealClient;
extern IChatClient* g_RealChatClient;
// The caller's module path, saved by IServerImpl::Startup.
extern char g_CallerModulePath[MAX_PATH];
// The "connected" flag: set by IServerImpl::Connect once the connection started, cleared by
// DisConnect, Shutdown and the IClient proxy's DisconnectClient, read by the pump
// (RPCClientPump). Defined in LocalClientProxy.cpp.
extern bool g_RPCConnected;

// Returns the singleton, creating it on first call. IServerImpl::Connect creates it; the
// client pump only fetches it. A packet pushed before Connect is dropped by PushToServer or
// the IClient proxy's packet send.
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

