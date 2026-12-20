// The perf option registry: the table of named float options, lookup by name and by IDS id, the
// loading and saving of PerfOptions.ini, and the application of changed values.
//
// The registry is described in PerfOptions.h.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#include "PerfOptions.h"
#include "GameFlow/Thorn/Script.h" // the skip_transition_scripts option's apply callback

#include "Space/Environment/CliAsteroid.h"
#include "Space/Environment/NebulaEffect.h"
#include "Common/CliArch.h"
#include "Common/Archetype.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/DecompExtended.h"
#include "Common/RTCSlider.h"
#include "Common/CmnMisc.h"
#include "Common/Timing.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "Space/HUD/HUDTarget.h"
#include "Space/PlayerBehavior.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
#include "Resources/StringIDs.h"
#include "Shading/Shading.h"
#include "Space/Environment/SolarWorld.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // An on/off option is on above this value.
    constexpr float PERF_TOGGLE_ON = 0.5f;
    // A material record option is on above this value.
    constexpr double PERF_OPTION_ON = 0.999;

    // ResolveTexturesGroup's group id for every material.
    constexpr int ALL_MATERIAL_GROUPS = 0;

    // Video memory below 17 MB counts as low; the mask keeps whole megabytes.
    constexpr unsigned long WHOLE_MEGABYTES_MASK = 0xfff00000;
    constexpr unsigned long LOW_VIDEO_MEMORY_BYTES = 17ul << 20;

    // high_detail_textures: above these values the full-size textures (not on low video
    // memory), 32-bit textures, the detail textures and the emissive textures are on.
    constexpr double FULL_SIZE_TEXTURES_ON = 0.6;
    constexpr double TEXTURES_32_BIT_ON = 0.5;
    constexpr double DETAIL_TEXTURES_ON = 0.4;
    constexpr double EMISSIVE_TEXTURES_ON = 0.3;

    // The largest texture width and height loaded without full-size textures; 0: no limit.
    constexpr unsigned long LOW_DETAIL_TEXTURE_SIZE_LIMIT = 0x80;
    constexpr unsigned long NO_TEXTURE_SIZE_LIMIT = 0;

    // level_of_detail below this value is the low detail range.
    constexpr double LOW_LEVEL_OF_DETAIL = 0.75;

    // The applied value of an option that was never applied.
    constexpr float PERF_OPTION_NOT_APPLIED = -1.f;

    // ProbeMachineGraphicsLevel's score without hardware geometry, and with low video memory
    // as well.
    constexpr float GRAPHICS_SCORE_NO_HARDWARE_GEOMETRY = 0.75f;
    constexpr float GRAPHICS_SCORE_LOW_VIDEO_MEMORY = 0.5f;

    // The PerfOptions.ini version this code writes; an older file is not read.
    constexpr float PERF_OPTIONS_VERSION = 5.f;
} // namespace

// Types and helpers local to this file.
namespace
{
    // Seven floats read back through GetPerfOptionSlot(index).
    float s_Slots[PERF_SLOT_COUNT] = {};

    bool s_SkipMachineWarnings = false;

    int   s_MaxSubmittedSounds = 0x20;
    bool  s_EnableTooltips = true;
    bool  s_EnableRollover = true;
    bool  s_Cockpit = false;
    bool  s_AutohideManeuverBar = false;
    bool  s_AdvancedGraphics = false;
    int   s_GeneralGraphics = -1;
    int   s_DefaultGraphics = 0;
    float s_SpaceDustDetail = 1.0f;
    float s_GenericEffectPerf = 1.0f;

    // ftol() truncates toward zero; everything below relies on that.
    int Ftol(float value)
    {
        return (int)value;
    }

    // ------------------------------------------------------------------
    // Apply callbacks.
    // ------------------------------------------------------------------

    // Retail: 0x00428e00
    void ApplyAudioMusic(float value) { SetClientAudioMusicVolume(value); }
    // Retail: 0x00428e30
    void ApplyAudioAmbient(float value) { SetClientAudioAmbientVolume(value); }
    // Retail: 0x00428e60
    void ApplyAudioSfx(float value) { SetClientAudioSfxVolume(value); }
    // Retail: 0x00428e90
    void ApplyAudioInterface(float value) { SetClientAudioInterfaceVolume(value); }
    // Retail: 0x00428ec0
    void ApplyAudioVoice(float value) { SetClientAudioVoiceVolume(value); }

    // Retail: 0x005b6230
    void ApplySoundMaxDistScale(float value)
    {
        // Readers go through GetPerfOptionSlot(PERF_SLOT_SOUND_MAX_DIST_SCALE).
        s_Slots[PERF_SLOT_SOUND_MAX_DIST_SCALE] = value;
    }

    // Retail: 0x005b4bd0
    void ApplySoundLevelOfDetail(float value)
    {
        // floor(2 * (1 - v)) in double, as on the x87 stack.
        s_Slots[PERF_SLOT_SOUND_LEVEL_OF_DETAIL] = value;
        SetClientSoundLOD((int)floor(2.0 * (1.0 - (double)value)));
    }

    // Retail: 0x005b6240
    void ApplyUse3DSounds(float value)
    {
        s_Slots[PERF_SLOT_USE3D_SOUNDS] = value;
    }

    // Retail: 0x005b6250
    void ApplyDynamicCommHead(float value)
    {
        s_Slots[PERF_SLOT_DYNAMIC_COMM_HEAD] = value;
    }

    // Retail: 0x005b6260
    void ApplyDifficultyScale(float value)
    {
        s_Slots[PERF_SLOT_DIFFICULTY_SCALE] = value;
    }

    // Retail: 0x005b3870
    void ApplyMaxSubmittedSounds(float value)
    {
        // The product and sum stay on the x87 stack, so they are not rounded to float.
        s_MaxSubmittedSounds = (int)((double)value * 100.0 + 0.5);
    }

    // Retail: 0x005b37e0
    void ApplyEnableTooltips(float value) { s_EnableTooltips = value > PERF_TOGGLE_ON; }
    // Retail: 0x005b3800
    void ApplyEnableRollover(float value) { s_EnableRollover = value > PERF_TOGGLE_ON; }
    // Retail: 0x005b3820
    void ApplyCockpit(float value) { s_Cockpit = value > PERF_TOGGLE_ON; }

    // Retail: 0x005b3840
    void ApplyAutohideManeuverBar(float value)
    {
        s_AutohideManeuverBar = value > PERF_TOGGLE_ON;
    }

    // Retail: 0x005b3890
    void ApplyGeneralGraphics(float value) { s_GeneralGraphics = Ftol(value); }
    // Retail: 0x005b38a0
    void ApplyAdvancedGraphics(float value) { s_AdvancedGraphics = value != 0.f; }
    // Retail: 0x005b38c0
    void ApplyDefaultGraphics(float value) { s_DefaultGraphics = Ftol(value); }

    // Retail: 0x0054c3e0
    void ApplySpaceDustDetail(float value) { s_SpaceDustDetail = value; }
    // Subtracted from the double 1.0.
    // Retail: 0x004f7090
    void ApplyGenericEffectPerf(float value)
    {
        s_GenericEffectPerf = (float)(1.0 - (double)value);
    }
    // Update existing suns using the quality before rounding it to float.
    // Retail: 0x00510bf0
    void ApplySunEffect(float value)
    {
        // 1.33333 is a double constant, not 4/3. The loop uses the unrounded q.
        double q = (double)value * 1.33333;
        if (q > 1.0)
            q = 1.0;
        g_SunEffectQuality = (float)q;

        // Every star of GetStarSphereList: its sun body's LOD reduction becomes
        // ftol(max LOD * (1.0f - q) + 0.5f).
        double const keep = 1.0 - q;
        StarSphereListNode* const sentinel = GetStarSphereList()->Sentinel;
        for (StarSphereListNode* node = sentinel->Next; node != sentinel; node = node->Next)
        {
            SunEffectBody* const body = node->Sphere->GetSunBody();
            body->SetLODReduction((int)((double)body->GetMaxLOD() * keep + 0.5));
        }
    }

    // The apply shared by AtmosphereMaterialConfig (MATERIAL_RECORD_ATMOSPHERE) and
    // HUDAnimConfig (MATERIAL_RECORD_HUD_ANIMATION).
    // Retail: 0x005b42a0
    void ApplyMaterialRecordOption(unsigned long recordIndex, float value)
    {
        if (DALib::g_MaterialLib == nullptr)
            return;
        unsigned long enabled = 1;
        if (!((double)value > PERF_OPTION_ON))
            enabled = 0;
        DALib::g_MaterialLib->SetGlobalRecordValue(recordIndex, &enabled);
        DALib::g_MaterialLib->ResolveTexturesGroup(ALL_MATERIAL_GROUPS, 0.0f);
    }

    // TurnSensitivity: the player's ship (HUDShipOfObjRw on GetPlayerObjRW, each step
    // null-tested), CEqObj::GetBehaviorInterface; a manager gets
    // IBehaviorManager::SetTurnSensitivity(value).
    // Retail: 0x004c70b0
    void ApplyTurnSensitivity(float value)
    {
        CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
        if (ship == nullptr)
            return;
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            return;
        behavior->SetTurnSensitivity(value);
    }

    void ApplyAtmosphereMaterialConfig(float value)
    {
        ApplyMaterialRecordOption(MATERIAL_RECORD_ATMOSPHERE, value);
    }
    void ApplyHUDAnimConfig(float value)
    {
        ApplyMaterialRecordOption(MATERIAL_RECORD_HUD_ANIMATION, value);
    }

    // Retail: 0x005b4700
    void ApplyUseEnvironmentMaps(float value)
    {
        // Cube map support keeps the raw value in PERF_SLOT_USE_ENVIRONMENT_MAPS,
        // every other path stores 0.
        // The HRESULT is not examined.
        unsigned long cubeMaps = 0;
        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (value > 0.f && pipe != nullptr)
        {
            pipe->QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS, &cubeMaps);
            if (cubeMaps != 0)
            {
                s_Slots[PERF_SLOT_USE_ENVIRONMENT_MAPS] = value;
                return;
            }
        }
        s_Slots[PERF_SLOT_USE_ENVIRONMENT_MAPS] = 0.f;
    }

    // Low video memory limits texture size independently of the 32-bit texture switch.
    // Retail: 0x005b4870
    void ApplyHighDetailTextures(float value)
    {
        unsigned long vidMem = 0;
        int lowVidMem = 0;
        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &vidMem) >= 0)
            lowVidMem = ((vidMem & WHOLE_MEGABYTES_MASK) < LOW_VIDEO_MEMORY_BYTES) ? 1 : 0;

        // Each flag is "v > double constant".
        double const v = (double)value;
        int const highDetail = (v > FULL_SIZE_TEXTURES_ON && lowVidMem == 0) ? 1 : 0;
        int const allow32BitTextures = (v > TEXTURES_32_BIT_ON) ? 1 : 0;
        unsigned long detailTextures = (v > DETAIL_TEXTURES_ON) ? 1 : 0;
        unsigned long emissiveTextures = (v > EMISSIVE_TEXTURES_ON) ? 1 : 0;

        if (DALib::g_MaterialLib != nullptr)
        {
            DALib::g_MaterialLib->SetGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES,
                                                       &detailTextures);
            DALib::g_MaterialLib->SetGlobalRecordValue(MATERIAL_RECORD_EMISSIVE_TEXTURES,
                                                       &emissiveTextures);
            DALib::g_MaterialLib->ResolveTexturesGroup(ALL_MATERIAL_GROUPS, 0.0f);
        }
        if (DALib::g_TextureLib != nullptr)
            DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT,
                                                highDetail != 0 ? NO_TEXTURE_SIZE_LIMIT
                                                                : LOW_DETAIL_TEXTURE_SIZE_LIMIT);
        s_Slots[PERF_SLOT_HIGH_DETAIL_TEXTURES] = highDetail != 0 ? 1.f : 0.f;
        pipe = DALib::g_Pipeline;
        if (pipe != nullptr)
            pipe->SetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, allow32BitTextures);
    }

    // level_of_detail: the option's three tail members, an archetype enumerator, a byte and a
    // float (the last two written by the apply below), are file statics.
    //
    // The enumerator: a record with a companion gets CliObjRecomputeLODPick(companion, 0); every
    // record returns true, so the walk never stops early.
    struct CFLevelOfDetailEnumerator : Archetype::CArchEnumeratorArchetype
    {
        // Retail: 0x005b4540
        bool Enumerate(Archetype::CRootArchetype* record) override
        {
            if (record->Companion != nullptr)
                Archetype::CliObjRecomputeLODPick(record->Companion, nullptr);
            return true;
        }
    };

    CFLevelOfDetailEnumerator s_LevelOfDetailEnumerator;
    bool s_LevelOfDetailLow = false;
    float s_LevelOfDetailScale = 0.f;

    // Set the global scale before recalculating the detail levels of loaded archetypes.
    // Retail: 0x005b4560
    void ApplyLevelOfDetail(float value)
    {
        // A NaN v is not low.
        bool const low = (double)value < LOW_LEVEL_OF_DETAIL;
        s_LevelOfDetailLow = low;

        // All on the x87 stack in double constants, then rounded once to float.
        double scale = 0.0;
        if (low)
            scale = (double)value * (4.0 / 3.0) * 0.5 + 0.5;
        else
            scale = ((double)value - LOW_LEVEL_OF_DETAIL) * 4.0 + 1.0;
        s_LevelOfDetailScale = (float)scale;

        Archetype::SetArchLODGlobals(low ? 1 : 0, s_LevelOfDetailScale);

        Archetype::EnumSimples(&s_LevelOfDetailEnumerator);
        Archetype::EnumShips(&s_LevelOfDetailEnumerator);
        Archetype::EnumEquipment(&s_LevelOfDetailEnumerator);
        Archetype::EnumSolars(&s_LevelOfDetailEnumerator);

        SolarSpheresApplyDetail(s_LevelOfDetailScale);
    }

    // ------------------------------------------------------------------
    // The registry: a fixed table in the static-initializer order of the registrars. That
    // order drives ApplyChangedPerfOptions and SavePerfOptions. The saved count is 36.
    // LoadPerfOptions compares the declared count with the known entries it reads.
    // ------------------------------------------------------------------
    PerfOption s_Options[] = {
        { "mouse_speed",              IDS_MOUSE_SENSITIVITY,      0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyMouseSpeedOption },
        { "gamma_ramp",               IDS_GAMMA,                  0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyGammaRampOption },
        { "DitherControl",            IDS_16_BIT_DITHER,          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyDitherControlOption },
        { "MipFilterControlCallback", 0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyMipFilterControlOption },
        // TurnSensitivity / Nebula / SunEffect / Asteroids / star_sphere: the constructor leaves
        // the IDS name at 0 and passes the IDS to the registration, which stores it when
        // non-zero.
        { "TurnSensitivity",          IDS_TURN_SENSITIVITY,       0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyTurnSensitivity },
        { "generic_effect_perf",      IDS_EFFECT_DETAIL,          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyGenericEffectPerf },
        { "Nebula",                   IDS_NEBULA_DETAIL,          0, 0.f, PERF_OPTION_NOT_APPLIED, NebulaApplyGlobalDetail },
        { "SunEffect",                IDS_SUN_EFFECTS,            0, 0.f, PERF_OPTION_NOT_APPLIED, ApplySunEffect },
        { "Asteroids",                IDS_SPACE_DETAIL,           0, 0.f, PERF_OPTION_NOT_APPLIED, CliAsteroidApplyGlobalDetail },
        { "space_dust_detail",        IDS_BACKGROUND_DUST,        0, 0.f, PERF_OPTION_NOT_APPLIED, ApplySpaceDustDetail },
        { "star_sphere",              IDS_BACKGROUND_STARS,       0, 0.f, PERF_OPTION_NOT_APPLIED, StarSphereApplyDetail },
        { "AtmosphereMaterialConfig", IDS_PLANET_ATMOSPHERES,     0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAtmosphereMaterialConfig },
        { "HUDAnimConfig",            IDS_HUD_ANIMATION,          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyHUDAnimConfig },
        { "level_of_detail",          IDS_OBJECT_DETAIL,          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyLevelOfDetail },
        { "use_environment_maps",     IDS_ENVIRONMENT_MAPS,       0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyUseEnvironmentMaps },
        { "high_detail_textures",     IDS_TEXTURE_DETAIL,         0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyHighDetailTextures },
        { "sound_max_dist_scale",     IDS_MAXIMUM_SOUND_DISTANCE, 0, 0.f, PERF_OPTION_NOT_APPLIED, ApplySoundMaxDistScale },
        { "sound_level_of_detail",    IDS_SOUND_DETAIL_LEVEL,     0, 0.f, PERF_OPTION_NOT_APPLIED, ApplySoundLevelOfDetail },
        { "USE_3D_SOUNDS",            IDS_USE_3D_SOUND,           0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyUse3DSounds },
        { "audio_music",              IDS_MUSIC_VOLUME,           0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAudioMusic },
        { "audio_ambient",            IDS_AMBIANCE_VOLUME,        0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAudioAmbient },
        { "audio_sfx",                IDS_SOUND_EFFECTS_VOLUME,   0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAudioSfx },
        { "audio_interface",          IDS_INTERFACE_VOLUME,       0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAudioInterface },
        { "audio_voice",              IDS_DIALOGUE_VOLUME,        0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAudioVoice },
        // The callback is COMMON.DLL's RtcSlider::SetSlider on the generic option class, whose
        // apply calls it with the value.
        { "rtc_performance",          IDS_CUT_SCENE_DETAIL,       0, 0.f, PERF_OPTION_NOT_APPLIED, RtcSlider::SetSlider },
        { "general_graphics",         0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyGeneralGraphics },
        { "advanced_graphics",        0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAdvancedGraphics },
        { "default_graphics",         0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyDefaultGraphics },
        // 1.0 = transition scripts enabled (the skip latch is set below 0.5), 1.0 on a first run;
        // cockpit (1.0) and DIFFICULTY_SCALE (step * 0.5, 1.0) get their first-run values from
        // CNNPreferences::ApplyPercent, which overwrites the Default * 0.01 seed of PrefOption::ParseLine.
        { "skip_transition_scripts",  IDS_TRANSITION_SCRIPTS,     0, 0.f, PERF_OPTION_NOT_APPLIED, GFScriptSequenceSetSkipOption },
        { "enable_tooltips",          IDS_TOOL_TIPS,              0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyEnableTooltips },
        { "enable_rollover",          IDS_ROLLOVER_HELP,          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyEnableRollover },
        { "cockpit",                  IDS_COCKPIT,                0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyCockpit },
        { "USE_DYNAMIC_COMM_HEAD",    IDS_DYNAMIC_COMM_WINDOW,    0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyDynamicCommHead },
        { "DIFFICULTY_SCALE",         IDS_DIFFICULTY,             0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyDifficultyScale },
        { "autohide_maneuver_bar",    IDS_AUTO_HIDE_MANEUVER_BAR, 0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAutohideManeuverBar },
        { "max_submitted_sounds",     IDS_TOTAL_SOUND_ELEMENTS,   0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyMaxSubmittedSounds },
    };

    unsigned const OPTION_COUNT = sizeof(s_Options) / sizeof(s_Options[0]);
} // namespace

    // Hardware graphics score in [0.25, 1.0], through
    // IRenderPipeline::QueryDeviceAbility.
    //
    // Ability index 4 = HW T&L flag (DevCaps HWTRANSFORMANDLIGHT && DRAWPRIMITIVES2EX).
    // Ability index 3 = video memory bytes.
    // Timing::GetMachineSpeed thresholds are 1000 / 800 / 700.
    // Retail: 0x004a92a0
    float ProbeMachineGraphicsLevel()
    {
        float gfxScore = 1.f;
        unsigned long abilityHwTnL = 0;
        unsigned long abilityVidMem = 0;

        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe != nullptr)
        {
            // The first Query is always reached with gfxScore already 1.0. Failure or a
            // non-zero HW-T&L flag jumps to the CPU-speed half with that 1.0 intact.
            abilityHwTnL = 0;
            Genresult const geometryResult =
                pipe->QueryDeviceAbility(Render::DEVICE_ABILITY_GEOMETRY, &abilityHwTnL);
            if (geometryResult >= 0 && abilityHwTnL == 0)
            {
                // No HW T&L: drop to GRAPHICS_SCORE_NO_HARDWARE_GEOMETRY, then maybe further
                // from VRAM.
                gfxScore = GRAPHICS_SCORE_NO_HARDWARE_GEOMETRY;
                abilityVidMem = 0;
                Genresult const memoryResult =
                    pipe->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &abilityVidMem);
                if (memoryResult >= 0)
                {
                    if ((abilityVidMem & WHOLE_MEGABYTES_MASK) < LOW_VIDEO_MEMORY_BYTES)
                        gfxScore = GRAPHICS_SCORE_LOW_VIDEO_MEMORY;
                }
            }
        }

        // No CPU speed test (0.1 to 3 s, lowered graphics for <= 1000 MHz): every CPU is rated
        // fast (cpuScore = 1.0f).
        float const cpuScore = 1.0f;

        if (gfxScore < cpuScore)
            return gfxScore;
        return cpuScore;
    }

// Retail: 0x005b36b0
PerfOption* FindPerfOption(char const* name)
{
    // The first option whose name matches; name is not null-tested.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        if (strcmp(s_Options[index].Name, name) == 0)
            return &s_Options[index];
    }
    return nullptr;
}

// Retail: 0x005b3770
PerfOption* FindPerfOptionByIDs(int idsName)
{
    // The first option whose IDS name equals idsName. Zero is not special-cased: it finds the
    // first option registered without an IDS name.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        if (s_Options[index].IDsName == idsName)
            return &s_Options[index];
    }
    return nullptr;
}

// Retail: 0x005b3510
float GetPerfOptionSlot(int index)
{
    // No bounds check.
    return s_Slots[index];
}

// Record each change before invoking its callback, in registration order.
// Retail: 0x005b40f0
void ApplyChangedPerfOptions()
{
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        PerfOption& option = s_Options[index];
        if (option.Applied == option.Value)
            continue;
        option.Applied = option.Value;
        if (option.Apply != nullptr)
            option.Apply(option.Value);
    }
}

bool GetSkipMachineWarnings()
{
    return s_SkipMachineWarnings;
}

void SetSkipMachineWarnings(bool skip)
{
    s_SkipMachineWarnings = skip;
}

// Retail: 0x005b3860
int GetMaxSubmittedSounds()
{
    return s_MaxSubmittedSounds;
}

float GetPerfSpaceDustDetail() { return s_SpaceDustDetail; }
float GetPerfGenericEffectPerf() { return s_GenericEffectPerf; }

// Apply callbacks only after validation. A failed check leaves values already read in place.
// Retail: 0x005b38d0
bool LoadPerfOptions(char const* fileName, RenderMode* display)
{
    char userPath[MAX_PATH];
    GetUserDataPath(userPath);

    char iniPath[MAX_PATH];
    _makepath(iniPath, nullptr, userPath, fileName, nullptr);

    for (int slot = 0; slot < PERF_SLOT_COUNT; ++slot)
        s_Slots[slot] = 0.f;

    bool ok = false;
    bool versionOk = false;
    int expected = 0;
    int parsed = 0;

    INIReader ini;
    if (!ini.Open(iniPath, false))
        return false;

    if (ini.ReadHeader())
    {
        do
        {
            if (ini.IsHeader("PerfVersion"))
            {
                if (!ini.ReadValue())
                    continue;
                do
                {
                    if (ini.IsValue("version"))
                        ok = ini.GetValueFloat(0) >= PERF_OPTIONS_VERSION;
                    else if (ini.IsValue("SkipMachineWarnings"))
                        s_SkipMachineWarnings = ini.GetValueBool(0);
                } while (ini.ReadValue());
                // The version verdict is stashed here and restored after every accepted
                // [PerfOptions] entry, so the last entry cannot decide the whole file.
                versionOk = ok;
            }
            else if (ini.IsHeader("PerfCount"))
            {
                while (ini.ReadValue())
                {
                    if (ini.IsValue("count"))
                        expected = Ftol(ini.GetValueFloat(0));
                }
            }
            else if (ini.IsHeader("PerfOptions"))
            {
                if (!ok)
                {
                    g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", __FILE__, __LINE__,
                          "perfoptions out of date -- reverting to defaults");
                    break;
                }
                while (ini.ReadValue())
                {
                    if (!ok)
                        break;
                    PerfOption* option = FindPerfOption(ini.GetNamePtr());
                    if (option == nullptr)
                        continue;
                    float const value = ini.GetValueFloat(0);
                    parsed += 1;
                    // A value below zero or NaN is rejected.
                    if (!(value >= 0.f))
                    {
                        ok = false;
                        versionOk = false;
                        continue;
                    }
                    option->Value = value;
                    ok = versionOk;
                }
            }
            else if (ini.IsHeader("Display") && display != nullptr)
            {
                while (ini.ReadValue())
                {
                    if (ini.IsValue("size"))
                    {
                        display->Width = ini.GetValueInt(0);
                        display->Height = ini.GetValueInt(1);
                    }
                    else if (ini.IsValue("color_bpp"))
                        display->ColorBpp = ini.GetValueInt(0);
                    else if (ini.IsValue("depth_bpp"))
                        display->DepthBpp = ini.GetValueInt(0);
                }
            }
        } while (ini.ReadHeader());

        // The file is trusted only when it lists exactly as many known options as it claims.
        if (parsed != expected)
            ok = false;
    }

    ini.Close();

    if (ok)
        ApplyChangedPerfOptions();

    return ok;
}

// Report the full registry count but write only options applied at least once.
// Retail: 0x005b3ec0
void SavePerfOptions(char const* fileName)
{
    char userPath[MAX_PATH];
    GetUserDataPath(userPath);

    char iniPath[MAX_PATH];
    _makepath(iniPath, nullptr, userPath, fileName, nullptr);

    FILE* file = fopen(iniPath, "w");
    if (file == nullptr)
        return;

    fprintf(file, "[PerfVersion]\nversion=%g\n", (double)PERF_OPTIONS_VERSION);
    fprintf(file, "SkipMachineWarnings=%s\n\n", s_SkipMachineWarnings ? "TRUE" : "FALSE");
    fprintf(file, "[PerfCount]\ncount=%g\n\n", (double)OPTION_COUNT);
    fprintf(file, "[PerfOptions]\n");
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        // Only options applied at least once (not PERF_OPTION_NOT_APPLIED) are written.
        if (s_Options[index].Applied >= 0.f)
            fprintf(file, "%s = %.2f\n", s_Options[index].Name, (double)s_Options[index].Applied);
    }
    // Always written, from the options object; the size is the resolution of the options, which
    // the borderless window keeps while it runs at its monitor's size.
    int width = 0;
    int height = 0;
    RenderMgrGetResolutionSetting(&width, &height);
    fprintf(file, "\n[Display]\n");
    fprintf(file, "size= %d, %d\n", width, height);
    fprintf(file, "color_bpp= %d\n", g_Display.ColorBpp);
    fprintf(file, "depth_bpp= %d\n", g_Display.DepthBpp);
    fclose(file);
}
