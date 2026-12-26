// fl_probe_refuse_<call>_server.dll: a server plugin that ignores one kind of call of the clients, as a wrong
// check of the server would. With it a scenario shows that its checks notice a refused packet. The
// name of the staged file selects the call:
//   fire         weapons
//   target       the selected target
//   sell         a sale at a dealer
//   chat         a chat line
//   ship_update  the position of the ship
//
//   python -I tools/harnesses/fl_probe run <scenario> --set
//     "test_plugin=refuse_call_server -> fl_probe_refuse_fire_server.dll"
//     --setting "[Plugins] server = flhook, fl_probe_refuse_fire"
//
// The runner builds it with cl (build_test_plugin) and stages it beside the EXE (test_plugin).

#include "Decomp/PluginServer.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>

DECOMP_PLUGIN_DECLARE("fl_probe_refuse", "");

namespace
{
    struct Call
    {
        const char* Name;
        unsigned int HookID; // 0: FireWeapon, which has no hook
    };

    constexpr Call CALLS[] = {
        {"fire", 0},
        {"target", DECOMP_SERVER_SET_TARGET},
        {"sell", DECOMP_SERVER_GOOD_SELL},
        {"chat", DECOMP_SERVER_SUBMIT_CHAT},
        {"ship_update", DECOMP_SERVER_SHIP_UPDATE},
    };

    // The place of IServer::FireWeapon in the virtual function table.
    constexpr int FIRE_WEAPON_SLOT = 0;

    using GetServerInterfaceFn = void*(__cdecl*)();

    int __cdecl OnCall(void* context, void* args)
    {
        return DECOMP_SKIP;
    }

    // IServer::FireWeapon(playerID, info).
    void __fastcall IgnoreFireWeapon(void* server, void* unusedEdx, unsigned int playerID, const void* info)
    {
    }

    bool IgnoreFire()
    {
        const HMODULE module = GetModuleHandleA("server.dll");
        const GetServerInterfaceFn getServer =
            module != nullptr
                ? reinterpret_cast<GetServerInterfaceFn>(GetProcAddress(module, "GetServerInterface"))
                : nullptr;
        if (getServer == nullptr)
            return false;
        void** const slot = &(*static_cast<void***>(getServer()))[FIRE_WEAPON_SLOT];
        DWORD protection = 0;
        if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection) == 0)
            return false;
        *slot = reinterpret_cast<void*>(&IgnoreFireWeapon);
        VirtualProtect(slot, sizeof(void*), protection, &protection);
        return true;
    }

    // The call that the name of this DLL selects, or null.
    const Call* SelectedCall()
    {
        HMODULE self = nullptr;
        char path[MAX_PATH] = {};
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<const char*>(&SelectedCall), &self);
        GetModuleFileNameA(self, path, MAX_PATH);
        for (const Call& call : CALLS)
        {
            char name[0x80];
            sprintf_s(name, "fl_probe_refuse_%s_server.dll", call.Name);
            if (strstr(path, name) != nullptr)
                return &call;
        }
        return nullptr;
    }
} // namespace

int __cdecl DecompPluginAttach(const DecompPluginHost* host)
{
    const Call* const call = SelectedCall();
    if (host->Host != DECOMP_HOST_DEDICATED_SERVER || call == nullptr)
        return 0;
    if (call->HookID != 0)
        host->RegisterHook(host->Plugin, call->HookID, DECOMP_HOOK_BEFORE, 0, OnCall, nullptr);
    else if (!IgnoreFire())
        return 0;
    char text[0x80];
    sprintf_s(text, "ignores the calls: %s", call->Name);
    host->Log(host->Plugin, DECOMP_LOG_NOTICE, text);
    return 1;
}

void __cdecl DecompPluginDetach(void)
{
}
