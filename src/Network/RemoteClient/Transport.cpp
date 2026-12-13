// RemoteClient's network side: hosts the DirectPlay session for remote players, gives each
// connecting client an id (up to 128), splits received data into packets and passes them to
// HandleClientPacket, and encodes and sends outgoing packets. A client that sends a type only a
// server sends, a client type no client sends, or anything but the login packet before its login
// is accepted, is disconnected. While a client's message is handled, the strings it makes Common
// put into its pool are counted against that client. The [Connections] keys (the limits on
// connections that have not logged in yet) go to the host before it starts hosting, and each
// accepted login is reported to it.
//
// Also the exports (GetClientInterface, GetChatClientInterface) and the hooks for the log
// function, session name, password, port, client count and per-client statistics.
//
// Retail: RemoteClient.dll.

#include "ClientImpl.h"
#include "RemoteClient/RemoteClient.h"
#include "DALib/Net.h"
#include "Server/Pub.h"
#include "Server/IServerImpl.h"
#include "RPC/Packet.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "../RemoteCommon/PacketRegistry.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "Decomp/MsvcrtCompat.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

// Types and helpers local to this file.
namespace
{
    IServer* s_LocalServer = static_cast<IServer*>(&g_Server);
    IChatServer* s_LocalChatServer = static_cast<IChatServer*>(&g_Server);
    // The heap buffer PushToClient encodes a packet into when it does not fit the stack buffer.
    int s_MaxServerPacketSize = 0x19000;

    const DecompExtended::Key PACKET_KEYS[] = {
        DecompExtended::Int("Network", "max_server_packet_size", &s_MaxServerPacketSize, 102400,
                          DecompExtended::SIDE_SERVER, "bytes",
                          "Largest packet the server sends to a client; a larger one (a character "
                          "with very many cargo or visit entries) is not sent.")
            .Range(10240.0, 16777216.0),
    };

    DecompExtended::Registration s_PacketKeysRegistration(PACKET_KEYS);

    // The limits on connections that have not logged in yet and the session's signing, handed
    // to the host before it starts hosting (CDPServer::SetConnectionSettings).
    int s_LoginSeconds = 15;
    int s_MaxPendingPerAddress = 3;
    int s_MaxConnectionsPerAddress = 16;
    int s_MaxPending = 16;
    int s_BlockAfterTimeouts = 3;
    int s_BlockSeconds = 60;
    bool s_SignedSession = true;

    const DecompExtended::Key CONNECTION_KEYS[] = {
        DecompExtended::Int("Connections", "login_seconds", &s_LoginSeconds, 15, DecompExtended::SIDE_SERVER, "s",
                          "Time a new connection has to log in, counted from the server's answer to its "
                          "connect; a connection that has not logged in by then is closed. A stock "
                          "client logs in right after that answer, once its server list page has "
                          "closed. 0: no limit. A server reachable only on a LAN keeps 15 and sets the "
                          "other limits of this section to 0.")
            .Range(0.0, 600.0),
        DecompExtended::Int("Connections", "max_pending_per_address", &s_MaxPendingPerAddress, 3,
                          DecompExtended::SIDE_SERVER, "connections",
                          "Connections of one IP address that have not logged in yet; a further "
                          "connect from the address is refused. An IPv6 address counts by its /64 "
                          "prefix. 0: no limit. Suggested: 8 for a LAN party behind one public "
                          "address, 0 for a server reachable only on a LAN.")
            .Range(0.0, 128.0),
        DecompExtended::Int("Connections", "max_connections_per_address", &s_MaxConnectionsPerAddress, 16,
                          DecompExtended::SIDE_SERVER, "connections",
                          "Connections of one IP address, logged in or not; a further connect from the "
                          "address is refused. 0: no limit. Suggested: the number of players plus 4 for "
                          "a LAN party behind one public address, 0 for a server reachable only on a "
                          "LAN.")
            .Range(0.0, 128.0),
        DecompExtended::Int("Connections", "max_pending", &s_MaxPending, 16, DecompExtended::SIDE_SERVER,
                          "connections",
                          "Connections of all addresses that have not logged in yet. A connect at the "
                          "limit is accepted, and the oldest such connection of the address with the "
                          "most of them is closed. 0: no limit. Suggested: 0 for a server reachable "
                          "only on a LAN.")
            .Range(0.0, 128.0),
        DecompExtended::Int("Connections", "block_after_timeouts", &s_BlockAfterTimeouts, 3,
                          DecompExtended::SIDE_SERVER, "connections",
                          "Connections of one IP address closed by login_seconds within 60 s that block "
                          "the address for block_seconds. 0: no block. Suggested: 0 for a LAN party "
                          "behind one public address and for a server reachable only on a LAN.")
            .Range(0.0, 100.0),
        DecompExtended::Int("Connections", "block_seconds", &s_BlockSeconds, 60, DecompExtended::SIDE_SERVER, "s",
                          "Time the connects of a blocked address are refused. Blocks are kept in "
                          "memory only and end with the server.")
            .Range(10.0, 86400.0),
        DecompExtended::Bool("Connections", "signed_session", &s_SignedSession, true, DecompExtended::SIDE_SERVER,
                           "The session is DirectPlay's fast-signed session: a connect from a forged "
                           "source address gets no connection, so the per-address limits hold. The "
                           "game packets are unchanged. Clients need DirectPlay of DirectX 9 or later, "
                           "which every current Windows has. Whether clients that run on Wine's "
                           "DirectPlay connect to a signed session is not known; off for clients that "
                           "cannot connect."),
    };

    DecompExtended::Registration s_ConnectionKeysRegistration(CONNECTION_KEYS);

    // The [Connections] keys as the host takes them.
    CConnectionSettings MakeConnectionSettings()
    {
        CConnectionSettings settings;
        settings.m_LoginSeconds = s_LoginSeconds;
        settings.m_MaxPendingPerAddress = s_MaxPendingPerAddress;
        settings.m_MaxConnectionsPerAddress = s_MaxConnectionsPerAddress;
        settings.m_MaxPending = s_MaxPending;
        settings.m_BlockAfterTimeouts = s_BlockAfterTimeouts;
        settings.m_BlockSeconds = s_BlockSeconds;
        settings.m_SignedSession = s_SignedSession;
        return settings;
    }

    // The 0x200-byte log buffer starts at byte 1; byte 0 stays zero, so the test for a trailing
    // newline reads a zero byte for an empty message.
    char s_ServerLogStorage[0x201] = {};

    int __cdecl DefaultServerLog(ErrorCode code, const char* format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        char* buffer = s_ServerLogStorage + 1;
        _vsnprintf(buffer, 0x200, format, arguments);
        va_end(arguments);
        size_t length = strlen(buffer);
        if (s_ServerLogStorage[length] != '\n' && length < 0x1ff)
        {
            buffer[length] = '\n';
            buffer[length + 1] = 0;
        }
        OutputDebugStringA(buffer);
        return 0;
    }

    RemoteClientLogFunction s_ServerLog = &DefaultServerLog;

    // Not in the original: while one client's message is decoded and handled, the strings it
    // makes Common put into its pool are counted against that client (StringCacheSetSource), for
    // the line Common logs when the pool is first found full; afterwards the source is 0 again.
    struct StringCacheSourceScope
    {
        explicit StringCacheSourceScope(unsigned int clientID) { StringCacheSetSource(clientID); }
        ~StringCacheSourceScope() { StringCacheSetSource(0); }
    };

    class CRemoteClientProxy : public CDPClientProxy
    {
    public:
        ~CRemoteClientProxy() override;
        void OnReceive(unsigned char* data, unsigned long size) override;
        void OnConnect(long result) override;
        void OnDisconnect() override;

        // Disconnects the client and drops what it still sends: retail answers bad input with
        // Disconnect() alone and goes on decoding and dispatching the messages DirectPlay has
        // already queued for the client.
        void Refuse()
        {
            m_Refused = true;
            Disconnect();
        }

        void MarkLoginAccepted() { m_LoginAccepted = true; }
        bool IsRefused() const { return m_Refused; }
        bool IsDisconnectReported() const { return m_DisconnectReported; }
        void MarkDisconnectReported() { m_DisconnectReported = true; }

    private:
        unsigned int m_ClientID = 0;
        // Set by RemoteClientMarkLoginAccepted once Server.dll accepts this connection's login.
        bool m_LoginAccepted = false;
        // Set when this module disconnects the client.
        bool m_Refused = false;
        // Set once the client count has been lowered and Server.dll has been told that this
        // client is gone.
        bool m_DisconnectReported = false;
    };

    // The client packet types no client sends (no sender in remoteserver.dll or freelancer.exe):
    // GFREQUESTSHIPINFO, the six debug packets, and TRADERESPONSE (freelancer.exe never calls
    // IServer::TradeResponse). Retail decodes them like any other type.
    bool RemoteClientIsUnsentClientType(unsigned int opcode)
    {
        switch (opcode)
        {
        case FLPacketOpcode(FLPACKET_CLIENT_GFREQUESTSHIPINFO):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGDESTROYOBJECT):
        case FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP):
            return true;
        default:
            return false;
        }
    }

    class CRemoteClientHost : public CDPServer
    {
    public:
        CDPClientProxy* CreateClientProxy() override;
    };
} // namespace

double CClientImpl::GetLinkSaturation(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetLinkSaturation() : 0.0;
}

unsigned int CClientImpl::GetSendQBytes(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQBytes() : 0;
}

unsigned int CClientImpl::GetSendQSize(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQSize() : 0;
}

// When Server.dll disconnects a client, Disconnect calls DestroyClient; DirectPlay then destroys
// the player and OnDisconnect runs. The original lowers the count and calls DisConnect in both
// passes, and frees the slot in the first, so its second pass acts on whichever client holds
// the id by then. Here each client is counted and reported once, and the slot stays taken until
// the proxy is destroyed (docs/retail_bugs_fixed.md, GA-202).
// Retail: 0x06b39a00
void CClientImpl::DisconnectClient(unsigned int clientID)
{
    CRemoteClientProxy* proxy = static_cast<CRemoteClientProxy*>(FindProxy(clientID));
    if (proxy != nullptr)
    {
        if (proxy->IsDisconnectReported())
            return;
        proxy->MarkDisconnectReported();
    }
    --m_NumClients;
    if (proxy != nullptr && !proxy->IsRefused())
        proxy->Refuse();
    RemoteClientGetServer()->DisConnect(clientID, FLConnection::NONE);
}

int CClientImpl::Update()
{
    // The host is missing when Startup could not allocate it.
    if (m_Host == nullptr)
        return 1;
    m_Host->DispatchMsgs();
    return 1;
}

bool CClientImpl::Startup(unsigned int maxPlayers, unsigned int port)
{
    m_NumClients = 0;
    // The factory comes before the host: Server.dll's OnConnect already sends through it, so
    // without it (memory exhausted) nothing is hosted. The host and the factory do not use
    // each other, and connects reach the factory only through Update.
    m_PacketFactory = RPCGetRemotePacketFactory();
    if (m_PacketFactory == nullptr)
    {
        s_ServerLog(ErrorCode{0x100004}, "CStartup: Could not initialize server sockets.");
        return false;
    }
    m_Host = CreateRemoteClientHost();
    // The host can be missing when memory is exhausted; the start-up then fails without
    // hosting.
    if (m_Host == nullptr)
    {
        s_ServerLog(ErrorCode{0x100004}, "CStartup: Could not initialize server sockets.");
        return false;
    }
    m_Host->SetConnectionSettings(MakeConnectionSettings());
    m_Host->BeginHosting(port);
    m_Host->SetSessionName(L"Freelancer Default Session Name");
    m_Host->SetPassword(L"");
    m_Host->SetMaxPlayers((int)maxPlayers);

    const char* failureMessage;
    if (RPCRegisterCommonPackets(m_PacketFactory) != 0)
        failureMessage = "CStartup: failed to register common packets";
    else if (RPCRegisterServerPackets(m_PacketFactory) != 0)
        failureMessage = "CStartup: failed to register server packets";
    else if (RPCRegisterClientPackets(m_PacketFactory) != 0)
        failureMessage = "CStartup: failed to register client packets";
    else
    {
        m_Started = true;
        return true;
    }

    s_ServerLog(ErrorCode{0x100004}, failureMessage);
    s_ServerLog(ErrorCode{0x100004}, "CStartup: Could not initialize server sockets.");
    return false;
}

void CClientImpl::Shutdown()
{
    s_ServerLog(ErrorCode{0x100004}, "CShutdown: shutdown remoteclient transmit layer");
    m_Started = false;
    if (m_PacketFactory != nullptr)
    {
        m_PacketFactory->Release();
        m_PacketFactory = nullptr;
    }
    delete m_Host;
    m_Host = nullptr;
}

// Try the stack buffer first, then retry with the configured packet limit before dropping the packet.
void CClientImpl::PushToClient(unsigned int clientID, CDAPacket* packet)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    if (proxy != nullptr)
    {
        if (packet == nullptr)
        {
            proxy->Disconnect();
            return;
        }

        unsigned char stackBuffer[0x2800];
        unsigned char* buffer = stackBuffer;
        unsigned int written = 0;
        if (packet->Encode(&buffer, sizeof(stackBuffer), &written) == 0)
        {
            proxy->Send(stackBuffer, written);
            packet->Release();
            return;
        }

        buffer = static_cast<unsigned char*>(malloc((size_t)s_MaxServerPacketSize));
        if (buffer != nullptr)
        {
            if (packet->Encode(&buffer, (unsigned int)s_MaxServerPacketSize, &written) == 0)
                proxy->Send(buffer, written);
            free(buffer);
        }
    }
    packet->Release();
}

// CLoginMgr::OnAddHost reads the wide description immediately after the final narrow colon.
void SetRemoteClientResponseData(bool allowPvp, bool allowNewPlayers,
    int serverVersion, const wchar_t* description, unsigned int serverID,
    const char* serverSignature)
{
    // Without a host (Startup could not allocate it) there is no response to set.
    if (g_Client.GetHost() == nullptr)
        return;
    char buffer[0x400];
    sprintf(buffer, "%d:%d:%d:%d:%s:", (unsigned int)allowPvp,
        (unsigned int)allowNewPlayers, serverVersion, serverID, serverSignature);
    unsigned int prefixLength = (unsigned int)strlen(buffer);
    wcscpy(reinterpret_cast<wchar_t*>(buffer + prefixLength), description);
    unsigned int descriptionLength = (unsigned int)wcslen(description);
    g_Client.GetHost()->SetEnumResponse(buffer, prefixLength + descriptionLength * 2 + 2);
}

void SetServerLogFunction(RemoteClientLogFunction function)
{
    if (function != nullptr)
        s_ServerLog = function;
}

void ForceClientLogout(unsigned int clientID)
{
    CDPClientProxy* proxy = g_Client.FindProxy(clientID);
    if (proxy != nullptr)
        proxy->Disconnect();
}

void GetRemoteClientPort(std::vector<unsigned long>& ports)
{
    // Without a host (Startup could not allocate it) no port is added.
    if (g_Client.GetHost() == nullptr)
        return;
    g_Client.GetHost()->GetPort(ports);
}

void SetRemoteClientPassword(const wchar_t* password)
{
    if (g_Client.GetHost() != nullptr)
        g_Client.GetHost()->SetPassword(password);
}

void SetRemoteClientSessionName(const wchar_t* name)
{
    if (g_Client.GetHost() != nullptr)
        g_Client.GetHost()->SetSessionName(name);
}

IServer* RemoteClientGetServer()
{
    return s_LocalServer;
}

IChatServer* RemoteClientGetChatServer()
{
    return s_LocalChatServer;
}

// Client IDs start at one. Zero has no proxy.
// Retail: 0x06b39630
CDPClientProxy* CClientImpl::FindProxy(unsigned int clientID) const
{
    return clientID != 0 && clientID <= 128 ? m_ClientProxies[clientID - 1] : nullptr;
}

void RemoteClientMarkLoginAccepted(unsigned int clientID)
{
    CDPClientProxy* const proxy = g_Client.FindProxy(clientID);
    if (proxy == nullptr)
        return;
    static_cast<CRemoteClientProxy*>(proxy)->MarkLoginAccepted();
    // The connection's login time ends.
    g_Client.GetHost()->NoteLoginAccepted(proxy);
}

extern "C" REMOTECLIENT_API IClient* GetClientInterface()
{
    return &g_Client;
}

extern "C" REMOTECLIENT_API IChatClient* GetChatClientInterface()
{
    return static_cast<IChatClient*>(&g_Client);
}

int GetNumClients()
{
    return g_Client.GetNumClients();
}

CDPServer* CreateRemoteClientHost()
{
    return new (std::nothrow) CRemoteClientHost();
}

CDPClientProxy* CRemoteClientHost::CreateClientProxy()
{
    return new (std::nothrow) CRemoteClientProxy();
}

// Retail: 0x06b39270
CRemoteClientProxy::~CRemoteClientProxy()
{
    // The original clears the slot whatever it holds; here only while it is this proxy's.
    if (m_ClientID != 0 && m_ClientID <= 128 && g_Client.GetClientProxy(m_ClientID - 1) == this)
        g_Client.SetClientProxy(m_ClientID - 1, nullptr);
}

// Retail: 0x06b393e0
void CRemoteClientProxy::OnDisconnect()
{
    if (m_DisconnectReported)
        return;
    g_Client.DisconnectClient(m_ClientID);
}

// Send the assigned ID before calling Server.dll, which can send more packets immediately.
// Retail: 0x06b39350
void CRemoteClientProxy::OnConnect(long result)
{
    // With all 128 slots taken the id stays 0: the count still rises, the connect response is
    // dropped (FindProxy(0) is null) and Server.dll is told about client 0, as in the original.
    if (m_ClientID == 0)
    {
        for (unsigned int index = 0; index < 128; ++index)
        {
            if (g_Client.GetClientProxy(index) == nullptr)
            {
                g_Client.SetClientProxy(index, this);
                m_ClientID = index + 1;
                break;
            }
        }
    }
    g_Client.CountClient();
    CConnectResponsePacket* packet = nullptr;
    // The factory is null when its first allocation failed (address space exhausted); then
    // no response is sent.
    CPacketFactory* const factory = g_Client.GetPacketFactory();
    if (factory != nullptr && factory->AllocateAs(FLPACKET_SERVER_CONNECTRESPONSE, &packet) == 0)
    {
        packet->Value = m_ClientID;
        g_Client.PushToClient(m_ClientID, packet);
    }
    RemoteClientGetServer()->OnConnect(m_ClientID);
}

// Retail: 0x06b392a0
void CRemoteClientProxy::OnReceive(unsigned char* data, unsigned long size)
{
    int remaining = (int)size;
    if (data == nullptr || remaining <= 0)
        return;
    if (m_Refused)
        return;

    StringCacheSourceScope const stringSource(m_ClientID);
    unsigned char* cursor = data;
    do
    {
        // The original reads the next header with whatever is left; a single byte left makes
        // the next decode run with a size of -1. Here the client is disconnected, as for a type
        // the registry does not know.
        if (remaining < 2)
        {
            Refuse();
            return;
        }
        unsigned short header;
        memcpy(&header, cursor, sizeof(header));
        unsigned int channel = header >> 8;
        unsigned int opcode = header & 0xff;
        cursor += 2;
        remaining -= 2;

        // The original allocates and decodes every registered type. Here, before the packet is
        // allocated, a client is disconnected that sends a type only a server sends
        // (PACKET_CHANNEL_SERVER), a client type no client sends, or, before its login is
        // accepted, anything but FLPACKET_CLIENT_LOGIN.
        if (channel == PACKET_CHANNEL_SERVER ||
            (channel == PACKET_CHANNEL_CLIENT && RemoteClientIsUnsentClientType(opcode)) ||
            (!m_LoginAccepted && (channel != PACKET_CHANNEL_CLIENT ||
                                 opcode != FLPacketOpcode(FLPACKET_CLIENT_LOGIN))))
        {
            Refuse();
            return;
        }

        CDAPacket* packet = nullptr;
        unsigned int decodedSize = 0;
        // Without a factory (its first allocation failed) the client is refused, as for a
        // packet that cannot be allocated.
        CPacketFactory* const factory = g_Client.GetPacketFactory();
        if (factory != nullptr)
            factory->Allocate(channel, opcode, &packet);
        if (packet == nullptr)
        {
            Refuse();
            return;
        }
        if (packet->Decode(cursor, remaining, &decodedSize) != 0)
        {
            // The original leaves the packet and what its decoder allocated; here it is
            // released.
            packet->Release();
            Refuse();
            return;
        }

        HandleClientPacket(m_ClientID, packet);
        if (m_Refused)
            return;
        remaining -= (int)decodedSize;
        // As in the original, and unlike the decoder loop of RemoteServer.dll, cursor is not
        // advanced past the decoded body.
    } while (remaining > 0);
}

// Write consecutive entries only for proxies that returned statistics.
int GetClientStats(ClientStats* stats, int* count)
{
    int written = 0;
    for (unsigned int index = 0; index < 128; ++index)
    {
        CDPClientProxy* proxy = g_Client.GetClientProxy(index);
        if (proxy == nullptr)
            continue;

        DPN_CONNECTION_INFO info;
        if (!proxy->GetConnectionStats(&info))
            continue;

        stats[written].BytesSentGuaranteed = info.dwBytesSentGuaranteed;
        stats[written].BytesReceivedGuaranteed = info.dwBytesReceivedGuaranteed;
        stats[written].PacketsSentGuaranteed = info.dwPacketsSentGuaranteed;
        stats[written].PacketsReceivedGuaranteed = info.dwPacketsReceivedGuaranteed;
        stats[written].ThroughputBPS = info.dwThroughputBPS;
        ++written;
    }
    *count = written;
    return written;
}
