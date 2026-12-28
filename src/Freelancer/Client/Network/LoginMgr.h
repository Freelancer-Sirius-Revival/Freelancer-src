// CLoginMgr, the client's connect and login context: the server list and the current server,
// the login and character state, and the network message reader.
//
// It derives from Gun2::IGUNQueueRead and CDPClient, and one static instance, g_LoginMgr, serves
// the whole client. ServerInfo is one server entry; LoginHistory keeps the per-server login
// times in the registry. The implementation is in LoginMgr.cpp.
//
// Retail: freelancer.exe, Client\LoginMgr.cpp (class CLoginMgr).

#pragma once

#include "Common/NewCharDB.h"
#include "DALib/Net.h"
#include "Server/CharacterSet.h"
#include "Server/IServerTypes.h"

#include <map>
#include <string>
#include <vector>

struct IServer;
class IChatServer;
class INIReader;
class CServerFilter;
struct ServerInfo;
struct ServerCharSelectVerifiedInfo;

// True when a comes before b in ascending order.
typedef bool (*ServerCompareFn)(ServerInfo const& a, ServerInfo const& b);

// The values ServerInfo::Ping holds before a round trip is known.
enum ServerPing : int
{
    SERVER_PING_NO_ANSWER = -1,   // the enum request timed out: "-"
    SERVER_PING_PENDING = -2,     // not measured yet: "????"
};

// One server entry.
struct ServerInfo
{
    ServerInfo();

    std::wstring Address;           // host/IP; L"localpass" in single player
    // IPv4 in host order, ntohl(inet_addr(host)); -1 (INADDR_NONE) by default; PageServerSelect's
    // address column key.
    int IpAddress;
    unsigned int Port;              // 0 = use Ports
    std::vector<unsigned int> Ports; // ports joined with ',' by Connect
    bool AddressValid;              // host and port are filled in
    // A ServerPing at first; 0 in single player; the DirectPlay round trip in ms, kept as the
    // unsigned minimum (OnAddHost); ServerFilter range key.
    int Ping;
    int LastResponseTime;           // timeGetTime of the last enum reply
    int EnumAttempts;
    bool EnumInFlight;                // cleared on every copy into m_PendingDirectServers
    bool Lan;                // ServerFilter key
    std::wstring Name;              // "MP Connect: Server %S"
    std::wstring Description;        // L"" in single player
    std::string ServerSig;
    int PlayerCount;                // 0 in single player; dwCurrentPlayers - 1
    int MaxPlayers;                 // 1 in single player; dwMaxPlayers - 1
    unsigned int Version;           // g_ClientGlobals.PackedVersion in single player
    unsigned int ID;                // key of FindServer / the login history
    bool Password;                 // PageServerSelect asks for a password
    bool AllowNewPlayers;
    bool AllowPvp;
    bool SessionValid;             // set when the session description is filled in
};

// One account the player logged in with before, loaded from HKCU\...\MP\Logins\Login%d by
// LoginHistory::Load. The payload of LoginHistory::Records.
struct LoginRecord
{
    std::wstring Account;           // "account" (hex-encoded in the registry)
    std::wstring Password;          // "password" (hex-encoded in the registry)
    unsigned int Time = 0;          // "time"
};

// The login history of CLoginMgr: the last login's server id and one record per server.
struct LoginHistory
{
    LoginHistory();

    // True on every path: the map cleared, then HKCU\<Freelancer>\MP\Logins\Login1, Login2, ...
    // read until one fails to open.
    bool Load();
    // True on every path: every record written back as Login1..LoginN, then Login(N+1)..
    // deleted until a delete fails.
    bool Save();
    // Whether this server has a login record.
    bool Contains(unsigned int id) const;
    // Records[id]: inserts a default record when id is absent.
    LoginRecord& GetRecord(unsigned int id);
    // Records[CurrentID].Time = time.
    void SetTime(unsigned int timeValue);
    // Records[CurrentID].Time. The argument is not read: the key is CurrentID whatever id is
    // passed.
    unsigned int GetTime(unsigned int serverID);

    unsigned int CurrentID;         // the last login's server id (set by CLoginMgr::SaveLogin)
    std::map<unsigned int, LoginRecord> Records;
};


// The result of WaitForServerResponse, passed on by CLoginMgr's Connect, Login and character
// requests.
enum ServerWaitResult : int
{
    SERVER_WAIT_FAILED = 0,          // timeout, no server, or disconnected
    SERVER_WAIT_ANSWERED = 1,
    SERVER_WAIT_CANCELLED = 2,       // the player closed the multiplayer wait
    SERVER_WAIT_SESSION_FULL = 4,    // the connect error DPNERR_SESSIONFULL
    SERVER_WAIT_CONNECT_ERROR = 5,   // any other connect error
    SERVER_WAIT_WRONG_PASSWORD = 6,  // the connect error DPNERR_INVALIDPASSWORD
    SERVER_WAIT_NAME_REFUSED = 4,    // CreateNewCharacter only: no character came back
};

class CLoginMgr : public Gun2::IGUNQueueRead, public CDPClient
{
public:
    CLoginMgr();
    virtual ~CLoginMgr();

    // The list server's reply GUN_TYPE_PAGE_RES into m_Servers / m_PendingDirectServers, the next page
    // requested through the browser. Reached through the CGunWrapper m_Gun (CreateGun).
    virtual long __stdcall Read(Gun2::GUNQueueMessage const* message) override;

    // One DirectPlay enum-hosts reply. Builds a ServerInfo from the session desc, the sender's
    // "hostname" / "port" components and the reply data "AllowPvp:AllowNewPlayers:Version:ID:
    // ServerSig:" followed by a wide Description; refreshes the m_Servers entry with the same
    // ServerSig and ID, or appends a new one.
    void OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE const* response) override;

    ServerWaitResult Connect(bool disconnectFirst);
    void OnConnectResponse(GameClientID clientID);  // called by IClientImpl::OnConnect
    bool SetupSinglePlayer();
    bool Logout();
    ServerWaitResult Login();
    // After a multiplayer login: the current server's id becomes the history's CurrentID, its
    // record gets the login name and time(nullptr), and the history is saved. Returns Save's
    // result (Login ignores it).
    bool SaveLogin();
    std::wstring GetLoginName() const;              // A copy of m_LoginName
    std::wstring GetLoginPassword() const;          // A copy of m_LoginPassword
    ServerInfo GetCurrentServer() const;           // A copy of m_CurrentServer
    void OnLoginResponse(GameClientID clientID, unsigned char const* status);
    ServerWaitResult RequestCharacterInfo();
    // RequestCharacterInfo's shape around IServer::DestroyCharacter: no server ->
    // SERVER_WAIT_FAILED; otherwise the list is dropped and the answer awaited
    // (SERVER_WAIT_ANSWERED = it came).
    ServerWaitResult DestroyCharacter(CharacterID const& charID);
    // DestroyCharacter's shape around IServer::CreateNewCharacter: no server ->
    // SERVER_WAIT_FAILED; the list dropped, the request sent, the answer awaited. An
    // answer that came with a roster returns the wait's result; an answer with an empty roster
    // asks for the character info again and turns that wait's SERVER_WAIT_ANSWERED into
    // SERVER_WAIT_NAME_REFUSED. SERVER_WAIT_ANSWERED means created, SERVER_WAIT_NAME_REFUSED
    // means refused.
    ServerWaitResult CreateNewCharacter(CreateCharacterInfo const& info);
    // The record at index in Characters, or null past the end.
    CharacterSet::CharacterInfo* CharacterAt(int index);
    void Reset();
    void ResetServerLists();
    // The player's choice between the lists of LAN and internet servers. Also resets the lists.
    void ChooseServerList(bool internet);
    bool IsInternetServerList() const { return m_InternetServerList; }
    // WinMain's "-S host:port": false for a null argument or a failed strdup; with a ':' (the
    // last one) a default ServerInfo whose Address is the widened host, IpAddress
    // ntohl(inet_addr(host)) and one port atoi(port) is appended to m_DirectServers; true
    // otherwise.
    bool AddDirectServer(char const* hostPort);
    IGunConnection::ConnectStatus GetGunStatus() const;
    void DestroyGun();
    ServerInfo* FindServer(unsigned int id);
    // False unless server.AddressValid and server.SessionValid are set; otherwise
    // m_CurrentServer = server, true.
    bool SetCurrentServer(ServerInfo const& server);
    // With the internet list chosen (ChooseServerList) and no Gun yet: a CGunWrapper on
    // "gundll.dll" for m_ListServerHost:m_ListServerPort, request count 0. Always true.
    bool CreateGun();
    // Without a connected browser: false. With one, the first time only (m_ServerListPage == 0):
    // RequestPage(SERVER_LIST_VIEW_ID, 0, 0, 0, 0) and m_ServerListPage + 1 -> true.
    bool RequestServerList();
    // LAN enumeration, LAN entries aging out (ping SERVER_PING_NO_ANSWER after 5 s, dropped
    // after 30 s), then the direct-server queue m_PendingDirectServers / m_RetryDirectServers
    // pinged five at a time.
    void PingServers();
    // The Gun's queue and Update, DispatchMsgs(-1), PingServers; true once a second at most
    // while m_ServerListChanged is set, which it then clears.
    bool PumpServerList();
    // The result borrows entries from m_Servers. The descending order swaps a and b.
    void GetFilteredServers(std::vector<ServerInfo*>& out, ServerCompareFn compare,
                            bool ascending, CServerFilter const& filter);
    // Erase the first m_PendingDirectServers entry with EnumInFlight set that matches server
    // (same ServerSig and ID when ServerSig is not empty, else same Address and Port when Port
    // is not zero); m_InFlightDirectEnums - 1.
    void RemovePendingDirect(ServerInfo const& server);
    // The same match over m_RetryDirectServers, any entry, no count change.
    void RemoveRetryDirect(ServerInfo const& server);
    bool IsKnownLogin(ServerInfo const& server) const;
    unsigned int GetLoginTime(ServerInfo const& server);
    void SetSelectCharacterName(wchar_t const* name);

    // The Characters walks. Each walks from the head and returns the record, or null at the end
    // of the list.
    CharacterSet::CharacterInfo* FindCharacterByName(wchar_t const* name);
    CharacterSet::CharacterInfo* FindCharacterByID(CharacterID const& charID);
    CharacterSet::CharacterInfo* FindRestartCharacter();
    CharacterSet::CharacterInfo* FindAutoSaveCharacter();
    // m_Factions emptied, then refilled with a copy of every NewChar [Faction] record
    // (NewChar::g_TheDB->ForEachFaction). Always true.
    bool ReloadFactions();
    // m_Factions.
    std::vector<NewCharFaction>& GetFactions();
    // The [Login] auto-login pick by m_SelectCharacterName, then SelectCharacter.
    bool SelectAutoCharacter();
    // The record whose ID == charID (CharacterID operator==), then SelectCharacter; with no
    // match SelectCharacter(nullptr), i.e. false.
    bool SelectCharacterByID(CharacterID const& charID);
    // IServer::CharacterSelect, wait for the answer (m_CharacterSelectResponse), then copy the
    // record, its name included, into the player globals (Player.cpp).
    bool SelectCharacter(CharacterSet::CharacterInfo* info);
    // Called by IClientImpl::SendServerCharSelectVerified with the CharacterSelect answer:
    // m_CharacterSelectResponse set and the response fields (Player.cpp
    // NotifyCharacterSelectComplete).
    void OnCharacterSelectResponse(ServerCharSelectVerifiedInfo const& response);
    void SetListServerHost(char const* host);
    void SetListServerPort(unsigned int port);
    void SetAppGUID(GUID const& guid);
    void LoadConfig(char const* iniPath);

    // m_CurrentServer itself (GetCurrentServer hands out a copy).
    ServerInfo const& GetCurrentServerRef() const { return m_CurrentServer; }
    void SetServerPassword(std::wstring const& value) { m_ServerPassword = value; }
    void SetServerPassword(wchar_t const* value) { m_ServerPassword = value; }
    // m_LoginName itself (GetLoginName hands out a copy).
    std::wstring const& GetLoginNameRef() const { return m_LoginName; }
    void SetLoginName(wchar_t const* value) { m_LoginName = value; }
    void SetLoginName(std::wstring&& value) { m_LoginName = std::move(value); }
    void SetLoginPassword(wchar_t const* value) { m_LoginPassword = value; }
    void SetLoginPassword(std::wstring&& value) { m_LoginPassword = std::move(value); }
    void SetCreateAccount(bool value) { m_CreateAccount = value; }
    LoginStatus GetLoginStatus() const { return m_LoginStatus; }
    void SetCharacterInfoArrived(bool value) { m_CharacterInfoArrived = value; }
    wchar_t const* GetSelectCharacterName() const { return m_SelectCharacterName; }
    unsigned int GetServerListPage() const { return m_ServerListPage; }
    // The server DLL for single player.
    char const* GetLocalServerModule() const { return m_LocalServerModule.c_str(); }

private:
    // The sections of LoadConfig.
    void ReadGameSection(INIReader& reader);
    void ReadListServerSection(INIReader& reader);
    void ReadLoginSection(INIReader& reader);

    // The steps of PingServers; now is its timeGetTime.
    void AgeLanServers(unsigned long now);
    void ExpireDirectEnums(unsigned long now);
    void RequeueRetryDirects();
    void StartDirectEnums();
    void SetListServerPing(ServerInfo const& entry, ServerPing ping);

    ServerInfo m_CurrentServer;
    std::wstring m_ServerPassword;                    // handed to IServer::Connect
    std::vector<ServerInfo> m_Servers;               // searched by FindServer
    std::vector<ServerInfo> m_DirectServers;         // copied into m_PendingDirectServers on reset
    std::vector<ServerInfo> m_PendingDirectServers;
    std::vector<ServerInfo> m_RetryDirectServers;
    bool m_ConnectedFlag;                                // set by OnConnectResponse
    std::wstring m_LoginName;                         // L"SinglePlayer" at first
    std::wstring m_LoginPassword;
    bool m_CreateAccount;                            // LoginInfo::CreateFlag
    bool m_LoginResponse;                            // set by OnLoginResponse
    LoginStatus m_LoginStatus;                        // LOGIN_STATUS_UNANSWERED at construction
public:
    COwnerList<CharacterSet::CharacterInfo> Characters; // filled by CharacterSelectReceiveCharacterInfo
    // CharacterSet::SaveFailureCount of the last character list; the load/save screen reports
    // failed saves when it is not zero.
    unsigned int SaveFailureCount;
private:
    bool m_CharacterInfoArrived;
    // A copy of every NewChar [Faction] record (NewCharDB.h), rebuilt by ReloadFactions.
    std::vector<NewCharFaction> m_Factions;
    wchar_t m_SelectCharacterName[24];                // [Login] char
    bool m_CharacterSelectResponse;                               // CharacterSelect answered
    std::string m_ListServerHost;                     // "FLListServer2"
    unsigned int m_ListServerPort;
    CGunWrapper* m_Gun;
    bool m_ServerListChanged;
    unsigned int m_ServerListPage;
    LoginHistory m_Logins;
    unsigned int m_InFlightDirectEnums;
    bool m_InternetServerList;                        // not changed by Reset
    std::string m_LocalServerModule;                  // [Freelancer] local_server
};

extern CLoginMgr g_LoginMgr;

// Connect-state globals.
extern bool g_ServerDisconnected;
extern bool g_ServerConnected;
extern bool g_NoPlayerDamage; // "+G" or "-G" of the command line; for the next login
extern IServer* g_Server;
extern IChatServer* g_ChatServer;

// Pump the server for up to spTimeout seconds. In multiplayer, show a cancellable dialog
// after mpTimeout seconds. Both timeouts count from the start of the request.
// The WaitForServerResponse timeouts of every request: the multiplayer dialog opens after the
// first, the wait ends after the second.
constexpr float SERVER_WAIT_DIALOG_SECONDS = 5.0f;
constexpr float SERVER_WAIT_LIMIT_SECONDS = 60.0f;

ServerWaitResult WaitForServerResponse(bool const* response, float mpTimeout, float spTimeout);
