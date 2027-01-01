// fl_probe_wreck_destroy_server.dll: a test DLL (test_plugin.h) for the scenario mp_wreck_destroyed.ini. It
// logs the parts of two wrecks and destroys the second as soon as its fuse has removed the parts.

#include "wreck_parts_watch.h"
#include "Server/SpaceObjInfo.h"

#pragma comment(lib, "../../../../../bin/server.lib")

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_wreck_destroy";
} // namespace

int __cdecl TestPluginStart()
{
    return 1;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
    WreckPartsWatch::Update(PLUGIN_NAME, &WreckPartsWatch::s_LeftWreck);
    if (WreckPartsWatch::Update(PLUGIN_NAME, &WreckPartsWatch::s_DestroyedWreck) == 0)
        pub::SpaceObj::Destroy((WorldObjectID)CreateID(WreckPartsWatch::s_DestroyedWreck.Nickname), DESTROY_FUSE);
}
