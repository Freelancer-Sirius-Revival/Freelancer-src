// What every test DLL of this folder has: the two functions that the probe calls (probe/
// test_plugins.cpp), the log and the replacement of a virtual function of the server.
//
// The runner builds a DLL with cl (build_test_plugin) and stages it beside the EXE (test_plugin).
// The probe loads it: fl_probe_*_client.dll into the game, fl_probe_*_server.dll into FLServer and
// into the single player game. The programs themselves know nothing of these DLLs.

#pragma once

#include "DACOM/FdumpSeverity.h"

#include <windows.h>

// Called once per frame, in the game from the first base or ship of the player on. deltaSeconds: the
// time of the probe's clock since the last call.
extern "C" __declspec(dllexport) void __cdecl TestPluginFrame(float deltaSeconds);

// Called once after loading. 0: the DLL does nothing in this process.
extern "C" __declspec(dllexport) int __cdecl TestPluginStart();

namespace TestPlugin
{
    // A line of the program's log: "Plugin <name>: <text>".
    inline void Log(const char* name, const char* text)
    {
        typedef void(__cdecl * FdumpFn)(int severity, const char* format, ...);
        FdumpFn* const fdump =
            reinterpret_cast<FdumpFn*>(GetProcAddress(GetModuleHandleA("dacom.dll"), "g_Fdump"));
        if (fdump != nullptr && *fdump != nullptr)
            (*fdump)(FDUMP_NOTICE, "Plugin %s: %s\n", name, text);
    }

    // The places in the virtual function table of IServer (Server/IServer.h).
    enum ServerSlot
    {
        SLOT_FIRE_WEAPON = 0,
        SLOT_SHUTDOWN = 10,
        SLOT_GF_GOOD_SELL = 44,
        SLOT_LAUNCH_COMPLETE = 47,
    };

    // The only function of IChatServer.
    const int SLOT_SUBMIT_CHAT = 0;

    // Puts function into the table of the server's object and returns the function that was there.
    // getter: GetServerInterface or GetChatServerInterface of Server.dll. null when that fails.
    inline void* ReplaceServerFunction(const char* getter, int slotIndex, void* function)
    {
        typedef void*(__cdecl * GetInterfaceFn)();
        const HMODULE module = GetModuleHandleA("server.dll");
        const GetInterfaceFn getInterface =
            module != nullptr ? reinterpret_cast<GetInterfaceFn>(GetProcAddress(module, getter)) : nullptr;
        if (getInterface == nullptr)
            return nullptr;
        void** const slot = &(*static_cast<void***>(getInterface()))[slotIndex];
        DWORD protection = 0;
        if (VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection) == 0)
            return nullptr;
        void* const previous = *slot;
        *slot = function;
        VirtualProtect(slot, sizeof(void*), protection, &protection);
        return previous;
    }

    // Whether the data of a chat message has this text. The text in it is not zero terminated.
    inline bool ChatDataHasText(const void* data, unsigned long size, const wchar_t* text)
    {
        const unsigned long length = (unsigned long)(wcslen(text) * sizeof(wchar_t));
        for (unsigned long start = 0; start + length <= size; ++start)
        {
            if (memcmp(static_cast<const char*>(data) + start, text, length) == 0)
                return true;
        }
        return false;
    }
} // namespace TestPlugin
