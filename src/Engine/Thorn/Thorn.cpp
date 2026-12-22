// The DLL entry of Thorn: DllMain registers the script engine, the parameter curves and the spline paths
// with DACOM and opens the Lua state. The declarations are in ThornInternal.h.
// docs/re/thorn.md describes the module.
//
// Retail: Thorn.dll, Src\THORN\Thorn.cpp and the DllMain parts of ParamCurve.cpp, SplinePath.cpp.

#include "ThornInternal.h"
#include "Decomp/TextOrEmpty.h"

// The DLL exports no names; its components are reached through DACOM registration.

void ThornFdump(const char* message)
{
    if (message != nullptr)
        OutputDebugStringA(message);
    if (g_Fdump != nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
              __FILE__, __LINE__,
              TextOrEmpty(message));
    }
}

// Retail: 0x06f3b8b0
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        if (RegisterScriptEngine() == GR_OK)
            ThornLuaOpen();
        RegisterParamCurves();
        RegisterSplinePaths();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        ThornLuaClose();
    }
    return TRUE;
}
