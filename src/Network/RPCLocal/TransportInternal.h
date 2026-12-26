// The transport of rpclocal: the packet queues between freelancer.exe and Server.dll and the
// session state (Transport.cpp).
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

#include "RPC/Packet.h"

// freelancer.exe calls IServerImpl, which queues packets of channel 1 or 3 for the server.
// Server.dll calls the client proxy, which queues packets of channel 1 or 2 for the client.
// IServerImpl::Update empties both queues. See docs/re/server.md.

// The two packet queues. They take no lock.
class RPCConnection
{
public:
    // Deletes the packets that are still queued.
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

// The state that IServerImpl and the client proxy share.
struct LocalSession
{
    // Made by IServerImpl::Connect, deleted by IServerImpl::Shutdown.
    RPCConnection* Connection = nullptr;
    // Set when IServerImpl::Connect makes the connection; cleared by DisConnect, Shutdown and the
    // proxy's DisconnectClient.
    bool Connected = false;
    // Set by the first client pump after Connect, cleared by DisconnectClient.
    bool PumpStarted = false;
    // Set together with PumpStarted, cleared only by Shutdown. Before that the proxy drops the
    // packets it sends.
    bool ClientAttached = false;
    // Server.dll's interfaces, set by IServerImpl::Startup.
    IServer* RealServer = nullptr;
    IChatServer* RealChatServer = nullptr;
    // The interfaces of freelancer.exe, set before its Startup is called.
    IClient* RealClient = nullptr;
    IChatClient* RealChatClient = nullptr;
    // The path of the client module, which the proxy loads.
    char CallerModulePath[MAX_PATH] = {};
};

LocalSession& RPCSession();

// Deletes the connection with its packets and resets every field.
void RPCEndSession();

// Creates the connection if there is none.
RPCConnection* RPCCreateConnection();

// Hands the packet to the client. The caller releases it.
void RPCHandleIncomingPacket(const CDAPacket* packet);

IClient* RPCGetClientProxy();
IChatClient* RPCGetChatClientProxy();
// Runs the Update of the client proxy.
void RPCClientPump();

