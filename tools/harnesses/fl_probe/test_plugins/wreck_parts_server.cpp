// fl_probe_wreck_parts_server.dll: a plugin of the server for the scenario mp_wreck_parts.ini. It logs the
// parts of a wreck (wreck_parts_watch.h).
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "wreck_parts_watch.h"
#include "Decomp/PluginServer.h"

DECOMP_PLUGIN_DECLARE("fl_probe_wreck_parts", "");

namespace
{
    DecompPluginHost const* s_Host = nullptr;

    int __cdecl OnUpdate(void* context, void* args)
    {
        WreckPartsWatch::Update(s_Host);
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
{
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_UPDATE, DECOMP_HOOK_AFTER, 0, OnUpdate, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
