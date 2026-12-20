// fl_probe_hd_import.dll: a DLL that imports FLHook.dll, as the plugins built for HD Edition's FLHook
// do (scenario mp_flhook_load.ini). The FLHook port must refuse it from its plugins folder without
// loading it: Windows would not find FLHook.dll.
//
// The runner builds it with cl (build_test_plugin, the import library from FLHook.def) and stages
// it as plugins/fl_probe_hd_import.dll.

#pragma comment(lib, "FLHook.lib")

extern "C" __declspec(dllimport) int FlProbeFlhookImport();

extern "C" __declspec(dllexport) int FlProbeCallFlhook()
{
    return FlProbeFlhookImport();
}
