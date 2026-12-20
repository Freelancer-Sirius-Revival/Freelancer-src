// net_guard.cpp -- Network guard.

#include "probe_internal.h"

namespace probe {

// ---------------------------------------------------------------------------
// Network guard
// ---------------------------------------------------------------------------
//
// Nothing a probe run does leaves this machine. The guard replaces the entry of every Winsock
// function in ws2_32.dll that names a destination or resolves a name with a jump to a check
// (inline hook), so it covers every caller: the game's modules, the system modules that do the
// sending (dpnet.dll and the DirectPlay NAT helpers dpnhupnp.dll and dpnhpast.dll, which load
// ws2_32.dll at run time) and wsock32.dll, whose exports forward to ws2_32.dll or call it.
//
// - Allowed destinations are 127.0.0.0/8, ::1, ::ffff:127.0.0.0/104 and this machine's own
//   unicast addresses (read with GetAdaptersAddresses when the guard is installed). Any other
//   destination fails with WSAEACCES: connect, WSAConnect, WSAConnectByList, WSAJoinLeaf,
//   sendto, WSASendTo, WSASendMsg, and the ConnectEx and WSASendMsg extension functions WSAIoctl
//   hands out. Broadcast addresses (255.255.255.255 and the subnets' broadcast addresses) and
//   multicast addresses are not allowed.
// - A multicast group join (setsockopt) fails with WSAEACCES.
// - Resolving any name but "localhost", this machine's own names, or a literal of an allowed
//   address fails with WSAHOST_NOT_FOUND: gethostbyname, getaddrinfo, GetAddrInfoW,
//   GetAddrInfoExA/W, WSAAsyncGetHostByName, WSAConnectByNameA/W, WSALookupServiceBeginA/W with a
//   name. A reverse lookup of an address other than loopback fails the same way: gethostbyaddr,
//   WSAAsyncGetHostByAddr, and getnameinfo and GetNameInfoW without NI_NUMERICHOST.
// - bind to the wildcard address or to an address that is neither loopback nor this machine's
//   own binds to 127.0.0.1 or ::1 instead. A bind to an own address stays: such a socket can
//   receive from the network, and every answer to another host is refused.
//
// Each refusal is logged as `net_blocked` (function, destination, calling module), each changed
// bind as `net_bind`, the own addresses and names as `net_local_addresses`, the installation as
// `net_guard` with every hooked function and its first bytes. If a function cannot be hooked the
// probe ends the process before the game reaches the network. In multiplayer roles the probe
// module is pinned so the guard lasts until the process ends; otherwise DACOM unloads the probe
// at shutdown and the guard restores the original bytes.

namespace {

using FnConnect = int(WSAAPI*)(SOCKET, const sockaddr*, int);

using FnWSAConnect = int(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS);

using FnWSAConnectByNameA = BOOL(WSAAPI*)(SOCKET, LPCSTR, LPCSTR, LPDWORD, LPSOCKADDR, LPDWORD,
                                          LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);

using FnWSAConnectByNameW = BOOL(WSAAPI*)(SOCKET, LPWSTR, LPWSTR, LPDWORD, LPSOCKADDR, LPDWORD,
                                          LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);

using FnWSAConnectByList = BOOL(WSAAPI*)(SOCKET, PSOCKET_ADDRESS_LIST, LPDWORD, LPSOCKADDR, LPDWORD,
                                         LPSOCKADDR, const timeval*, LPWSAOVERLAPPED);

using FnWSAJoinLeaf = SOCKET(WSAAPI*)(SOCKET, const sockaddr*, int, LPWSABUF, LPWSABUF, LPQOS, LPQOS,
                                      DWORD);

using FnSendTo = int(WSAAPI*)(SOCKET, const char*, int, int, const sockaddr*, int);

using FnWSASendTo = int(WSAAPI*)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int,
                                 LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);

using FnWSASendMsg = int(WSAAPI*)(SOCKET, LPWSAMSG, DWORD, LPDWORD, LPWSAOVERLAPPED,
                                  LPWSAOVERLAPPED_COMPLETION_ROUTINE);

using FnWSAIoctl = int(WSAAPI*)(SOCKET, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPWSAOVERLAPPED,
                                LPWSAOVERLAPPED_COMPLETION_ROUTINE);

using FnSetSockOpt = int(WSAAPI*)(SOCKET, int, int, const char*, int);

using FnBind = int(WSAAPI*)(SOCKET, const sockaddr*, int);

using FnGetHostByName = hostent*(WSAAPI*)(const char*);

using FnGetHostByAddr = hostent*(WSAAPI*)(const char*, int, int);

using FnGetAddrInfo = INT(WSAAPI*)(PCSTR, PCSTR, const ADDRINFOA*, PADDRINFOA*);

using FnGetAddrInfoW = INT(WSAAPI*)(PCWSTR, PCWSTR, const ADDRINFOW*, PADDRINFOW*);

using FnGetAddrInfoExA = INT(WSAAPI*)(PCSTR, PCSTR, DWORD, LPGUID, const ADDRINFOEXA*, PADDRINFOEXA*,
                                      timeval*, LPOVERLAPPED, LPLOOKUPSERVICE_COMPLETION_ROUTINE,
                                      LPHANDLE);

using FnGetAddrInfoExW = INT(WSAAPI*)(PCWSTR, PCWSTR, DWORD, LPGUID, const ADDRINFOEXW*,
                                      PADDRINFOEXW*, timeval*, LPOVERLAPPED,
                                      LPLOOKUPSERVICE_COMPLETION_ROUTINE, LPHANDLE);

using FnAsyncGetHostByName = HANDLE(WSAAPI*)(HWND, u_int, const char*, char*, int);

using FnAsyncGetHostByAddr = HANDLE(WSAAPI*)(HWND, u_int, const char*, int, int, char*, int);

using FnGetNameInfo = INT(WSAAPI*)(const SOCKADDR*, socklen_t, PCHAR, DWORD, PCHAR, DWORD, INT);

using FnGetNameInfoW = INT(WSAAPI*)(const SOCKADDR*, socklen_t, PWCHAR, DWORD, PWCHAR, DWORD, INT);

using FnLookupServiceBeginA = INT(WSAAPI*)(LPWSAQUERYSETA, DWORD, LPHANDLE);

using FnLookupServiceBeginW = INT(WSAAPI*)(LPWSAQUERYSETW, DWORD, LPHANDLE);

FnConnect g_RealConnect = nullptr;

FnWSAConnect g_RealWSAConnect = nullptr;

FnWSAConnectByNameA g_RealWSAConnectByNameA = nullptr;

FnWSAConnectByNameW g_RealWSAConnectByNameW = nullptr;

FnWSAConnectByList g_RealWSAConnectByList = nullptr;

FnWSAJoinLeaf g_RealWSAJoinLeaf = nullptr;

FnSendTo g_RealSendTo = nullptr;

FnWSASendTo g_RealWSASendTo = nullptr;

FnWSASendMsg g_RealWSASendMsg = nullptr;

FnWSAIoctl g_RealWSAIoctl = nullptr;

FnSetSockOpt g_RealSetSockOpt = nullptr;

FnBind g_RealBind = nullptr;

FnGetHostByName g_RealGetHostByName = nullptr;

FnGetHostByAddr g_RealGetHostByAddr = nullptr;

FnGetAddrInfo g_RealGetAddrInfo = nullptr;

FnGetAddrInfoW g_RealGetAddrInfoW = nullptr;

FnGetAddrInfoExA g_RealGetAddrInfoExA = nullptr;

FnGetAddrInfoExW g_RealGetAddrInfoExW = nullptr;

FnAsyncGetHostByName g_RealAsyncGetHostByName = nullptr;

FnAsyncGetHostByAddr g_RealAsyncGetHostByAddr = nullptr;

FnGetNameInfo g_RealGetNameInfo = nullptr;

FnGetNameInfoW g_RealGetNameInfoW = nullptr;

FnLookupServiceBeginA g_RealLookupServiceBeginA = nullptr;

FnLookupServiceBeginW g_RealLookupServiceBeginW = nullptr;

// Refused attempts are counted per api, destination and calling module; the first few of each
// are logged as net_blocked lines (DirectPlay repeats its LAN enumeration many times a second),
// and net_guard_summary lists every count.
constexpr LONG kNetBlockedLinesPerDestination = 5;

constexpr size_t kNetBlockedDestinationLimit = 512;

struct NetBlockedDestination {
    std::string api;
    std::string destination;
    std::string caller;
    LONG count;
};

SRWLOCK g_NetBlockedLock = SRWLOCK_INIT;

std::vector<NetBlockedDestination> g_NetBlockedDestinations;

volatile LONG g_NetBlockedCount = 0;

volatile LONG g_NetBindCount = 0;

// sockaddr_in6 without sin6_scope_id, which older callers pass.
constexpr int kMinSockaddrIn6Length = 24;

bool IsLoopbackIpv4(const in_addr& address) {
    return (ntohl(address.s_addr) >> 24) == 127;
}

bool IsLoopbackIpv6(const in6_addr& address) {
    static const uint8_t kLoopback[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    static const uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.s6_addr, kLoopback, sizeof(kLoopback)) == 0) {
        return true;
    }
    return std::memcmp(address.s6_addr, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0 &&
           address.s6_addr[12] == 127;
}

// This machine's own unicast addresses and names, read once when the guard is installed
// (GetAdaptersAddresses, GetComputerNameEx) and logged as `net_local_addresses`. Addresses are
// compared exactly; a subnet's broadcast address is not among them.
std::vector<in_addr> g_OwnIpv4;

std::vector<in6_addr> g_OwnIpv6;

std::vector<std::string> g_OwnNames;

bool IsOwnIpv4(const in_addr& address) {
    return std::any_of(g_OwnIpv4.begin(), g_OwnIpv4.end(),
                       [&address](const in_addr& own) { return own.s_addr == address.s_addr; });
}

bool IsOwnIpv6(const in6_addr& address) {
    static const uint8_t kV4MappedPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (std::memcmp(address.s6_addr, kV4MappedPrefix, sizeof(kV4MappedPrefix)) == 0) {
        in_addr v4{};
        std::memcpy(&v4, address.s6_addr + 12, sizeof(v4));
        return IsOwnIpv4(v4);
    }
    return std::any_of(g_OwnIpv6.begin(), g_OwnIpv6.end(), [&address](const in6_addr& own) {
        return std::memcmp(own.s6_addr, address.s6_addr, sizeof(own.s6_addr)) == 0;
    });
}

void ReadOwnAddresses() {
    ULONG size = 32 * 1024;
    std::vector<unsigned char> buffer;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 3 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer.resize(size);
        rc = GetAdaptersAddresses(AF_UNSPEC,
                                  GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
    }
    std::string ipv4;
    std::string ipv6;
    char text[INET6_ADDRSTRLEN] = {};
    if (rc == NO_ERROR) {
        for (auto* adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); adapter != nullptr;
             adapter = adapter->Next) {
            for (auto* unicast = adapter->FirstUnicastAddress; unicast != nullptr; unicast = unicast->Next) {
                const sockaddr* address = unicast->Address.lpSockaddr;
                if (address->sa_family == AF_INET) {
                    const in_addr v4 = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
                    if (!IsLoopbackIpv4(v4) && !IsOwnIpv4(v4)) {
                        g_OwnIpv4.push_back(v4);
                        inet_ntop(AF_INET, &v4, text, sizeof(text));
                        ipv4 += std::string(ipv4.empty() ? "\"" : ",\"") + text + "\"";
                    }
                } else if (address->sa_family == AF_INET6) {
                    const in6_addr v6 = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
                    if (!IsLoopbackIpv6(v6) && !IsOwnIpv6(v6)) {
                        g_OwnIpv6.push_back(v6);
                        inet_ntop(AF_INET6, &v6, text, sizeof(text));
                        ipv6 += std::string(ipv6.empty() ? "\"" : ",\"") + text + "\"";
                    }
                }
            }
        }
    }
    std::string names;
    for (COMPUTER_NAME_FORMAT format :
         {ComputerNameDnsHostname, ComputerNameDnsFullyQualified, ComputerNameNetBIOS}) {
        char name[256] = {};
        DWORD length = sizeof(name);
        if (!GetComputerNameExA(format, name, &length) || length == 0) {
            continue;
        }
        const std::string lower = ToLower(name);
        if (std::find(g_OwnNames.begin(), g_OwnNames.end(), lower) == g_OwnNames.end()) {
            g_OwnNames.push_back(lower);
            names += std::string(names.empty() ? "\"" : ",\"") + JsonEscape(lower) + "\"";
        }
    }
    WriteLogLine("\"event\":\"net_local_addresses\",\"ok\":" + std::string(rc == NO_ERROR ? "true" : "false") +
                 ",\"ipv4\":[" + ipv4 + "],\"ipv6\":[" + ipv6 + "],\"names\":[" + names + "]");
}

// A null address (connected socket) and AF_UNSPEC (dissolves a datagram association) name no
// destination.
bool IsLocalDestination(const sockaddr* address, int length) {
    if (address == nullptr) {
        return true;
    }
    if (length < static_cast<int>(sizeof(address->sa_family))) {
        return false;
    }
    switch (address->sa_family) {
    case AF_UNSPEC:
        return true;
    case AF_INET: {
        if (length < static_cast<int>(sizeof(sockaddr_in))) {
            return false;
        }
        const in_addr& v4 = reinterpret_cast<const sockaddr_in*>(address)->sin_addr;
        return IsLoopbackIpv4(v4) || IsOwnIpv4(v4);
    }
    case AF_INET6: {
        if (length < kMinSockaddrIn6Length) {
            return false;
        }
        const in6_addr& v6 = reinterpret_cast<const sockaddr_in6*>(address)->sin6_addr;
        return IsLoopbackIpv6(v6) || IsOwnIpv6(v6);
    }
    default:
        return false;
    }
}

std::string FormatSockaddr(const sockaddr* address, int length) {
    if (address == nullptr) {
        return "(none)";
    }
    char text[INET6_ADDRSTRLEN] = {};
    if (address->sa_family == AF_INET && length >= static_cast<int>(sizeof(sockaddr_in))) {
        const auto* in4 = reinterpret_cast<const sockaddr_in*>(address);
        inet_ntop(AF_INET, &in4->sin_addr, text, sizeof(text));
        return std::string(text) + ":" + std::to_string(ntohs(in4->sin_port));
    }
    if (address->sa_family == AF_INET6 && length >= kMinSockaddrIn6Length) {
        const auto* in6 = reinterpret_cast<const sockaddr_in6*>(address);
        inet_ntop(AF_INET6, &in6->sin6_addr, text, sizeof(text));
        return "[" + std::string(text) + "]:" + std::to_string(ntohs(in6->sin6_port));
    }
    return "family " + std::to_string(address->sa_family) + " length " + std::to_string(length);
}

std::string FormatRawAddress(const char* address, int length, int family) {
    char text[INET6_ADDRSTRLEN] = {};
    if (address != nullptr && family == AF_INET && length >= 4) {
        inet_ntop(AF_INET, address, text, sizeof(text));
        return text;
    }
    if (address != nullptr && family == AF_INET6 && length >= 16) {
        inet_ntop(AF_INET6, address, text, sizeof(text));
        return text;
    }
    return "family " + std::to_string(family) + " length " + std::to_string(length);
}

bool IsLocalRawAddress(const char* address, int length, int family) {
    if (address == nullptr) {
        return false;
    }
    if (family == AF_INET && length >= 4) {
        return IsLoopbackIpv4(*reinterpret_cast<const in_addr*>(address));
    }
    if (family == AF_INET6 && length >= 16) {
        return IsLoopbackIpv6(*reinterpret_cast<const in6_addr*>(address));
    }
    return false;
}

// "localhost", this machine's own names (Windows answers them from its own address list), and
// literals of loopback or own addresses; every other name would need a resolver.
bool IsLocalHostName(const std::string& rawName) {
    std::string name = ToLower(Trim(rawName));
    if (!name.empty() && name.back() == '.') {
        name.pop_back();
    }
    if (name == "localhost" || std::find(g_OwnNames.begin(), g_OwnNames.end(), name) != g_OwnNames.end()) {
        return true;
    }
    in_addr v4{};
    if (inet_pton(AF_INET, name.c_str(), &v4) == 1) {
        return IsLoopbackIpv4(v4) || IsOwnIpv4(v4);
    }
    if (name.size() > 2 && name.front() == '[' && name.back() == ']') {
        name = name.substr(1, name.size() - 2);
    }
    in6_addr v6{};
    if (inet_pton(AF_INET6, name.c_str(), &v6) == 1) {
        return IsLoopbackIpv6(v6) || IsOwnIpv6(v6);
    }
    return false;
}

void LogNetBlocked(const char* api, const char* kind, const std::string& destination,
                   const void* returnAddress) {
    InterlockedIncrement(&g_NetBlockedCount);
    const std::string caller = ToLower(ModuleNameOfAddress(returnAddress));
    const std::string shortDestination = destination.substr(0, 256);
    LONG seen = 0;
    AcquireSRWLockExclusive(&g_NetBlockedLock);
    auto entry = std::find_if(g_NetBlockedDestinations.begin(), g_NetBlockedDestinations.end(),
                              [&](const NetBlockedDestination& d) {
                                  return d.api == api && d.destination == shortDestination && d.caller == caller;
                              });
    if (entry != g_NetBlockedDestinations.end()) {
        seen = ++entry->count;
    } else if (g_NetBlockedDestinations.size() < kNetBlockedDestinationLimit) {
        g_NetBlockedDestinations.push_back({api, shortDestination, caller, 1});
        seen = 1;
    }
    ReleaseSRWLockExclusive(&g_NetBlockedLock);
    if (seen == 0 || seen > kNetBlockedLinesPerDestination) {
        return;
    }
    WriteLogLine("\"event\":\"net_blocked\",\"api\":\"" + std::string(api) + "\",\"kind\":\"" + kind +
                 "\",\"dest\":\"" + JsonEscape(shortDestination) + "\",\"caller\":\"" +
                 JsonEscape(caller) + "\"");
}

// The first allowed use of each pair of local socket address and destination is logged as
// `net_allowed` (`from` is the socket's own address); the summary lists every pair with its
// count and the times of its first and last use.
struct NetAllowedPair {
    std::string key;
    std::string api;
    std::string from;
    std::string destination;
    unsigned long count;
    double first;
    double last;
};

constexpr size_t kNetAllowedLogLimit = 256;

SRWLOCK g_NetAllowedLock = SRWLOCK_INIT;

std::vector<NetAllowedPair> g_NetAllowedPairs;

volatile LONG g_NetAllowedCount = 0;

void NoteAllowedDestination(SOCKET s, const char* api, const sockaddr* address, int length,
                            const void* returnAddress) {
    if (address == nullptr || length < static_cast<int>(sizeof(address->sa_family)) ||
        address->sa_family == AF_UNSPEC) {
        return;
    }
    InterlockedIncrement(&g_NetAllowedCount);
    const std::string destination = FormatSockaddr(address, length);
    sockaddr_storage local = {};
    int localLength = sizeof(local);
    const std::string from = getsockname(s, reinterpret_cast<sockaddr*>(&local), &localLength) == 0
                                 ? FormatSockaddr(reinterpret_cast<const sockaddr*>(&local), localLength)
                                 : std::string("unbound");
    const std::string key = std::string(api) + " " + from + " " + destination;
    const double now = ElapsedSec();
    bool fresh = false;
    AcquireSRWLockExclusive(&g_NetAllowedLock);
    const auto known = std::find_if(g_NetAllowedPairs.begin(), g_NetAllowedPairs.end(),
                                    [&key](const NetAllowedPair& pair) { return pair.key == key; });
    if (known != g_NetAllowedPairs.end()) {
        ++known->count;
        known->last = now;
    } else if (g_NetAllowedPairs.size() < kNetAllowedLogLimit) {
        g_NetAllowedPairs.push_back({key, api, from, destination, 1, now, now});
        fresh = true;
    }
    ReleaseSRWLockExclusive(&g_NetAllowedLock);
    if (fresh) {
        WriteLogLine("\"event\":\"net_allowed\",\"api\":\"" + std::string(api) + "\",\"from\":\"" +
                     JsonEscape(from) + "\",\"dest\":\"" + JsonEscape(destination) + "\",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(returnAddress))) + "\"");
    }
}

int RefuseSocketCall(const char* api, const char* kind, const std::string& destination,
                     const void* returnAddress) {
    LogNetBlocked(api, kind, destination, returnAddress);
    WSASetLastError(WSAEACCES);
    return SOCKET_ERROR;
}

void RefuseLookup(const char* api, const std::string& name, const void* returnAddress) {
    LogNetBlocked(api, "resolve", name, returnAddress);
    WSASetLastError(WSAHOST_NOT_FOUND);
}

std::string NameOrOwnHost(const char* name) {
    return name != nullptr ? std::string(name) : std::string("(this computer)");
}

std::string NameOrOwnHost(const wchar_t* name) {
    return name != nullptr ? WideToUtf8(name) : std::string("(this computer)");
}

int WSAAPI GuardConnect(SOCKET s, const sockaddr* name, int nameLength) {
    if (!IsLocalDestination(name, nameLength)) {
        return RefuseSocketCall("connect", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "connect", name, nameLength, _ReturnAddress());
    return g_RealConnect(s, name, nameLength);
}

int WSAAPI GuardWSAConnect(SOCKET s, const sockaddr* name, int nameLength, LPWSABUF callerData,
                           LPWSABUF calleeData, LPQOS sqos, LPQOS gqos) {
    if (!IsLocalDestination(name, nameLength)) {
        return RefuseSocketCall("WSAConnect", "connect", FormatSockaddr(name, nameLength),
                                _ReturnAddress());
    }
    NoteAllowedDestination(s, "WSAConnect", name, nameLength, _ReturnAddress());
    return g_RealWSAConnect(s, name, nameLength, callerData, calleeData, sqos, gqos);
}

BOOL WSAAPI GuardWSAConnectByNameA(SOCKET s, LPCSTR nodeName, LPCSTR serviceName,
                                   LPDWORD localLength, LPSOCKADDR localAddress,
                                   LPDWORD remoteLength, LPSOCKADDR remoteAddress,
                                   const timeval* timeout, LPWSAOVERLAPPED reserved) {
    if (nodeName == nullptr || !IsLocalHostName(nodeName)) {
        RefuseLookup("WSAConnectByNameA", NameOrOwnHost(nodeName), _ReturnAddress());
        return FALSE;
    }
    return g_RealWSAConnectByNameA(s, nodeName, serviceName, localLength, localAddress, remoteLength,
                                   remoteAddress, timeout, reserved);
}

BOOL WSAAPI GuardWSAConnectByNameW(SOCKET s, LPWSTR nodeName, LPWSTR serviceName,
                                   LPDWORD localLength, LPSOCKADDR localAddress,
                                   LPDWORD remoteLength, LPSOCKADDR remoteAddress,
                                   const timeval* timeout, LPWSAOVERLAPPED reserved) {
    if (nodeName == nullptr || !IsLocalHostName(WideToUtf8(nodeName))) {
        RefuseLookup("WSAConnectByNameW", NameOrOwnHost(nodeName), _ReturnAddress());
        return FALSE;
    }
    return g_RealWSAConnectByNameW(s, nodeName, serviceName, localLength, localAddress, remoteLength,
                                   remoteAddress, timeout, reserved);
}

BOOL WSAAPI GuardWSAConnectByList(SOCKET s, PSOCKET_ADDRESS_LIST list, LPDWORD localLength,
                                  LPSOCKADDR localAddress, LPDWORD remoteLength,
                                  LPSOCKADDR remoteAddress, const timeval* timeout,
                                  LPWSAOVERLAPPED reserved) {
    if (list != nullptr) {
        for (INT i = 0; i < list->iAddressCount; ++i) {
            const SOCKET_ADDRESS& entry = list->Address[i];
            if (!IsLocalDestination(entry.lpSockaddr, entry.iSockaddrLength)) {
                RefuseSocketCall("WSAConnectByList", "connect",
                                 FormatSockaddr(entry.lpSockaddr, entry.iSockaddrLength),
                                 _ReturnAddress());
                return FALSE;
            }
        }
    }
    return g_RealWSAConnectByList(s, list, localLength, localAddress, remoteLength, remoteAddress,
                                  timeout, reserved);
}

SOCKET WSAAPI GuardWSAJoinLeaf(SOCKET s, const sockaddr* name, int nameLength, LPWSABUF callerData,
                               LPWSABUF calleeData, LPQOS sqos, LPQOS gqos, DWORD flags) {
    if (!IsLocalDestination(name, nameLength)) {
        RefuseSocketCall("WSAJoinLeaf", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
        return INVALID_SOCKET;
    }
    return g_RealWSAJoinLeaf(s, name, nameLength, callerData, calleeData, sqos, gqos, flags);
}

int WSAAPI GuardSendTo(SOCKET s, const char* buffer, int length, int flags, const sockaddr* to,
                       int toLength) {
    if (!IsLocalDestination(to, toLength)) {
        return RefuseSocketCall("sendto", "send", FormatSockaddr(to, toLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "sendto", to, toLength, _ReturnAddress());
    return g_RealSendTo(s, buffer, length, flags, to, toLength);
}

int WSAAPI GuardWSASendTo(SOCKET s, LPWSABUF buffers, DWORD bufferCount, LPDWORD sent, DWORD flags,
                          const sockaddr* to, int toLength, LPWSAOVERLAPPED overlapped,
                          LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (!IsLocalDestination(to, toLength)) {
        return RefuseSocketCall("WSASendTo", "send", FormatSockaddr(to, toLength), _ReturnAddress());
    }
    NoteAllowedDestination(s, "WSASendTo", to, toLength, _ReturnAddress());
    return g_RealWSASendTo(s, buffers, bufferCount, sent, flags, to, toLength, overlapped, completion);
}

int WSAAPI GuardWSASendMsg(SOCKET s, LPWSAMSG message, DWORD flags, LPDWORD sent,
                           LPWSAOVERLAPPED overlapped, LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (message != nullptr && !IsLocalDestination(message->name, message->namelen)) {
        return RefuseSocketCall("WSASendMsg", "send", FormatSockaddr(message->name, message->namelen),
                                _ReturnAddress());
    }
    if (message != nullptr) {
        NoteAllowedDestination(s, "WSASendMsg", message->name, message->namelen, _ReturnAddress());
    }
    return g_RealWSASendMsg(s, message, flags, sent, overlapped, completion);
}

// The extension functions belong to the socket's provider; the wrappers ask for the real one
// on every call.
template <typename Fn>
Fn RealExtensionFunction(SOCKET s, GUID id) {
    Fn function = nullptr;
    DWORD bytes = 0;
    if (g_RealWSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &id, sizeof(id), &function,
                       sizeof(function), &bytes, nullptr, nullptr) != 0) {
        return nullptr;
    }
    return function;
}

BOOL PASCAL GuardConnectEx(SOCKET s, const sockaddr* name, int nameLength, PVOID sendBuffer,
                           DWORD sendLength, LPDWORD sent, LPOVERLAPPED overlapped) {
    if (!IsLocalDestination(name, nameLength)) {
        RefuseSocketCall("ConnectEx", "connect", FormatSockaddr(name, nameLength), _ReturnAddress());
        return FALSE;
    }
    const LPFN_CONNECTEX real = RealExtensionFunction<LPFN_CONNECTEX>(s, WSAID_CONNECTEX);
    if (real == nullptr) {
        return FALSE;
    }
    NoteAllowedDestination(s, "ConnectEx", name, nameLength, _ReturnAddress());
    return real(s, name, nameLength, sendBuffer, sendLength, sent, overlapped);
}

INT PASCAL GuardSendMsgExtension(SOCKET s, LPWSAMSG message, DWORD flags, LPDWORD sent,
                                 LPWSAOVERLAPPED overlapped,
                                 LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    if (message != nullptr && !IsLocalDestination(message->name, message->namelen)) {
        return RefuseSocketCall("WSASendMsg (extension)", "send",
                                FormatSockaddr(message->name, message->namelen), _ReturnAddress());
    }
    const LPFN_WSASENDMSG real = RealExtensionFunction<LPFN_WSASENDMSG>(s, WSAID_WSASENDMSG);
    if (real == nullptr) {
        return SOCKET_ERROR;
    }
    if (message != nullptr) {
        NoteAllowedDestination(s, "WSASendMsg (extension)", message->name, message->namelen,
                               _ReturnAddress());
    }
    return real(s, message, flags, sent, overlapped, completion);
}

int WSAAPI GuardWSAIoctl(SOCKET s, DWORD code, LPVOID input, DWORD inputLength, LPVOID output,
                         DWORD outputLength, LPDWORD returned, LPWSAOVERLAPPED overlapped,
                         LPWSAOVERLAPPED_COMPLETION_ROUTINE completion) {
    const int result = g_RealWSAIoctl(s, code, input, inputLength, output, outputLength, returned,
                                      overlapped, completion);
    if (result != 0 || code != SIO_GET_EXTENSION_FUNCTION_POINTER || input == nullptr ||
        inputLength < sizeof(GUID) || output == nullptr || outputLength < sizeof(void*)) {
        return result;
    }
    const GUID& id = *static_cast<const GUID*>(input);
    const GUID connectEx = WSAID_CONNECTEX;
    const GUID sendMsg = WSAID_WSASENDMSG;
    if (IsEqualGUID(id, connectEx)) {
        *static_cast<LPFN_CONNECTEX*>(output) = &GuardConnectEx;
    } else if (IsEqualGUID(id, sendMsg)) {
        *static_cast<LPFN_WSASENDMSG*>(output) = &GuardSendMsgExtension;
    }
    return result;
}

bool IsMulticastJoin(int level, int option) {
    if (level == IPPROTO_IP) {
        return option == IP_ADD_MEMBERSHIP || option == IP_ADD_SOURCE_MEMBERSHIP ||
               option == MCAST_JOIN_GROUP || option == MCAST_JOIN_SOURCE_GROUP;
    }
    if (level == IPPROTO_IPV6) {
        return option == IPV6_ADD_MEMBERSHIP || option == MCAST_JOIN_GROUP ||
               option == MCAST_JOIN_SOURCE_GROUP;
    }
    return false;
}

int WSAAPI GuardSetSockOpt(SOCKET s, int level, int option, const char* value, int valueLength) {
    if (IsMulticastJoin(level, option)) {
        std::string group = "group";
        if (level == IPPROTO_IP && option == IP_ADD_MEMBERSHIP && value != nullptr &&
            valueLength >= static_cast<int>(sizeof(ip_mreq))) {
            group = FormatRawAddress(value, 4, AF_INET);
        } else if (level == IPPROTO_IPV6 && option == IPV6_ADD_MEMBERSHIP && value != nullptr &&
                   valueLength >= static_cast<int>(sizeof(ipv6_mreq))) {
            group = FormatRawAddress(value, 16, AF_INET6);
        }
        return RefuseSocketCall("setsockopt", "multicast_join", group, _ReturnAddress());
    }
    return g_RealSetSockOpt(s, level, option, value, valueLength);
}

int WSAAPI GuardBind(SOCKET s, const sockaddr* name, int nameLength) {
    if (name != nullptr && name->sa_family == AF_INET &&
        nameLength >= static_cast<int>(sizeof(sockaddr_in)) &&
        !IsLoopbackIpv4(reinterpret_cast<const sockaddr_in*>(name)->sin_addr) &&
        !IsOwnIpv4(reinterpret_cast<const sockaddr_in*>(name)->sin_addr)) {
        sockaddr_in local = *reinterpret_cast<const sockaddr_in*>(name);
        local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        InterlockedIncrement(&g_NetBindCount);
        const int result = g_RealBind(s, reinterpret_cast<sockaddr*>(&local), sizeof(local));
        const int error = result == 0 ? 0 : WSAGetLastError();
        WriteLogLine("\"event\":\"net_bind\",\"from\":\"" + FormatSockaddr(name, nameLength) +
                     "\",\"to\":\"" + FormatSockaddr(reinterpret_cast<sockaddr*>(&local), sizeof(local)) +
                     "\",\"error\":" + std::to_string(error) + ",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(_ReturnAddress()))) + "\"");
        WSASetLastError(error);
        return result;
    }
    if (name != nullptr && name->sa_family == AF_INET6 && nameLength >= kMinSockaddrIn6Length &&
        !IsLoopbackIpv6(reinterpret_cast<const sockaddr_in6*>(name)->sin6_addr) &&
        !IsOwnIpv6(reinterpret_cast<const sockaddr_in6*>(name)->sin6_addr)) {
        sockaddr_in6 local{};
        const int length = (std::min)(nameLength, static_cast<int>(sizeof(local)));
        std::memcpy(&local, name, static_cast<size_t>(length));
        std::memset(&local.sin6_addr, 0, sizeof(local.sin6_addr));
        local.sin6_addr.s6_addr[15] = 1;
        local.sin6_scope_id = 0;
        InterlockedIncrement(&g_NetBindCount);
        const int result = g_RealBind(s, reinterpret_cast<sockaddr*>(&local), length);
        const int error = result == 0 ? 0 : WSAGetLastError();
        WriteLogLine("\"event\":\"net_bind\",\"from\":\"" + FormatSockaddr(name, nameLength) +
                     "\",\"to\":\"" + FormatSockaddr(reinterpret_cast<sockaddr*>(&local), length) +
                     "\",\"error\":" + std::to_string(error) + ",\"caller\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(_ReturnAddress()))) + "\"");
        WSASetLastError(error);
        return result;
    }
    return g_RealBind(s, name, nameLength);
}

hostent* WSAAPI GuardGetHostByName(const char* name) {
    if (name == nullptr || !IsLocalHostName(name)) {
        RefuseLookup("gethostbyname", NameOrOwnHost(name), _ReturnAddress());
        return nullptr;
    }
    return g_RealGetHostByName(name);
}

hostent* WSAAPI GuardGetHostByAddr(const char* address, int length, int family) {
    if (!IsLocalRawAddress(address, length, family)) {
        RefuseLookup("gethostbyaddr", FormatRawAddress(address, length, family), _ReturnAddress());
        return nullptr;
    }
    return g_RealGetHostByAddr(address, length, family);
}

// A null node name asks for this computer's wildcard or loopback addresses, which needs no
// resolver.
INT WSAAPI GuardGetAddrInfo(PCSTR node, PCSTR service, const ADDRINFOA* hints, PADDRINFOA* result) {
    if (node != nullptr && !IsLocalHostName(node)) {
        RefuseLookup("getaddrinfo", node, _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfo(node, service, hints, result);
}

INT WSAAPI GuardGetAddrInfoW(PCWSTR node, PCWSTR service, const ADDRINFOW* hints, PADDRINFOW* result) {
    if (node != nullptr && !IsLocalHostName(WideToUtf8(node))) {
        RefuseLookup("GetAddrInfoW", WideToUtf8(node), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoW(node, service, hints, result);
}

INT WSAAPI GuardGetAddrInfoExA(PCSTR name, PCSTR service, DWORD nameSpace, LPGUID providerId,
                               const ADDRINFOEXA* hints, PADDRINFOEXA* result, timeval* timeout,
                               LPOVERLAPPED overlapped,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE completion, LPHANDLE handle) {
    if (name != nullptr && !IsLocalHostName(name)) {
        RefuseLookup("GetAddrInfoExA", name, _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoExA(name, service, nameSpace, providerId, hints, result, timeout,
                                overlapped, completion, handle);
}

INT WSAAPI GuardGetAddrInfoExW(PCWSTR name, PCWSTR service, DWORD nameSpace, LPGUID providerId,
                               const ADDRINFOEXW* hints, PADDRINFOEXW* result, timeval* timeout,
                               LPOVERLAPPED overlapped,
                               LPLOOKUPSERVICE_COMPLETION_ROUTINE completion, LPHANDLE handle) {
    if (name != nullptr && !IsLocalHostName(WideToUtf8(name))) {
        RefuseLookup("GetAddrInfoExW", WideToUtf8(name), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetAddrInfoExW(name, service, nameSpace, providerId, hints, result, timeout,
                                overlapped, completion, handle);
}

HANDLE WSAAPI GuardAsyncGetHostByName(HWND window, u_int message, const char* name, char* buffer,
                                      int bufferLength) {
    if (name == nullptr || !IsLocalHostName(name)) {
        RefuseLookup("WSAAsyncGetHostByName", NameOrOwnHost(name), _ReturnAddress());
        return nullptr;
    }
    return g_RealAsyncGetHostByName(window, message, name, buffer, bufferLength);
}

HANDLE WSAAPI GuardAsyncGetHostByAddr(HWND window, u_int message, const char* address, int length,
                                      int family, char* buffer, int bufferLength) {
    if (!IsLocalRawAddress(address, length, family)) {
        RefuseLookup("WSAAsyncGetHostByAddr", FormatRawAddress(address, length, family),
                     _ReturnAddress());
        return nullptr;
    }
    return g_RealAsyncGetHostByAddr(window, message, address, length, family, buffer, bufferLength);
}

// Only a host name wanted without NI_NUMERICHOST needs a resolver.
bool NeedsReverseLookup(const SOCKADDR* address, socklen_t length, DWORD hostLength, INT flags) {
    return hostLength != 0 && (flags & NI_NUMERICHOST) == 0 && !IsLocalDestination(address, length);
}

INT WSAAPI GuardGetNameInfo(const SOCKADDR* address, socklen_t length, PCHAR host, DWORD hostLength,
                            PCHAR service, DWORD serviceLength, INT flags) {
    if (host != nullptr && NeedsReverseLookup(address, length, hostLength, flags)) {
        RefuseLookup("getnameinfo", FormatSockaddr(address, length), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetNameInfo(address, length, host, hostLength, service, serviceLength, flags);
}

INT WSAAPI GuardGetNameInfoW(const SOCKADDR* address, socklen_t length, PWCHAR host,
                             DWORD hostLength, PWCHAR service, DWORD serviceLength, INT flags) {
    if (host != nullptr && NeedsReverseLookup(address, length, hostLength, flags)) {
        RefuseLookup("GetNameInfoW", FormatSockaddr(address, length), _ReturnAddress());
        return WSAHOST_NOT_FOUND;
    }
    return g_RealGetNameInfoW(address, length, host, hostLength, service, serviceLength, flags);
}

// A query without a service instance name (network list, provider enumeration) names no host.
INT WSAAPI GuardLookupServiceBeginA(LPWSAQUERYSETA query, DWORD flags, LPHANDLE lookup) {
#pragma warning(suppress : 4996)  // the ANSI query set is deprecated, still exported
    const char* name = query != nullptr ? query->lpszServiceInstanceName : nullptr;
    if (name != nullptr && *name != '\0' && !IsLocalHostName(name)) {
        RefuseLookup("WSALookupServiceBeginA", name, _ReturnAddress());
        return SOCKET_ERROR;
    }
    return g_RealLookupServiceBeginA(query, flags, lookup);
}

INT WSAAPI GuardLookupServiceBeginW(LPWSAQUERYSETW query, DWORD flags, LPHANDLE lookup) {
    const wchar_t* name = query != nullptr ? query->lpszServiceInstanceName : nullptr;
    if (name != nullptr && *name != L'\0' && !IsLocalHostName(WideToUtf8(name))) {
        RefuseLookup("WSALookupServiceBeginW", WideToUtf8(name), _ReturnAddress());
        return SOCKET_ERROR;
    }
    return g_RealLookupServiceBeginW(query, flags, lookup);
}

struct NetGuardHook {
    const char* name;
    void* replacement;
    void** original;
    uint8_t* target;
    uint8_t savedBytes[8];
    size_t savedLength;
    uint8_t* savedAt;
};

NetGuardHook g_NetGuardHooks[] = {
    {"connect", reinterpret_cast<void*>(&GuardConnect), reinterpret_cast<void**>(&g_RealConnect)},
    {"WSAConnect", reinterpret_cast<void*>(&GuardWSAConnect), reinterpret_cast<void**>(&g_RealWSAConnect)},
    {"WSAConnectByNameA", reinterpret_cast<void*>(&GuardWSAConnectByNameA),
     reinterpret_cast<void**>(&g_RealWSAConnectByNameA)},
    {"WSAConnectByNameW", reinterpret_cast<void*>(&GuardWSAConnectByNameW),
     reinterpret_cast<void**>(&g_RealWSAConnectByNameW)},
    {"WSAConnectByList", reinterpret_cast<void*>(&GuardWSAConnectByList),
     reinterpret_cast<void**>(&g_RealWSAConnectByList)},
    {"WSAJoinLeaf", reinterpret_cast<void*>(&GuardWSAJoinLeaf), reinterpret_cast<void**>(&g_RealWSAJoinLeaf)},
    {"sendto", reinterpret_cast<void*>(&GuardSendTo), reinterpret_cast<void**>(&g_RealSendTo)},
    {"WSASendTo", reinterpret_cast<void*>(&GuardWSASendTo), reinterpret_cast<void**>(&g_RealWSASendTo)},
    {"WSASendMsg", reinterpret_cast<void*>(&GuardWSASendMsg), reinterpret_cast<void**>(&g_RealWSASendMsg)},
    {"WSAIoctl", reinterpret_cast<void*>(&GuardWSAIoctl), reinterpret_cast<void**>(&g_RealWSAIoctl)},
    {"setsockopt", reinterpret_cast<void*>(&GuardSetSockOpt), reinterpret_cast<void**>(&g_RealSetSockOpt)},
    {"bind", reinterpret_cast<void*>(&GuardBind), reinterpret_cast<void**>(&g_RealBind)},
    {"gethostbyname", reinterpret_cast<void*>(&GuardGetHostByName),
     reinterpret_cast<void**>(&g_RealGetHostByName)},
    {"gethostbyaddr", reinterpret_cast<void*>(&GuardGetHostByAddr),
     reinterpret_cast<void**>(&g_RealGetHostByAddr)},
    {"getaddrinfo", reinterpret_cast<void*>(&GuardGetAddrInfo), reinterpret_cast<void**>(&g_RealGetAddrInfo)},
    {"GetAddrInfoW", reinterpret_cast<void*>(&GuardGetAddrInfoW), reinterpret_cast<void**>(&g_RealGetAddrInfoW)},
    {"GetAddrInfoExA", reinterpret_cast<void*>(&GuardGetAddrInfoExA),
     reinterpret_cast<void**>(&g_RealGetAddrInfoExA)},
    {"GetAddrInfoExW", reinterpret_cast<void*>(&GuardGetAddrInfoExW),
     reinterpret_cast<void**>(&g_RealGetAddrInfoExW)},
    {"WSAAsyncGetHostByName", reinterpret_cast<void*>(&GuardAsyncGetHostByName),
     reinterpret_cast<void**>(&g_RealAsyncGetHostByName)},
    {"WSAAsyncGetHostByAddr", reinterpret_cast<void*>(&GuardAsyncGetHostByAddr),
     reinterpret_cast<void**>(&g_RealAsyncGetHostByAddr)},
    {"getnameinfo", reinterpret_cast<void*>(&GuardGetNameInfo), reinterpret_cast<void**>(&g_RealGetNameInfo)},
    {"GetNameInfoW", reinterpret_cast<void*>(&GuardGetNameInfoW), reinterpret_cast<void**>(&g_RealGetNameInfoW)},
    {"WSALookupServiceBeginA", reinterpret_cast<void*>(&GuardLookupServiceBeginA),
     reinterpret_cast<void**>(&g_RealLookupServiceBeginA)},
    {"WSALookupServiceBeginW", reinterpret_cast<void*>(&GuardLookupServiceBeginW),
     reinterpret_cast<void**>(&g_RealLookupServiceBeginW)},
};

uint8_t* g_TrampolineArena = nullptr;

size_t g_TrampolineArenaUsed = 0;

constexpr size_t kTrampolineArenaSize = 4096;

constexpr size_t kTrampolineSlotSize = 32;

constexpr size_t kJumpLength = 5;

uint8_t* AllocateTrampoline() {
    if (g_TrampolineArena == nullptr) {
        g_TrampolineArena = static_cast<uint8_t*>(VirtualAlloc(
            nullptr, kTrampolineArenaSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (g_TrampolineArena == nullptr) {
            return nullptr;
        }
        std::memset(g_TrampolineArena, 0xCC, kTrampolineArenaSize);
    }
    if (g_TrampolineArenaUsed + kTrampolineSlotSize > kTrampolineArenaSize) {
        return nullptr;
    }
    uint8_t* slot = g_TrampolineArena + g_TrampolineArenaUsed;
    g_TrampolineArenaUsed += kTrampolineSlotSize;
    return slot;
}

int32_t RelativeOffset(const uint8_t* instructionEnd, const void* destination) {
    return static_cast<int32_t>(reinterpret_cast<uintptr_t>(destination) -
                                reinterpret_cast<uintptr_t>(instructionEnd));
}

// The bytes after an opcode taken by its ModRM operand (ModRM, SIB, displacement), 32-bit
// addressing.
size_t ModRmLength(const uint8_t* modRm) {
    const uint8_t mod = static_cast<uint8_t>(modRm[0] >> 6);
    const uint8_t rm = static_cast<uint8_t>(modRm[0] & 7);
    if (mod == 3) {
        return 1;
    }
    size_t length = 1;
    if (rm == 4) {
        length += 1;
        if (mod == 0 && (modRm[1] & 7) == 5) {
            length += 4;
        }
    } else if (mod == 0 && rm == 5) {
        length += 4;
    }
    if (mod == 1) {
        length += 1;
    } else if (mod == 2) {
        length += 4;
    }
    return length;
}

// Length of a function-entry instruction that still works when copied to the trampoline
// (relative is set for a call or jump whose rel32 operand needs adjusting); 0 for anything the
// guard does not move.
size_t MovableInstructionLength(const uint8_t* code, bool& relative) {
    relative = false;
    size_t prefixes = 0;
    bool operandSize16 = false;
    while (prefixes < 2 && (code[prefixes] == 0x64 || code[prefixes] == 0x65 || code[prefixes] == 0x66)) {
        operandSize16 = operandSize16 || code[prefixes] == 0x66;
        ++prefixes;
    }
    const uint8_t* op = code + prefixes;
    if (op[0] >= 0x50 && op[0] <= 0x5F) {  // push / pop register
        return prefixes + 1;
    }
    if (op[0] >= 0xB8 && op[0] <= 0xBF) {  // mov register, immediate
        return prefixes + (operandSize16 ? 3 : 5);
    }
    switch (op[0]) {
    case 0x90:  // nop
        return prefixes + 1;
    case 0x6A:  // push imm8
        return prefixes + 2;
    case 0x68:  // push imm32
        return prefixes + 5;
    case 0xA1:  // mov eax, [moffs32]
    case 0xA3:  // mov [moffs32], eax
        return prefixes + 5;
    case 0xE8:  // call rel32
    case 0xE9:  // jmp rel32
        if (prefixes != 0) {
            return 0;
        }
        relative = true;
        return 5;
    case 0x01: case 0x03: case 0x09: case 0x0B: case 0x21: case 0x23: case 0x29: case 0x2B:
    case 0x31: case 0x33: case 0x39: case 0x3B: case 0x84: case 0x85: case 0x87: case 0x88:
    case 0x89: case 0x8A: case 0x8B: case 0x8D:
        return prefixes + 1 + ModRmLength(op + 1);
    case 0x80: case 0x83: case 0xC6:  // group 1 / mov with imm8
        return prefixes + 1 + ModRmLength(op + 1) + 1;
    case 0x81: case 0xC7:  // group 1 / mov with imm32
        return prefixes + 1 + ModRmLength(op + 1) + (operandSize16 ? 2 : 4);
    case 0xFF: {  // inc, dec, call, jmp, push r/m: absolute or register operand
        const uint8_t reg = static_cast<uint8_t>((op[1] >> 3) & 7);
        if (reg == 7) {
            return 0;
        }
        return prefixes + 1 + ModRmLength(op + 1);
    }
    default:
        return 0;
    }
}

bool WriteCode(uint8_t* at, const uint8_t* bytes, size_t length) {
    DWORD oldProtect = 0;
    if (!VirtualProtect(at, length, PAGE_EXECUTE_READWRITE, &oldProtect)) {
        return false;
    }
    std::memcpy(at, bytes, length);
    DWORD ignored = 0;
    VirtualProtect(at, length, oldProtect, &ignored);
    FlushInstructionCache(GetCurrentProcess(), at, length);
    return true;
}

std::string HexBytes(const uint8_t* bytes, size_t length) {
    static const char kDigits[] = "0123456789abcdef";
    std::string out;
    for (size_t i = 0; i < length; ++i) {
        out.push_back(kDigits[bytes[i] >> 4]);
        out.push_back(kDigits[bytes[i] & 15]);
    }
    return out;
}

// A hot-patchable entry (mov edi, edi after five bytes of padding) takes a long jump in the
// padding and a two-byte short jump over the entry; the original continues after mov edi, edi.
bool InstallHotpatchHook(NetGuardHook& hook) {
    uint8_t* target = hook.target;
    if (target[0] != 0x8B || target[1] != 0xFF) {
        return false;
    }
    for (int i = 1; i <= static_cast<int>(kJumpLength); ++i) {
        if (target[-i] != 0xCC && target[-i] != 0x90) {
            return false;
        }
    }
    uint8_t* pad = target - kJumpLength;
    std::memcpy(hook.savedBytes, pad, kJumpLength + 2);
    hook.savedAt = pad;
    hook.savedLength = kJumpLength + 2;
    uint8_t longJump[kJumpLength] = {0xE9};
    const int32_t rel = RelativeOffset(pad + kJumpLength, hook.replacement);
    std::memcpy(longJump + 1, &rel, sizeof(rel));
    if (!WriteCode(pad, longJump, sizeof(longJump))) {
        return false;
    }
    *hook.original = target + 2;
    const uint8_t shortJump[2] = {0xEB, static_cast<uint8_t>(-static_cast<int>(kJumpLength + 2))};
    return WriteCode(target, shortJump, sizeof(shortJump));
}

// Any other entry: whole instructions covering five bytes move to a trampoline that jumps back,
// and the entry becomes a jump to the replacement.
bool InstallTrampolineHook(NetGuardHook& hook) {
    uint8_t* target = hook.target;
    uint8_t* trampoline = AllocateTrampoline();
    if (trampoline == nullptr) {
        return false;
    }
    size_t copied = 0;
    while (copied < kJumpLength) {
        bool relative = false;
        const size_t length = MovableInstructionLength(target + copied, relative);
        if (length == 0 || copied + length + kJumpLength > kTrampolineSlotSize) {
            return false;
        }
        std::memcpy(trampoline + copied, target + copied, length);
        if (relative) {
            int32_t rel = 0;
            std::memcpy(&rel, target + copied + 1, sizeof(rel));
            const uint8_t* destination = target + copied + length + rel;
            const int32_t moved = RelativeOffset(trampoline + copied + length, destination);
            std::memcpy(trampoline + copied + 1, &moved, sizeof(moved));
        }
        copied += length;
    }
    trampoline[copied] = 0xE9;
    const int32_t back = RelativeOffset(trampoline + copied + kJumpLength, target + copied);
    std::memcpy(trampoline + copied + 1, &back, sizeof(back));

    uint8_t entry[kTrampolineSlotSize];
    std::memset(entry, 0xCC, sizeof(entry));
    entry[0] = 0xE9;
    const int32_t rel = RelativeOffset(target + kJumpLength, hook.replacement);
    std::memcpy(entry + 1, &rel, sizeof(rel));
    if (copied > sizeof(hook.savedBytes)) {
        return false;
    }
    hook.savedLength = copied;
    std::memcpy(hook.savedBytes, target, copied);
    hook.savedAt = target;
    *hook.original = trampoline;
    return WriteCode(target, entry, copied);
}

bool g_NetGuardInstalled = false;

// IDirectPlay8Server::Host starts dpnsvr.exe, a separate process outside the guard that answers
// enumeration queries from the network on port 6073, unless the session flags carry
// DPNSESSION_NODPNSVR. The probe adds the flag: DALib.dll's CoCreateInstance is hooked, and the
// Host entry of the DirectPlay server's interface table is replaced when the first server
// object is created. The client finds the server at its own port, so DPNSVR is not needed.
struct DpnApplicationDesc {
    DWORD size;
    DWORD flags;
    GUID instance;
    GUID application;
    DWORD maxPlayers;
    DWORD currentPlayers;
    WCHAR* sessionName;
    WCHAR* password;
    void* reservedData;
    DWORD reservedDataSize;
    void* applicationReservedData;
    DWORD applicationReservedDataSize;
};

constexpr DWORD kDpnSessionNoDpnSvr = 0x40;

constexpr size_t kDirectPlay8ServerHostSlot = 13;

const GUID kClsidDirectPlay8Server = {
    0xda825e1b, 0x6830, 0x43d7, {0x83, 0x5d, 0x0b, 0x5a, 0xd8, 0x29, 0x56, 0xa2}};

using FnCoCreateInstance = HRESULT(WINAPI*)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);

using FnDirectPlay8ServerHost = HRESULT(STDMETHODCALLTYPE*)(void*, const DpnApplicationDesc*, void**,
                                                            DWORD, const void*, const void*, void*,
                                                            DWORD);

FnCoCreateInstance g_RealCoCreateInstance = nullptr;

FnDirectPlay8ServerHost g_RealDirectPlay8ServerHost = nullptr;

HRESULT STDMETHODCALLTYPE HookDirectPlay8ServerHost(void* server, const DpnApplicationDesc* desc,
                                                    void** devices, DWORD deviceCount,
                                                    const void* security, const void* credentials,
                                                    void* playerContext, DWORD flags) {
    if (desc == nullptr) {
        return g_RealDirectPlay8ServerHost(server, desc, devices, deviceCount, security, credentials,
                                           playerContext, flags);
    }
    DpnApplicationDesc local = *desc;
    local.flags |= kDpnSessionNoDpnSvr;
    const HRESULT hr = g_RealDirectPlay8ServerHost(server, &local, devices, deviceCount, security,
                                                   credentials, playerContext, flags);
    char msg[192];
    std::snprintf(msg, sizeof(msg),
                  "\"event\":\"dplay_host\",\"session_flags\":%lu,\"applied\":%lu,\"devices\":%lu,"
                  "\"hr\":\"0x%08lX\",\"ok\":%s",
                  static_cast<unsigned long>(desc->flags), static_cast<unsigned long>(local.flags),
                  static_cast<unsigned long>(deviceCount), static_cast<unsigned long>(hr),
                  SUCCEEDED(hr) ? "true" : "false");
    WriteLogLine(msg);
    return hr;
}

void PatchDirectPlay8ServerHost(void* server) {
    void** table = *static_cast<void***>(server);
    void** slot = &table[kDirectPlay8ServerHostSlot];
    if (*slot == reinterpret_cast<void*>(&HookDirectPlay8ServerHost)) {
        return;
    }
    DWORD oldProtect = 0;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &oldProtect)) {
        WriteLogLine("\"event\":\"error\",\"detail\":\"DirectPlay server Host entry not writable\"");
        return;
    }
    g_RealDirectPlay8ServerHost = reinterpret_cast<FnDirectPlay8ServerHost>(*slot);
    *slot = reinterpret_cast<void*>(&HookDirectPlay8ServerHost);
    DWORD ignored = 0;
    VirtualProtect(slot, sizeof(void*), oldProtect, &ignored);
}

// DirectPlay messages and connects (multiplayer roles): the message handler DALib passes to
// Initialize is wrapped, and the session-level messages are logged as `dplay_message` (connect
// result, a client's connect indication with its address and the answer, players created and
// destroyed, the end of the session); IDirectPlay8Client::Connect is logged as `dplay_connect`
// with the host and device addresses.
using FnDpnMessageHandler = HRESULT(WINAPI*)(void* context, DWORD type, void* message);

using FnDirectPlay8Initialize = HRESULT(STDMETHODCALLTYPE*)(void* self, void* context, FnDpnMessageHandler handler,
                                                            DWORD flags);

using FnDirectPlay8ClientConnect = HRESULT(STDMETHODCALLTYPE*)(void* self, const void* appDesc, void* host,
                                                               void* device, const void* security,
                                                               const void* credentials, const void* userData,
                                                               DWORD userDataSize, void* asyncContext,
                                                               DWORD* asyncHandle, DWORD flags);

using FnDirectPlay8AddressGetUrlA = HRESULT(STDMETHODCALLTYPE*)(void* self, char* url, DWORD* chars);

constexpr size_t kDirectPlay8InitializeSlot = 3;

constexpr size_t kDirectPlay8ClientConnectSlot = 7;

constexpr size_t kDirectPlay8AddressGetUrlASlot = 10;

// IDirectPlay8Address::AddComponent (name, data, size in bytes, DPNA_DATATYPE_*).
using FnDirectPlay8AddressAddComponent = HRESULT(STDMETHODCALLTYPE*)(void* self, const wchar_t* name,
                                                                     const void* data, DWORD size, DWORD type);

constexpr size_t kDirectPlay8AddressAddComponentSlot = 18;

constexpr DWORD kDpnMsgConnectComplete = 0xFFFF0005;

constexpr DWORD kDpnMsgCreatePlayer = 0xFFFF0007;

constexpr DWORD kDpnMsgDestroyPlayer = 0xFFFF0009;

constexpr DWORD kDpnMsgIndicateConnect = 0xFFFF000E;

constexpr DWORD kDpnMsgIndicatedConnectAborted = 0xFFFF000F;

constexpr DWORD kDpnMsgTerminateSession = 0xFFFF0016;

const GUID kClsidDirectPlay8Client = {
    0x743f1dc6, 0x5aba, 0x429f, {0x8b, 0xdf, 0xc5, 0x4d, 0x03, 0x25, 0x3d, 0xc2}};

FnDirectPlay8Initialize g_RealServerInitialize = nullptr;

FnDirectPlay8Initialize g_RealClientInitialize = nullptr;

FnDirectPlay8ClientConnect g_RealClientConnect = nullptr;

SRWLOCK g_DpnHandlerLock = SRWLOCK_INIT;

std::vector<std::pair<void*, FnDpnMessageHandler>> g_DpnHandlers;

// Logs the session-level DirectPlay messages as `dplay_message` and counts each under
// `dplay.<kind>` for wait_event. The answers to the client's host enumeration reach a handler the
// probe does not wrap; HookOnAddHost counts them.
// receive_delay_ms (client): DPN_MSGID_RECEIVE messages are copied and handed to the game's
// handler by ReceiveDelayThread that much later, in the order they came. DirectPlay keeps its
// own buffer (the hook returns S_OK); the game's handler gets a copy of the data without a buffer
// handle, so DALib returns no buffer for it. The copies are kept until the process ends. Delivery
// stops once the quit is posted.
constexpr DWORD kDpnMsgReceive = 0xFFFF0011;

struct DelayedReceive {
    double dueMs;
    void* context;
    FnDpnMessageHandler handler;
    unsigned char header[64];
};

SRWLOCK g_DelayedReceiveLock = SRWLOCK_INIT;

std::deque<DelayedReceive> g_DelayedReceives;

HANDLE g_DelayedReceiveThread = nullptr;

volatile LONG g_DelayedReceiveCount = 0;

DWORD WINAPI ReceiveDelayThread(void*) {
    for (;;) {
        DelayedReceive item = {};
        bool due = false;
        AcquireSRWLockExclusive(&g_DelayedReceiveLock);
        if (!g_DelayedReceives.empty() && g_DelayedReceives.front().dueMs <= WallClockMs()) {
            item = g_DelayedReceives.front();
            g_DelayedReceives.pop_front();
            due = true;
        }
        ReleaseSRWLockExclusive(&g_DelayedReceiveLock);
        if (g_QuitPosted) {
            return 0;
        }
        if (!due) {
            Sleep(1);
            continue;
        }
        __try {
            item.handler(item.context, kDpnMsgReceive, item.header);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
}

bool DelayReceive(void* context, FnDpnMessageHandler original, const void* message) {
    const auto* words = static_cast<const DWORD*>(message);
    const DWORD headerSize = (std::min)(static_cast<DWORD>(64), words[0]);
    // DPNMSG_RECEIVE: dwSize, dpnidSender, pvPlayerContext, pReceiveData, dwReceiveDataSize,
    // hBufferHandle, ...
    if (headerSize < 24) {
        return false;
    }
    DelayedReceive item = {};
    item.dueMs = WallClockMs() + g_Config.receiveDelayMs;
    AcquireSRWLockShared(&g_DelayedReceiveLock);
    if (!g_DelayedReceives.empty() && g_DelayedReceives.back().dueMs > item.dueMs) {
        item.dueMs = g_DelayedReceives.back().dueMs;
    }
    ReleaseSRWLockShared(&g_DelayedReceiveLock);
    item.context = context;
    item.handler = original;
    std::memcpy(item.header, message, headerSize);
    const DWORD dataSize = words[4];
    auto* copy = new unsigned char[dataSize > 0 ? dataSize : 1];
    if (dataSize > 0) {
        std::memcpy(copy, reinterpret_cast<const void*>(static_cast<uintptr_t>(words[3])), dataSize);
    }
    unsigned char* const data = copy;
    std::memcpy(item.header + 12, &data, sizeof(data));
    const DWORD noHandle = 0;
    std::memcpy(item.header + 20, &noHandle, sizeof(noHandle));
    AcquireSRWLockExclusive(&g_DelayedReceiveLock);
    g_DelayedReceives.push_back(item);
    if (g_DelayedReceiveThread == nullptr) {
        g_DelayedReceiveThread = CreateThread(nullptr, 0, &ReceiveDelayThread, nullptr, 0, nullptr);
    }
    ReleaseSRWLockExclusive(&g_DelayedReceiveLock);
    if (InterlockedIncrement(&g_DelayedReceiveCount) == 1) {
        WriteLogLine("\"event\":\"receive_delay\",\"ms\":" + std::to_string(g_Config.receiveDelayMs));
    }
    return true;
}

HRESULT WINAPI HookDpnMessageHandler(void* context, DWORD type, void* message) {
    FnDpnMessageHandler original = nullptr;
    AcquireSRWLockShared(&g_DpnHandlerLock);
    for (const auto& entry : g_DpnHandlers) {
        if (entry.first == context) {
            original = entry.second;
        }
    }
    ReleaseSRWLockShared(&g_DpnHandlerLock);
    bool waiting = false;
    if (type == kDpnMsgReceive && g_DelayedReceiveThread != nullptr) {
        AcquireSRWLockShared(&g_DelayedReceiveLock);
        waiting = !g_DelayedReceives.empty();
        ReleaseSRWLockShared(&g_DelayedReceiveLock);
    }
    if (type == kDpnMsgReceive && original != nullptr && (g_Config.receiveDelayMs > 0 || waiting) &&
        g_ProbeRole == "client" &&
        message != nullptr && DelayReceive(context, original, message)) {
        return S_OK;
    }
    const HRESULT result = original != nullptr ? original(context, type, message) : E_FAIL;
    const auto* words = static_cast<const DWORD*>(message);
    char msg[640];
    msg[0] = '\0';
    const char* kind = nullptr;
    switch (type) {
    case kDpnMsgConnectComplete:
        kind = "connect_complete";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"connect_complete\",\"hr\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[3]));
        break;
    case kDpnMsgTerminateSession:
        kind = "terminate_session";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"terminate_session\",\"hr\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[1]));
        break;
    case kDpnMsgCreatePlayer:
        kind = "create_player";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"create_player\",\"player\":\"0x%08lX\"",
                      static_cast<unsigned long>(words[1]));
        break;
    case kDpnMsgDestroyPlayer:
        kind = "destroy_player";
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"dplay_message\",\"kind\":\"destroy_player\",\"player\":\"0x%08lX\",\"reason\":%lu",
                      static_cast<unsigned long>(words[1]), static_cast<unsigned long>(words[3]));
        break;
    case kDpnMsgIndicateConnect:
        kind = "indicate_connect";
        std::snprintf(msg, sizeof(msg),
                      "\"event\":\"dplay_message\",\"kind\":\"indicate_connect\",\"player_address\":\"%s\","
                      "\"answer\":\"0x%08lX\"",
                      JsonEscape(DirectPlayAddressUrl(reinterpret_cast<void*>(static_cast<uintptr_t>(words[7]))))
                          .c_str(),
                      static_cast<unsigned long>(result));
        break;
    case kDpnMsgIndicatedConnectAborted:
        kind = "indicated_connect_aborted";
        std::snprintf(msg, sizeof(msg), "\"event\":\"dplay_message\",\"kind\":\"indicated_connect_aborted\"");
        break;
    default:
        break;
    }
    if (kind != nullptr) {
        WriteLogLine(msg);
        CountGameEvent(std::string("dplay.") + kind);
    }
    return result;
}

HRESULT DirectPlayInitialize(FnDirectPlay8Initialize real, void* self, void* context,
                             FnDpnMessageHandler handler, DWORD flags) {
    if (handler == nullptr) {
        return real(self, context, handler, flags);
    }
    AcquireSRWLockExclusive(&g_DpnHandlerLock);
    g_DpnHandlers.emplace_back(context, handler);
    ReleaseSRWLockExclusive(&g_DpnHandlerLock);
    return real(self, context, &HookDpnMessageHandler, flags);
}

HRESULT STDMETHODCALLTYPE HookServerInitialize(void* self, void* context, FnDpnMessageHandler handler, DWORD flags) {
    return DirectPlayInitialize(g_RealServerInitialize, self, context, handler, flags);
}

HRESULT STDMETHODCALLTYPE HookClientInitialize(void* self, void* context, FnDpnMessageHandler handler, DWORD flags) {
    return DirectPlayInitialize(g_RealClientInitialize, self, context, handler, flags);
}

HRESULT STDMETHODCALLTYPE HookClientConnect(void* self, const void* appDesc, void* host, void* device,
                                            const void* security, const void* credentials,
                                            const void* userData, DWORD userDataSize, void* asyncContext,
                                            DWORD* asyncHandle, DWORD flags) {
    if (g_Config.mpConnectLoopback && host != nullptr) {
        const std::string before = DirectPlayAddressUrl(host);
        static const wchar_t kLoopback[] = L"127.0.0.1";
        const auto addComponent = reinterpret_cast<FnDirectPlay8AddressAddComponent>(
            (*static_cast<void***>(host))[kDirectPlay8AddressAddComponentSlot]);
        const HRESULT set = addComponent(host, L"hostname", kLoopback, sizeof(kLoopback), 1);  // DPNA_DATATYPE_STRING
        char setResult[16];
        std::snprintf(setResult, sizeof(setResult), "0x%08lX", static_cast<unsigned long>(set));
        WriteLogLine("\"event\":\"dplay_connect_loopback\",\"from\":\"" + JsonEscape(before) + "\",\"to\":\"" +
                     JsonEscape(DirectPlayAddressUrl(host)) + "\",\"hr\":\"" + setResult + "\"");
    }
    const HRESULT hr = g_RealClientConnect(self, appDesc, host, device, security, credentials, userData,
                                           userDataSize, asyncContext, asyncHandle, flags);
    g_LastConnectHost = DirectPlayAddressUrl(host);
    char result[16];
    std::snprintf(result, sizeof(result), "0x%08lX", static_cast<unsigned long>(hr));
    WriteLogLine("\"event\":\"dplay_connect\",\"host\":\"" + JsonEscape(DirectPlayAddressUrl(host)) +
                 "\",\"device\":\"" + JsonEscape(DirectPlayAddressUrl(device)) + "\",\"hr\":\"" + result + "\"");
    return hr;
}

HRESULT WINAPI HookCoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD context, REFIID iid,
                                    LPVOID* object) {
    const HRESULT hr = g_RealCoCreateInstance(clsid, outer, context, iid, object);
    if (FAILED(hr) || object == nullptr || *object == nullptr) {
        return hr;
    }
    if (IsEqualCLSID(clsid, kClsidDirectPlay8Server)) {
        PatchDirectPlay8ServerHost(*object);
        if (!g_ProbeRole.empty()) {
            ReplaceVtableSlot(*object, kDirectPlay8InitializeSlot, reinterpret_cast<void*>(&HookServerInitialize),
                              reinterpret_cast<void**>(&g_RealServerInitialize));
        }
    } else if (IsEqualCLSID(clsid, kClsidDirectPlay8Client) && !g_ProbeRole.empty()) {
        ReplaceVtableSlot(*object, kDirectPlay8InitializeSlot, reinterpret_cast<void*>(&HookClientInitialize),
                          reinterpret_cast<void**>(&g_RealClientInitialize));
        ReplaceVtableSlot(*object, kDirectPlay8ClientConnectSlot, reinterpret_cast<void*>(&HookClientConnect),
                          reinterpret_cast<void**>(&g_RealClientConnect));
    }
    return hr;
}

}  // namespace

// The net_guard_summary event: totals and the refused attempts per destination.
void LogNetGuardSummary() {
    std::string line = "\"event\":\"net_guard_summary\",\"blocked\":" + std::to_string(g_NetBlockedCount) +
                       ",\"bind_changed\":" + std::to_string(g_NetBindCount) + ",\"allowed\":" +
                       std::to_string(g_NetAllowedCount) + ",\"destinations\":[";
    AcquireSRWLockShared(&g_NetBlockedLock);
    for (size_t i = 0; i < g_NetBlockedDestinations.size(); ++i) {
        const NetBlockedDestination& d = g_NetBlockedDestinations[i];
        line += std::string(i == 0 ? "" : ",") + "{\"api\":\"" + d.api + "\",\"dest\":\"" +
                JsonEscape(d.destination) + "\",\"caller\":\"" + JsonEscape(d.caller) +
                "\",\"count\":" + std::to_string(d.count) + "}";
    }
    ReleaseSRWLockShared(&g_NetBlockedLock);
    line += "],\"allowed_pairs\":[";
    AcquireSRWLockShared(&g_NetAllowedLock);
    for (size_t i = 0; i < g_NetAllowedPairs.size(); ++i) {
        const NetAllowedPair& pair = g_NetAllowedPairs[i];
        char times[64];
        std::snprintf(times, sizeof(times), ",\"first_s\":%.3f,\"last_s\":%.3f}", pair.first, pair.last);
        line += std::string(i == 0 ? "" : ",") + "{\"api\":\"" + pair.api + "\",\"from\":\"" +
                JsonEscape(pair.from) + "\",\"dest\":\"" + JsonEscape(pair.destination) +
                "\",\"count\":" + std::to_string(pair.count) + times;
    }
    ReleaseSRWLockShared(&g_NetAllowedLock);
    WriteLogLine(line + "]");
}

// FL_PROBE_ROLE: "server" (FLServer.exe, also taken from the executable name), "client" (the
// game in a multiplayer run) or "guard_test" (the network guard test program); empty in
// single-player runs.
std::string g_ProbeRole;

// Logs net_guard; false when a function that exists could not be hooked.
bool InstallNetworkGuard() {
    ReadOwnAddresses();
    HMODULE ws2 = GetModuleHandleA("ws2_32.dll");
    std::string functions;
    std::string failed;
    std::string absent;
    int hooked = 0;
    for (NetGuardHook& hook : g_NetGuardHooks) {
        hook.target = ws2 != nullptr ? reinterpret_cast<uint8_t*>(GetProcAddress(ws2, hook.name)) : nullptr;
        if (hook.target == nullptr) {
            absent += std::string(absent.empty() ? "" : ",") + hook.name;
            continue;
        }
        const NetGuardHook* alias = nullptr;
        for (const NetGuardHook& other : g_NetGuardHooks) {
            if (&other == &hook) {
                break;
            }
            if (other.target == hook.target) {
                alias = &other;
            }
        }
        const std::string prologue = HexBytes(hook.target, 8);
        std::string method;
        if (alias != nullptr) {
            *hook.original = *alias->original;
            method = std::string("alias of ") + alias->name;
        } else if (InstallHotpatchHook(hook)) {
            method = "hotpatch";
        } else if (InstallTrampolineHook(hook)) {
            method = "trampoline";
        } else {
            failed += std::string(failed.empty() ? "" : ",") + hook.name + " (" + prologue + ")";
            continue;
        }
        ++hooked;
        if (!functions.empty()) {
            functions += ",";
        }
        functions += "{\"name\":\"" + std::string(hook.name) + "\",\"module\":\"" +
                     JsonEscape(ToLower(ModuleNameOfAddress(hook.target))) + "\",\"method\":\"" + method +
                     "\",\"entry\":\"" + prologue + "\"}";
    }
    if (g_TrampolineArena != nullptr) {
        DWORD ignored = 0;
        VirtualProtect(g_TrampolineArena, kTrampolineArenaSize, PAGE_EXECUTE_READ, &ignored);
    }

    // wsock32.dll forwards its socket functions to ws2_32.dll; its own setsockopt calls
    // ws2_32.dll's after translating the Winsock 1 option numbers.
    std::string wsock32 = "not loaded";
    if (HMODULE ws1 = GetModuleHandleA("wsock32.dll")) {
        wsock32 = "forwards";
        for (const char* name : {"connect", "sendto", "bind", "gethostbyname", "gethostbyaddr"}) {
            if (GetProcAddress(ws1, name) != GetProcAddress(ws2, name)) {
                wsock32 = std::string("own ") + name;
            }
        }
    }
    const bool ok = ws2 != nullptr && failed.empty();
    g_NetGuardInstalled = hooked > 0;
    WriteLogLine("\"event\":\"net_guard\",\"ok\":" + std::string(ok ? "true" : "false") +
                 ",\"hooked\":" + std::to_string(hooked) + ",\"failed\":\"" + JsonEscape(failed) +
                 "\",\"absent\":\"" + absent + "\",\"wsock32\":\"" + wsock32 + "\",\"functions\":[" +
                 functions + "]");
    return ok;
}

// The original bytes go back before DACOM unloads the probe.
void RemoveNetworkGuard() {
    if (!g_NetGuardInstalled) {
        return;
    }
    for (NetGuardHook& hook : g_NetGuardHooks) {
        if (hook.savedAt != nullptr && hook.savedLength != 0) {
            WriteCode(hook.savedAt, hook.savedBytes, hook.savedLength);
            hook.savedAt = nullptr;
        }
    }
    g_NetGuardInstalled = false;
}

std::string DirectPlayAddressUrl(void* address) {
    if (address == nullptr) {
        return "";
    }
    char url[512] = {};
    DWORD chars = sizeof(url);
    const auto getUrl = reinterpret_cast<FnDirectPlay8AddressGetUrlA>(
        (*static_cast<void***>(address))[kDirectPlay8AddressGetUrlASlot]);
    return SUCCEEDED(getUrl(address, url, &chars)) ? std::string(url) : std::string("?");
}

// The host address of the client's last IDirectPlay8Client::Connect (client_report refuses to
// send unless it names 127.0.0.1).
std::string g_LastConnectHost;

void InstallDirectPlayHostHook() {
    PatchModuleIat(GetModuleHandleA("DALib.dll"), "ole32.dll", "CoCreateInstance",
                   reinterpret_cast<void*>(&HookCoCreateInstance),
                   reinterpret_cast<void**>(&g_RealCoCreateInstance));
}

}  // namespace probe
