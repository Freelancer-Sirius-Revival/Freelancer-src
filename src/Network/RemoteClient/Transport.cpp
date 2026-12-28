// The network side of RemoteClient.dll: hosts the DirectPlay session, gives each client an id
// from 1 to 128, decodes what the clients send and encodes what the server sends. Also the
// exports for FLServer.exe and Server.dll.
//
// A client is disconnected when it sends a packet type that only a server sends, a client packet
// that no client sends, or anything but LOGIN before its login is accepted. The [Connections]
// keys limit the connections that have not logged in yet.
//
// Retail: RemoteClient.dll.

#include "ClientImpl.h"
#include "RemoteClient/RemoteClient.h"
#include "DALib/Net.h"
#include "Server/Pub.h"
#include "Server/IServerImpl.h"
#include "Server/PlayerDB.h"
#include "Server/PluginConnections.h"
#include "Decomp/PluginServer.h"
#include "RPC/Packet.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "../RemoteCommon/PacketRegistry.h"
#include "../RemoteCommon/RPCWireStream.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "Decomp/MsvcrtCompat.h"
#include "DACOM/FdumpSeverity.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <memory>
#include <new>

// Constants local to this file.
namespace
{
    // In characters.
    constexpr unsigned int SERVER_LOG_TEXT_SIZE = 0x200;
} // namespace

// Types and helpers local to this file.
namespace
{
    IServer* s_LocalServer = GetServerInterface();
    IChatServer* s_LocalChatServer = static_cast<IChatServer*>(&g_Server);
    // In bytes.
    int s_MaxServerPacketSize = 102400;

    const DecompExtended::Key PACKET_KEYS[] = {
        DecompExtended::Int("Network", "max_server_packet_size", &s_MaxServerPacketSize, 102400,
                          DecompExtended::SIDE_SERVER, "bytes",
                          "Maximum size of an outgoing server packet. The server skips larger packets, "
                          "for example character records with extensive cargo or visit lists.")
            .Range(10240.0, 16777216.0),
    };

    DecompExtended::Registration s_PacketKeysRegistration(PACKET_KEYS);

    // Given to the host before it starts hosting.
    int s_LoginSeconds = 15;
    int s_MaxPendingPerAddress = 3;
    int s_MaxConnectionsPerAddress = 16;
    int s_MaxPending = 16;
    int s_BlockAfterTimeouts = 3;
    int s_BlockSeconds = 60;
    bool s_SignedSession = true;

    // The messages of a client are counted over this time. After a stall of the server the messages
    // of several seconds arrive at once.
    constexpr int COUNT_SECONDS = 10;
    int s_MaxMessagesPerSecond = 1000;

    const DecompExtended::Key CONNECTION_KEYS[] = {
        DecompExtended::Int("Connections", "login_seconds", &s_LoginSeconds, 15, DecompExtended::SIDE_SERVER, "s",
                          "Login deadline after the server answers a connection request; 0 for "
                          "none. The original client logs in once the server list closes. For "
                          "LAN-only games, keep 15 and disable the other limits of this section.")
            .Range(0.0, 600.0),
        DecompExtended::Int("Connections", "max_pending_per_address", &s_MaxPendingPerAddress, 3,
                          DecompExtended::SIDE_SERVER, "connections",
                          "Maximum pending logins per IPv4 address or IPv6 "
                          "/64 prefix. The server rejects additional "
                          "connections. Use 8 for a LAN party sharing one "
                          "public IP. Set to 0 to disable the limit on a LAN.")
            .Range(0.0, 128.0),
        DecompExtended::Int("Connections", "max_connections_per_address", &s_MaxConnectionsPerAddress, 16,
                          DecompExtended::SIDE_SERVER, "connections",
                          "Maximum connections per address, including pending logins; the server "
                          "rejects more. For players who share a public address, use the player "
                          "count plus 4. 0 for no limit on a LAN.")
            .Range(0.0, 128.0),
        DecompExtended::Int("Connections", "max_pending", &s_MaxPending, 16, DecompExtended::SIDE_SERVER,
                          "connections",
                          "Maximum pending logins of all addresses. At the limit a new "
                          "connection closes the oldest pending login of the address that has "
                          "the most. 0 for no limit on a LAN.")
            .Range(0.0, 128.0),
        DecompExtended::Int("Connections", "block_after_timeouts", &s_BlockAfterTimeouts, 3,
                          DecompExtended::SIDE_SERVER, "connections",
                          "Number of login timeouts from one address in 60 seconds that "
                          "triggers a block lasting block_seconds. Use 0 to disable "
                          "blocks for LAN-only games or players sharing a public address.")
            .Range(0.0, 100.0),
        DecompExtended::Int("Connections", "block_seconds", &s_BlockSeconds, 60, DecompExtended::SIDE_SERVER, "s",
                          "How long the server rejects new connections from a "
                          "blocked address. Restarting the server clears all blocks.")
            .Range(10.0, 86400.0),
        DecompExtended::Bool("Connections", "signed_session", &s_SignedSession, true, DecompExtended::SIDE_SERVER,
                           "Use DirectPlay's fast-signed session, so forged source addresses "
                           "cannot connect and the per-address limits hold. Clients need DirectX "
                           "9 or later. Not tested with Wine's DirectPlay; turn off if clients "
                           "cannot connect."),
        DecompExtended::Int("Connections", "max_messages_per_second", &s_MaxMessagesPerSecond, 1000,
                          DecompExtended::SIDE_SERVER, "messages",
                          "A client that sends more, on average over 10 s, is disconnected; 0 for no "
                          "limit. A ship that fires eight of the fastest guns of the original sends "
                          "about 130, one per shot and one per hit. The server's log names the most "
                          "that each client has sent.")
            .Range(0.0, 100000.0),
    };

    DecompExtended::Registration s_ConnectionKeysRegistration(CONNECTION_KEYS);

    ConnectionSettings MakeConnectionSettings()
    {
        ConnectionSettings settings;
        settings.LoginSeconds = s_LoginSeconds;
        settings.MaxPendingPerAddress = s_MaxPendingPerAddress;
        settings.MaxConnectionsPerAddress = s_MaxConnectionsPerAddress;
        settings.MaxPending = s_MaxPending;
        settings.BlockAfterTimeouts = s_BlockAfterTimeouts;
        settings.BlockSeconds = s_BlockSeconds;
        settings.SignedSession = s_SignedSession;
        return settings;
    }

    // Byte 0 stays 0, so that the test for a line break at the end is also safe for an empty
    // text.
    char s_ServerLogStorage[SERVER_LOG_TEXT_SIZE + 1] = {};

    int __cdecl DefaultServerLog(ErrorCode code, const char* format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        char* buffer = s_ServerLogStorage + 1;
        _vsnprintf(buffer, SERVER_LOG_TEXT_SIZE, format, arguments);
        va_end(arguments);
        size_t length = strlen(buffer);
        if (s_ServerLogStorage[length] != '\n' && length < SERVER_LOG_TEXT_SIZE - 1)
        {
            buffer[length] = '\n';
            buffer[length + 1] = 0;
        }
        OutputDebugStringA(buffer);
        return 0;
    }

    RemoteClientLogFunction s_ServerLog = &DefaultServerLog;

    // While this object exists, the strings that Common puts into its pool are counted for the
    // client. Common names the client when it logs that the pool is full.
    struct StringCacheSourceScope
    {
        explicit StringCacheSourceScope(GameClientID clientID) { StringCacheSetSource(clientID); }
        ~StringCacheSourceScope() { StringCacheSetSource(NO_CLIENT_ID); }
    };

    class CRemoteClientProxy : public CDPClientProxy
    {
    public:
        ~CRemoteClientProxy() override;
        void OnReceive(unsigned char const* data, unsigned long size) override;
        void OnConnect(long result) override;
        void OnDisconnect() override;

        // Disconnects the client and ignores everything it still sends, also the messages that
        // DirectPlay has already queued.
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
        // Counts a received message. False when the client has sent too many.
        bool CountMessage();
        // Disconnects the client because of what it has sent and writes the reason to the log.
        void RefuseMessage(std::string const& reason);

        GameClientID m_ClientID = NO_CLIENT_ID;
        // Server.dll has accepted the login.
        bool m_LoginAccepted = false;
        // This module has disconnected the client.
        bool m_Refused = false;
        // Server.dll knows that the client is gone, and the client is no longer counted.
        bool m_DisconnectReported = false;
        // The messages since m_CountStart (GetTickCount), and the most in one count.
        unsigned long m_CountStart = GetTickCount();
        unsigned int m_MessageCount = 0;
        unsigned int m_HighestCount = 0;
    };

    // Only printable ASCII, so that a name cannot forge a line of the log.
    std::string ToLogText(wchar_t const* text)
    {
        std::string out;
        for (; *text != L'\0'; ++text)
            out.append(1, *text >= L' ' && *text <= L'~' ? (char)*text : '?');
        return out;
    }

    // The limit for the lines about packets that disconnect a client, of all clients together. Each
    // client causes one line per connection. The lines over the limit are counted and named in the next
    // line.
    constexpr unsigned int REFUSAL_LINES_PER_SECOND = 20;
    unsigned long s_RefusalSecondStart = 0;
    unsigned int s_RefusalLines = 0;
    unsigned int s_RefusalLinesLeftOut = 0;

    bool TakeRefusalLine()
    {
        unsigned long const now = GetTickCount();
        if (now - s_RefusalSecondStart >= 1000)
        {
            s_RefusalSecondStart = now;
            s_RefusalLines = 0;
        }
        if (s_RefusalLines >= REFUSAL_LINES_PER_SECOND)
        {
            ++s_RefusalLinesLeftOut;
            return false;
        }
        ++s_RefusalLines;
        return true;
    }

    // What the line in the log says about a packet that Decode has refused.
    std::string DecodeErrorText(unsigned int error)
    {
        switch (error)
        {
        case PACKET_DECODE_OVERRUN:
            return "it is too short, or a size or count in it is not allowed";
        case PACKET_DECODE_NAME_TOO_LONG:
            return "a character name in it is too long";
        case PACKET_NO_MEMORY:
            return "no memory for it";
        default:
            return "error " + std::to_string(error);
        }
    }

    // The client packets that no client sends. One of them disconnects the client.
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

double CClientImpl::GetLinkSaturation(GameClientID clientID) const
{
    CDPClientProxy const* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetLinkSaturation() : 0.0;
}

unsigned int CClientImpl::GetSendQBytes(GameClientID clientID) const
{
    CDPClientProxy const* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQBytes() : 0;
}

unsigned int CClientImpl::GetSendQSize(GameClientID clientID) const
{
    CDPClientProxy const* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQSize() : 0;
}

bool CClientImpl::GetConnection(GameClientID clientID, DecompConnectionInfo& info)
{
    CDPClientProxy* const proxy = FindProxy(clientID);
    DPN_CONNECTION_INFO stats = {};
    if (proxy == nullptr || !proxy->GetConnectionStats(&stats))
        return false;
    info.RoundTripMs = stats.dwRoundTripLatencyMS;
    info.ThroughputBytesPerSecond = stats.dwThroughputBPS;
    info.PeakThroughputBytesPerSecond = stats.dwPeakThroughputBPS;
    info.BytesSentGuaranteed = stats.dwBytesSentGuaranteed;
    info.PacketsSentGuaranteed = stats.dwPacketsSentGuaranteed;
    info.BytesSentNonGuaranteed = stats.dwBytesSentNonGuaranteed;
    info.PacketsSentNonGuaranteed = stats.dwPacketsSentNonGuaranteed;
    info.BytesRetried = stats.dwBytesRetried;
    info.PacketsRetried = stats.dwPacketsRetried;
    info.BytesDropped = stats.dwBytesDropped;
    info.PacketsDropped = stats.dwPacketsDropped;
    info.BytesReceivedGuaranteed = stats.dwBytesReceivedGuaranteed;
    info.PacketsReceivedGuaranteed = stats.dwPacketsReceivedGuaranteed;
    info.BytesReceivedNonGuaranteed = stats.dwBytesReceivedNonGuaranteed;
    info.PacketsReceivedNonGuaranteed = stats.dwPacketsReceivedNonGuaranteed;
    info.QueuedMessages = proxy->GetSendQSize();
    info.QueuedBytes = proxy->GetSendQBytes();
    info.LinkSaturation = proxy->GetLinkSaturation();
    proxy->GetAddress(info.Address, DECOMP_CLIENT_ADDRESS_CHARS);
    return true;
}

// Called twice when Server.dll disconnects a client: DirectPlay then destroys the player, and
// OnDisconnect calls it again. Only the first call counts and reports. The slot stays taken until
// the proxy is destroyed, so the second call cannot hit another client with the same id
// (docs/retail_bugs_fixed.md, GA-202).
// Retail: 0x06b39a00
void CClientImpl::DisconnectClient(GameClientID clientID)
{
    CRemoteClientProxy* proxy = static_cast<CRemoteClientProxy*>(FindProxy(clientID));
    if (proxy != nullptr)
    {
        if (proxy->IsDisconnectReported())
            return;
        proxy->MarkDisconnectReported();
    }
    if (clientID != NO_CLIENT_ID && (unsigned int)clientID <= MAX_REMOTE_CLIENTS)
        m_DelayedLogouts[(unsigned int)clientID - 1].Waiting = false;
    --m_NumClients;
    if (proxy != nullptr && !proxy->IsRefused())
        proxy->Refuse();
    RemoteClientGetServer()->DisConnect(clientID, FLConnection::NONE);
}

bool CClientImpl::DelayLogout(GameClientID clientID)
{
    if (clientID == NO_CLIENT_ID || (unsigned int)clientID > MAX_REMOTE_CLIENTS)
        return false;
    unsigned int const delay = ServerPluginsLogoutDelay(clientID);
    if (delay == 0)
        return false;
    m_DelayedLogouts[(unsigned int)clientID - 1] = {true, GetTickCount(), delay};
    return true;
}

void CClientImpl::FinishDelayedLogouts()
{
    unsigned long const now = GetTickCount();
    for (unsigned int index = 0; index < MAX_REMOTE_CLIENTS; ++index)
    {
        DelayedLogout const& logout = m_DelayedLogouts[index];
        if (logout.Waiting && now - logout.Start >= logout.Delay)
            DisconnectClient((GameClientID)(index + 1));
    }
}

int CClientImpl::Update()
{
    // Startup had no memory for the host.
    if (m_Host == nullptr)
        return 1;
    m_Host->DispatchMsgs();
    FinishDelayedLogouts();
    return 1;
}

bool CClientImpl::Startup(unsigned int maxPlayers, unsigned int port)
{
    m_NumClients = 0;
    // Before the host: Server.dll already sends packets from its OnConnect.
    m_PacketFactory = RPCGetRemotePacketFactory();
    if (m_PacketFactory == nullptr)
    {
        s_ServerLog(ErrorCode{FDUMP_TRACE1}, "CStartup: Could not initialize server sockets.");
        return false;
    }
    m_Host = CreateRemoteClientHost();
    if (m_Host == nullptr)
    {
        s_ServerLog(ErrorCode{FDUMP_TRACE1}, "CStartup: Could not initialize server sockets.");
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
        return true;

    s_ServerLog(ErrorCode{FDUMP_TRACE1}, failureMessage);
    s_ServerLog(ErrorCode{FDUMP_TRACE1}, "CStartup: Could not initialize server sockets.");
    return false;
}

void CClientImpl::Shutdown()
{
    s_ServerLog(ErrorCode{FDUMP_TRACE1}, "CShutdown: shutdown remoteclient transmit layer");
    if (m_PacketFactory != nullptr)
    {
        m_PacketFactory->Release();
        m_PacketFactory = nullptr;
    }
    delete m_Host;
    m_Host = nullptr;
}

// A packet that does not fit the stack buffer is encoded again into a buffer of
// s_MaxServerPacketSize bytes. A larger packet is dropped. A null packet disconnects the client.
void CClientImpl::PushToClient(GameClientID clientID, CDAPacket* packet)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    if (packet == nullptr)
    {
        if (proxy != nullptr)
            proxy->Disconnect();
        return;
    }
    if (proxy != nullptr)
    {
        unsigned char stackBuffer[0x2800];
        unsigned char* buffer = stackBuffer;
        unsigned int written = 0;
        if (packet->Encode(&buffer, sizeof(stackBuffer), &written) == 0)
        {
            proxy->Send(stackBuffer, written);
            packet->Release();
            return;
        }

        const std::unique_ptr<unsigned char[]> largeBuffer(
            new (std::nothrow) unsigned char[(size_t)s_MaxServerPacketSize]);
        buffer = largeBuffer.get();
        if (buffer != nullptr)
        {
            if (packet->Encode(&buffer, (unsigned int)s_MaxServerPacketSize, &written) == 0)
                proxy->Send(largeBuffer.get(), written);
        }
    }
    packet->Release();
}

// The answer to a server search: a narrow text and, directly behind its last colon, the wide
// description (CLoginMgr::OnAddHost).
void SetRemoteClientResponseData(bool allowPvp, bool allowNewPlayers,
    int serverVersion, const wchar_t* description, unsigned int serverID,
    const char* serverSignature)
{
    // Startup had no memory for the host.
    if (g_Client.GetHost() == nullptr)
        return;
    std::string response = std::string(allowPvp ? "1" : "0") + (allowNewPlayers ? ":1:" : ":0:") +
        std::to_string(serverVersion) + ":" + std::to_string((int)serverID) + ":" + serverSignature + ":";
    response.append(reinterpret_cast<const char*>(description), (std::wcslen(description) + 1) * sizeof(wchar_t));
    g_Client.GetHost()->SetEnumResponse(response.data(), (unsigned long)response.size());
}

void SetServerLogFunction(RemoteClientLogFunction function)
{
    if (function != nullptr)
        s_ServerLog = function;
}

void ForceClientLogout(GameClientID clientID)
{
    CDPClientProxy* proxy = g_Client.FindProxy(clientID);
    if (proxy != nullptr)
        proxy->Disconnect();
}

void GetRemoteClientPort(std::vector<unsigned long>& ports)
{
    // Startup had no memory for the host.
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

// Client ids start at 1.
// Retail: 0x06b39630
CDPClientProxy* CClientImpl::FindProxy(GameClientID clientID) const
{
    return clientID != NO_CLIENT_ID && (unsigned int)clientID <= MAX_REMOTE_CLIENTS ? m_ClientProxies[(unsigned int)clientID - 1] : nullptr;
}

void RemoteClientMarkLoginAccepted(GameClientID clientID)
{
    CDPClientProxy* const proxy = g_Client.FindProxy(clientID);
    if (proxy == nullptr)
        return;
    static_cast<CRemoteClientProxy*>(proxy)->MarkLoginAccepted();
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
    s_ServerLog(ErrorCode{FDUMP_TRACE1}, "Client %u has left; it sent at most %u messages in %d seconds",
                (unsigned int)m_ClientID, m_HighestCount, COUNT_SECONDS);
    // Another proxy can have the slot.
    unsigned int const index = (unsigned int)m_ClientID - 1;
    if (m_ClientID != NO_CLIENT_ID && index < MAX_REMOTE_CLIENTS && g_Client.GetClientProxy(index) == this)
        g_Client.SetClientProxy(index, nullptr);
}

// Retail: 0x06b393e0
void CRemoteClientProxy::OnDisconnect()
{
    if (m_DisconnectReported)
        return;
    if (m_LoginAccepted && g_Client.DelayLogout(m_ClientID))
    {
        m_DisconnectReported = true;
        return;
    }
    g_Client.DisconnectClient(m_ClientID);
}

// The client gets its id before Server.dll is told, because Server.dll sends packets at once.
// Retail: 0x06b39350
void CRemoteClientProxy::OnConnect(long result)
{
    // Without a free slot the id stays 0: the client gets no answer, but it is counted and
    // Server.dll is told about client 0.
    if (m_ClientID == NO_CLIENT_ID)
    {
        for (unsigned int index = 0; index < MAX_REMOTE_CLIENTS; ++index)
        {
            if (g_Client.GetClientProxy(index) == nullptr && !g_Client.IsLogoutDelayed(index))
            {
                g_Client.SetClientProxy(index, this);
                m_ClientID = (GameClientID)(index + 1);
                break;
            }
        }
    }
    g_Client.CountClient();
    CConnectResponsePacket* packet = new CConnectResponsePacket;
    packet->Value = (unsigned int)m_ClientID;
    g_Client.PushToClient(m_ClientID, packet);
    RemoteClientGetServer()->OnConnect(m_ClientID);
}

bool CRemoteClientProxy::CountMessage()
{
    unsigned long const now = GetTickCount();
    if (now - m_CountStart >= COUNT_SECONDS * 1000)
    {
        m_CountStart = now;
        m_MessageCount = 0;
    }
    ++m_MessageCount;
    if (m_MessageCount > m_HighestCount)
        m_HighestCount = m_MessageCount;
    return s_MaxMessagesPerSecond == 0 ||
           m_MessageCount <= (unsigned int)s_MaxMessagesPerSecond * COUNT_SECONDS;
}

void CRemoteClientProxy::RefuseMessage(std::string const& reason)
{
    if (TakeRefusalLine())
    {
        wchar_t const* const character = g_Players.GetActiveCharacterName(m_ClientID);
        wchar_t address[DECOMP_CLIENT_ADDRESS_CHARS] = {};
        GetAddress(address, DECOMP_CLIENT_ADDRESS_CHARS);
        std::string line = "Client " + std::to_string((unsigned int)m_ClientID) + " (" +
                           (character != nullptr ? ToLogText(character) : "no character") + ", " +
                           ToLogText(address) + ") is disconnected: " + reason;
        if (s_RefusalLinesLeftOut != 0)
            line += " (" + std::to_string(s_RefusalLinesLeftOut) + " more clients before, not logged)";
        s_RefusalLinesLeftOut = 0;
        s_ServerLog(ErrorCode{FDUMP_WARNING}, "%s", line.c_str());
    }
    Refuse();
}

// Retail: 0x06b392a0
void CRemoteClientProxy::OnReceive(unsigned char const* data, unsigned long size)
{
    int remaining = (int)size;
    if (data == nullptr || remaining <= 0)
        return;
    if (m_Refused)
        return;
    if (!CountMessage())
    {
        s_ServerLog(ErrorCode{FDUMP_WARNING},
                    "Client %u is disconnected: more than %d messages per second for %d seconds "
                    "([Connections] max_messages_per_second)",
                    (unsigned int)m_ClientID, s_MaxMessagesPerSecond, COUNT_SECONDS);
        Refuse();
        return;
    }

    StringCacheSourceScope const stringSource(m_ClientID);
    unsigned char const* cursor = data;
    do
    {
        // One byte is left: disconnect the client.
        unsigned short header;
        if (remaining < (int)sizeof(header))
        {
            RefuseMessage("a single byte after the last packet of a message");
            return;
        }
        memcpy(&header, cursor, sizeof(header));
        unsigned int channel = header >> RPC_HEADER_CHANNEL_SHIFT;
        unsigned int opcode = header & RPC_HEADER_RECEIVED_OPCODE_MASK;
        cursor += sizeof(header);
        remaining -= (int)sizeof(header);

        CPacketFactory* const factory = g_Client.GetPacketFactory();
        char const* const typeName = factory != nullptr ? factory->GetTypeName(channel, opcode) : nullptr;
        if (typeName == nullptr)
        {
            RefuseMessage("unknown packet type, channel " + std::to_string(channel) + ", number " +
                          std::to_string(opcode));
            return;
        }
        // Tested before the packet is allocated.
        if (channel == PACKET_CHANNEL_SERVER ||
            (channel == PACKET_CHANNEL_CLIENT && RemoteClientIsUnsentClientType(opcode)))
        {
            RefuseMessage(std::string("no client sends ") + typeName);
            return;
        }
        if (!m_LoginAccepted && (channel != PACKET_CHANNEL_CLIENT ||
                                 opcode != FLPacketOpcode(FLPACKET_CLIENT_LOGIN)))
        {
            RefuseMessage(std::string(typeName) + " before the login");
            return;
        }

        CDAPacket* packet = nullptr;
        unsigned int decodedSize = 0;
        factory->Allocate(channel, opcode, &packet);
        unsigned int const error = packet->Decode(cursor, remaining, &decodedSize);
        if (error != 0)
        {
            packet->Release();
            RefuseMessage(std::string(typeName) + " cannot be read: " + DecodeErrorText(error));
            return;
        }

        HandleClientPacket(m_ClientID, packet);
        if (m_Refused)
            return;
        remaining -= (int)decodedSize;
        // cursor is not moved behind the packet that was read, so only the first packet of a
        // message is read correctly.
    } while (remaining > 0);
}

// Clients without statistics are left out.
int GetClientStats(ClientStats* stats, int* count)
{
    int written = 0;
    for (unsigned int index = 0; index < MAX_REMOTE_CLIENTS; ++index)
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
