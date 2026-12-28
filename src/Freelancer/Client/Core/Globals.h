// The settings, the command line and the global state of the client.
//
// Retail: freelancer.exe, the BSS and .data recovered from WinMain.

#pragma once

#include <windows.h>

#include "GameOptions.h"
#include "Render/RenderMode.h"

// Copies at most capacity - 1 characters and a terminator. Returns the length of the copy. A null
// src returns 0 and leaves dest as it is.
unsigned CopyBoundedString(char* dest, unsigned capacity, const char* src);

// Length is the answer of CopyBoundedString.
struct ClientPathString
{
    unsigned Length;
    char Text[MAX_PATH];

    const char* CStr() const { return Text; }
};

struct ClientCommandLine;

// With these values the pipeline chooses the mode.
constexpr int RENDER_MODE_SELECT_INDEX = -1;
constexpr int RENDER_MODE_DISPLAY_COLOR_BPP = -1;
constexpr int RENDER_MODE_ANY_DEPTH_BPP = -1;

// The settings g_Display. The base is the display mode.
struct DisplaySettings : RenderMode
{
    int Options[GAME_OPT_COUNT];
    ClientPathString INIPath;
    ClientPathString DataPath;      // [Freelancer] data path
    ClientPathString MovieFiles[3]; // [Startup] movie_file
    ClientPathString GateTunnels;   // [Data] gate_tunnels
    ClientPathString JumpEffect;    // [Data] jump_effect
    // [Developer] run_when_inactive: a single-player game in a window goes on while the window is
    // inactive.
    bool PresentWhenInactive;

    void LoadStartupConfig(const ClientCommandLine* commandLine);

    // Applies the words +B, -B, +F, -F, +W and +M<width>. True when there was one.
    bool ApplyCmdlineOverrides(const ClientCommandLine* commandLine);
};

// Parse splits the text at spaces and tabs; double quotes keep a word together. It cuts a text that
// is too long and drops words after the 16th.
struct ClientCommandLine
{
    unsigned Count = 0;
    char* Argv[16] = {};
    char Buffer[0x200] = {};

    void Parse(const char* commandLine);
};

// A word such as "+M800" or "-F". Letter is in upper case, and 0 for a word without a sign.
struct CommandLineSwitch
{
    char Letter;
    bool Plus;
    const char* Value;
};

CommandLineSwitch ParseSwitch(const char* token);

struct IEnvironment;

struct ClientGlobals
{
    HINSTANCE Instance;
    HWND Window;
    HMODULE Resources;
    unsigned int PackedVersion;
    IEnvironment* CurrentState;
};

extern DisplaySettings g_Display;
extern ClientGlobals g_ClientGlobals;

// "+X" of the command line.
extern bool g_FpExceptionTrap;

bool InitializeEngine(const ClientCommandLine* commandLine);

// Shows the string and, below it, the text (null for none), and ends the program.
__declspec(noreturn) void __cdecl ClientFatalError(unsigned int id, const char* text);
void OpenSpewLog();
// The trap is off while a frame is drawn.
void SetFpuExceptionTrap(bool enable);
