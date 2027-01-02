// fl_probe_solar_shield_server.dll: a test DLL (test_plugin.h) for the scenario mp_solar_shield.ini. After the first
// launch of a player it drains the shield of one solar and sets the hull of two solars to 0. Then it
// sets the clock of the repair ahead, so that the scenario does not wait 10 minutes. It logs the
// shields of three solars (solar_shield_watch.h).

#include "solar_shield_watch.h"
#include "../export_lookup.h"

#include <string.h>

namespace
{
    const char* const PLUGIN_NAME = "fl_probe_solar_shield";

    const double DELAY_AFTER_LAUNCH = 3.0;

    // The server repairs the hull 600 s after the damage (WEAPONS_OFFLINE_RECOVERY_TIME in
    // SrvEqObj.cpp).
    const double REPAIR_CLOCK_AHEAD = 580.0;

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

    double s_ClockAhead = 0.0;

    double __cdecl ReadAhead()
    {
        return Timing::Read() + s_ClockAhead;
    }

    // Server.dll reads Timing::Read only for the time of the last damage and for the repair after it.
    bool ReplaceRepairClock()
    {
        unsigned char* const base = reinterpret_cast<unsigned char*>(GetModuleHandleA("Server.dll"));
        if (base == nullptr)
            return false;
        const IMAGE_NT_HEADERS* const headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(
            base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const IMAGE_IMPORT_DESCRIPTOR* import = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(
            base + headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
        for (; import->Name != 0; ++import)
        {
            if (_stricmp(reinterpret_cast<const char*>(base + import->Name), "Common.dll") != 0)
                continue;
            const IMAGE_THUNK_DATA* name =
                reinterpret_cast<const IMAGE_THUNK_DATA*>(base + import->OriginalFirstThunk);
            IMAGE_THUNK_DATA* address = reinterpret_cast<IMAGE_THUNK_DATA*>(base + import->FirstThunk);
            for (; name->u1.AddressOfData != 0; ++name, ++address)
            {
                if (IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal))
                    continue;
                const IMAGE_IMPORT_BY_NAME* const entry =
                    reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + name->u1.AddressOfData);
                if (strcmp(reinterpret_cast<const char*>(entry->Name), "?Read@Timing@@YANXZ") != 0)
                    continue;
                DWORD protection = 0;
                if (VirtualProtect(address, sizeof(*address), PAGE_READWRITE, &protection) == 0)
                    return false;
                address->u1.Function = reinterpret_cast<ULONG_PTR>(&ReadAhead);
                VirtualProtect(address, sizeof(*address), protection, &protection);
                return true;
            }
        }
        return false;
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
    return s_LaunchComplete != nullptr && ReplaceRepairClock() ? 1 : 0;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
    if (s_Launched && !s_Done && Timing::GetGlobalTime() - s_LaunchTime >= DELAY_AFTER_LAUNCH)
    {
        s_Done = true;
        DestroyHulls();
        s_ClockAhead = REPAIR_CLOCK_AHEAD;
    }
    SolarShieldWatch::Update(PLUGIN_NAME);
}
