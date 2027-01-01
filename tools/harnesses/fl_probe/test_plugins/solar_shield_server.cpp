// fl_probe_solar_shield_server.dll: a test DLL (test_plugin.h) for the scenario mp_solar_shield.ini. After the first
// launch of a player it drains the shield of one solar and sets the hull of two solars to 0. It logs
// the shields of three solars (solar_shield_watch.h).

#include "solar_shield_watch.h"
#include "../export_lookup.h"

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_solar_shield";

    const double DELAY_AFTER_LAUNCH = 3.0;

    typedef int(__cdecl* DrainShieldsFn)(unsigned int objID);
    typedef int(__cdecl* SetRelativeHealthFn)(const unsigned int& objID, float ratio);

    bool s_Launched = false;
    double s_LaunchTime = 0.0;
    bool s_Done = false;

    template <class Function>
    Function ServerExport(const char* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA("Server.dll"), name));
    }

    void DestroyHulls()
    {
        const unsigned int down = SolarShieldWatch::SolarID("fl_probe_solar_down");
        const unsigned int up = SolarShieldWatch::SolarID("fl_probe_solar_up");
        ServerExport<DrainShieldsFn>("?DrainShields@SpaceObj@pub@@YAHI@Z")(down);
        const SetRelativeHealthFn setHealth =
            ServerExport<SetRelativeHealthFn>("?SetRelativeHealth@SpaceObj@pub@@YAHABIM@Z");
        setHealth(down, 0.0f);
        setHealth(up, 0.0f);
    }

    typedef void(__fastcall* LaunchCompleteFn)(void* server, void* unusedEdx, unsigned int baseObjID,
                                               unsigned int objectID);

    LaunchCompleteFn s_LaunchComplete = nullptr;

    // IServer::LaunchComplete(baseObjID, objectID).
    void __fastcall OnLaunchComplete(void* server, void* unusedEdx, unsigned int baseObjID, unsigned int objectID)
    {
        s_LaunchComplete(server, unusedEdx, baseObjID, objectID);
        if (!s_Launched)
            s_LaunchTime = Timing::GetGlobalTime();
        s_Launched = true;
    }
} // namespace

int __cdecl TestPluginStart()
{
    s_LaunchComplete = reinterpret_cast<LaunchCompleteFn>(TestPlugin::ReplaceServerFunction(
        "GetServerInterface", TestPlugin::SLOT_LAUNCH_COMPLETE, reinterpret_cast<void*>(&OnLaunchComplete)));
    return s_LaunchComplete != nullptr ? 1 : 0;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
    if (s_Launched && !s_Done && Timing::GetGlobalTime() - s_LaunchTime >= DELAY_AFTER_LAUNCH)
    {
        s_Done = true;
        DestroyHulls();
    }
    SolarShieldWatch::Update(PLUGIN_NAME);
}
