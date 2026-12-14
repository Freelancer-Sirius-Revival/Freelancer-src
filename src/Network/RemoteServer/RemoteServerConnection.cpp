// RemoteServer's connection object and exports: connects to the server through DALib's DirectPlay
// client, sends the queued packets (PushToServer), receives incoming data and hands each decoded
// packet to IServerImpl::HandlePacket (ServerPacketReceivers.cpp).
//
// Exports GetServerInterface and GetChatServerInterface.
//
// Retail: RemoteServer.dll.

#include <windows.h>
#define RPCLOCAL_EXPORTS
#define REMOTESERVER_INSTANCE_DEFINITION
#include "RPC/IServerImpl.h"
#undef REMOTESERVER_INSTANCE_DEFINITION
#include "Server/Pub.h"
#include "RPC/IClient.h"
#include "Common/CmnMisc.h"
// CollisionGroupDesc's complete definition, for IClient::SendServerSetCollisionGroups.
#include "Common/Archetype.h"
#include "Common/DecompExtended.h"
#include "DALib/Net.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "Decomp/MsvcrtCompat.h"

#include <list>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

// Types and helpers local to this file.
namespace
{
    HMODULE s_ClientModule = nullptr;
    IClient* s_LoadedClient = nullptr;
    IChatClient* s_LoadedChatClient = nullptr;
    IClient* s_StartupClient = nullptr;

    // The stack buffer PushToServer encodes one packet into.
    constexpr unsigned int ENCODE_BUFFER_SIZE = 0x2800;

    // The largest packet PushToServer sends; above ENCODE_BUFFER_SIZE a packet that does not fit
    // the stack buffer is encoded into a heap buffer of this size.
    int s_MaxClientPacketSize = 0x2800;

    const DecompExtended::Key PACKET_KEYS[] = {
        DecompExtended::Int("Network", "max_client_packet_size", &s_MaxClientPacketSize, 10240,
                          DecompExtended::SIDE_CLIENT, "bytes",
                          "Maximum size of a packet sent by the client. The client skips larger packets.")
            .Range(10240.0, 16777216.0),
    };

    DecompExtended::Registration s_PacketKeysRegistration(PACKET_KEYS);

    typedef IClient* (__cdecl* GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl* GetChatClientInterfaceFn)();

    // The caller's StartupInfo owns the client-module path.
    // Retail: 0x06bd1000
    IClient* LoadClientModule(const char* modulePath)
    {
        s_ClientModule = LoadLibraryA(modulePath);
        if (s_ClientModule == nullptr)
            return s_LoadedClient;
        // freelancer.exe exports both getters. A module without one of them (another host
        // program) leaves that interface null, as a module that does not load leaves both.
        GetClientInterfaceFn clientGetter = reinterpret_cast<GetClientInterfaceFn>(GetProcAddress(s_ClientModule, "GetClientInterface"));
        if (clientGetter != nullptr)
            s_LoadedClient = clientGetter();
        GetChatClientInterfaceFn chatGetter = reinterpret_cast<GetChatClientInterfaceFn>(GetProcAddress(s_ClientModule, "GetChatClientInterface"));
        if (chatGetter != nullptr)
            s_LoadedChatClient = chatGetter();
        return s_LoadedClient;
    }

    // Release the matching module reference and clear both facades.
    // Retail: 0x06bd1050
    void UnloadClientModule()
    {
        if (s_ClientModule == nullptr)
            return;
        FreeLibrary(s_ClientModule);
        s_ClientModule = nullptr;
        s_LoadedClient = nullptr;
        s_LoadedChatClient = nullptr;
    }
} // namespace

class CRemoteServerConnection;

// The IServer and IChatServer the game gets from GetServerInterface: an IServerImpl that owns
// the DirectPlay connection and sends and receives the packets.
struct CRemoteServerImpl final : IServerImpl
{
    bool Startup(const StartupInfo& info) override;
    void Shutdown() override;
    int Update() override;
    void PushToServer(CDAPacket* packet) override;
    void Connect(const char* serverName, unsigned short* password) override;
    void DisConnect(unsigned int sessionID, FLConnection type) override;
    void SetActiveConnection(FLConnection connection) override;
    bool SwapConnections(FLConnection connA, FLConnection connB) override;
    // Called by the connection's OnReceive: decodes a received block packet by packet and
    // hands each to HandlePacket.
    void DecodeReceivedPackets(const unsigned char* data, unsigned int size);

    void SetConnected(bool connected) { m_Connected = connected; }

private:
    CRemoteServerConnection* m_Connection = nullptr;
    // The original has a CRITICAL_SECTION here that Startup initialises and Shutdown deletes;
    // nothing enters it, in this module or in freelancer.exe.
    // Written by OnDisconnect, DisConnect and SetActiveConnection; nothing in this module reads
    // either.
    bool m_Connected = false;
    FLConnection m_ActiveConnection = FLConnection::NONE;
};

extern "C" __declspec(dllexport) CRemoteServerImpl g_Server;
CRemoteServerImpl g_Server;

class CRemoteServerConnection final : public CDPClient
{
public:
    void OnReceive(unsigned char* data, unsigned long size) override;
    void OnConnect(long result) override;
    void OnDisconnect() override;
};

extern int RegisterCommonPackets(CPacketFactory* packetFactory);
extern int RegisterServerPackets(CPacketFactory* packetFactory);
extern int RegisterClientPackets(CPacketFactory* packetFactory);

// This derived class is the real network object; the exported base keeps its
// no-op bodies.
// Retail: 0x06bd9930
bool CRemoteServerImpl::Startup(const StartupInfo& info)
{
    bool result = false;
    s_StartupClient = LoadClientModule(info.ModulePath);
    if (s_StartupClient != nullptr) {
        result = s_StartupClient->Startup(info.MaxPlayers, info.Port);
        m_Connection = new (std::nothrow) CRemoteServerConnection;
        // The connection can be missing when memory is exhausted. Update and every send call
        // through it, so Startup fails, as for a missing packet factory.
        if (m_Connection == nullptr)
            result = false;
        if (result) {
            // Each registration returns 0 on success, and the first failure skips the rest.
            // result is already true here and nothing clears it, so a failed registration does
            // not make Startup fail, as in the original. A null factory (its first allocation
            // failed) does: every sender allocates through it.
            m_PacketFactory = RPCGetRemotePacketFactory();
            if (m_PacketFactory == nullptr)
                result = false;
            if (m_PacketFactory != nullptr &&
                RegisterClientPackets(m_PacketFactory) == 0 &&
                RegisterCommonPackets(m_PacketFactory) == 0 &&
                RegisterServerPackets(m_PacketFactory) == 0) {
                result = true;
            }
        }
    }
    return result;
}

// The client facade shuts down before its DirectPlay transport.
// Retail: 0x06bd9a70
void CRemoteServerImpl::Shutdown()
{
    if (s_StartupClient != nullptr) {
        s_StartupClient->Shutdown();
    }
    if (m_Connection != nullptr) {
        delete m_Connection;
        m_Connection = nullptr;
    }
    if (m_PacketFactory != nullptr) {
        m_PacketFactory->Release();
    }
    UnloadClientModule();
}

// Dispatch DirectPlay messages with a 100 ms timeout while the server has permission to run.
// Retail: 0x06bd9c90
int CRemoteServerImpl::Update()
{
    GiveServerRunPermission();
    m_Connection->DispatchMsgs(100);
    WaitForClientRunPermission();
    return 1;
}

// Releases the packet whether or not encoding and sending succeed.
// Retail: 0x06bd9ac0
void CRemoteServerImpl::PushToServer(CDAPacket* packet)
{
    unsigned char buffer[ENCODE_BUFFER_SIZE];
    unsigned char* bufferStart = buffer;
    unsigned int length;
    if (packet->Encode(&bufferStart, sizeof(buffer), &length) == 0) {
        m_Connection->Send(buffer, length);
        packet->Release();
        return;
    }

    if ((unsigned int)s_MaxClientPacketSize > sizeof(buffer))
    {
        unsigned char* const heapBuffer =
            static_cast<unsigned char*>(malloc((size_t)s_MaxClientPacketSize));
        if (heapBuffer != nullptr)
        {
            unsigned char* heapStart = heapBuffer;
            if (packet->Encode(&heapStart, (unsigned int)s_MaxClientPacketSize, &length) == 0)
                m_Connection->Send(heapBuffer, length);
            free(heapBuffer);
        }
    }
    packet->Release();
}

// The original skips only the 2-byte id of a packet that fails Allocate or Decode, leaks a
// packet whose Decode failed and then reads the rest of its body as ids. The wire carries no
// packet length, so here the skip is kept only for an id with no packet type: a client packet
// id, a failed decode and a decode that reports more bytes than were left end the block, and
// a packet that failed is released.
// Retail: 0x06bd9cd0
void CRemoteServerImpl::DecodeReceivedPackets(const unsigned char* data, unsigned int size)
{
    const unsigned char* cursor = data;
    unsigned int remaining = size;

    while (remaining >= 2) {
        unsigned short packetID = *(const unsigned short*)cursor;
        unsigned int channel = packetID >> 8;
        unsigned int opcode = packetID & 0xff;

        cursor += 2;
        remaining -= 2;

        // Only a client sends client packets: RemoteClient allocates none for sending.
        // The original decodes them here and HandlePacket then ignores them; here they end the
        // block before Allocate.
        if (channel == PACKET_CHANNEL_CLIENT)
            return;
        CDAPacket* packet = nullptr;
        if (!m_PacketFactory || m_PacketFactory->Allocate(channel, opcode, &packet) != 0)
            continue;
        unsigned int bytesRead = 0;
        if (packet->Decode(cursor, remaining, &bytesRead) != 0 || bytesRead > remaining) {
            packet->Release();
            return;
        }
        cursor += bytesRead;
        remaining -= bytesRead;
        HandlePacket(packet);
    }
}

// A null DirectPlay buffer is ignored.
// Retail: 0x06bd98a0
void CRemoteServerConnection::OnReceive(unsigned char* data, unsigned long size)
{
    if (data != nullptr) {
        g_Server.DecodeReceivedPackets(data, size);
    }
}

// Retail: 0x06bd98c0
void CRemoteServerConnection::OnDisconnect()
{
    g_Server.SetConnected(false);
    s_StartupClient->DisconnectClient(0);
}

// Reports only failed DirectPlay connections, to freelancer.exe's HandleConnectError.
// Retail: 0x06bd98e0
void CRemoteServerConnection::OnConnect(long result)
{
    if (result == 0)
        return;
    typedef void (__cdecl* HandleConnectErrorFn)(long);
    HandleConnectErrorFn handler = reinterpret_cast<HandleConnectErrorFn>(GetProcAddress(GetModuleHandleA(nullptr), "HandleConnectError"));
    handler(result);
}

// The remote server's own slot always answers false.
// Retail: 0x06bd9b30
bool CRemoteServerImpl::SwapConnections(FLConnection connA, FLConnection connB)
{
    return false;
}

// Accepts only values below FLConnection::REMOTE, in a signed comparison.
// Retail: 0x06bd9b40
void CRemoteServerImpl::SetActiveConnection(FLConnection connection)
{
    if ((int)connection < (int)FLConnection::REMOTE) {
        m_ActiveConnection = connection;
    }
}

// Notifies the client facade without closing the DirectPlay connection.
// Retail: 0x06bd9c70
void CRemoteServerImpl::DisConnect(unsigned int sessionID, FLConnection type)
{
    m_Connected = false;
    s_StartupClient->DisconnectClient(0);
}

// Skips the seven-character URL prefix of serverName ("tcpip, ", CLoginMgr::Connect) and queues
// one connect attempt per port, right to left.
// Retail: 0x06bd9b50
void CRemoteServerImpl::Connect(const char* serverName, unsigned short* password)
{
    const ptrdiff_t URL_PREFIX_LENGTH = 7;
    GUID applicationGUID = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};
    m_Connection->SetGUID(applicationGUID);
    char* copy = _strdup(serverName);
    char* host = copy;
    // The copy is null when memory is exhausted; then no attempt is queued, as for a name
    // without ':'.
    char* separator = (copy != nullptr) ? std::strrchr(copy, ':') : nullptr;
    // A name whose part before the last ':' is shorter than the prefix (passed by a host program
    // other than freelancer.exe) queues no attempt, as a name without ':' does.
    if (separator != nullptr && separator - copy >= URL_PREFIX_LENGTH) {
        char* ports = separator + 1;
        *separator = '\0';
        host += URL_PREFIX_LENGTH;
        char* comma = std::strrchr(ports, ',');
        wchar_t address[1024];
        while (comma != nullptr) {
            *comma = '\0';
            unsigned short port = (unsigned short)MsvcrtAtoi(comma + 1);
            _swprintf(address, L"x-directplay:/hostname=%S;port=%d", host, (unsigned int)port);
            m_Connection->AddConnectAttempt(address, reinterpret_cast<wchar_t*>(password));
            comma = std::strrchr(ports, ',');
        }
        unsigned short port = (unsigned short)MsvcrtAtoi(ports);
        _swprintf(address, L"x-directplay:/hostname=%S;port=%d", host, (unsigned int)port);
        m_Connection->AddConnectAttempt(address, reinterpret_cast<wchar_t*>(password));
    }
    m_Connection->ProcessConnectAttempt();
    std::free(copy);
}

extern "C" __declspec(dllexport) IServer* __cdecl GetServerInterface()
{
    return &g_Server;
}

extern "C" __declspec(dllexport) void* __cdecl GetChatServerInterface()
{
    return static_cast<IChatServer*>(&g_Server);
}

// Each network DLL defines the trivial IClient special members, as in the original.
IClient::IClient() {}
IClient::IClient(const IClient& other) {}
IClient& IClient::operator=(const IClient& other) { return *this; }

