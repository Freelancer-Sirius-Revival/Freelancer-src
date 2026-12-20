// PluginHost: the loader of the plugin DLLs and the registry of their hooks, shared by the
// three hosts of the plugin interface (Decomp/Plugin.h).
//
// freelancer.exe attaches the plugins of host GAME at start and detaches them at exit; Server.dll
// attaches those of host LOCAL_SERVER or DEDICATED_SERVER in IServerImpl::Startup and detaches
// them in Shutdown. The list comes from decomp_extended.ini: [Plugins] game for GAME and
// LOCAL_SERVER, [Plugins] server for DEDICATED_SERVER. Each name N stands for the file
// N<suffix>.dll beside the EXE (suffix "_client" for GAME, "_server" for the server hosts).
//
// A host calls RunHooks at the sites of its hook ids, on the thread that runs the host; the
// registry is not locked.
//
// Decomp-only: no retail counterpart.

#pragma once

#include "Exports.h"
#include "Decomp/Plugin.h"

namespace PluginHost
{
    // The host's functions beyond the shared ones, and the number of hook ids it knows (ids
    // 1 to hookCount - 1).
    struct HostTables
    {
        const DecompClientApi* Client;
        const DecompServerApi* Server;
        unsigned int HookCount;
    };

    // Loads, checks and attaches the plugins listed for host, in list order. Every failure is one
    // log line naming the file and the reason; the host goes on without that plugin.
    COMMON_API void Attach(DecompHost host, HostTables const& tables);

    // Detaches and unloads the plugins of host in reverse order and drops their hooks.
    COMMON_API void Detach(DecompHost host);

    // A plugin of host has a hook for hookID at step (to skip building a payload).
    COMMON_API bool HasHooks(DecompHost host, unsigned int hookID, DecompHookStep step);

    // Calls the hooks of host for hookID at step with args. Returns DECOMP_SKIP when a BEFORE hook
    // of a refusable hook id returned it (the remaining hooks are not called), else
    // DECOMP_CONTINUE.
    COMMON_API int RunHooks(DecompHost host, unsigned int hookID, DecompHookStep step, void* args,
                            bool refusable);

    // Writes back every decomp_extended.ini value a plugin of host has changed with SetSetting
    // while SinglePlayer() was true, and forgets them. Returns the number of values written.
    COMMON_API unsigned int RestoreSettings(DecompHost host);
} // namespace PluginHost
