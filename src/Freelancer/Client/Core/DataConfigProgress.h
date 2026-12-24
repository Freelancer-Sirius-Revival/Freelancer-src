// The keys of freelancer.ini that the client reads itself, and the settings of intro.ini.
//
// Retail: freelancer.exe, Client\main.cpp.

#pragma once

#include "Common/IDTypes.h"

#include <windows.h>

#include <vector>

// [Images] and [IntroBases] of intro.ini.
struct IntroConfigState
{
    static constexpr unsigned PATH_CAPACITY = 0x40;

    char TGAPath[PATH_CAPACITY];
    // The picture of the title screen. Empty when intro.ini cannot be read.
    char Logo[PATH_CAPACITY];
    // "bDrawScripts"
    bool DrawScripts;
    // The bases whose start room is the background of the main menu. The original has Intro1_Base,
    // Intro2_Base and Intro3_Base.
    std::vector<UniverseBaseID> IntroBases;
    // The menu picks a base at each visit. The original keeps the first pick.
    bool RandomIntroOnMenuVisit;
};

const IntroConfigState* GetIntroConfigState();

// Always returns true.
bool LoadClientINIData(const char* iniPath);
