// test_plugins.cpp -- Loads the test DLLs of a scenario (test_plugin = ...) and calls them.

#include "probe_internal.h"

#include <sstream>

namespace probe {

// The runner names the staged DLLs in FL_PROBE_PLUGINS, paths below the folder of the EXE with ";"
// between them. fl_probe_*_client.dll is for the game, fl_probe_*_server.dll for the process that runs
// the server, which in single player is the game. test_plugins/test_plugin.h has their functions.
//
// Event: test_plugin with the name of the DLL and whether it has started.

namespace {

using FnTestPluginStart = int(__cdecl*)();
using FnTestPluginFrame = void(__cdecl*)(float deltaSeconds);

std::vector<FnTestPluginFrame> g_TestPluginFrames;
bool g_TestPluginsLoaded = false;
ULONGLONG g_TestPluginsMs = 0;

// FLServer: after the start of the server. The game: in space or on a base, so Server.dll (in
// multiplayer remoteserver.dll) has started and the first loading is over.
bool TestPluginsReady() {
    if (g_ProbeRole == "server") {
        return GetModuleHandleA("server.dll") != nullptr;
    }
    if (g_ProbeRole != "client" && ScenePlayerShip() != 0) {
        return true;
    }
    return GetGameEventCount("entered_space") > 0 || GetGameEventCount("entered_base") > 0;
}

void LoadTestPlugin(const std::string& name) {
    const HMODULE module = LoadLibraryA((GetExeDir() + "\\" + name).c_str());
    const DWORD error = module != nullptr ? 0 : GetLastError();
    const auto start =
        module != nullptr ? reinterpret_cast<FnTestPluginStart>(GetProcAddress(module, "TestPluginStart")) : nullptr;
    const auto frame =
        module != nullptr ? reinterpret_cast<FnTestPluginFrame>(GetProcAddress(module, "TestPluginFrame")) : nullptr;
    const bool ok = start != nullptr && frame != nullptr && start() != 0;
    if (ok) {
        g_TestPluginFrames.push_back(frame);
    }
    WriteLogLine("\"event\":\"test_plugin\",\"name\":\"" + JsonEscape(name) + "\",\"ok\":" + (ok ? "true" : "false") +
                 ",\"error\":" + std::to_string(error) + ",\"frame\":" + std::to_string(g_TotalFrames));
}

void LoadTestPlugins(const char* ending) {
    std::istringstream names(GetEnvString("FL_PROBE_PLUGINS"));
    std::string name;
    while (std::getline(names, name, ';')) {
        const std::string lower = ToLower(name);
        const size_t length = std::strlen(ending);
        if (lower.size() > length && lower.compare(lower.size() - length, length, ending) == 0) {
            LoadTestPlugin(name);
        }
    }
}

}  // namespace

void TestPluginsTick() {
    // Before the client DLLs and without waiting for a ship: story_server reports a mission from its
    // first frame on.
    static bool s_ServerLoaded = false;
    if (!s_ServerLoaded && g_ProbeRole != "client" && GetModuleHandleA("server.dll") != nullptr) {
        s_ServerLoaded = true;
        LoadTestPlugins("_server.dll");
    }
    if (!g_TestPluginsLoaded && TestPluginsReady()) {
        g_TestPluginsLoaded = true;
        g_TestPluginsMs = ProbeClockMs();
        if (g_ProbeRole != "server") {
            LoadTestPlugins("_client.dll");
        }
    }
    if (!g_TestPluginsLoaded) {
        return;
    }
    const ULONGLONG now = ProbeClockMs();
    const float deltaSeconds = static_cast<float>(now - g_TestPluginsMs) / 1000.0f;
    g_TestPluginsMs = now;
    for (const FnTestPluginFrame frame : g_TestPluginFrames) {
        frame(deltaSeconds);
    }
}

}  // namespace probe
