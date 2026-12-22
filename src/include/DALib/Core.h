// The exports of DALib.dll that need neither the engine nor the render headers: the two error
// hooks and Startup / OpenData / CloseData / Shutdown. DALib.h includes it and adds the interface
// pointers.
// FLServer.exe's MFC code can include this header and Net.h, but not DALib.h: that one includes
// the DirectX 8 headers, whose enums are also in d3d9types.h, which afxwin.h includes.
//
// Retail: DALib.dll.

#pragma once

#include <windows.h>

#ifdef DALIB_EXPORTS
#define DALIB_API __declspec(dllexport)
#else
#define DALIB_API __declspec(dllimport)
#endif

using FatalErrorFnType = void(__cdecl*)(unsigned int, const char*);
using CriticalWarningFnType = bool(__cdecl*)(unsigned int, const char*);

// The resources.dll string ids for g_CriticalWarningFn; the texts ask whether to go on without the
// subsystem.
enum CriticalWarningId : unsigned int
{
    CRITICAL_WARNING_SOUND_INIT_FAILED = 0xd3,
    CRITICAL_WARNING_DIRECTPLAY_INIT_FAILED = 0xd4,
};

DALIB_API extern FatalErrorFnType g_FatalErrorFn;  // retail: FatalErrorFn
DALIB_API extern CriticalWarningFnType g_CriticalWarningFn;  // retail: CriticalWarningFn

namespace DALib
{
    // Loads the DACOM INI and creates the system container, the sound devices, the engine and the
    // effect library. False when DACOM fails, or when the host does not want to go on without
    // sound.
    DALIB_API bool __cdecl Startup(HWND hwnd, const char* iniPath);
    // Opens the DOS file system at dataPath as g_DataFileSystem.
    DALIB_API void __cdecl OpenData(const char* dataPath);
    DALIB_API void __cdecl CloseData();
    // Does not release g_DataFileSystem: the host calls CloseData.
    DALIB_API void __cdecl Shutdown(HWND hwnd);
}
