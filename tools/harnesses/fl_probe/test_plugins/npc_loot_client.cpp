// fl_probe_npc_loot_client.dll: a plugin of the game for the scenarios npc_loot.ini and
// scene_npc_loot.ini. It has the server place the crates of fl_probe_npc_loot.txt, a file beside
// the EXE with a line for each crate:
//   <seconds after the start of the session> <seconds until it is removed> <equipment> <x> <y> <z>
// When the time of a crate is over, it logs whether an NPC has taken it, and removes it if not.
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginClient.h"
#include "Server/SpaceObjInfo.h"
#include "../export_lookup.h"

#include <windows.h>
#include <stdio.h>
#include <string>
#include <vector>

DECOMP_PLUGIN_DECLARE("fl_probe_npc_loot", "");

namespace
{
    const char* const LIST_FILE = "fl_probe_npc_loot.txt";

    struct Crate
    {
        float StartTime;
        float EndTime;
        char Contents[64];
        Vector Position;
        unsigned int ObjectID;
        bool Finished;
    };

    typedef int(__cdecl* CreateLootFn)(unsigned int& outID, const pub::SpaceObj::LootInfo& info);
    typedef int(__cdecl* ExistsFn)(unsigned int objID);
    typedef int(__cdecl* DestroyFn)(unsigned int objID, DestroyType type);
    typedef unsigned int(__cdecl* CreateIDFn)(const char* nickname);

    const DecompPluginHost* s_Host = nullptr;
    std::vector<Crate> s_Crates;
    float s_SessionTime = 0.0f;
    bool s_InSession = false;

    template <class Function>
    Function Export(const char* module, const char* name)
    {
        return reinterpret_cast<Function>(FindExport(GetModuleHandleA(module), name));
    }

    void Log(const char* contents, const char* result)
    {
        char text[0x100];
        sprintf_s(text, "%s %s", contents, result);
        s_Host->Log(s_Host->Plugin, DECOMP_LOG_NOTICE, text);
    }

    void ReadCrates()
    {
        char path[MAX_PATH] = "";
        GetModuleFileNameA(nullptr, path, MAX_PATH);
        const std::string exePath = path;
        const std::string listPath = exePath.substr(0, exePath.find_last_of('\\') + 1) + LIST_FILE;

        FILE* file = nullptr;
        if (fopen_s(&file, listPath.c_str(), "r") != 0)
        {
            Log(LIST_FILE, "not found");
            return;
        }
        Crate crate = {};
        float duration = 0.0f;
        while (fscanf_s(file, "%f %f %63s %f %f %f", &crate.StartTime, &duration, crate.Contents,
                        (unsigned int)sizeof(crate.Contents), &crate.Position.x, &crate.Position.y,
                        &crate.Position.z) == 6)
        {
            crate.EndTime = crate.StartTime + duration;
            s_Crates.push_back(crate);
        }
        fclose(file);
    }

    void PlaceCrate(Crate* crate)
    {
        const CreateIDFn createID = Export<CreateIDFn>("Common.dll", "?CreateID@@YAIPBD@Z");
        const CreateLootFn createLoot =
            Export<CreateLootFn>("Server.dll", "?CreateLoot@SpaceObj@pub@@YAHAAIABULootInfo@12@@Z");

        pub::SpaceObj::LootInfo info = {};
        info.SystemID = (StarSystemID)createID("Li01");
        info.EquipArchID = (GameArchetypeID)createID(crate->Contents);
        info.Position = crate->Position;
        info.Orientation = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        info.Units = 1;
        info.HitPtsScale = 1.0f;
        info.CanAITractor = true;
        if (createLoot(crate->ObjectID, info) != 0)
        {
            Log(crate->Contents, "not created");
            crate->Finished = true;
        }
    }

    void FinishCrate(Crate* crate)
    {
        const ExistsFn existsAndAlive = Export<ExistsFn>("Server.dll", "?ExistsAndAlive@SpaceObj@pub@@YAHI@Z");
        const DestroyFn destroy = Export<DestroyFn>("Server.dll", "?Destroy@SpaceObj@pub@@YAHIW4DestroyType@@@Z");
        crate->Finished = true;
        if (existsAndAlive(crate->ObjectID) != 0)
        {
            Log(crate->Contents, "taken");
            return;
        }
        Log(crate->Contents, "left");
        destroy(crate->ObjectID, DESTROY_VANISH);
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
        for (Crate& crate : s_Crates)
        {
            if (crate.Finished || s_SessionTime < crate.StartTime)
                continue;
            if (crate.ObjectID == 0)
                PlaceCrate(&crate);
            else if (s_SessionTime >= crate.EndTime)
                FinishCrate(&crate);
        }
        return DECOMP_CONTINUE;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    if (host->Host != DECOMP_HOST_GAME)
        return 0;
    s_Host = host;
    ReadCrates();
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_SESSION_START, DECOMP_HOOK_AFTER, 0, OnSessionStart, nullptr);
    host->RegisterHook(host->Plugin, DECOMP_CLIENT_FRAME, DECOMP_HOOK_AFTER, 0, OnFrame, nullptr);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
    s_Host = nullptr;
}
