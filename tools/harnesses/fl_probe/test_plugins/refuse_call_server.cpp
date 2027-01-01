// fl_probe_refuse_<call>_server.dll: a test DLL (test_plugin.h) that makes the server ignore one kind of
// call of the clients, as a wrong check of the server would. With it a scenario shows that its checks
// notice a refused packet. The name of the staged file selects the call:
//   fire         weapons
//   sell         a sale at a dealer
//   chat         a chat line
//
//   python -I tools/harnesses/fl_probe run <scenario> --set
//     "test_plugin=refuse_call_server -> fl_probe_refuse_fire_server.dll"

#include "test_plugin.h"

#include <stdio.h>
#include <string.h>

namespace
{
    // IServer::FireWeapon(playerID, info).
    void __fastcall IgnoreFireWeapon(void* server, void* unusedEdx, unsigned int playerID, const void* info)
    {
    }

    // IServer::GFGoodSell(info, sessionID).
    void __fastcall IgnoreGoodSell(void* server, void* unusedEdx, const void* info, unsigned int clientID)
    {
    }

    // IChatServer::SubmitChat(sender, size, data, target, systemID).
    void __fastcall IgnoreSubmitChat(void* server, void* unusedEdx, unsigned int sender, unsigned long size,
                                     const void* data, unsigned int target, unsigned int systemID)
    {
    }

    struct Call
    {
        const char* Name;
        const char* Getter;
        int Slot;
        void* Replacement;
    };

    const Call CALLS[] = {
        {"fire", "GetServerInterface", TestPlugin::SLOT_FIRE_WEAPON, reinterpret_cast<void*>(&IgnoreFireWeapon)},
        {"sell", "GetServerInterface", TestPlugin::SLOT_GF_GOOD_SELL, reinterpret_cast<void*>(&IgnoreGoodSell)},
        {"chat", "GetChatServerInterface", TestPlugin::SLOT_SUBMIT_CHAT, reinterpret_cast<void*>(&IgnoreSubmitChat)},
    };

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

int __cdecl TestPluginStart()
{
    const Call* const call = SelectedCall();
    if (call == nullptr || TestPlugin::ReplaceServerFunction(call->Getter, call->Slot, call->Replacement) == nullptr)
        return 0;
    char text[0x80];
    sprintf_s(text, "ignores the calls: %s", call->Name);
    TestPlugin::Log("fl_probe_refuse", text);
    return 1;
}

void __cdecl TestPluginFrame(float /*deltaSeconds*/)
{
}
