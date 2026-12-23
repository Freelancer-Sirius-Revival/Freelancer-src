// fl_probe_settings_server.dll: a server plugin of the probe's tests (scenario
// mp_flhook_crash_catcher.ini). It logs, three seconds after the server's start, the values of the
// settings that FLHook's plugin crash_catcher changes.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginServer.h"

#include <windows.h>
#include <stdio.h>

DECOMP_PLUGIN_DECLARE("fl_probe_settings", "");

namespace
{
    constexpr ULONGLONG LOG_DELAY_MS = 3000;

    DecompPluginHost const* s_Host = nullptr;
    ULONGLONG s_FirstUpdate = 0;
    bool s_Logged = false;

    void LogSetting(char const* section, char const* key)
    {
        char value[0x40] = "";
        s_Host->GetSetting(section, key, value, sizeof(value));
        char text[0x100];
        sprintf_s(text, "setting [%s] %s = %s", section, key, value);
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    int __cdecl OnUpdate(void* context, void* args)
    {
        ULONGLONG const now = GetTickCount64();
        if (s_FirstUpdate == 0)
            s_FirstUpdate = now;
        if (!s_Logged && now - s_FirstUpdate >= LOG_DELAY_MS)
        {
            s_Logged = true;
            LogSetting("Visibility", "npc_view_distance");
            LogSetting("NpcLife", "persist_distance_mp");
        }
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
