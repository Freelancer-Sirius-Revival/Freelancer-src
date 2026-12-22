// Loads the plugin DLLs and calls their hooks (Decomp/Plugin.h).
//
// freelancer.exe is the host GAME, Server.dll the host LOCAL_SERVER or DEDICATED_SERVER. The
// plugins are listed in decomp_extended.ini: [Plugins] game for the first two, [Plugins] server for
// the last. A name N stands for the file N_client.dll (GAME) or N_server.dll beside the EXE.
//
// Hooks run on the thread of the host. There is no lock.

#pragma once

#include "Exports.h"
#include "Decomp/Plugin.h"

namespace PluginHost
{
    // HookCount is the number of hook ids of the host; they start at 1.
    struct HostTables
    {
        const DecompClientApi* Client;
        const DecompServerApi* Server;
        unsigned int HookCount;
    };

    // A plugin that fails is logged and left out.
    COMMON_API void Attach(DecompHost host, HostTables const& tables);

    // In reverse order.
    COMMON_API void Detach(DecompHost host);

    // Tells whether arguments for the hooks are needed.
    COMMON_API bool HasHooks(DecompHost host, unsigned int hookID, DecompHookStep step);

    // DECOMP_SKIP when a BEFORE hook refused the event, which only counts with refusable. The hooks
    // after it are not called.
    COMMON_API int RunHooks(DecompHost host, unsigned int hookID, DecompHookStep step, void* args,
                            bool refusable);

    // Undoes the changes that plugins made with SetSetting in single player. Returns their number.
    COMMON_API unsigned int RestoreSettings(DecompHost host);
} // namespace PluginHost
