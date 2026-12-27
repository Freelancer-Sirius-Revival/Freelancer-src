// The connections of the clients and the server load, for plugins (Decomp/PluginServer.h).
//
// Decomp-only.

#include "ServerPluginApi.h"
#include "ServerPlugins.h"

#include "Server/PluginConnections.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"

#include <algorithm>

// Constants and variables local to this file.
namespace
{
    constexpr unsigned int MAX_LOGOUT_DELAY_MS = 600000;

    unsigned int s_FrameTime = 0;
} // namespace

int __cdecl ServerPluginGetConnection(unsigned int clientID, DecompConnectionInfo* info)
{
    if (info == nullptr || info->Size < sizeof(DecompConnectionInfo) || g_ClientInterface == nullptr)
        return 0;
    DecompConnectionInfo result = {sizeof(DecompConnectionInfo), clientID};
    if (!g_ClientInterface->GetConnection((GameClientID)clientID, result))
        return 0;
    *info = result;
    return 1;
}

unsigned int __cdecl ServerPluginGetFrameTime()
{
    return s_FrameTime;
}

void ServerPluginsSetFrameTime(unsigned int milliseconds)
{
    s_FrameTime = milliseconds;
}

unsigned int ServerPluginsLogoutDelay(GameClientID clientID)
{
    DecompServerConnectionLostArgs args = {sizeof(args), (unsigned int)clientID, 0};
    ServerPluginsRunHooks(DECOMP_SERVER_CONNECTION_LOST, DECOMP_HOOK_BEFORE, &args);
    return (std::min)(args.DelayMs, MAX_LOGOUT_DELAY_MS);
}
