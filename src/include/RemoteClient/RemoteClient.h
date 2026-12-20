// RemoteClient.dll's public exports: the server-side half of the transport (client statistics, the
// error callback, the IClient and IChatClient getters).
//
// ClientStats: only the final five words are written by RemoteClient.dll; the caller owns the
// preceding part of each record.
//
// Retail: RemoteClient.dll.

#pragma once

#include <vector>

#ifdef REMOTECLIENT_EXPORTS
#define REMOTECLIENT_API __declspec(dllexport)
#define REMOTECLIENT_GETTER_API __declspec(dllexport)
#else
#define REMOTECLIENT_API __declspec(dllimport)
#define REMOTECLIENT_GETTER_API
#endif

class IClient;
class IChatClient;

// The number of client slots: client ids run from 1 to MAX_REMOTE_CLIENTS, one proxy each.
constexpr unsigned int MAX_REMOTE_CLIENTS = 128;

// Only the final five words are written by RemoteClient.dll.
// The caller owns the preceding part of each statistics record.
struct ClientStats  // retail: client_stats_t
{
    unsigned char Field_0x00[0x64];
    unsigned long BytesSentGuaranteed;
    unsigned long BytesReceivedGuaranteed;
    unsigned long PacketsSentGuaranteed;
    unsigned long PacketsReceivedGuaranteed;
    unsigned long ThroughputBPS;
};

// ErrorCode is part of the decorated name of the exported logging callback.
struct ErrorCode
{
    unsigned int Value;
};
typedef int (__cdecl* RemoteClientLogFunction)(ErrorCode code, const char* format, ...);

extern "C"
{
    // Several RPC modules export their own getters. Callers select the owner DLL.
    REMOTECLIENT_GETTER_API IClient* GetClientInterface();
    REMOTECLIENT_GETTER_API IChatClient* GetChatClientInterface();
}

// Publish a narrow host response prefix followed immediately by the wide description.
REMOTECLIENT_API void SetRemoteClientResponseData(bool allowPvp, bool allowNewPlayers,
    int serverVersion, const wchar_t* description, unsigned int serverID,
    const char* serverSignature);
REMOTECLIENT_API int GetNumClients();
// Write one entry per successful query, up to MAX_REMOTE_CLIENTS. Return the number written and store it
// in count, which is an output only.
REMOTECLIENT_API int GetClientStats(ClientStats* stats, int* count);
REMOTECLIENT_API void SetRemoteClientSessionName(const wchar_t* name);
REMOTECLIENT_API void SetRemoteClientPassword(const wchar_t* password);
// Append the host's ports to the supplied list.
REMOTECLIENT_API void GetRemoteClientPort(std::vector<unsigned long>& ports);
REMOTECLIENT_API void ForceClientLogout(unsigned int clientID);
REMOTECLIENT_API void SetServerLogFunction(RemoteClientLogFunction function);
