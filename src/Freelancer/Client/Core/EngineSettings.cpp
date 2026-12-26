// The keys of decomp_extended.ini for values that the engine DLLs hold. The engine DLLs do not link
// Common.dll, so their keys are here, and each value goes to its DLL through an exported function
// (Decomp/EngineSettings.h).
//
// Decomp-only: no retail counterpart.

#include "EngineSettings.h"
#include "RenderMgr.h"
#include "Common/DecompExtended.h"
#include "Decomp/EngineSettings.h"

#include <cmath>
#include <windows.h>

namespace
{
    // D3DTEXTURESTAGESTATETYPE of Direct3D 8, which Rp9SetTextureStageDefault takes.
    const unsigned long D3D8_TSS_MAG_FILTER = 16;
    const unsigned long D3D8_TSS_MIN_FILTER = 17;
    const unsigned long D3D8_TSS_MIP_FILTER = 18;
    const unsigned long D3D8_TSS_MAX_ANISOTROPY = 21;

    // D3DTEXTUREFILTERTYPE values.
    const int TEXTURE_FILTER_NONE = 0;
    const int TEXTURE_FILTER_POINT = 1;
    const int TEXTURE_FILTER_LINEAR = 2;
    const int TEXTURE_FILTER_ANISOTROPIC = 3;

    const int RP9_MAX_ANISOTROPY = 1;
    const int DEFAULT_MAX_ANISOTROPY = 16;

    // Calls the exported function of an engine DLL. Does nothing when the DLL is not loaded.
    template <typename SetterType, typename... Args>
    void CallSetter(const char* module, const char* name, Args... args)
    {
        const HMODULE handle = GetModuleHandleA(module);
        if (handle == nullptr)
            return;
        const SetterType setter = reinterpret_cast<SetterType>(GetProcAddress(handle, name));
        if (setter != nullptr)
            setter(args...);
    }

    bool s_MuteWhenInactive = true;
    float s_InactiveVolume = 0.0f;
    bool s_HasInactiveVolume = false;

    // inactive_volume = 0 also overrides mute_when_inactive = false.
    float InactiveVolume()
    {
        if (s_HasInactiveVolume)
            return s_InactiveVolume;
        return s_MuteWhenInactive ? 0.0f : 1.0f;
    }

    void InactiveVolumeChanged()
    {
        s_HasInactiveVolume = true;
        SendEngineSettings();
    }

    const DecompExtended::Key INACTIVE_VOLUME_KEYS[] = {
        DecompExtended::Float("Sound", "inactive_volume", &s_InactiveVolume, 0.0f,
                              DecompExtended::SIDE_CLIENT, "",
                              "Volume while another window has focus. 0: no sound. 0.5: half the "
                              "signal level. 1: normal volume. mute_when_inactive is then ignored.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_InactiveVolumeRegistration(INACTIVE_VOLUME_KEYS, InactiveVolumeChanged);

    bool s_LoadSoundEffects = true;
    float s_SingleLodDrawDistance = 1000000.0f;
    int s_TextureMagFilter = TEXTURE_FILTER_ANISOTROPIC;
    int s_TextureMinFilter = TEXTURE_FILTER_ANISOTROPIC;
    // The mip filter is g_RenderMipFilter (RenderMgr.cpp).
    int s_MaxAnisotropy = DEFAULT_MAX_ANISOTROPY;
    bool s_LogStreamSourceErrors = true;
    int s_AdapterIndex = 0;
    int s_MultiSampleCount = 4;
    bool s_VSync = true;

    const DecompExtended::EnumName TEXTURE_FILTER_NAMES[] = {
        {"point", TEXTURE_FILTER_POINT},
        {"linear", TEXTURE_FILTER_LINEAR},
        {"anisotropic", TEXTURE_FILTER_ANISOTROPIC},
    };

    // Direct3D 9 takes no anisotropic mip filter.
    const DecompExtended::EnumName MIP_FILTER_NAMES[] = {
        {"none", TEXTURE_FILTER_NONE},
        {"point", TEXTURE_FILTER_POINT},
        {"linear", TEXTURE_FILTER_LINEAR},
    };

    // RP9 already uses the original value.
    void ApplyTextureStageDefault(unsigned long d3d8Type, int value, int original)
    {
        if (value == original)
            return;
        CallSetter<decltype(&Rp9SetTextureStageDefault)>("RP9.dll", "Rp9SetTextureStageDefault",
                                                         d3d8Type, (unsigned long)value);
    }

    const DecompExtended::Key ENGINE_KEYS[] = {
        DecompExtended::Bool("Sound", "mute_when_inactive", &s_MuteWhenInactive, true,
                           DecompExtended::SIDE_CLIENT,
                           "Only used if inactive_volume is missing. true: no sound while "
                           "another window has focus. false: normal volume."),
        DecompExtended::Bool("Sound", "load_sound_effects", &s_LoadSoundEffects, true,
                           DecompExtended::SIDE_CLIENT,
                           "Sound effects, voices and interface sounds are loaded. false: none "
                           "of them, only music plays."),
        DecompExtended::Float("Graphics", "single_lod_draw_distance", &s_SingleLodDrawDistance,
                            1000000.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Draw distance of objects that have only one model (planets drawn as "
                            "spheres, suns). Multiplayer advantage: planets and suns drawn "
                            "farther away.")
            .AtLeast(0.0),
        DecompExtended::Enum("Graphics", "texture_mag_filter", &s_TextureMagFilter,
                           TEXTURE_FILTER_ANISOTROPIC, TEXTURE_FILTER_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Filter for textures seen from close up, unless a material sets its "
                           "own. Graphics cards without anisotropic filtering use linear. "
                           "Original: linear."),
        DecompExtended::Enum("Graphics", "texture_min_filter", &s_TextureMinFilter,
                           TEXTURE_FILTER_ANISOTROPIC, TEXTURE_FILTER_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Filter for textures seen from far away, unless a material sets its "
                           "own. Graphics cards without anisotropic filtering use linear. "
                           "Original: linear."),
        DecompExtended::Enum("Graphics", "texture_mip_filter", &g_RenderMipFilter,
                           TEXTURE_FILTER_LINEAR, MIP_FILTER_NAMES, DecompExtended::SIDE_CLIENT,
                           "Transition between the sizes of a texture (mipmaps) with growing "
                           "distance. linear: smooth (trilinear filtering). point: visible "
                           "steps. none: only the full size is used. Original: point."),
        DecompExtended::Int("Graphics", "max_anisotropy", &s_MaxAnisotropy, DEFAULT_MAX_ANISOTROPY,
                          DecompExtended::SIDE_CLIENT, "",
                          "Degree of anisotropic filtering, at most what the graphics card "
                          "supports. It only has an effect if texture_mag_filter or "
                          "texture_min_filter is anisotropic. Original: 1.")
            .Range(1.0, 16.0),
        DecompExtended::Bool("Log", "stream_source_errors", &s_LogStreamSourceErrors, true,
                           DecompExtended::SIDE_CLIENT,
                           "Errors of the renderer when it sets a vertex buffer are written to "
                           "FLSpew.txt."),
        DecompExtended::Int("Graphics", "adapter", &s_AdapterIndex, 0, DecompExtended::SIDE_CLIENT,
                          "adapter number",
                          "Number of the monitor for full screen and borderless mode. 0: primary "
                          "monitor, also used for an invalid number. In window mode Windows "
                          "chooses the monitor.")
            .AtLeast(0.0),
        DecompExtended::Int("Graphics", "multisample_count", &s_MultiSampleCount, 4,
                          DecompExtended::SIDE_CLIENT, "samples per pixel",
                          "Anti-aliasing samples per pixel (2, 4, 8 or 16 on most graphics "
                          "cards). 0 or 1: no anti-aliasing. Original: 0. If the graphics card "
                          "does not offer the number, the game uses the next lower one and logs "
                          "this. Takes effect when the display mode is set.")
            .Range(0.0, 16.0),
        DecompExtended::Bool("Graphics", "vsync", &s_VSync, true, DecompExtended::SIDE_CLIENT,
                           "Frames are shown in step with the refresh of the monitor. false: "
                           "each frame is shown at once, which can cause tearing and allows more "
                           "frames per second than the refresh rate. Takes effect when the "
                           "display mode is set."),
    };

    DecompExtended::Registration s_EngineKeysRegistration(ENGINE_KEYS, SendEngineSettings);
} // namespace

// In hundredths of a decibel. The mixer levels stay as they are, so switching between windows many
// times does not add up.
void UpdateAudioFocus(bool active)
{
    const float volume = InactiveVolume();
    const long offset = active || volume <= 0.0f || volume >= 1.0f
                            ? 0 : (long)std::round(2000.0 * std::log10(volume));
    CallSetter<decltype(&SoundManagerSetFocusOffset)>(
        "SoundManager.dll", "SoundManagerSetFocusOffset", offset);
    CallSetter<decltype(&SoundStreamerSetFocusOffset)>(
        "SoundStreamer.dll", "SoundStreamerSetFocusOffset", offset);
}

void SendEngineSettings()
{
    CallSetter<decltype(&SoundManagerSetGlobalFocus)>(
        "SoundManager.dll", "SoundManagerSetGlobalFocus", InactiveVolume() > 0.0f);
    CallSetter<decltype(&SoundStreamerSetGlobalFocus)>(
        "SoundStreamer.dll", "SoundStreamerSetGlobalFocus", InactiveVolume() > 0.0f);
    UpdateAudioFocus(ClientAppIsActive());
    CallSetter<decltype(&SoundManagerSetLoadWaves)>(
        "SoundManager.dll", "SoundManagerSetLoadWaves", s_LoadSoundEffects);

    CallSetter<decltype(&RendCompSetSingleLodDistance)>(
        "RendComp.dll", "RendCompSetSingleLodDistance", s_SingleLodDrawDistance);

    ApplyTextureStageDefault(D3D8_TSS_MAG_FILTER, s_TextureMagFilter, TEXTURE_FILTER_LINEAR);
    ApplyTextureStageDefault(D3D8_TSS_MIN_FILTER, s_TextureMinFilter, TEXTURE_FILTER_LINEAR);
    ApplyTextureStageDefault(D3D8_TSS_MIP_FILTER, g_RenderMipFilter, TEXTURE_FILTER_POINT);
    ApplyTextureStageDefault(D3D8_TSS_MAX_ANISOTROPY, s_MaxAnisotropy, RP9_MAX_ANISOTROPY);
    CallSetter<decltype(&Rp9SetLogStreamSourceErrors)>(
        "RP9.dll", "Rp9SetLogStreamSourceErrors", s_LogStreamSourceErrors);
    CallSetter<decltype(&Rp9SetAdapterIndex)>(
        "RP9.dll", "Rp9SetAdapterIndex", (unsigned long)s_AdapterIndex);
    CallSetter<decltype(&Rp9SetMultiSampleCount)>(
        "RP9.dll", "Rp9SetMultiSampleCount", (unsigned long)s_MultiSampleCount);
    CallSetter<decltype(&Rp9SetVSync)>("RP9.dll", "Rp9SetVSync", s_VSync);
}
