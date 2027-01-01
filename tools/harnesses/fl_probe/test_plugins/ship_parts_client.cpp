// fl_probe_ship_parts_client.dll: a test DLL (test_plugin.h) for the scenario inventory_selection.ini. It
// lights the fuses of scenarios/inventory/fuses.ini on the player's ship: one damages the port wing three
// times, the other removes the star wing.

#include "test_plugin.h"
#include "../export_lookup.h"

#include <windows.h>
#include <stdio.h>

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_ship_parts";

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

    float s_SessionTime = 0.0f;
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
        TestPlugin::Log(PLUGIN_NAME, text);
    }
} // namespace

int __cdecl TestPluginStart()
{
    return 1;
}

void __cdecl TestPluginFrame(float deltaSeconds)
{
    s_SessionTime += deltaSeconds;
    if (s_LitCount < (int)_countof(FUSES) && s_SessionTime >= FUSES[s_LitCount].Time)
    {
        LightFuse(FUSES[s_LitCount].Name);
        ++s_LitCount;
    }
}
