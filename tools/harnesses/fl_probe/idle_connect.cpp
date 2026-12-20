// idle_connect.cpp -- Opens DirectPlay 8 client connections to the FLServer on this machine and
// sends nothing on them: connections that never log in.
//
// Each connection is its own IDirectPlay8Client, set up as the game's client sets up its one
// (CDPClient, src/Engine/DALib/DPClient.cpp): the same caps (connect timeout 3000 ms, one retry,
// keep-alive after 5000 ms), the TCP/IP service provider on both addresses, the host address
// "x-directplay:/hostname=<host>;port=<port>" (CRemoteServerImpl::Connect) and Freelancer's
// application GUID. The host is 127.0.0.1, fixed here. The connections open one after the
// other: each waits for its connect result (at most 10 s) and the given spacing before the next.
// They are held until the hold time after the last connect has passed, then closed; the hold
// ends early when the server has closed every accepted connection.
//
// The program loads fl_probe.dll first (role idle_connect), whose network guard refuses every
// destination outside 127.0.0.0/8 and this machine's own addresses, and attempts nothing when
// the guard is not installed.
//
// Every result is one JSON line in the log (and on standard output):
//   idle_connect  kind = started | accepted | refused, conn, t_ms, hr
//   idle_closed   kind = server (DirectPlay ended the session) | helper (closed at the end),
//                 conn, t_ms, held_ms (from the accepted connect), hr
//   idle_receive  conn, t_ms, bytes (a message from the server)
//   idle_summary  count, accepted, refused, no_answer, closed_by_server, held_to_end
// t_ms counts from the program's start.
//
// Usage: idle_connect.exe <fl_probe.dll> <port> <count 1..16> <hold seconds> <spacing ms>
//                         <log.jsonl> [source address in 127.0.0.0/8]
// The source address goes on the device address (the local address DirectPlay binds); without
// it DirectPlay chooses.

#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define INITGUID
#include "DPlay8Min.h"

#pragma comment(lib, "ole32.lib")

namespace {

constexpr int kMaxConnections = 16;
constexpr DWORD kConnectWaitMs = 10000;
const wchar_t kHost[] = L"127.0.0.1";
// Freelancer's application GUID (freelancer.ini AppGUID, CRemoteServerImpl::Connect).
const GUID kFreelancerApplication = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};

struct Connection {
    int index = 0;
    IDirectPlay8Client* client = nullptr;
    HANDLE connectDone = nullptr;
    volatile LONG answered = 0;
    volatile LONG accepted = 0;
    volatile LONG closedByServer = 0;
    DWORD acceptedAt = 0;
};

Connection g_Connections[kMaxConnections];
CRITICAL_SECTION g_LogLock;
FILE* g_Log = nullptr;
DWORD g_Start = 0;

DWORD Elapsed() {
    return GetTickCount() - g_Start;
}

void WriteEvent(const char* body) {
    EnterCriticalSection(&g_LogLock);
    std::printf("{%s}\n", body);
    std::fflush(stdout);
    if (g_Log != nullptr) {
        std::fprintf(g_Log, "{%s}\n", body);
        std::fflush(g_Log);
    }
    LeaveCriticalSection(&g_LogLock);
}

void ConnectEvent(const Connection& conn, const char* kind, HRESULT hr) {
    char body[256];
    std::snprintf(body, sizeof(body), "\"event\":\"idle_connect\",\"kind\":\"%s\",\"conn\":%d,\"t_ms\":%lu,\"hr\":\"0x%08lx\"",
                  kind, conn.index, Elapsed(), static_cast<unsigned long>(hr));
    WriteEvent(body);
}

void ClosedEvent(const Connection& conn, const char* kind, HRESULT hr) {
    char body[256];
    const DWORD now = Elapsed();
    std::snprintf(body, sizeof(body),
                  "\"event\":\"idle_closed\",\"kind\":\"%s\",\"conn\":%d,\"t_ms\":%lu,\"held_ms\":%lu,\"hr\":\"0x%08lx\"",
                  kind, conn.index, now, now - conn.acceptedAt, static_cast<unsigned long>(hr));
    WriteEvent(body);
}

HRESULT WINAPI HandleMessage(void* context, DWORD messageId, void* message) {
    Connection* conn = static_cast<Connection*>(context);
    if (conn == nullptr || message == nullptr) {
        return S_OK;
    }
    switch (messageId) {
    case DPN_MSGID_CONNECT_COMPLETE: {
        const HRESULT hr = static_cast<DPNMSG_CONNECT_COMPLETE*>(message)->hResultCode;
        if (SUCCEEDED(hr)) {
            conn->acceptedAt = Elapsed();
            InterlockedExchange(&conn->accepted, 1);
        }
        ConnectEvent(*conn, SUCCEEDED(hr) ? "accepted" : "refused", hr);
        InterlockedExchange(&conn->answered, 1);
        SetEvent(conn->connectDone);
        break;
    }
    case DPN_MSGID_TERMINATE_SESSION: {
        if (InterlockedExchange(&conn->closedByServer, 1) == 0 && conn->accepted) {
            ClosedEvent(*conn, "server", static_cast<DPNMSG_TERMINATE_SESSION*>(message)->hResultCode);
        }
        break;
    }
    case DPN_MSGID_RECEIVE: {
        char body[160];
        std::snprintf(body, sizeof(body), "\"event\":\"idle_receive\",\"conn\":%d,\"t_ms\":%lu,\"bytes\":%lu",
                      conn->index, Elapsed(),
                      static_cast<unsigned long>(static_cast<DPNMSG_RECEIVE*>(message)->dwReceiveDataSize));
        WriteEvent(body);
        break;
    }
    default:
        break;
    }
    return S_OK;
}

IDirectPlay8Address* CreateAddress() {
    IDirectPlay8Address* address = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                                reinterpret_cast<void**>(&address)))) {
        return nullptr;
    }
    return address;
}

// Starts the connect of one connection; false when DirectPlay refuses the call itself.
bool StartConnect(Connection& conn, unsigned port, const wchar_t* source) {
    HRESULT hr = CoCreateInstance(CLSID_DirectPlay8Client, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Client,
                                  reinterpret_cast<void**>(&conn.client));
    if (FAILED(hr)) {
        ConnectEvent(conn, "refused", hr);
        return false;
    }
    conn.client->Initialize(&conn, &HandleMessage, 0);
    DPN_CAPS caps{};
    caps.dwSize = sizeof(caps);
    caps.dwConnectTimeout = 3000;
    caps.dwConnectRetries = 1;
    caps.dwKeepAliveTimeout = 5000;
    conn.client->SetCaps(&caps, 0);

    IDirectPlay8Address* hostAddr = CreateAddress();
    IDirectPlay8Address* deviceAddr = CreateAddress();
    if (hostAddr == nullptr || deviceAddr == nullptr) {
        if (hostAddr != nullptr) hostAddr->Release();
        if (deviceAddr != nullptr) deviceAddr->Release();
        ConnectEvent(conn, "refused", E_FAIL);
        return false;
    }
    wchar_t url[128];
    std::swprintf(url, sizeof(url) / sizeof(url[0]), L"x-directplay:/hostname=%s;port=%u", kHost, port);
    hostAddr->BuildFromURLW(url);
    hostAddr->SetSP(&CLSID_DP8SP_TCPIP);
    deviceAddr->SetSP(&CLSID_DP8SP_TCPIP);
    if (source != nullptr) {
        deviceAddr->AddComponent(L"hostname", source, static_cast<DWORD>((std::wcslen(source) + 1) * sizeof(wchar_t)),
                                 DPNA_DATATYPE_STRING);
    }

    DPN_APPLICATION_DESC appDesc{};
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = kFreelancerApplication;
    DPNHANDLE handle = 0;
    ConnectEvent(conn, "started", S_OK);
    hr = conn.client->Connect(&appDesc, hostAddr, deviceAddr, nullptr, nullptr, nullptr, 0, nullptr, &handle, 0);
    hostAddr->Release();
    deviceAddr->Release();
    if (hr != S_OK && hr != DPNSUCCESS_PENDING) {
        ConnectEvent(conn, "refused", hr);
        InterlockedExchange(&conn.answered, 1);
        return false;
    }
    return true;
}

// A source address is accepted only inside 127.0.0.0/8.
bool IsLoopbackText(const char* text) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    char rest = 0;
    return std::sscanf(text, "%u.%u.%u.%u%c", &a, &b, &c, &d, &rest) == 4 && a == 127 && b < 256 && c < 256 &&
           d < 256;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 7) {
        std::fprintf(stderr,
                     "usage: idle_connect.exe <fl_probe.dll> <port> <count 1..16> <hold seconds> <spacing ms> "
                     "<log.jsonl> [source address in 127.0.0.0/8]\n");
        return 2;
    }
    const unsigned port = static_cast<unsigned>(std::strtoul(argv[2], nullptr, 10));
    const int count = std::atoi(argv[3]);
    const double holdSeconds = std::atof(argv[4]);
    const DWORD spacingMs = static_cast<DWORD>(std::strtoul(argv[5], nullptr, 10));
    if (port == 0 || port > 65535 || count < 1 || count > kMaxConnections || holdSeconds < 0 || holdSeconds > 600) {
        std::fprintf(stderr, "port 1..65535, count 1..%d, hold 0..600 s\n", kMaxConnections);
        return 2;
    }
    std::wstring source;
    if (argc >= 8) {
        if (!IsLoopbackText(argv[7])) {
            std::fprintf(stderr, "the source address has to be in 127.0.0.0/8: %s\n", argv[7]);
            return 2;
        }
        source.assign(argv[7], argv[7] + std::strlen(argv[7]));
    }

    InitializeCriticalSection(&g_LogLock);
    g_Start = GetTickCount();
    g_Log = std::fopen(argv[6], "wb");

    SetEnvironmentVariableA("FL_PROBE_ROLE", "idle_connect");
    SetEnvironmentVariableA("FL_PROBE_SCENARIO", "idle_connect (no scenario)");
    if (GetEnvironmentVariableA("FL_PROBE_LOG", nullptr, 0) == 0) {
        std::fprintf(stderr, "FL_PROBE_LOG has to name the probe log\n");
        return 2;
    }
    // The guard writes `net_guard` to the probe log; a guard that does not install ends the
    // process inside LoadLibrary.
    if (LoadLibraryA(argv[1]) == nullptr) {
        std::fprintf(stderr, "cannot load %s (error %lu)\n", argv[1], GetLastError());
        return 2;
    }

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (int i = 0; i < count; ++i) {
        Connection& conn = g_Connections[i];
        conn.index = i + 1;
        conn.connectDone = CreateEventA(nullptr, TRUE, FALSE, nullptr);
        if (StartConnect(conn, port, source.empty() ? nullptr : source.c_str())) {
            if (WaitForSingleObject(conn.connectDone, kConnectWaitMs) != WAIT_OBJECT_0) {
                ConnectEvent(conn, "no_answer", S_FALSE);
            }
        }
        if (i + 1 < count && spacingMs > 0) {
            Sleep(spacingMs);
        }
    }

    // The hold ends early once no connection is open any more: each one refused, without an
    // answer or closed by the server.
    const DWORD holdUntil = Elapsed() + static_cast<DWORD>(holdSeconds * 1000.0);
    while (Elapsed() < holdUntil) {
        bool anyOpen = false;
        for (int i = 0; i < count; ++i) {
            if (g_Connections[i].accepted && !g_Connections[i].closedByServer) {
                anyOpen = true;
            }
        }
        if (!anyOpen) {
            break;
        }
        Sleep(100);
    }

    int accepted = 0, refused = 0, noAnswer = 0, closedByServer = 0, heldToEnd = 0;
    for (int i = 0; i < count; ++i) {
        Connection& conn = g_Connections[i];
        if (conn.accepted) {
            ++accepted;
            if (InterlockedExchange(&conn.closedByServer, 1) == 0) {
                ++heldToEnd;
                ClosedEvent(conn, "helper", S_OK);
            } else {
                ++closedByServer;
            }
        } else if (conn.answered) {
            ++refused;
        } else {
            ++noAnswer;
        }
        if (conn.client != nullptr) {
            conn.client->CancelAsyncOperation(0, DPNCANCEL_ALL_OPERATIONS);
            conn.client->Close(0);
            conn.client->Release();
            conn.client = nullptr;
        }
        CloseHandle(conn.connectDone);
    }
    char body[256];
    std::snprintf(body, sizeof(body),
                  "\"event\":\"idle_summary\",\"count\":%d,\"accepted\":%d,\"refused\":%d,\"no_answer\":%d,"
                  "\"closed_by_server\":%d,\"held_to_end\":%d,\"t_ms\":%lu",
                  count, accepted, refused, noAnswer, closedByServer, heldToEnd, Elapsed());
    WriteEvent(body);
    CoUninitialize();
    if (g_Log != nullptr) {
        std::fclose(g_Log);
    }
    return 0;
}
