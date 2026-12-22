// The options of PerfOptions.ini: the table, loading, saving and applying.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#include "PerfOptions.h"
#include "GameFlow/Thorn/Script.h"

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

#include <algorithm>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

namespace
{
    constexpr float PERF_TOGGLE_ON = 0.5f;
    // For the options of the material library.
    constexpr double PERF_OPTION_ON = 0.999;

    constexpr int ALL_MATERIAL_GROUPS = 0;

    // The mask keeps whole megabytes.
    constexpr unsigned long WHOLE_MEGABYTES_MASK = 0xfff00000;
    constexpr unsigned long LOW_VIDEO_MEMORY_BYTES = 17ul << 20;

    // The options that high_detail_textures switches on above these values. Full-size textures also
    // need enough video memory.
    constexpr double FULL_SIZE_TEXTURES_ON = 0.6;
    constexpr double TEXTURES_32_BIT_ON = 0.5;
    constexpr double DETAIL_TEXTURES_ON = 0.4;
    constexpr double EMISSIVE_TEXTURES_ON = 0.3;

    // In pixels; 0 stands for no limit.
    constexpr unsigned long LOW_DETAIL_TEXTURE_SIZE_LIMIT = 0x80;
    constexpr unsigned long NO_TEXTURE_SIZE_LIMIT = 0;

    constexpr double LOW_LEVEL_OF_DETAIL = 0.75;

    constexpr float PERF_OPTION_NOT_APPLIED = -1.f;

    constexpr float GRAPHICS_SCORE_NO_HARDWARE_GEOMETRY = 0.75f;
    constexpr float GRAPHICS_SCORE_LOW_VIDEO_MEMORY = 0.5f;

    // An older file is not read.
    constexpr float PERF_OPTIONS_VERSION = 5.f;
} // namespace

namespace
{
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

    int Ftol(float value)
    {
        return (int)value;
    }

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
        s_Slots[PERF_SLOT_SOUND_MAX_DIST_SCALE] = value;
    }

    // Retail: 0x005b4bd0
    void ApplySoundLevelOfDetail(float value)
    {
        s_Slots[PERF_SLOT_SOUND_LEVEL_OF_DETAIL] = value;
        SetClientSoundLOD((int)floor(2.0 * (1.0 - value)));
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
        s_MaxSubmittedSounds = (int)(value * 100.0 + 0.5);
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
    // Retail: 0x004f7090
    void ApplyGenericEffectPerf(float value)
    {
        s_GenericEffectPerf = 1.0f - value;
    }
    // Retail: 0x00510bf0
    void ApplySunEffect(float value)
    {
        g_SunEffectQuality = std::min<float>(value * 1.33333f, 1.0f);

        // Every star loses the share of its detail levels that the quality leaves out.
        float const dropped = 1.0f - g_SunEffectQuality;
        for (CStarSphere* const star : GetStarSphereList())
        {
            SunEffectBody* const body = star->GetSunBody();
            body->SetLODReduction((int)(body->GetMaxLOD() * dropped + 0.5f));
        }
    }

    // Retail: 0x005b42a0
    void ApplyMaterialRecordOption(unsigned long recordIndex, float value)
    {
        if (DALib::g_MaterialLib == nullptr)
            return;
        unsigned long enabled = value > PERF_OPTION_ON ? 1 : 0;
        DALib::g_MaterialLib->SetGlobalRecordValue(recordIndex, &enabled);
        DALib::g_MaterialLib->ResolveTexturesGroup(ALL_MATERIAL_GROUPS, 0.0f);
    }

    // Applies to the ship that the player has at this moment.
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
        // Needs a card with cube maps.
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

    // Retail: 0x005b4870
    void ApplyHighDetailTextures(float value)
    {
        unsigned long vidMem = 0;
        int lowVidMem = 0;
        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe->QueryDeviceAbility(Render::DEVICE_ABILITY_VIDEO_MEMORY, &vidMem) >= 0)
            lowVidMem = ((vidMem & WHOLE_MEGABYTES_MASK) < LOW_VIDEO_MEMORY_BYTES) ? 1 : 0;

        int const highDetail = (value > FULL_SIZE_TEXTURES_ON && lowVidMem == 0) ? 1 : 0;
        int const allow32BitTextures = (value > TEXTURES_32_BIT_ON) ? 1 : 0;
        unsigned long detailTextures = (value > DETAIL_TEXTURES_ON) ? 1 : 0;
        unsigned long emissiveTextures = (value > EMISSIVE_TEXTURES_ON) ? 1 : 0;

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

    // Chooses the detail level of every loaded model again.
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

    // The global scale comes first: the models below use it.
    // Retail: 0x005b4560
    void ApplyLevelOfDetail(float value)
    {
        bool const low = value < LOW_LEVEL_OF_DETAIL;
        s_LevelOfDetailLow = low;
        s_LevelOfDetailScale = (float)(low ? value * (4.0 / 3.0) * 0.5 + 0.5
                                           : (value - LOW_LEVEL_OF_DETAIL) * 4.0 + 1.0);

        Archetype::SetArchLODGlobals(low, s_LevelOfDetailScale);

        Archetype::EnumSimples(&s_LevelOfDetailEnumerator);
        Archetype::EnumShips(&s_LevelOfDetailEnumerator);
        Archetype::EnumEquipment(&s_LevelOfDetailEnumerator);
        Archetype::EnumSolars(&s_LevelOfDetailEnumerator);

        SolarSpheresApplyDetail(s_LevelOfDetailScale);
    }

    // The order is the order in which the options are applied and saved.
    PerfOption s_Options[] = {
        { "mouse_speed",              IDS_MOUSE_SENSITIVITY,      0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyMouseSpeedOption },
        { "gamma_ramp",               IDS_GAMMA,                  0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyGammaRampOption },
        { "DitherControl",            IDS_16_BIT_DITHER,          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyDitherControlOption },
        { "MipFilterControlCallback", 0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyMipFilterControlOption },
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
        { "rtc_performance",          IDS_CUT_SCENE_DETAIL,       0, 0.f, PERF_OPTION_NOT_APPLIED, RtcSlider::SetSlider },
        { "general_graphics",         0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyGeneralGraphics },
        { "advanced_graphics",        0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyAdvancedGraphics },
        { "default_graphics",         0,                          0, 0.f, PERF_OPTION_NOT_APPLIED, ApplyDefaultGraphics },
        // Above 0.5 the transition scripts are played.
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

    // Retail: 0x004a92a0
    float ProbeMachineGraphicsLevel()
    {
        float gfxScore = 1.f;
        unsigned long abilityHwTnL = 0;
        unsigned long abilityVidMem = 0;

        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe != nullptr)
        {
            abilityHwTnL = 0;
            Genresult const geometryResult =
                pipe->QueryDeviceAbility(Render::DEVICE_ABILITY_GEOMETRY, &abilityHwTnL);
            if (geometryResult >= 0 && abilityHwTnL == 0)
            {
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

        float const cpuScore = 1.0f;

        if (gfxScore < cpuScore)
            return gfxScore;
        return cpuScore;
    }

// Retail: 0x005b36b0
PerfOption* FindPerfOption(char const* name)
{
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
    // idsName 0 finds the first option without a name.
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
    return s_Slots[index];
}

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

// Rejects a file of an older version, with a negative value or with another number of known options
// than its count says. The options read until then keep their new values, but none is applied.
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
                // A later value must not hide a rejected one.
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
                    // Also rejects NaN.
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

        if (parsed != expected)
            ok = false;
    }

    ini.Close();

    if (ok)
        ApplyChangedPerfOptions();

    return ok;
}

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

    fprintf(file, "[PerfVersion]\nversion=%g\n", PERF_OPTIONS_VERSION);
    fprintf(file, "SkipMachineWarnings=%s\n\n", s_SkipMachineWarnings ? "TRUE" : "FALSE");
    fprintf(file, "[PerfCount]\ncount=%g\n\n", (double)OPTION_COUNT);
    fprintf(file, "[PerfOptions]\n");
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        // The others were never applied.
        if (s_Options[index].Applied >= 0.f)
            fprintf(file, "%s = %.2f\n", s_Options[index].Name, s_Options[index].Applied);
    }
    // The resolution of the options, not the size of the borderless window.
    int width = 0;
    int height = 0;
    RenderMgrGetResolutionSetting(&width, &height);
    fprintf(file, "\n[Display]\n");
    fprintf(file, "size= %d, %d\n", width, height);
    fprintf(file, "color_bpp= %d\n", g_Display.ColorBpp);
    fprintf(file, "depth_bpp= %d\n", g_Display.DepthBpp);
    fclose(file);
}
