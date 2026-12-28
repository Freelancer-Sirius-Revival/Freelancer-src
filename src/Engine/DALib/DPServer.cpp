// CDPServer (Net.h), the DirectPlay 8 server of the game server: hosts a session on a port,
// accepts players, sends to them and reports connection statistics.
//
// DirectPlay calls HandleDPServerMsg on its own threads, which queues the messages; DispatchMsgs
// handles them on the server's thread. Each client has a CDPClientProxy.
//
// Added by the decomp: the limits on connections that have not logged in yet
// (ConnectionSettings, ConnectionTable).
//
// Retail: DALib.dll, class CDPServer.

#include "DALib/Net.h"
#include "DACOM/DACOM.h"
#include "ConnectionTable.h"
#include "Decomp/TextBuffer.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <list>
#include <string>
#include <vector>

CDPServer* CDPServer::s_Server = nullptr;
unsigned long CDPServer::s_LastMsgReceivedTime = timeGetTime();

// Types and helpers local to this file.
namespace
{
    // Every proxy that exists.
    std::list<CDPClientProxy*> s_ClientProxies;
    CRITICAL_SECTION s_ClientProxiesCs;
    struct ClientProxyRegistryInit
    {
        ClientProxyRegistryInit() { InitializeCriticalSection(&s_ClientProxiesCs); }
        ~ClientProxyRegistryInit() { DeleteCriticalSection(&s_ClientProxiesCs); }
    } s_ClientProxyRegistryInit;

    // The remote IP address without the port, or an empty text.
    std::string RemoteAddressText(IDirectPlay8Address* address)
    {
        wchar_t buffer[64] = {};
        DWORD size = sizeof(buffer) - sizeof(wchar_t);
        DWORD type = 0;
        if (address == nullptr || FAILED(address->GetComponentByName(L"hostname", buffer, &size, &type)) ||
            type != DPNA_DATATYPE_STRING)
            return std::string();

        std::string text;
        for (const wchar_t* cursor = buffer; *cursor != L'\0'; ++cursor)
        {
            const wchar_t character = *cursor;
            const bool allowed = (character >= L'0' && character <= L'9') || (character >= L'a' && character <= L'f') ||
                                 (character >= L'A' && character <= L'F') || character == L'.' || character == L':' ||
                                 character == L'%';
            if (!allowed)
                return std::string();
            text += (char)character;
        }
        return text;
    }

    // The address the limits count a connect under and the log names, or "(unknown)" when
    // DirectPlay gives none that reads as one.
    std::string ConnectAddress(IDirectPlay8Address* address)
    {
        std::string const text = RemoteAddressText(address);
        return text.empty() ? "(unknown)" : ConnectionAddressKey(text);
    }

    const char* RefusalName(ConnectionTable::Verdict verdict)
    {
        switch (verdict)
        {
        case ConnectionTable::REFUSE_BLOCKED:
            return "blocked";
        case ConnectionTable::REFUSE_PENDING_PER_ADDRESS:
            return "max_pending_per_address";
        case ConnectionTable::REFUSE_CONNECTIONS_PER_ADDRESS:
            return "max_connections_per_address";
        default:
            return "accepted";
        }
    }

    // The limits on connections that have not logged in yet, and their log lines. DirectPlay calls
    // Admit on its own threads. The clock is read inside the lock, so the table sees the times in
    // order. The log lines wait until DispatchMsgs writes them outside the lock.
    class ConnectionGate
    {
    public:
        ConnectionGate() { InitializeCriticalSection(&m_Lock); }
        ~ConnectionGate() { DeleteCriticalSection(&m_Lock); }

        void SetSettings(const ConnectionSettings& settings)
        {
            EnterCriticalSection(&m_Lock);
            m_Settings = settings;
            m_Table.SetSettings(settings);
            char line[0x200];
            _snprintf_s(line, _TRUNCATE,
                        "Connections: login_seconds %d, max_pending_per_address %d, max_connections_per_address %d, "
                        "max_pending %d, block_after_timeouts %d, block_seconds %d, signed_session %s",
                        settings.LoginSeconds, settings.MaxPendingPerAddress, settings.MaxConnectionsPerAddress,
                        settings.MaxPending, settings.BlockAfterTimeouts, settings.BlockSeconds,
                        settings.SignedSession ? "true" : "false");
            m_Lines.push_back(line);
            LeaveCriticalSection(&m_Lock);
        }

        void Clear()
        {
            EnterCriticalSection(&m_Lock);
            m_Table.Clear();
            m_Budget.Clear();
            m_Lines.clear();
            LeaveCriticalSection(&m_Lock);
        }

        bool Admit(CDPClientProxy* proxy, const std::string& address)
        {
            EnterCriticalSection(&m_Lock);
            const unsigned long now = timeGetTime();
            const ConnectionTable::Verdict verdict = m_Table.Connect(proxy, address, now);
            if (verdict != ConnectionTable::ACCEPT)
                AddLine(now, "connect from %s refused: %s", address.c_str(), RefusalName(verdict));
            LeaveCriticalSection(&m_Lock);
            return verdict == ConnectionTable::ACCEPT;
        }

        void Created(CDPClientProxy* proxy)
        {
            EnterCriticalSection(&m_Lock);
            m_Table.Created(proxy, timeGetTime());
            LeaveCriticalSection(&m_Lock);
        }

        void LoggedIn(CDPClientProxy* proxy)
        {
            EnterCriticalSection(&m_Lock);
            m_Table.LoggedIn(proxy);
            LeaveCriticalSection(&m_Lock);
        }

        void Closed(CDPClientProxy* proxy)
        {
            EnterCriticalSection(&m_Lock);
            m_Table.Closed(proxy);
            LeaveCriticalSection(&m_Lock);
        }

        // Returns the connections to close and the log lines; both are handled after the lock is
        // released.
        void Tick(std::vector<CDPClientProxy*>& closes, std::vector<std::string>& lines)
        {
            EnterCriticalSection(&m_Lock);
            const unsigned long now = timeGetTime();
            m_Table.Tick(now);
            std::vector<ConnectionTable::Event> events;
            m_Table.TakeEvents(events);
            for (const ConnectionTable::Event& event : events)
            {
                const char* const address = event.Address.c_str();
                switch (event.Kind)
                {
                case ConnectionTable::EVENT_CLOSE_LOGIN_TIME:
                    closes.push_back(static_cast<CDPClientProxy*>(event.Connection));
                    AddLine(now, "connection from %s closed: no login within %d s", address, m_Settings.LoginSeconds);
                    break;
                case ConnectionTable::EVENT_CLOSE_PENDING_LIMIT:
                    closes.push_back(static_cast<CDPClientProxy*>(event.Connection));
                    AddLine(now, "connection from %s closed: pending limit, oldest of the address with the most", address);
                    break;
                case ConnectionTable::EVENT_BLOCKED:
                    AddLine(now, "address %s blocked for %d s after %d connections without login", address,
                            m_Settings.BlockSeconds, event.Count);
                    break;
                case ConnectionTable::EVENT_UNBLOCKED:
                    AddLine(now, "address %s unblocked", address);
                    break;
                }
            }

            const unsigned long refused = m_Budget.TakeRefused(now);
            if (refused != 0)
            {
                char line[0x80];
                _snprintf_s(line, _TRUNCATE, "Connections: %lu more lines over the log budget of %u a second", refused,
                            LogBudget::LINES_PER_SECOND);
                m_Lines.push_back(line);
            }
            lines.insert(lines.end(), m_Lines.begin(), m_Lines.end());
            m_Lines.clear();
            LeaveCriticalSection(&m_Lock);
        }

    private:
        // The caller holds the lock.
        void AddLine(unsigned long now, const char* format, ...)
        {
            if (!m_Budget.Take(now))
                return;
            char line[0x200] = "Connections: ";
            const size_t prefix = strlen(line);
            va_list arguments;
            va_start(arguments, format);
            _vsnprintf_s(line + prefix, sizeof(line) - prefix, _TRUNCATE, format, arguments);
            va_end(arguments);
            m_Lines.push_back(line);
        }

        CRITICAL_SECTION m_Lock;
        ConnectionSettings m_Settings;
        ConnectionTable m_Table;
        LogBudget m_Budget;
        std::vector<std::string> m_Lines;
    } s_ConnectionGate;
} // namespace

// Retail: 0x065c4bf0
CDPServer::CDPServer()
{
    s_Server = this;

    const HRESULT hr = CoCreateInstance(CLSID_DirectPlay8Server, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_IDirectPlay8Server, (void**)(&m_Server));
    if (FAILED(hr))
    {
        (*g_CriticalWarningFn)(CRITICAL_WARNING_DIRECTPLAY_INIT_FAILED, nullptr);
        return;
    }

    m_Server->Initialize(this, &HandleDPServerMsg, 0);

    m_AppDesc.dwSize = sizeof(m_AppDesc);
    m_AppDesc.dwFlags = DPNSESSION_CLIENT_SERVER;
    m_AppDesc.dwMaxPlayers = 0x10;
    m_AppDesc.pwszSessionName = m_SessionName;
    CopyToBuffer(m_SessionName, L"DPServer Generic");
    m_Server->SetApplicationDesc(&m_AppDesc, 0);
    m_Server->SetApplicationDesc(&m_AppDesc, 0);

    m_AppDesc.guidApplication = {0xA690F026, 0x26F0, 0x4E57,
                                {0xAC, 0xA0, 0xEC, 0xF8, 0x68, 0xE4, 0x8D, 0x21}};

    // Milliseconds: 1 second for a connection attempt, five retries, keep-alive after 1 second.
    DPN_CAPS caps{};
    caps.dwSize = sizeof(caps);
    caps.dwConnectTimeout = 1000;
    caps.dwConnectRetries = 5;
    caps.dwKeepAliveTimeout = 1000;
    m_Server->SetCaps(&caps, 0);
}

// Retail: 0x065c4d70
CDPServer::~CDPServer()
{
    m_Hosting = false;
    m_IncomingMsgs.SetEmptyEvent();
    ReleaseHostAddresses();

    if (m_Server != nullptr)
    {
        m_Server->Close(0);
        m_Server->Release();
    }
    s_ConnectionGate.Clear();
    s_Server = nullptr;
}

// Retail: 0x065c4e30
void CDPServer::UpdateDescription()
{
    if (m_Server != nullptr)
        m_Server->SetApplicationDesc(&m_AppDesc, 0);
}

// Retail: 0x065c4e50
void CDPServer::SetGUID(GUID const& guid)
{
    m_AppDesc.guidApplication = guid;
}

// The name is cut after 259 characters.
// Retail: 0x065c4e70
void CDPServer::SetSessionName(const wchar_t* name)
{
    CopyToBuffer(m_SessionName, name);
    UpdateDescription();
}

// The server's own player takes one place.
// Retail: 0x065c4ea0
void CDPServer::SetMaxPlayers(int maxPlayers)
{
    m_AppDesc.dwMaxPlayers = maxPlayers + 1;
    UpdateDescription();
}

// newPassword: empty for none; cut after 259 characters.
// Retail: 0x065c4ec0
void CDPServer::SetPassword(const wchar_t* newPassword)
{
    if (newPassword[0] == L'\0')
    {
        m_AppDesc.pwszPassword = nullptr;
        m_AppDesc.dwFlags &= ~DPNSESSION_REQUIREPASSWORD;
    }
    else
    {
        CopyToBuffer(m_Password, newPassword);
        m_AppDesc.pwszPassword = m_Password;
        m_AppDesc.dwFlags |= DPNSESSION_REQUIREPASSWORD;
    }
    UpdateDescription();
}

void CDPServer::SetConnectionSettings(const ConnectionSettings& settings)
{
    s_ConnectionGate.SetSettings(settings);
    if (settings.SignedSession)
        m_AppDesc.dwFlags |= DPNSESSION_FAST_SIGNED;
    else
        m_AppDesc.dwFlags &= ~DPNSESSION_FAST_SIGNED;
}

void CDPServer::NoteLoginAccepted(CDPClientProxy* proxy)
{
    s_ConnectionGate.LoggedIn(proxy);
}

// Retail: 0x065c4f20
void CDPServer::GetHostAddresses()
{
    if (m_Server == nullptr || m_NumHostAddresses != 0)
        return;

    m_NumHostAddresses = sizeof(m_HostAddresses) / sizeof(m_HostAddresses[0]);
    if (FAILED(m_Server->GetLocalHostAddresses(m_HostAddresses, &m_NumHostAddresses, 0)))
    {
        m_NumHostAddresses = 0;
        return;
    }

    for (DWORD i = 0; i < m_NumHostAddresses; ++i)
    {
        char url[0x400];
        DWORD urlLen = sizeof(url);
        if (FAILED(m_HostAddresses[i]->GetURLA(url, &urlLen)))
            continue;

        OutputDebugStringA("\n");
        OutputDebugStringA("HOSTING URL: ");
        OutputDebugStringA(url);
        OutputDebugStringA("\n\n");
    }
}

// Retail: 0x065c4fd0
void CDPServer::ReleaseHostAddresses()
{
    for (DWORD i = 0; i < m_NumHostAddresses; ++i)
    {
        if (m_HostAddresses[i] != nullptr)
        {
            m_HostAddresses[i]->Release();
            m_HostAddresses[i] = nullptr;
        }
    }
    m_NumHostAddresses = 0;
}

// Retail: 0x065c5020
CDPClientProxy* CDPServer::CreateClientProxy()
{
    return new CDPClientProxy();
}

// port 0 lets DirectPlay choose one.
// Retail: 0x065c5080
bool CDPServer::BeginHosting(unsigned int port)
{
    if (m_Server == nullptr)
        return false;
    if (m_Hosting)
        return true;

    IDirectPlay8Address* deviceAddr = nullptr;
    CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                      (void**)(&deviceAddr));
    if (deviceAddr == nullptr)
        return false;
    deviceAddr->SetSP(&CLSID_DP8SP_TCPIP);
    if (port != 0)
        deviceAddr->AddComponent(L"port", &port, sizeof(port), DPNA_DATATYPE_DWORD);

    IDirectPlay8Address* devices[1] = {deviceAddr};
    const HRESULT hr = m_Server->Host(&m_AppDesc, devices, 1, nullptr, nullptr, nullptr, 0);
    deviceAddr->Release();
    if (FAILED(hr))
        return false;

    m_Hosting = true;
    GetHostAddresses();
    return true;
}

// m_Hosting stays set, so BeginHosting does not start a new session.
// Retail: 0x065c5140
void CDPServer::StopHosting()
{
    if (m_Server != nullptr)
        m_Server->Close(0);
}

// Retail: 0x065c5150
void CDPServer::GetPort(std::vector<unsigned long>& ports)
{
    for (DWORD i = 0; i < m_NumHostAddresses; ++i)
    {
        unsigned long port = 0;
        DWORD size = sizeof(port);
        DWORD type = DPNA_DATATYPE_DWORD;
        m_HostAddresses[i]->GetComponentByName(L"port", &port, &size, &type);
        ports.push_back(port);
    }
}

// Retail: 0x065c5360
bool CDPServer::SendTo(CDPClientProxy* proxy, void* data, unsigned long size)
{
    if (m_Server == nullptr || proxy == nullptr)
        return false;
    DPN_BUFFER_DESC bufferDesc{size, (BYTE*)data};
    DPNHANDLE asyncHandle = 0;
    const HRESULT hr = m_Server->SendTo(proxy->m_PlayerID, &bufferDesc, 1, 0, proxy, &asyncHandle, DPNSEND_GUARANTEED | DPNSEND_COALESCE);
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail: 0x065c53d0
void CDPServer::DisconnectClient(unsigned long playerID)
{
    if (m_Server != nullptr)
        m_Server->DestroyClient(playerID, nullptr, 0, 0);
}

// Retail: 0x065c53f0
bool CDPServer::GetConnectionStats(CDPClientProxy const* proxy, DPN_CONNECTION_INFO* info)
{
    if (m_Server == nullptr || proxy == nullptr || info == nullptr)
        return false;
    info->dwSize = sizeof(DPN_CONNECTION_INFO);
    return m_Server->GetConnectionInfo(proxy->m_PlayerID, info, 0) == S_OK;
}

// The statistics of the server's own player.
// Retail: 0x065c5440
bool CDPServer::GetConnectionStats(DPN_CONNECTION_INFO* info)
{
    if (m_Server == nullptr || info == nullptr)
        return false;
    info->dwSize = sizeof(DPN_CONNECTION_INFO);
    return m_Server->GetConnectionInfo(m_OwnPlayerID, info, 0) == S_OK;
}

// Retail: 0x065c5480
unsigned int CDPServer::GetSendQSize(CDPClientProxy const* proxy) const
{
    if (m_Server == nullptr || proxy == nullptr)
        return 0;
    DWORD numMsgs = 0, numBytes = 0;
    m_Server->GetSendQueueInfo(proxy->m_PlayerID, &numMsgs, &numBytes, DPNGETSENDQUEUEINFO_PRIORITY_NORMAL);
    return numMsgs;
}

// The bytes waiting in DirectPlay for this client; GetSendQSize gives the messages.
// Retail: 0x065c54c0
unsigned int CDPServer::GetSendQBytes(CDPClientProxy const* proxy) const
{
    if (m_Server == nullptr || proxy == nullptr)
        return 0;
    DWORD numMsgs = 0, numBytes = 0;
    m_Server->GetSendQueueInfo(proxy->m_PlayerID, &numMsgs, &numBytes, DPNGETSENDQUEUEINFO_PRIORITY_NORMAL);
    return numBytes;
}

void CDPServer::GetClientAddress(CDPClientProxy const* proxy, wchar_t* address, unsigned int capacity)
{
    IDirectPlay8Address* remote = nullptr;
    if (m_Server == nullptr || proxy == nullptr ||
        FAILED(m_Server->GetClientAddress(proxy->m_PlayerID, &remote, 0)) || remote == nullptr)
        return;
    std::string const text = RemoteAddressText(remote);
    remote->Release();
    if (text.size() >= capacity)
        return;
    std::copy(text.begin(), text.end(), address);
    address[text.size()] = L'\0';
}

std::string CDPServer::GetClientLogAddress(CDPClientProxy const* proxy)
{
    IDirectPlay8Address* remote = nullptr;
    if (m_Server != nullptr && proxy != nullptr)
        m_Server->GetClientAddress(proxy->m_PlayerID, &remote, 0);
    std::string const address = ConnectAddress(remote);
    if (remote != nullptr)
        remote->Release();
    return address;
}

// Retail: 0x065c5500
bool CDPServer::SetEnumResponse(void const* data, unsigned long size)
{
    if (size > sizeof(m_EnumResponseData))
        return false;
    if (data != nullptr)
    {
        memcpy(m_EnumResponseData, data, size);
        m_EnumResponseSize = size;
    }
    else
    {
        m_EnumResponseSize = 0;
    }
    return true;
}

// Retail: 0x065c5560
unsigned long CDPServer::GetLastMsgTimestamp()
{
    return s_LastMsgReceivedTime;
}

// Closes the session of the running server after a crash.
// Retail: 0x065c5570
void CDPServer::CrashCleanup()
{
    if (s_Server != nullptr && s_Server->m_Server != nullptr)
        s_Server->m_Server->Close(0);
}

// Called on DirectPlay's threads.
// Retail: 0x065c4670
long __stdcall CDPServer::HandleDPServerMsg(void* userContext, unsigned long messageID, void* msgData)
{
    CDPServer* self = static_cast<CDPServer*>(userContext);
    long result = 0;

    switch (messageID)
    {
    case DPN_MSGID_CREATE_PLAYER:
    {
        const DPNMSG_CREATE_PLAYER* const msg = static_cast<DPNMSG_CREATE_PLAYER*>(msgData);
        if (msg->pvPlayerContext == nullptr)
        {
            // The server's own player.
            self->m_OwnPlayerID = msg->dpnidPlayer;
            return 0;
        }
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->pvPlayerContext);
        proxy->m_PlayerID = msg->dpnidPlayer;
        CDPMessage* const message = new CDPMessage();
        message->Type = SERVER_MSG_PLAYER_CREATED;
        message->Owner = proxy;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_DESTROY_PLAYER:
    {
        const DPNMSG_DESTROY_PLAYER* const msg = static_cast<DPNMSG_DESTROY_PLAYER*>(msgData);
        if (msg->pvPlayerContext == nullptr)
        {
            self->m_OwnPlayerID = 0;
            return 0;
        }
        CDPMessage* const message = new CDPMessage();
        message->Type = SERVER_MSG_PLAYER_DESTROYED;
        message->Owner = msg->pvPlayerContext;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_ENUM_HOSTS_QUERY:
    {
        DPNMSG_ENUM_HOSTS_QUERY* const msg = static_cast<DPNMSG_ENUM_HOSTS_QUERY*>(msgData);
        msg->pvResponseData = self->m_EnumResponseSize != 0 ? self->m_EnumResponseData : nullptr;
        msg->dwResponseDataSize = self->m_EnumResponseSize;
        break;
    }
    case DPN_MSGID_INDICATE_CONNECT:
    {
        DPNMSG_INDICATE_CONNECT* const msg = static_cast<DPNMSG_INDICATE_CONNECT*>(msgData);
        CDPClientProxy* proxy = self->CreateClientProxy();
        // Refused before DirectPlay creates a player.
        if (proxy == nullptr || !s_ConnectionGate.Admit(proxy, ConnectAddress(msg->pAddressPlayer)))
        {
            delete proxy;
            result = E_FAIL;
            break;
        }
        proxy->m_Owner = self;
        msg->pvPlayerContext = proxy;

        EnterCriticalSection(&s_ClientProxiesCs);
        s_ClientProxies.push_back(proxy);
        LeaveCriticalSection(&s_ClientProxiesCs);
        break;
    }
    case DPN_MSGID_INDICATED_CONNECT_ABORTED:
    {
        const DPNMSG_INDICATED_CONNECT_ABORTED* const msg = static_cast<DPNMSG_INDICATED_CONNECT_ABORTED*>(msgData);
        if (msg->pvPlayerContext == nullptr)
            break;

        CDPMessage* const message = new CDPMessage();
        message->Type = SERVER_MSG_CONNECT_ABORTED;
        message->Owner = msg->pvPlayerContext;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_RECEIVE:
    {
        const DPNMSG_RECEIVE* const msg = static_cast<DPNMSG_RECEIVE*>(msgData);
        if (msg->pvPlayerContext == nullptr)
            break;

        CDPMessage* const message = new CDPMessage();
        message->SenderID = msg->dpnidSender;
        message->Size = msg->dwReceiveDataSize;
        message->Data = msg->pReceiveData;
        message->ReceiveBufferHandle = msg->hBufferHandle;
        message->Owner = msg->pvPlayerContext;
        self->m_IncomingMsgs.Add(message);
        result = DPNSUCCESS_PENDING;
        self->s_LastMsgReceivedTime = timeGetTime();
        break;
    }
    default:
        break;
    }

    return result;
}

// Helpers local to this file.
namespace
{
    // The answer to a ping: LINK_QUALITY_FULL for an empty queue, 0 for a saturation of 1 or more.
    unsigned char LinkQualityByte(double saturation)
    {
        if (saturation > 1.0)
            saturation = 1.0;
        return (unsigned char)(LINK_QUALITY_FULL - (long)(saturation * 255.0));
    }

    // Answers a ping with the link quality of the client.
    void SendLinkQuality(IDirectPlay8Server* server, CDPClientProxy* proxy, DPNID playerID)
    {
        const unsigned char quality = LinkQualityByte(proxy->GetLinkSaturation());
        DPN_BUFFER_DESC bufferDesc{sizeof(quality), (unsigned char*)(&quality)};
        DPNHANDLE asyncHandle = 0;
        server->SendTo(playerID, &bufferDesc, 1, 0, proxy, &asyncHandle, DPNSEND_GUARANTEED | DPNSEND_COALESCE);
    }

    void DeleteProxy(CDPClientProxy* proxy)
    {
        s_ConnectionGate.Closed(proxy);
        EnterCriticalSection(&s_ClientProxiesCs);
        s_ClientProxies.remove(proxy);
        LeaveCriticalSection(&s_ClientProxiesCs);
        delete proxy;
    }
} // namespace

// Retail: 0x065c4940
void CDPServer::DispatchMsgs()
{
    if (!m_Hosting)
        return;

    CDPMsgList working;
    working.Lock();
    working.MoveList(m_IncomingMsgs);
    for (CDPMessage* msg = working.GetNextMsg(); msg != nullptr; msg = working.GetNextMsg())
    {
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->Owner);
        switch (msg->Type)
        {
        case SERVER_MSG_RECEIVE:
            if (msg->Size != PING_MESSAGE_SIZE)
                proxy->OnReceive(msg->Data, msg->Size);
            else if (m_Server != nullptr)
                SendLinkQuality(m_Server, proxy, proxy->m_PlayerID);
            if (msg->ReceiveBufferHandle != 0 && m_Server != nullptr)
                m_Server->ReturnBuffer(msg->ReceiveBufferHandle, 0);
            break;
        case SERVER_MSG_PLAYER_CREATED:
            proxy->OnConnect(0);
            s_ConnectionGate.Created(proxy);
            break;
        case SERVER_MSG_CONNECT_ABORTED:
            DeleteProxy(proxy);
            break;
        case SERVER_MSG_PLAYER_DESTROYED:
            proxy->OnDisconnect();
            DeleteProxy(proxy);
            break;
        default:
            break;
        }
        delete msg;
    }
    working.Unlock();

    // After the messages above, so that a login that has arrived still counts.
    std::vector<CDPClientProxy*> closes;
    std::vector<std::string> lines;
    s_ConnectionGate.Tick(closes, lines);
    for (CDPClientProxy* const proxy : closes)
        proxy->Disconnect();
    for (const std::string& line : lines)
        g_Fdump(FDUMP_NOTICE, "%s", line.c_str());

    EnterCriticalSection(&s_ClientProxiesCs);
    for (std::list<CDPClientProxy*>::iterator it = s_ClientProxies.begin(); it != s_ClientProxies.end(); ++it)
        (*it)->UpdateQueueHistory();
    LeaveCriticalSection(&s_ClientProxiesCs);
}
