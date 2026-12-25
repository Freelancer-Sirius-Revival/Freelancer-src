// fl_probe_npc_loot_client.dll: a plugin of the game for scenario npc_loot.ini. Five seconds after
// the player's session starts it has the server place a crate near the NPC of the test mission. It
// logs whether the crate is gone after 20 seconds, removes one that is left, and goes on with the
// next contents.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginClient.h"
#include "Server/SpaceObjInfo.h"

#include <windows.h>
#include <stdio.h>

DECOMP_PLUGIN_DECLARE("fl_probe_npc_loot", "");

namespace
{
    char const* const CONTENTS[] = {"commodity_gold", "li_gun01_mark01", "commodity_alien_artifacts"};
    constexpr int CONTENTS_COUNT = sizeof(CONTENTS) / sizeof(CONTENTS[0]);
    constexpr float FIRST_CRATE = 5.0f;
    constexpr float CRATE_SECONDS = 20.0f;
    // On the path of the NPC of npc_loot/msn.ini.
    constexpr Vector CRATE_POSITION = {-32900.0f, 150.0f, -26400.0f};

    typedef int(__cdecl* CreateLootFn)(unsigned int& outID, pub::SpaceObj::LootInfo const& info);
    typedef int(__cdecl* ExistsFn)(unsigned int objID);
    typedef int(__cdecl* DestroyFn)(unsigned int objID, DestroyType type);
    typedef unsigned int(__cdecl* CreateIDFn)(char const* nickname);

    DecompPluginHost const* s_Host = nullptr;
    float s_SessionTime = 0.0f;
    unsigned int s_CrateID = 0;
    int s_Index = -1;
    bool s_InSession = false;

    template <class Function>
    Function Export(char const* module, char const* name)
    {
        return reinterpret_cast<Function>(GetProcAddress(GetModuleHandleA(module), name));
    }

    void Log(char const* contents, char const* result)
    {
        char text[0x100];
        sprintf_s(text, "%s %s", contents, result);
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    void PlaceCrate(char const* contents)
    {
        CreateIDFn const createID = Export<CreateIDFn>("Common.dll", "?CreateID@@YAIPBD@Z");
        CreateLootFn const createLoot =
            Export<CreateLootFn>("Server.dll", "?CreateLoot@SpaceObj@pub@@YAHAAIABULootInfo@12@@Z");

        pub::SpaceObj::LootInfo crate = {};
        crate.SystemID = createID("Li01");
        crate.EquipArchID = createID(contents);
        crate.Position = CRATE_POSITION;
        crate.Orientation = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        crate.Units = 1;
        crate.HitPtsScale = 1.0f;
        crate.CanAITractor = true;
        s_CrateID = 0;
        if (createLoot(s_CrateID, crate) != 0)
            Log(contents, "not created");
    }

    void FinishCrate(char const* contents)
    {
        ExistsFn const existsAndAlive = Export<ExistsFn>("Server.dll", "?ExistsAndAlive@SpaceObj@pub@@YAHI@Z");
        DestroyFn const destroy = Export<DestroyFn>("Server.dll", "?Destroy@SpaceObj@pub@@YAHIW4DestroyType@@@Z");
        if (existsAndAlive(s_CrateID) != 0)
        {
            Log(contents, "taken");
            return;
        }
        Log(contents, "left");
        destroy(s_CrateID, DESTROY_VANISH);
    }

    int __cdecl OnSessionStart(void* context, void* args)
    {
        s_InSession = true;
        return DECOMP_CONTINUE;
    }

    int __cdecl OnFrame(void* context, void* args)
    {
        if (!s_InSession || s_Index >= CONTENTS_COUNT)
            return DECOMP_CONTINUE;
        s_SessionTime += static_cast<DecompFrameArgs const*>(args)->DeltaSeconds;
        if (s_SessionTime < FIRST_CRATE + CRATE_SECONDS * (float)(s_Index + 1))
            return DECOMP_CONTINUE;
        if (s_Index >= 0)
            FinishCrate(CONTENTS[s_Index]);
        ++s_Index;
        if (s_Index < CONTENTS_COUNT)
            PlaceCrate(CONTENTS[s_Index]);
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(DecompPluginHost const* host)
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
