// The client's shared state and the structures behind it: the options object (DisplaySettings),
// the command-line block, the client globals, the bounded string copy and the start-up calls
// of WinMain.
//
// The render manager state is in RenderMgr.h, the frame timer in FrameTimer.h. The definitions
// are in Window.cpp, RenderMgr.cpp, Config.cpp, EngineInit.cpp and Main.cpp.
//
// Retail: freelancer.exe, the BSS and .data recovered from WinMain.

#pragma once

#include <windows.h>

#include "GameOptions.h"
#include "Render/RenderMode.h"

// The exe's bounded string copy: copies min(strlen(src), capacity - 1) chars and a terminator
// into dest and returns the count copied. A null src returns 0 and leaves dest untouched
// (callers that can see a null clear the buffer themselves). Shared by the options object below
// and many loaders across the exe.
unsigned CopyBoundedString(char* dest, unsigned capacity, const char* src);

// The {length, text[0x104]} path buffer the options object keeps its strings in.
// CopyBoundedString fills Text and the caller stores the returned length in front of it; CStr
// returns Text.
struct ClientPathString
{
    unsigned Length;
    char Text[MAX_PATH];

    const char* CStr() const { return Text; }
};

struct ClientCommandLine;

// The RenderMode values that leave the choice to the pipeline: no adapter mode index
// (CreateBuffers selects one), the display's colour depth, and any depth buffer.
constexpr int RENDER_MODE_SELECT_INDEX = -1;
constexpr int RENDER_MODE_DISPLAY_COLOR_BPP = -1;
constexpr int RENDER_MODE_ANY_DEPTH_BPP = -1;

// The options object g_Display. Its base is the render mode RenderMgrCreateBuffers hands to the
// pipeline's CreateBuffers as the out mode; the rest is LoadStartupConfig's freelancer.ini state.
// LoadStartupConfig sets the mode to -1, 60, 1024 x 768, -1, -1, 0, interval 1, 2 buffers,
// SwapFlip 1 (cleared by "+B"), full screen ("F"/"W").
struct DisplaySettings : RenderMode
{
    // LoadStartupConfig sets the defaults before the developer overrides are applied.
    int Options[GAME_OPT_COUNT];
    ClientPathString INIPath;       // "Freelancer.ini"
    ClientPathString DataPath;      // "..\\Data" / [Freelancer] data path
    ClientPathString MovieFiles[3]; // [Startup] movie_file, first three only
    ClientPathString GateTunnels;   // [Data] gate_tunnels
    ClientPathString JumpEffect;    // [Data] jump_effect
    // Cleared by LoadStartupConfig, set by [Developer] run_when_inactive; ClientWndProc's
    // WM_ACTIVATEAPP keeps a windowed single-player session presenting with it.
    bool PresentWhenInactive;
    // The original has a flag here that "+Q"/"-Q" sets and nothing reads.

    // Called on g_Display with WinMain's command line.
    void LoadStartupConfig(const ClientCommandLine* commandLine);

    // Works on the RenderMode base: applies "+B/-B", "+F/-F", "+W", "+M<size>". True if any of those letters was seen.
    bool ApplyCmdlineOverrides(const ClientCommandLine* commandLine);
};

// WinMain's command-line block. The constructor zeroes Count; Parse copies lpCmdLine into Buffer
// and splits it in place on " \t", honouring double quotes, appending each token to Argv.
// Parse truncates the text to fit Buffer and stops when Argv is full.
struct ClientCommandLine
{
    unsigned Count;
    char* Argv[16];
    char Buffer[0x200];

    ClientCommandLine();
    void Parse(const char* commandLine);
};

struct IEnvironment;

struct ClientGlobals
{
    HINSTANCE Instance;
    HWND Window;
    HMODULE Resources;
    unsigned int PackedVersion;
    IEnvironment* CurrentState; // the current client state (IEnvironment.h)
};

extern DisplaySettings g_Display;
extern ClientGlobals g_ClientGlobals;

// "+X"/"-X" (LoadStartupConfig's command-line loop); WinMain and the frame bracket
// (TryBeginFrame / EndSceneHalf) gate SetFpuExceptionTrap on it.
extern bool g_FpExceptionTrap;

// The "WinDebug" root window: InitializeEngine stores WinFactoryCreate("WinDebug", "WinDebug", 0,
// 0), the atexit teardown deletes its tree. No WinFactory in the exe registers the class
// "WinDebug", so the root is always null.
struct CWin3D;
extern CWin3D* g_WinDebugRoot;

bool InitializeEngine(const ClientCommandLine* commandLine);
void OpenSpewLog();
// Developer FPU-exception-trap toggle, "+X"/"-X"-gated (g_FpExceptionTrap). It runs every frame
// (off in TryBeginFrame, on again in EndSceneHalf), not just once at WinMain startup.
void SetFpuExceptionTrap(bool enable);
