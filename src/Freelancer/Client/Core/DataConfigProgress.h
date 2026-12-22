// The client's own pass over freelancer.ini after DataConfig::Startup, and the intro.ini state.
//
// It reads the [Data] keys that Common.dll leaves to the client (fonts, rich_fonts, sounds,
// voices, effects, effect_shapes, debris, intro, HUD, igraph), the [Resources] DLLs, then
// audio\SoundCFG.ini, and calls the intro.ini [Images] reader. The progress object of
// DataConfig::Startup itself is not here: it is InitializeEngine's CDataConfigPump
// (Core/EngineInit.cpp).
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include <windows.h>

// [Images] of intro.ini.
struct IntroConfigState
{
    static constexpr unsigned PATH_CAPACITY = 0x40;

    char TGAPath[PATH_CAPACITY];  // "TgaPath"
    // After a successful parse "FRONT_freelancerlogo.tga" (bounded at 0x3f chars) is copied
    // here; the title screen loads it.
    char Logo[PATH_CAPACITY];
    // (rand() * 3) >> 15 after a successful parse; CIntroFocus::Init picks Intro1_Base /
    // Intro2_Base / Intro3_Base from it.
    int IntroBasePick;
    // Starts true; only a "bDrawScripts" key rewrites it.
    bool DrawScripts;
};

IntroConfigState const* GetIntroConfigState();

// InitializeEngine passes g_Display.INIPath. Always true.
bool LoadClientINIData(char const* iniPath);
