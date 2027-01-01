// fl_probe_solar_shield_client.dll: a test DLL (test_plugin.h) for the scenario mp_solar_shield.ini. It logs
// the shields of three solars (solar_shield_watch.h).

#include "solar_shield_watch.h"

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_solar_shield";
} // namespace

int __cdecl TestPluginStart()
{
    return 1;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
    SolarShieldWatch::Update(PLUGIN_NAME);
}
