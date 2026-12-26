// fl_probe_solar_shield_client.dll: a plugin of the game for the scenario mp_solar_shield.ini. It logs
// the shields of three solars (solar_shield_watch.h).
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "solar_shield_watch.h"
#include "Decomp/PluginClient.h"

DECOMP_PLUGIN_DECLARE("fl_probe_solar_shield", "");

namespace
{
    const DecompPluginHost* s_Host = nullptr;

    int __cdecl OnFrame(void* context, void* args)
    {
        SolarShieldWatch::Update(s_Host);
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_GAME)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER, 0, OnFrame, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
