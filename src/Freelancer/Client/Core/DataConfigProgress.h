// The keys of freelancer.ini that the client reads itself, and the settings of intro.ini.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include <windows.h>

// [Images] of intro.ini.
struct IntroConfigState
{
    static constexpr unsigned PATH_CAPACITY = 0x40;

    char TGAPath[PATH_CAPACITY];
    // The picture of the title screen. Empty when intro.ini cannot be read.
    char Logo[PATH_CAPACITY];
    // 0 to 2: the menu shows Intro1_Base, Intro2_Base or Intro3_Base.
    int IntroBasePick;
    // "bDrawScripts"
    bool DrawScripts;
};

IntroConfigState const* GetIntroConfigState();

// Always returns true.
bool LoadClientINIData(char const* iniPath);
