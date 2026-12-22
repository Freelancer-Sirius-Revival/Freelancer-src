// CDPClient (Net.h), the game's DirectPlay 8 client: connects to a server, searches hosts, sends
// messages and measures ping and link quality.
//
// DirectPlay calls HandleClientMsg on its own threads, which queues the messages; the game calls
// DispatchMsgs to handle them and to send the ping.
//
// Retail: DALib.dll, class CDPClient.

// This file defines the DirectPlay 8 GUIDs of dplay8.h.
#define INITGUID

#include "DALib/Net.h"
#include "DPNetCodec.h"
#include "Decomp/TextOrEmpty.h"

unsigned long CDPClient::s_LastMsgReceivedTime = timeGetTime();
unsigned long CDPClient::s_PingSendTime = 0;
unsigned long CDPClient::s_PingReceiveTime = 0;
unsigned long CDPClient::s_PingSendCount = 0;
unsigned long CDPClient::s_PingReceiveCount = 0;
unsigned long CDPClient::s_PingLastTime = 0;
unsigned long CDPClient::s_RoundTripTime = 0;
unsigned long CDPClient::s_SourcePort = 0;
unsigned long CDPClient::s_LinkQuality = LINK_QUALITY_FULL;
// Types and helpers local to this file.
namespace
{
    // CDPMessage::Type values.
    enum MsgType : unsigned long
    {
        MSG_RECEIVE = 0,
        MSG_CONNECT_COMPLETE = 1,
        MSG_DISCONNECTED = 3,
        MSG_ENUM_HOSTS_RESPONSE = 4,
    };

    CDPClient* s_ActiveClient = nullptr;

    // Zero bytes after the copy of a host enumeration answer (see CopyHostResponse).
    constexpr unsigned long RESPONSE_TERMINATOR_BYTES = 3;
    // A ping goes out when more than this many milliseconds have passed since the last one.
    constexpr DWORD PING_WAIT_MS = 999;
    constexpr unsigned char PING_REQUEST_BYTE = 1;
} // namespace

// Retail: 0x065c2090
CDPClient::CDPClient()
{
    s_ActiveClient = this;

    CoInitialize(nullptr);
    m_CoInitialized = true;

    const HRESULT hr = CoCreateInstance(CLSID_DirectPlay8Client, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_IDirectPlay8Client, (void**)(&m_Client));
    if (FAILED(hr))
    {
        // A global CDPClient is constructed before WinMain sets the warning function. The game then
        // starts without a DirectPlay client; connecting and the host searches fail.
        if (g_CriticalWarningFn != nullptr)
        {
            g_CriticalWarningFn(CRITICAL_WARNING_DIRECTPLAY_INIT_FAILED, nullptr);
        }
        return;
    }

    m_Client->Initialize(this, &HandleClientMsg, 0);

    // Milliseconds: 3 seconds for a connection attempt, one retry, keep-alive after 5 seconds.
    DPN_CAPS caps{};
    caps.dwSize = sizeof(caps);
    caps.dwConnectTimeout = 3000;
    caps.dwConnectRetries = 1;
    caps.dwKeepAliveTimeout = 5000;
    m_Client->SetCaps(&caps, 0);
}

// Closes the connection at once: DirectPlay tells the server and does not wait for the messages
// still to be sent.
// Retail: 0x065c21c0
CDPClient::~CDPClient()
{
    if (s_ActiveClient == this)
        s_ActiveClient = nullptr;

    if (m_Client != nullptr)
    {
        m_Client->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
        m_Client->Close(DPNCLOSE_IMMEDIATE);
        m_Client->Release();
    }

    if (m_CoInitialized)
        CoUninitialize();
}

// Retail: 0x065c22e0
IDirectPlay8Client* CDPClient::GetClient()
{
    return m_Client;
}

// Keeps the queued connection attempts.
// Retail: 0x065c22f0
void CDPClient::Cleanup()
{
    if (m_Client != nullptr)
    {
        m_Client->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
        m_Client->Close(DPNCLOSE_IMMEDIATE);
        m_Client->Release();
        m_Client = nullptr;
    }
    if (m_CoInitialized)
    {
        CoUninitialize();
        m_CoInitialized = false;
    }
}

// Retail: 0x065c2340
bool CDPClient::AddConnectAttempt(const wchar_t* host, const wchar_t* password)
{
    if (m_Connected)
        return false;
    m_PendingConnectAttempts.emplace_back(TextOrEmpty(host), TextOrEmpty(password));
    return true;
}

// Retail: 0x065c2580
bool CDPClient::ProcessConnectAttempt()
{
    if (m_PendingConnectAttempts.empty())
        return false;
    const std::pair<std::wstring, std::wstring> attempt = m_PendingConnectAttempts.front();
    // The attempt is removed only after the call, which uses its text.
    const bool started = ConnectToServer(attempt.first.c_str(),
                                          attempt.second.empty() ? nullptr : attempt.second.c_str());
    m_PendingConnectAttempts.pop_front();
    return started;
}

// host is a DirectPlay URL.
// Retail: 0x065c2610
bool CDPClient::ConnectToServer(const wchar_t* host, const wchar_t* password)
{
    if (m_Client == nullptr)
    {
        return false;
    }

    s_PingSendTime = timeGetTime();
    s_PingReceiveTime = 0;
    s_PingSendCount = 0;
    s_PingReceiveCount = 0;
    s_PingLastTime = 0;

    IDirectPlay8Address* hostAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IDirectPlay8Address, (void**)(&hostAddr))))
        return false;

    IDirectPlay8Address* deviceAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IDirectPlay8Address, (void**)(&deviceAddr))))
    {
        hostAddr->Release();
        return false;
    }

    hostAddr->BuildFromURLW((WCHAR*)(host));
    hostAddr->SetSP(&CLSID_DP8SP_TCPIP);
    deviceAddr->SetSP(&CLSID_DP8SP_TCPIP);
    // The local port of the client (command line -p), so it goes into the device address.
    if (s_SourcePort != 0)
        deviceAddr->AddComponent(L"port", &s_SourcePort, sizeof(s_SourcePort), DPNA_DATATYPE_DWORD);

    DPN_APPLICATION_DESC appDesc{};
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = m_ApplicationGUID;
    if (password != nullptr)
    {
        appDesc.dwFlags |= DPNSESSION_REQUIREPASSWORD;
        appDesc.pwszPassword = const_cast<WCHAR*>(password);
    }

    m_ConnectResult = DPNSUCCESS_PENDING;
    // Not m_EnumHostsHandle, which belongs to the host enumeration.
    DPNHANDLE connectHandle = 0;
    const HRESULT hr = m_Client->Connect(&appDesc, hostAddr, deviceAddr, nullptr, nullptr, nullptr, 0,
                                        nullptr, &connectHandle, 0);
    hostAddr->Release();
    deviceAddr->Release();
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail: 0x065c2790
void CDPClient::Close()
{
    if (m_Client != nullptr)
    {
        m_Client->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
        m_Client->Close(DPNCLOSE_IMMEDIATE);
    }
}

// Retail: 0x065c27c0
void CDPClient::CancelEnums()
{
    if (m_Client != nullptr)
        m_Client->CancelAsyncOperation(0, DPNCANCEL_ENUM);
}

// Retail: 0x065c27e0
bool CDPClient::Send(unsigned char* data, unsigned long size)
{
    if (!m_Connected)
        return false;

    DPN_BUFFER_DESC bufferDesc{size, data};
    DPNHANDLE asyncHandle = 0;
    const HRESULT hr = m_Client->Send(&bufferDesc, 1, 0, nullptr, &asyncHandle, DPNSEND_GUARANTEED | DPNSEND_COALESCE);
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail: 0x065c2850
void CDPClient::SetGUID(GUID& guid)
{
    m_ApplicationGUID = guid;
}

// Asks the whole local network, until CancelEnums.
// Retail: 0x065c2870
bool CDPClient::EnumerateHosts()
{
    if (m_Client == nullptr)
        return false;

    constexpr DWORD ENUM_HOSTS_CLS_CTX = CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER;

    IDirectPlay8Address* hostAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, ENUM_HOSTS_CLS_CTX,
                                 IID_IDirectPlay8Address, (void**)(&hostAddr))))
        return false;

    IDirectPlay8Address* deviceAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, ENUM_HOSTS_CLS_CTX,
                                 IID_IDirectPlay8Address, (void**)(&deviceAddr))))
    {
        hostAddr->Release();
        return false;
    }

    if (FAILED(hostAddr->SetSP(&CLSID_DP8SP_TCPIP)))
    {
        deviceAddr->Release();
        hostAddr->Release();
        return false;
    }
    if (FAILED(deviceAddr->SetSP(&CLSID_DP8SP_TCPIP)))
    {
        deviceAddr->Release();
        hostAddr->Release();
        return false;
    }

    DPN_APPLICATION_DESC appDesc{};
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = m_ApplicationGUID;

    // The user context 0 marks the answers as LAN servers for CLoginMgr::OnAddHost; EnumerateHost
    // passes the CDPClient instead.
    const HRESULT hr = m_Client->EnumHosts(&appDesc, hostAddr, deviceAddr, nullptr, 0, INFINITE, 0, 0,
                                          nullptr, &m_EnumHostsHandle, 0);
    deviceAddr->Release();
    hostAddr->Release();
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail: 0x065c29d0
bool CDPClient::EnumerateHost(const wchar_t* hostAddress, unsigned long port, unsigned long enumCount,
                               unsigned long retryInterval, unsigned long timeOut)
{
    if (m_Client == nullptr)
        return false;

    DPN_APPLICATION_DESC appDesc{};
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = m_ApplicationGUID;
    DPNHANDLE asyncHandle = 0;
    IDirectPlay8Address* hostAddr = nullptr;
    IDirectPlay8Address* deviceAddr = nullptr;

    if (CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                         (void**)(&hostAddr)) != S_OK)
        return false;
    if (CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                         (void**)(&deviceAddr)) != S_OK)
    {
        hostAddr->Release();
        return false;
    }

    wchar_t url[0x400];
    _swprintf(url, L"x-directplay:/hostname=%s", hostAddress);
    bool started = false;
    if (hostAddr->BuildFromURLW(url) == S_OK && hostAddr->SetSP(&CLSID_DP8SP_TCPIP) == S_OK &&
        deviceAddr->SetSP(&CLSID_DP8SP_TCPIP) == S_OK &&
        (port == 0 || hostAddr->AddComponent(L"port", &port, sizeof(port), DPNA_DATATYPE_DWORD) == S_OK))
    {
        const HRESULT hr = m_Client->EnumHosts(&appDesc, hostAddr, deviceAddr, nullptr, 0, enumCount, retryInterval,
                                              timeOut, this, &asyncHandle, DPNENUMHOSTS_NOBROADCASTFALLBACK);
        started = hr == S_OK || hr == DPNSUCCESS_PENDING;
    }
    deviceAddr->Release();
    hostAddr->Release();
    return started;
}

// Retail: 0x065c2bc0
unsigned long CDPClient::GetLastMsgTimestamp()
{
    return s_LastMsgReceivedTime;
}

// Retail: 0x065c2c40
bool CDPClient::IsPingOutstanding()
{
    return s_PingReceiveCount < s_PingSendCount;
}

// Retail: 0x065c2c50
void CDPClient::SetSourcePort(unsigned long port)
{
    s_SourcePort = port;
}

// Retail: 0x065c2c60
unsigned long CDPClient::GetLinkQuality()
{
    return s_LinkQuality;
}

// The last measured round trip in milliseconds; while an answer is due, the time waited so far when
// that is longer.
// Retail: 0x065c2bd0
unsigned long CDPClient::GetPingDelay()
{
    if (s_PingSendCount == 0)
        return 0;
    if (s_PingSendCount == s_PingReceiveCount)
    {
        s_PingLastTime = s_PingReceiveTime - s_PingSendTime;
        return s_PingReceiveTime - s_PingSendTime;
    }
    const DWORD now = timeGetTime();
    unsigned long elapsed = now - s_PingSendTime;
    if (elapsed <= s_PingLastTime)
        elapsed = s_PingLastTime;
    return elapsed;
}

// The number of messages waiting in DirectPlay.
// Retail: 0x065c2c10
unsigned long CDPClient::GetSendQueueSize()
{
    if (s_ActiveClient == nullptr || s_ActiveClient->m_Client == nullptr)
        return 0;
    DWORD numMsgs = 0;
    s_ActiveClient->m_Client->GetSendQueueInfo(&numMsgs, nullptr, DPNGETSENDQUEUEINFO_PRIORITY_NORMAL);
    return numMsgs;
}

// Helpers local to this file.
namespace
{
    bool IsUsableHostResponse(const DPNMSG_ENUM_HOSTS_RESPONSE* msg)
    {
        // DEVIATION (deviations.md "DALib: IPv6 host enumeration answers dropped"): the current
        // dpnet.dll also answers over IPv6. The game can neither read such an address (inet_addr)
        // nor connect to a link-local one without its zone. The same host answers over IPv4 as
        // well.
        wchar_t senderHost[0x400];
        DWORD senderHostSize = sizeof(senderHost);
        DWORD senderHostType = DPNA_DATATYPE_STRING;
        if (msg->pAddressSender != nullptr &&
            SUCCEEDED(msg->pAddressSender->GetComponentByName(L"hostname", senderHost,
                                                              &senderHostSize, &senderHostType)) &&
            wcschr(senderHost, L':') != nullptr)
            return false;

        return msg->pApplicationDescription != nullptr &&
               msg->pApplicationDescription->pwszSessionName != nullptr;
    }

    // A copy with its own data and description, and a reference to the sender's address.
    // DispatchMsgs frees it.
    DPNMSG_ENUM_HOSTS_RESPONSE* CopyHostResponse(const DPNMSG_ENUM_HOSTS_RESPONSE* msg)
    {
        msg->pAddressSender->AddRef();

        DPNMSG_ENUM_HOSTS_RESPONSE* const copy =
            static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(malloc(sizeof(DPNMSG_ENUM_HOSTS_RESPONSE)));
        copy->dwSize = sizeof(DPNMSG_ENUM_HOSTS_RESPONSE);
        copy->pAddressSender = msg->pAddressSender;
        copy->pAddressDevice = nullptr;
        if (msg->pvResponseData != nullptr)
        {
            // CLoginMgr::OnAddHost reads the data with strchr and as a wide string; the three zero
            // bytes after it end both at any alignment.
            copy->pvResponseData = malloc(msg->dwResponseDataSize + RESPONSE_TERMINATOR_BYTES);
            copy->dwResponseDataSize = msg->dwResponseDataSize;
            memcpy(copy->pvResponseData, msg->pvResponseData, copy->dwResponseDataSize);
            memset(static_cast<char*>(copy->pvResponseData) + copy->dwResponseDataSize, 0, RESPONSE_TERMINATOR_BYTES);
        }
        else
        {
            copy->pvResponseData = nullptr;
            copy->dwResponseDataSize = 0;
        }
        copy->pvUserContext = msg->pvUserContext;
        copy->dwRoundTripLatencyMS = msg->dwRoundTripLatencyMS;

        const DPN_APPLICATION_DESC* const source = msg->pApplicationDescription;
        DPN_APPLICATION_DESC* const desc = static_cast<DPN_APPLICATION_DESC*>(malloc(sizeof(DPN_APPLICATION_DESC)));
        desc->dwSize = sizeof(DPN_APPLICATION_DESC);
        desc->dwFlags = source->dwFlags;
        desc->guidInstance = source->guidInstance;
        desc->guidApplication = source->guidApplication;
        desc->dwMaxPlayers = source->dwMaxPlayers;
        desc->dwCurrentPlayers = source->dwCurrentPlayers;
        const size_t nameBytes = wcslen(source->pwszSessionName) * sizeof(WCHAR) + sizeof(WCHAR);
        desc->pwszSessionName = static_cast<WCHAR*>(malloc(nameBytes));
        memcpy(desc->pwszSessionName, source->pwszSessionName, nameBytes);
        desc->pwszPassword = nullptr;
        desc->pvReservedData = nullptr;
        desc->dwReservedDataSize = 0;
        desc->pvApplicationReservedData = nullptr;
        desc->dwApplicationReservedDataSize = 0;
        copy->pApplicationDescription = desc;
        return copy;
    }
} // namespace

// Called on DirectPlay's threads: queues the messages and updates the ping values.
// Retail: 0x065c19d0
long __stdcall CDPClient::HandleClientMsg(void* userContext, unsigned long messageID, void* msgData)
{
    CDPClient* self = static_cast<CDPClient*>(userContext);
    long result = 0;

    switch (messageID)
    {
    case DPN_MSGID_ASYNC_OP_COMPLETE:
    {
        if (self == nullptr)
            break;
        const DPNMSG_ASYNC_OP_COMPLETE* const msg = static_cast<DPNMSG_ASYNC_OP_COMPLETE*>(msgData);
        if (msg->hAsyncOp == self->m_EnumHostsHandle)
            self->m_EnumHostsHandle = 0;
        break;
    }
    case DPN_MSGID_CONNECT_COMPLETE:
    {
        if (self == nullptr)
            break;
        s_LastMsgReceivedTime = timeGetTime();
        const DPNMSG_CONNECT_COMPLETE* const msg = static_cast<DPNMSG_CONNECT_COMPLETE*>(msgData);
        CDPMessage* const message = new CDPMessage();
        message->Owner = self;
        message->Type = MSG_CONNECT_COMPLETE;
        message->ConnectResult = msg->hResultCode;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_ENUM_HOSTS_RESPONSE:
    {
        if (self == nullptr)
            break;

        const DPNMSG_ENUM_HOSTS_RESPONSE* const msg = static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(msgData);
        if (!IsUsableHostResponse(msg))
            break;

        CDPMessage* const message = new CDPMessage();
        message->Owner = self;
        message->Type = MSG_ENUM_HOSTS_RESPONSE;
        message->HostResponse = CopyHostResponse(msg);
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_RECEIVE:
    {
        DPN_CONNECTION_INFO connInfo;
        connInfo.dwSize = sizeof(DPN_CONNECTION_INFO);
        self->m_Client->GetConnectionInfo(&connInfo, 0);
        const DWORD now = timeGetTime();
        s_LastMsgReceivedTime = now;

        const DPNMSG_RECEIVE* const msg = static_cast<DPNMSG_RECEIVE*>(msgData);
        if (msg->dwReceiveDataSize > PING_MESSAGE_SIZE)
        {
            CDPMessage* const message = new CDPMessage();
            message->SenderID = msg->dpnidSender;
            message->Size = msg->dwReceiveDataSize;
            message->Data = msg->pReceiveData;
            message->ReceiveBufferHandle = msg->hBufferHandle;
            message->Owner = self;
            self->m_IncomingMsgs.Add(message);
            result = DPNSUCCESS_PENDING;
            s_RoundTripTime = connInfo.dwRoundTripLatencyMS;
        }
        else
        {
            s_PingReceiveTime = now;
            if (msg->dwReceiveDataSize != 0)
                s_LinkQuality = msg->pReceiveData[0];
            s_PingReceiveCount++;
            s_RoundTripTime = connInfo.dwRoundTripLatencyMS;
        }
        break;
    }
    case DPN_MSGID_TERMINATE_SESSION:
    {
        if (self == nullptr)
            break;
        s_LastMsgReceivedTime = timeGetTime();
        CDPMessage* const message = new CDPMessage();
        message->Owner = self;
        message->Type = MSG_DISCONNECTED;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    default:
        break;
    }

    return result;
}

// Sends a ping only when the previous one was answered.
// Retail: 0x065c1d90
void CDPClient::DispatchMsgs(unsigned long timeoutMs)
{
    static DPNetCodec codec;

    if (m_Connected && s_PingSendCount == s_PingReceiveCount)
    {
        const DWORD now = timeGetTime();
        if (now - s_PingSendTime > PING_WAIT_MS)
        {
            s_PingSendTime = timeGetTime();
            s_PingSendCount++;
            unsigned char pingByte = PING_REQUEST_BYTE;
            DPN_BUFFER_DESC bufferDesc{sizeof(pingByte), &pingByte};
            DPNHANDLE asyncHandle = 0;
            m_Client->Send(&bufferDesc, 1, 0, nullptr, &asyncHandle, DPNSEND_GUARANTEED | DPNSEND_COALESCE);
        }
    }

    m_WorkingMsgs.Lock();
    m_WorkingMsgs.MoveList(m_IncomingMsgs);
    for (CDPMessage* msg = m_WorkingMsgs.GetNextMsg(); msg != nullptr; msg = m_WorkingMsgs.GetNextMsg())
    {
        switch (msg->Type)
        {
        case MSG_RECEIVE:
        {
            unsigned char decompressBuffer[DPNetCodec::MAX_DECOMPRESSED_SIZE + 1];
            if (codec.Decompress(msg->Data, msg->Size, decompressBuffer, DPNetCodec::MAX_DECOMPRESSED_SIZE))
                OnReceive(decompressBuffer, codec.GetLastDecompressedSize());
            else
                OnReceive(msg->Data, msg->Size);
            if (msg->ReceiveBufferHandle != 0)
                m_Client->ReturnBuffer(msg->ReceiveBufferHandle, 0);
            break;
        }
        case MSG_CONNECT_COMPLETE:
        {
            if (msg->ConnectResult == S_OK)
            {
                m_Connected = true;
                m_PendingConnectAttempts.clear();
            }
            if (!m_PendingConnectAttempts.empty())
            {
                const std::pair<std::wstring, std::wstring> attempt = m_PendingConnectAttempts.front();
                const bool started = ConnectToServer(
                    attempt.first.c_str(),
                    attempt.second.empty() ? nullptr : attempt.second.c_str());
                m_PendingConnectAttempts.pop_front();
                if (started)
                    break;
            }
            m_ConnectResult = msg->ConnectResult;
            OnConnect(msg->ConnectResult);
            break;
        }
        case MSG_DISCONNECTED:
            s_PingSendTime = timeGetTime();
            s_PingReceiveTime = 0;
            s_PingSendCount = 0;
            s_PingReceiveCount = 0;
            s_PingLastTime = 0;
            OnDisconnect();
            m_Connected = false;
            break;
        case MSG_ENUM_HOSTS_RESPONSE:
        {
            DPNMSG_ENUM_HOSTS_RESPONSE* const response = msg->HostResponse;
            OnAddHost(response);
            response->pAddressSender->Release();
            free(response->pApplicationDescription->pwszSessionName);
            free((DPN_APPLICATION_DESC*)(response->pApplicationDescription));
            free(response->pvResponseData);
            free(response);
            break;
        }
        default:
            break;
        }
        delete msg;
    }
    m_WorkingMsgs.Unlock();
}
