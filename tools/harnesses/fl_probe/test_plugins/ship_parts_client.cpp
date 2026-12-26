// fl_probe_ship_parts_client.dll: a plugin of the game for the scenario inventory_selection.ini. It
// lights the fuses of scenarios/inventory/fuses.ini on the player's ship: one damages the port wing three
// times, the other removes the star wing.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginClient.h"
#include "../export_lookup.h"

#include <windows.h>
#include <stdio.h>

DECOMP_PLUGIN_DECLARE("fl_probe_ship_parts", "");

namespace
{
    struct TimedFuse
    {
        float Time; // seconds after the start of the session
        const char* Name;
    };

    const TimedFuse FUSES[] = {{10.0f, "fl_probe_hit_wing"},
                               {15.0f, "fl_probe_hit_wing"},
                               {20.0f, "fl_probe_hit_wing"},
                               {30.0f, "fl_probe_lose_wing"}};

    typedef int(__cdecl* GetPlayerShipFn)(const unsigned int& playerID, unsigned int& outShipID);
    typedef int(__cdecl* LightFuseFn)(const unsigned int& objID, const char* fuseName, float delay);

    // The only player of a single player session
    const unsigned int PLAYER_ID = 1;

    const DecompPluginHost* s_Host = nullptr;
    float s_SessionTime = 0.0f;
    bool s_InSession = false;
    int s_LitCount = 0;

    template <class Function>
    Function ServerExport(const char* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA("Server.dll"), name));
    }

    void LightFuse(const char* fuseName)
    {
        unsigned int shipID = 0;
        const int shipResult = ServerExport<GetPlayerShipFn>("?GetShip@Player@pub@@YAHABIAAI@Z")(PLAYER_ID, shipID);
        const int fuseResult = ServerExport<LightFuseFn>("?LightFuse@SpaceObj@pub@@YAHABIPBDM@Z")(shipID, fuseName, 0.0f);
        char text[0x80];
        sprintf_s(text, "%s: %s", fuseName, shipResult == 0 && fuseResult == 0 ? "lit" : "failed");
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    int __cdecl OnSessionStart(void* context, void* args)
    {
        s_InSession = true;
        return DECOMP_CONTINUE;
    }

    int __cdecl OnFrame(void* context, void* args)
    {
        if (!s_InSession)
            return DECOMP_CONTINUE;
        s_SessionTime += static_cast<const DecompFrameArgs*>(args)->DeltaSeconds;
        if (s_LitCount < (int)_countof(FUSES) && s_SessionTime >= FUSES[s_LitCount].Time)
        {
            LightFuse(FUSES[s_LitCount].Name);
            ++s_LitCount;
        }
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_GAME)
        return 0;
    s_Host = host;
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_SESSION_START, DECOMP_HOOK_AFTER, 0, OnSessionStart, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER, 0, OnFrame, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
