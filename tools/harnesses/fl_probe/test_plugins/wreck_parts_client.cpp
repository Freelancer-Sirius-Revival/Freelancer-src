// fl_probe_wreck_parts_client.dll: a test DLL (test_plugin.h) for the scenario mp_wreck_destroyed.ini. It logs
// the parts of two wrecks (wreck_parts_watch.h).

#include "wreck_parts_watch.h"

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_wreck_parts";
} // namespace

int __cdecl TestPluginStart()
{
    return 1;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
    WreckPartsWatch::Update(PLUGIN_NAME, &WreckPartsWatch::s_LeftWreck);
    WreckPartsWatch::Update(PLUGIN_NAME, &WreckPartsWatch::s_DestroyedWreck);
}
