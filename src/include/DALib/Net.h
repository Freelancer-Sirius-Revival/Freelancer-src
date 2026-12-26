// The DirectPlay 8 network classes of DALib.dll (CDPClient, CDPServer, CDPMsgList, CGunWrapper,
// ...), the transport of RemoteClient.dll and remoteserver.dll.
//
// Retail: DALib.dll.

#pragma once

// Not DALib.h: FLServer.exe's MFC code includes this header (see Core.h).
#include "Core.h"

#include <windows.h>

#include "SDK/DPlay8Min.h"

#include "GunDll/GunDll.h"

#include "ConnectionSettings.h"

// A message of this size is a ping, or the answer with the link quality byte.
constexpr unsigned long PING_MESSAGE_SIZE = 1;
// The link quality of a connection without queued data.
constexpr unsigned char LINK_QUALITY_FULL = 0xFF;

#include <list>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Each module that derives from these classes gets its own copies of the members defined in this
// header and exports them. The other members are DALib's. Such a module cannot use the static data
// members directly: DALib.lib has no import for them.
#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS)
#define DALIB_NET_API __declspec(dllexport)
#else
#define DALIB_NET_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTECLIENT_EXPORTS) || \
    defined(REMOTESERVER_EXPORTS)
#define DALIB_NET_BASE_API __declspec(dllexport)
#else
#define DALIB_NET_BASE_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTESERVER_EXPORTS)
#define DALIB_NET_CLIENT_API __declspec(dllexport)
#else
#define DALIB_NET_CLIENT_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(FREELANCER_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define DALIB_NET_SERVER_API __declspec(dllexport)
#else
#define DALIB_NET_SERVER_API __declspec(dllimport)
#endif

#if defined(DALIB_EXPORTS) || defined(REMOTECLIENT_EXPORTS)
#define DALIB_NET_PROXY_API __declspec(dllexport)
#else
#define DALIB_NET_PROXY_API __declspec(dllimport)
#endif

// C4251: every module compiles the std:: members from this header with the same STL.
// C4275: Gun2::IGUNQueueRead, the base of CGunWrapper, is not exported.
#pragma warning(push)
#pragma warning(disable : 4251 4275)

class CDPMessage;
class CDPClientProxy;
class CDPServer;

class DALIB_NET_BASE_API IDPMsgHandler
{
public:
    // Declared so that the class has no move members, which would be exported too.
    IDPMsgHandler& operator=(const IDPMsgHandler&) = default;

    virtual void OnReceive(const unsigned char* data, unsigned long size)
    {
        (void)data;
        (void)size;
    }
    virtual void OnConnect(long result)
    {
        (void)result;
    }
    virtual void OnDisconnect()
    {
    }
    virtual void OnAddHost(const _DPNMSG_ENUM_HOSTS_RESPONSE* response)
    {
        (void)response;
    }
};

// CDPMessage::Type of a message for CDPClient.
enum ClientMsgType : unsigned long
{
    CLIENT_MSG_RECEIVE = 0,
    CLIENT_MSG_CONNECT_COMPLETE = 1,
    CLIENT_MSG_DISCONNECTED = 3,
    CLIENT_MSG_ENUM_HOSTS_RESPONSE = 4,
};

// CDPMessage::Type of a message for CDPServer.
enum ServerMsgType : unsigned long
{
    SERVER_MSG_RECEIVE = 0,
    SERVER_MSG_PLAYER_CREATED = 1,
    SERVER_MSG_CONNECT_ABORTED = 2,
    SERVER_MSG_PLAYER_DESTROYED = 3,
};

// A queue entry. A copy shares the pointers.
class DALIB_API CDPMessage
{
public:
    CDPMessage() = default;
    virtual ~CDPMessage() = default;

    unsigned char* const GetData() const
    {
        return Data;
    }
    const unsigned long GetSize() const
    {
        return Size;
    }

    unsigned long Type = 0;         // ClientMsgType or ServerMsgType
    unsigned char* Data = nullptr;
    unsigned long Size = 0;
    // CLIENT_MSG_ENUM_HOSTS_RESPONSE: the copy of the enumeration answer, freed by CDPClient::DispatchMsgs.
    _DPNMSG_ENUM_HOSTS_RESPONSE* HostResponse = nullptr;
    DPNHANDLE ReceiveBufferHandle = 0; // goes back to DirectPlay after the dispatch
    unsigned long SenderID = 0;     // DPNID of the sender
    void* Owner = nullptr;          // the CDPClient or CDPClientProxy
    HRESULT ConnectResult = 0;      // CLIENT_MSG_CONNECT_COMPLETE: the result
};

// A locked message queue with an event that is set while the queue is not empty.
class DALIB_NET_BASE_API CDPMsgList
{
public:
    CDPMsgList();
    virtual ~CDPMsgList();

    void Lock();
    void Unlock();
    void Add(CDPMessage* message);
    // Null when the queue is empty.
    CDPMessage* GetNextMsg();
    CDPMessage* PeekNextMsg();
    // Moves the messages of one sender into dest.
    void ExtractMsgs(unsigned long id, CDPMsgList& dest);
    // Moves every message of other into this list.
    void MoveList(CDPMsgList& other);  // retail: CopyList
    void WaitForMsg(unsigned long timeoutMs);
    // Wakes WaitForMsg without a message.
    void Wake();  // retail: SetEmptyEvent

private:
    std::list<CDPMessage*> m_Messages;
    CRITICAL_SECTION m_Cs;
    HANDLE m_WakeEvent = nullptr;
};

// A client connection; a derived class handles the events.
class DALIB_NET_CLIENT_API CDPClient : public IDPMsgHandler
{
public:
    CDPClient();
    virtual ~CDPClient();

    IDirectPlay8Client* GetClient() const;

    void Cleanup();
    // password: the session password, null or empty for none.
    bool AddConnectAttempt(const wchar_t* host, const wchar_t* password);
    // Starts the oldest queued attempt and removes it, also when it cannot be started.
    bool ProcessConnectAttempt();
    void Close();
    void CancelEnums();
    // Also true while DirectPlay still sends the message.
    bool Send(unsigned char* data, unsigned long size);
    void SetGUID(const GUID& applicationGUID);
    bool EnumerateHosts();
    // The last three go to IDirectPlay8Client::EnumHosts as dwEnumCount, dwRetryInterval and
    // dwTimeOut.
    bool EnumerateHost(const wchar_t* hostAddress, unsigned long port, unsigned long enumCount,
                       unsigned long retryInterval, unsigned long timeOut);

    long GetConnectResult() const
    {
        return m_ConnectResult;
    }

    // Handles the queued messages and sends the ping. Call it on the game thread: DirectPlay's own
    // threads only fill the queue.
    void DispatchMsgs(unsigned long timeoutMs);

    static unsigned long GetLastMsgTimestamp();
    static unsigned long GetPingDelay();
    static unsigned long GetSendQueueSize();
    static bool IsPingOutstanding();
    static void SetSourcePort(unsigned long port);
    static unsigned long GetLinkQuality();

protected:
    // password: null for none.
    bool ConnectToServer(const wchar_t* host, const wchar_t* password);
    // Clears the counters and starts the wait for the next ping.
    static void ResetPing();

    static long __stdcall HandleClientMsg(void* userContext, unsigned long messageID, void* msgData);

    static unsigned long s_LastMsgReceivedTime; // retail: m_dwLastMsgReceivedTime
    static unsigned long s_PingSendTime;        // retail: m_dwPingSendTime
    static unsigned long s_PingReceiveTime;     // retail: m_dwPingReceiveTime
    static unsigned long s_PingSendCount;       // retail: m_dwPingSendCount
    static unsigned long s_PingReceiveCount;    // retail: m_dwPingReceiveCount
    static unsigned long s_PingLastTime;        // retail: m_dwPingLastTime
    static unsigned long s_RoundTripTime;       // retail: m_dwRoundTripTime
    static unsigned long s_SourcePort;          // retail: m_dwSourcePort
    static unsigned long s_LinkQuality;         // retail: m_dwLinkQuality

private:
    IDirectPlay8Client* m_Client = nullptr;
    bool m_Connected = false;

    CDPMsgList m_IncomingMsgs;                 // filled by HandleClientMsg on DirectPlay's threads
    CDPMsgList m_WorkingMsgs;                  // the messages DispatchMsgs works on

    GUID m_ApplicationGUID{};

protected:
    // The running host enumeration; 0 when there is none.
    DPNHANDLE m_EnumHostsHandle = 0;

private:
    long m_ConnectResult = 0;

    std::list<std::pair<std::wstring, std::wstring>> m_PendingConnectAttempts;
    bool m_CoInitialized = false;
};

// The server's side of one client connection; a derived class handles the events.
class DALIB_NET_PROXY_API CDPClientProxy : public IDPMsgHandler
{
public:
    CDPClientProxy();
    virtual ~CDPClientProxy();

    // Sends the queued messages in blocks. False when the connection is closed.
    bool SendMsgs();
    // Queues a copy of the data and calls SendMsgs; always true.
    bool Send(const void* data, unsigned long size);
    bool Disconnect();
    bool GetConnectionStats(_DPN_CONNECTION_INFO* info);
    double GetLinkSaturation() const;
    // Takes a sample of the bytes waiting here and in DirectPlay, at most once a second. The link
    // saturation is the mean of the last three samples times 0.0005.
    void UpdateQueueHistory();
    unsigned int GetSendQSize() const;
    unsigned int GetSendQBytes() const;
    // Decomp-only. Writes the remote IP address without the port, or an empty text. capacity in
    // characters.
    void GetAddress(wchar_t* address, unsigned int capacity);
    // Decomp-only. The remote IP address as in the log lines about connections: an IPv6 address only
    // with its /64 prefix, "(unknown)" without an address.
    std::string GetLogAddress() const;

private:
    CDPServer* m_Owner = nullptr;
    unsigned long m_PlayerID = 0;
    bool m_Connected = true;

    friend class CDPServer;

    DWORD m_LastActivityTime = 0;
    CDPMsgList m_SendQueue;
    int m_QueuedBytes = 0;
    int m_QueuedCount = 0;
    unsigned long m_QueueHistory[3] = {1000, 1000, 1000};
    DWORD m_LastHistoryUpdateTime = 0;
    double m_LinkSaturation = 0.0;
};

class DALIB_NET_SERVER_API CDPServer
{
public:
    CDPServer();
    virtual ~CDPServer();
    // A derived server returns its own CDPClientProxy class.
    virtual CDPClientProxy* CreateClientProxy();

    void SetGUID(const GUID& guid);
    void SetSessionName(const wchar_t* name);
    void SetMaxPlayers(int maxPlayers);
    void SetPassword(const wchar_t* password);
    // Copies the answer to host queries, at most 0x400 bytes. Null data removes it.
    bool SetEnumResponse(const void* data, unsigned long size);

    bool BeginHosting(unsigned int port);
    void StopHosting();

    bool SendTo(CDPClientProxy* proxy, void* data, unsigned long size);
    void DisconnectClient(unsigned long playerID);
    bool GetConnectionStats(const CDPClientProxy* proxy, _DPN_CONNECTION_INFO* info);
    bool GetConnectionStats(_DPN_CONNECTION_INFO* info);
    unsigned int GetSendQSize(const CDPClientProxy* proxy) const;
    unsigned int GetSendQBytes(const CDPClientProxy* proxy) const;
    // Decomp-only. See CDPClientProxy::GetAddress.
    void GetClientAddress(const CDPClientProxy* proxy, wchar_t* address, unsigned int capacity);
    // Decomp-only. As CDPClientProxy::GetLogAddress.
    std::string GetClientLogAddress(const CDPClientProxy* proxy);
    // Appends one port for each host address; 0 when it has none.
    void GetPort(std::vector<unsigned long>& ports);

    // Handles the queued messages, then closes the connections that are over a limit.
    void DispatchMsgs();

    // Decomp-only. Call it before BeginHosting: the session is signed or not from its start.
    void SetConnectionSettings(const ConnectionSettings& settings);
    // Decomp-only. The login of proxy's connection was accepted; its login time ends.
    void NoteLoginAccepted(CDPClientProxy* proxy);

    static unsigned long GetLastMsgTimestamp();
    static void CrashCleanup();

protected:
    static long __stdcall HandleDPServerMsg(void* userContext, unsigned long messageID, void* msgData);

    void GetHostAddresses();
    void ReleaseHostAddresses();
    void UpdateDescription();

    static unsigned long s_LastMsgReceivedTime; // retail: m_dwLastMsgReceivedTime
    static CDPServer* s_Server;                  // retail: m_pServer

private:
    IDirectPlay8Server* m_Server = nullptr;
    DPN_APPLICATION_DESC m_AppDesc{};
    wchar_t m_SessionName[260]{};
    wchar_t m_Password[260]{};

    IDirectPlay8Address* m_HostAddresses[64]{};
    DWORD m_NumHostAddresses = 0;

    bool m_Hosting = false;
    unsigned long m_OwnPlayerID = 0;

    CDPMsgList m_IncomingMsgs;

    unsigned char m_EnumResponseData[0x400]{};
    unsigned long m_EnumResponseSize = 0;
};

// The connection to the matchmaking service in gundll.dll, and the reader of its messages.
class DALIB_NET_API CGunWrapper : public Gun2::IGUNQueueRead
{
public:
    CGunWrapper(const char* dllPath, const GUID& guid, const char* serverName, unsigned long port,
                const wchar_t* cdKey);
    virtual long __stdcall Read(const Gun2::GUNQueueMessage* message) override;
    virtual ~CGunWrapper();

    IGunConnection::ConnectStatus GetStatus() const;
    // Gets the host and browser interfaces once connected; connects again after a failure.
    void Update();
    static void Shutdown();

    IGunConnection* GetConnection() const
    {
        return m_Connection;
    }
    IGunHost* GetHost() const
    {
        return m_Host;
    }
    IGunBrowser* GetBrowser() const
    {
        return m_Browser;
    }
    void DispatchQueue()
    {
        if (m_Connection != nullptr)
        {
            m_Connection->DispatchQueue(this);
        }
    }

private:
    HMODULE m_Module;
    IGunConnection* m_Connection;
    IGunHost* m_Host;
    IGunBrowser* m_Browser;
    IGunConnection::ConnectStatus m_Status;
    std::string m_ServerName;
    unsigned long m_Port;
    unsigned long m_RetryTime;                // timeGetTime() value of the next connection attempt
};

#pragma warning(pop)
