// The graphics, sound and comfort options that PerfOptions.ini in the user's folder keeps. Every
// option has a function that applies its value.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#pragma once

// LoadPerfOptions returns false for a missing or old file. The start then sets the defaults with
// CNNPreferences::SeedGraphicsDefaults.

struct RenderMode;

struct PerfOption
{
    const char* Name;
    int         IDsName;        // 0 = not in the options menu
    void        (*Apply)(float); // null for an option that is only read through Applied
    float       Value = 0.f;
    float       Applied = -1.f; // the value in effect; -1 for none yet
};

PerfOption* FindPerfOption(const char* name);
PerfOption* FindPerfOptionByIDs(int idsName);

// Values that other code reads through GetPerfOptionSlot.
enum PerfSlot
{
    PERF_SLOT_USE_ENVIRONMENT_MAPS = 0,
    PERF_SLOT_HIGH_DETAIL_TEXTURES = 1,
    PERF_SLOT_SOUND_MAX_DIST_SCALE = 2,
    PERF_SLOT_SOUND_LEVEL_OF_DETAIL = 3,
    PERF_SLOT_USE3D_SOUNDS = 4,
    PERF_SLOT_DYNAMIC_COMM_HEAD = 5,
    PERF_SLOT_DIFFICULTY_SCALE = 6,
    PERF_SLOT_COUNT = 7
};

float GetPerfOptionSlot(int index);

// Applies the options whose Value differs from Applied.
void ApplyChangedPerfOptions();

// fileName has no folder. Loading reads the resolution of [Display] into display; saving takes it
// from g_Display. The options for the display mode go to and come from RenderMgr.
bool LoadPerfOptions(const char* fileName, RenderMode* display);
void SavePerfOptions(const char* fileName);

// 0.25 to 1, from the abilities of the graphics card.
float ProbeMachineGraphicsLevel();

bool GetSkipMachineWarnings();
void SetSkipMachineWarnings(bool skip);

// How many sounds can play at the same time.
int GetMaxSubmittedSounds();

float GetPerfSpaceDustDetail();
float GetPerfGenericEffectPerf();
