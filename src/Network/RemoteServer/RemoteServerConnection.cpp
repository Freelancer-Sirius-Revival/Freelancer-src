// RemoteServer's connection object and exports: connects to the server through DALib's DirectPlay
// client, sends the packets, decodes what arrives and hands each packet to HandlePacket. Also the
// exports GetServerInterface and GetChatServerInterface.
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
#include "Common/Archetype.h"
#include "Common/DecompExtended.h"
#include "DALib/Net.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/PacketRegistry.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "Decomp/MsvcrtCompat.h"

#include <list>
#include <memory>
#include <new>
#include <string>
#include <cstdio>
#include <cwchar>

// Types and helpers local to this file.
namespace
{
    HMODULE s_ClientModule = nullptr;
    IClient* s_LoadedClient = nullptr;
    IChatClient* s_LoadedChatClient = nullptr;
    IClient* s_StartupClient = nullptr;

    // In bytes.
    constexpr unsigned int ENCODE_BUFFER_SIZE = 0x2800;

    constexpr unsigned long DISPATCH_TIMEOUT_MS = 100;

    // In bytes. A packet that does not fit the stack buffer is encoded again into a buffer of
    // this size.
    int s_MaxClientPacketSize = 10240;

    const DecompExtended::Key PACKET_KEYS[] = {
        DecompExtended::Int("Network", "max_client_packet_size", &s_MaxClientPacketSize, 10240,
                          DecompExtended::SIDE_CLIENT, "bytes",
                          "Maximum size of a packet sent by the client. The client skips larger packets.")
            .Range(10240.0, 16777216.0),
    };

    DecompExtended::Registration s_PacketKeysRegistration(PACKET_KEYS);

    typedef IClient* (__cdecl* GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl* GetChatClientInterfaceFn)();

    // Retail: 0x06bd1000
    IClient* LoadClientModule(const char* modulePath)
    {
        s_ClientModule = LoadLibraryA(modulePath);
        if (s_ClientModule == nullptr)
            return s_LoadedClient;
        // Another host program may not export both.
        GetClientInterfaceFn clientGetter = reinterpret_cast<GetClientInterfaceFn>(GetProcAddress(s_ClientModule, "GetClientInterface"));
        if (clientGetter != nullptr)
            s_LoadedClient = clientGetter();
        GetChatClientInterfaceFn chatGetter = reinterpret_cast<GetChatClientInterfaceFn>(GetProcAddress(s_ClientModule, "GetChatClientInterface"));
        if (chatGetter != nullptr)
            s_LoadedChatClient = chatGetter();
        return s_LoadedClient;
    }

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

// The object that the game gets from GetServerInterface.
struct CRemoteServerImpl final : IServerImpl
{
    bool Startup(const StartupInfo& info) override;
    void Shutdown() override;
    void Update() override;
    void PushToServer(CDAPacket* packet) override;
    void Connect(const char* serverName, const wchar_t* password) override;
    void DisConnect(unsigned int sessionID, FLConnection type) override;
    // Decodes a received message, which can hold several packets, and handles each of them.
    void DecodeReceivedPackets(const unsigned char* data, unsigned int size);

private:
    CRemoteServerConnection* m_Connection = nullptr;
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

// Retail: 0x06bd9930
bool CRemoteServerImpl::Startup(const StartupInfo& info)
{
    bool result = false;
    s_StartupClient = LoadClientModule(info.ModulePath);
    if (s_StartupClient != nullptr)
    {
        result = s_StartupClient->Startup(info.MaxPlayers, info.Port);
        m_Connection = new (std::nothrow) CRemoteServerConnection;
        // Out of memory: Update and every sender need the connection.
        if (m_Connection == nullptr)
            result = false;
        if (result)
        {
            // A failed registration does not fail the start; a missing factory does, because
            // every sender needs it.
            m_PacketFactory = RPCGetRemotePacketFactory();
            if (m_PacketFactory == nullptr)
                result = false;
            else if (RPCRegisterClientPackets(m_PacketFactory) == 0 &&
                     RPCRegisterCommonPackets(m_PacketFactory) == 0)
                RPCRegisterServerPackets(m_PacketFactory);
        }
    }
    return result;
}

// The client is shut down before its connection.
// Retail: 0x06bd9a70
void CRemoteServerImpl::Shutdown()
{
    if (s_StartupClient != nullptr)
    {
        s_StartupClient->Shutdown();
    }
    if (m_Connection != nullptr)
    {
        delete m_Connection;
        m_Connection = nullptr;
    }
    if (m_PacketFactory != nullptr)
    {
        m_PacketFactory->Release();
    }
    UnloadClientModule();
}

// Handles network messages while the server thread may run.
// Retail: 0x06bd9c90
void CRemoteServerImpl::Update()
{
    GiveServerRunPermission();
    m_Connection->DispatchMsgs(DISPATCH_TIMEOUT_MS);
    WaitForClientRunPermission();
}

// Releases the packet also when it cannot be sent.
// Retail: 0x06bd9ac0
void CRemoteServerImpl::PushToServer(CDAPacket* packet)
{
    unsigned char buffer[ENCODE_BUFFER_SIZE];
    unsigned char* bufferStart = buffer;
    unsigned int length;
    if (packet->Encode(&bufferStart, sizeof(buffer), &length) == 0)
    {
        m_Connection->Send(buffer, length);
        packet->Release();
        return;
    }

    if ((unsigned int)s_MaxClientPacketSize > sizeof(buffer))
    {
        const std::unique_ptr<unsigned char[]> heapBuffer(
            new (std::nothrow) unsigned char[(size_t)s_MaxClientPacketSize]);
        if (heapBuffer != nullptr)
        {
            unsigned char* heapStart = heapBuffer.get();
            if (packet->Encode(&heapStart, (unsigned int)s_MaxClientPacketSize, &length) == 0)
                m_Connection->Send(heapBuffer.get(), length);
        }
    }
    packet->Release();
}

// The packets have no length field. An id without a packet type is skipped (2 bytes). A client
// packet, a packet that cannot be decoded or one that is longer than the message ends the
// message.
// Retail: 0x06bd9cd0
void CRemoteServerImpl::DecodeReceivedPackets(const unsigned char* data, unsigned int size)
{
    const unsigned char* cursor = data;
    unsigned int remaining = size;

    while (remaining >= sizeof(unsigned short))
    {
        unsigned short packetID = *(const unsigned short*)cursor;
        unsigned int channel = packetID >> RPC_HEADER_CHANNEL_SHIFT;
        unsigned int opcode = packetID & RPC_HEADER_RECEIVED_OPCODE_MASK;

        cursor += sizeof(packetID);
        remaining -= sizeof(packetID);

        if (channel == PACKET_CHANNEL_CLIENT)
            return;
        CDAPacket* packet = nullptr;
        if (!m_PacketFactory || m_PacketFactory->Allocate(channel, opcode, &packet) != 0)
            continue;
        unsigned int bytesRead = 0;
        if (packet->Decode(cursor, remaining, &bytesRead) != 0 || bytesRead > remaining)
        {
            packet->Release();
            return;
        }
        cursor += bytesRead;
        remaining -= bytesRead;
        HandlePacket(packet);
    }
}

// Retail: 0x06bd98a0
void CRemoteServerConnection::OnReceive(unsigned char* data, unsigned long size)
{
    if (data != nullptr)
    {
        g_Server.DecodeReceivedPackets(data, size);
    }
}

// Retail: 0x06bd98c0
void CRemoteServerConnection::OnDisconnect()
{
    s_StartupClient->DisconnectClient(0);
}

// A failed connection is reported to HandleConnectError of the program.
// Retail: 0x06bd98e0
void CRemoteServerConnection::OnConnect(long result)
{
    if (result == S_OK)
        return;
    typedef void (__cdecl* HandleConnectErrorFn)(long);
    HandleConnectErrorFn handler = reinterpret_cast<HandleConnectErrorFn>(GetProcAddress(GetModuleHandleA(nullptr), "HandleConnectError"));
    handler(result);
}

// Only tells the client; the DirectPlay connection stays open.
// Retail: 0x06bd9c70
void CRemoteServerImpl::DisConnect(unsigned int sessionID, FLConnection type)
{
    s_StartupClient->DisconnectClient(0);
}

// serverName is a prefix of seven characters ("tcpip, ", CLoginMgr::Connect), the address, ':'
// and a list of ports with commas. Starts one attempt to connect per port, from the last to the
// first.
// Retail: 0x06bd9b50
void CRemoteServerImpl::Connect(const char* serverName, const wchar_t* password)
{
    const ptrdiff_t URL_PREFIX_LENGTH = 7;
    GUID applicationGUID = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};
    m_Connection->SetGUID(applicationGUID);
    std::string copy = serverName;
    char* host = &copy[0];
    char* separator = std::strrchr(host, ':');
    // A name without ':' or without the prefix starts no attempt.
    if (separator != nullptr && separator - host >= URL_PREFIX_LENGTH)
    {
        char* ports = separator + 1;
        *separator = '\0';
        host += URL_PREFIX_LENGTH;
        char* comma = std::strrchr(ports, ',');
        wchar_t address[1024];
        while (comma != nullptr)
        {
            *comma = '\0';
            unsigned short port = (unsigned short)MsvcrtAtoi(comma + 1);
            _swprintf(address, L"x-directplay:/hostname=%S;port=%d", host, (unsigned int)port);
            m_Connection->AddConnectAttempt(address, password);
            comma = std::strrchr(ports, ',');
        }
        unsigned short port = (unsigned short)MsvcrtAtoi(ports);
        _swprintf(address, L"x-directplay:/hostname=%S;port=%d", host, (unsigned int)port);
        m_Connection->AddConnectAttempt(address, password);
    }
    m_Connection->ProcessConnectAttempt();
}

extern "C" __declspec(dllexport) IServer* __cdecl GetServerInterface()
{
    return &g_Server;
}

extern "C" __declspec(dllexport) void* __cdecl GetChatServerInterface()
{
    return static_cast<IChatServer*>(&g_Server);
}
