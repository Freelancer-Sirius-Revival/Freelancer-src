// fl_probe_solar_shield_server.dll: a server plugin for the scenario mp_solar_shield.ini. After the first
// launch of a player it drains the shield of one solar and sets the hull of two solars to 0. It logs
// the shields of three solars (solar_shield_watch.h).
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "solar_shield_watch.h"
#include "Decomp/PluginServer.h"
#include "../export_lookup.h"

DECOMP_PLUGIN_DECLARE("fl_probe_solar_shield", "");

namespace
{
    double const DELAY_AFTER_LAUNCH = 3.0;

    typedef int(__cdecl* DrainShieldsFn)(unsigned int objID);
    typedef int(__cdecl* SetRelativeHealthFn)(unsigned int const& objID, float ratio);

    DecompPluginHost const* s_Host = nullptr;
    bool s_Launched = false;
    double s_LaunchTime = 0.0;
    bool s_Done = false;

    template <class Function>
    Function ServerExport(char const* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA("Server.dll"), name));
    }

    void DestroyHulls()
    {
        unsigned int const down = SolarShieldWatch::SolarID("fl_probe_solar_down");
        unsigned int const up = SolarShieldWatch::SolarID("fl_probe_solar_up");
        ServerExport<DrainShieldsFn>("?DrainShields@SpaceObj@pub@@YAHI@Z")(down);
        SetRelativeHealthFn const setHealth =
            ServerExport<SetRelativeHealthFn>("?SetRelativeHealth@SpaceObj@pub@@YAHABIM@Z");
        setHealth(down, 0.0f);
        setHealth(up, 0.0f);
    }

    int __cdecl OnLaunch(void* context, void* args)
    {
        if (!s_Launched)
            s_LaunchTime = Timing::GetGlobalTime();
        s_Launched = true;
        return DECOMP_CONTINUE;
    }

    int __cdecl OnUpdate(void* context, void* args)
    {
        if (s_Launched && !s_Done && Timing::GetGlobalTime() - s_LaunchTime >= DELAY_AFTER_LAUNCH)
        {
            s_Done = true;
            DestroyHulls();
        }
        SolarShieldWatch::Update(s_Host);
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
{
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_SERVER_LAUNCH_COMPLETE, DECOMP_HOOK_AFTER, 0, OnLaunch, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_SERVER_UPDATE, DECOMP_HOOK_AFTER, 0, OnUpdate, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
