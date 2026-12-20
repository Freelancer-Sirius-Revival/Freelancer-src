// The decomp_extended.ini keys of values the engine DLLs keep (RP9, RendComp, SoundManager,
// SoundStreamer). The engine DLLs do not link Common.dll, so their keys are
// declared here; when the file changes one, the value goes to the DLL through the setter the DLL
// exports (Decomp/EngineSettings.h). The file is read at process start, before DACOM loads the
// engine DLLs ([Libraries] in dacom.ini); InitializeEngine hands the values over once they are
// loaded.
//
// Decomp-only: no retail counterpart.

#include "EngineSettings.h"
#include "RenderMgr.h"
#include "Common/DecompExtended.h"
#include "Decomp/EngineSettings.h"

#include <cmath>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // D3D8 texture stage state numbers (d3d8types.h) the RP9 setter takes.
    const unsigned long D3D8_TSS_MAG_FILTER = 16;
    const unsigned long D3D8_TSS_MIN_FILTER = 17;
    const unsigned long D3D8_TSS_MIP_FILTER = 18;
    const unsigned long D3D8_TSS_MAX_ANISOTROPY = 21;

    // D3DTEXTUREFILTERTYPE values.
    const int TEXTURE_FILTER_NONE = 0;
    const int TEXTURE_FILTER_POINT = 1;
    const int TEXTURE_FILTER_LINEAR = 2;
    const int TEXTURE_FILTER_ANISOTROPIC = 3;

    // RP9's own degree of anisotropy, and the key's default.
    const int RP9_MAX_ANISOTROPY = 1;
    const int DEFAULT_MAX_ANISOTROPY = 16;

    // The setter an engine DLL exports, null when the DLL is not loaded.
    template <typename SetterType>
    SetterType FindSetter(char const* module, char const* name)
    {
        HMODULE const handle = GetModuleHandleA(module);
        if (handle == nullptr)
            return nullptr;
        return reinterpret_cast<SetterType>(GetProcAddress(handle, name));
    }

    // The values; each starts at the one the engine DLL holds.
    bool s_MuteWhenInactive = true;
    float s_InactiveVolume = 0.0f;
    bool s_HasInactiveVolume = false;

    // An explicit zero also overrides an older mute_when_inactive = false.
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
                              "Volume while another window has focus. 0 mutes the game, 0.5 halves "
                              "the signal level and 1 keeps the normal volume. Overrides mute_when_inactive.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_InactiveVolumeRegistration(INACTIVE_VOLUME_KEYS, InactiveVolumeChanged);

    bool s_LoadSoundEffects = true;
    float s_SingleLodDrawDistance = 1000000.0f;
    int s_TextureMagFilter = TEXTURE_FILTER_ANISOTROPIC;
    int s_TextureMinFilter = TEXTURE_FILTER_ANISOTROPIC;
    // The mip filter is g_RenderMipFilter (RenderMgr.cpp), which the frame start also sets on
    // the first texture stage.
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

    // A texture stage default that differs from RP9's own goes to RP9.
    void ApplyTextureStageDefault(unsigned long d3d8Type, int value, int original)
    {
        if (value == original)
            return;
        decltype(&Rp9SetTextureStageDefault) const setter =
            FindSetter<decltype(&Rp9SetTextureStageDefault)>("RP9.dll",
                                                             "Rp9SetTextureStageDefault");
        if (setter != nullptr)
            setter(d3d8Type, (unsigned long)value);
    }

    const DecompExtended::Key ENGINE_KEYS[] = {
        DecompExtended::Bool("Sound", "mute_when_inactive", &s_MuteWhenInactive, true,
                           DecompExtended::SIDE_CLIENT,
                           "Legacy setting used only when inactive_volume is absent. "
                           "True mutes background audio and false keeps full volume."),
        DecompExtended::Bool("Sound", "load_sound_effects", &s_LoadSoundEffects, true,
                           DecompExtended::SIDE_CLIENT,
                           "Sound effects, voices and interface sounds load; false leaves the "
                           "game without them (streamed music stays)."),
        DecompExtended::Float("Graphics", "single_lod_draw_distance", &s_SingleLodDrawDistance,
                            1000000.0f, DecompExtended::SIDE_CLIENT, "m",
                            "Distance up to which an object with a single level of detail "
                            "(sphere planets, suns) is drawn. "
                            "In multiplayer this gives the player planets and suns drawn farther "
                            "away; servers that forbid it need their own check.")
            .AtLeast(0.0),
        DecompExtended::Enum("Graphics", "texture_mag_filter", &s_TextureMagFilter,
                           TEXTURE_FILTER_ANISOTROPIC, TEXTURE_FILTER_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Default filter for magnified textures; materials that set their own "
                           "keep it. A card without anisotropic filtering uses linear."),
        DecompExtended::Enum("Graphics", "texture_min_filter", &s_TextureMinFilter,
                           TEXTURE_FILTER_ANISOTROPIC, TEXTURE_FILTER_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Default filter for minified textures; materials that set their own "
                           "keep it. A card without anisotropic filtering uses linear."),
        DecompExtended::Enum("Graphics", "texture_mip_filter", &g_RenderMipFilter,
                           TEXTURE_FILTER_LINEAR, MIP_FILTER_NAMES, DecompExtended::SIDE_CLIENT,
                           "Filter between mipmap levels (linear: trilinear filtering; point: "
                           "the nearest level)."),
        DecompExtended::Int("Graphics", "max_anisotropy", &s_MaxAnisotropy, DEFAULT_MAX_ANISOTROPY,
                          DecompExtended::SIDE_CLIENT, "",
                          "Default degree of anisotropic filtering; takes effect with an "
                          "anisotropic filter. A value above the card's maximum uses that "
                          "maximum.")
            .Range(1.0, 16.0),
        DecompExtended::Bool("Log", "stream_source_errors", &s_LogStreamSourceErrors, true,
                           DecompExtended::SIDE_CLIENT,
                           "A failed vertex stream bind in the renderer is written to "
                           "FLSpew.txt."),
        DecompExtended::Int("Graphics", "adapter", &s_AdapterIndex, 0, DecompExtended::SIDE_CLIENT,
                          "adapter number",
                          "Monitor for fullscreen and borderless modes. "
                          "Use 0 for the primary display. Invalid indices "
                          "fall back to 0. Windows positions framed "
                          "windows independently. The startup memory "
                          "test always checks the primary adapter.")
            .AtLeast(0.0),
        DecompExtended::Int("Graphics", "multisample_count", &s_MultiSampleCount, 4,
                          DecompExtended::SIDE_CLIENT, "samples per pixel",
                          "Anti-aliasing: the picture is drawn with this many samples per pixel "
                          "(2, 4, 8 or 16 on most cards); 0 or 1 draws without. A count the card "
                          "does not offer for the display mode is logged, and the highest lower "
                          "count it offers is used, or none. Takes effect when the display mode "
                          "is set.")
            .Range(0.0, 16.0),
        DecompExtended::Bool("Graphics", "vsync", &s_VSync, true, DecompExtended::SIDE_CLIENT,
                           "Frames are shown on the monitor's vertical blank. false shows each "
                           "frame at once, which allows tearing and a frame rate above the "
                           "monitor's refresh rate. Takes effect when the display mode is set."),
    };

    DecompExtended::Registration s_EngineKeysRegistration(ENGINE_KEYS, SendEngineSettings);
} // namespace

// DirectSound uses hundredths of a decibel. Keep the original mixer levels intact
// so repeated switches between windows never compound the reduction.
void UpdateAudioFocus(bool active)
{
    float const volume = InactiveVolume();
    long const offset = active || volume <= 0.0f || volume >= 1.0f
                            ? 0 : (long)std::round(2000.0 * std::log10((double)volume));
    auto const effects = FindSetter<decltype(&SoundManagerSetFocusOffset)>(
        "SoundManager.dll", "SoundManagerSetFocusOffset");
    auto const music = FindSetter<decltype(&SoundStreamerSetFocusOffset)>(
        "SoundStreamer.dll", "SoundStreamerSetFocusOffset");
    if (effects != nullptr)
        effects(offset);
    if (music != nullptr)
        music(offset);
}

// Hands every value to its engine DLL; a DLL that is not loaded yet is skipped.
void SendEngineSettings()
{
    decltype(&SoundManagerSetGlobalFocus) const soundFocus =
        FindSetter<decltype(&SoundManagerSetGlobalFocus)>("SoundManager.dll",
                                                          "SoundManagerSetGlobalFocus");
    if (soundFocus != nullptr)
        soundFocus(InactiveVolume() > 0.0f);
    decltype(&SoundStreamerSetGlobalFocus) const streamFocus =
        FindSetter<decltype(&SoundStreamerSetGlobalFocus)>("SoundStreamer.dll",
                                                           "SoundStreamerSetGlobalFocus");
    if (streamFocus != nullptr)
        streamFocus(InactiveVolume() > 0.0f);
    UpdateAudioFocus(ClientAppIsActive());
    decltype(&SoundManagerSetLoadWaves) const loadWaves =
        FindSetter<decltype(&SoundManagerSetLoadWaves)>("SoundManager.dll",
                                                        "SoundManagerSetLoadWaves");
    if (loadWaves != nullptr)
        loadWaves(s_LoadSoundEffects);

    decltype(&RendCompSetSingleLodDistance) const lodDistance =
        FindSetter<decltype(&RendCompSetSingleLodDistance)>("RendComp.dll",
                                                            "RendCompSetSingleLodDistance");
    if (lodDistance != nullptr)
        lodDistance(s_SingleLodDrawDistance);

    ApplyTextureStageDefault(D3D8_TSS_MAG_FILTER, s_TextureMagFilter, TEXTURE_FILTER_LINEAR);
    ApplyTextureStageDefault(D3D8_TSS_MIN_FILTER, s_TextureMinFilter, TEXTURE_FILTER_LINEAR);
    ApplyTextureStageDefault(D3D8_TSS_MIP_FILTER, g_RenderMipFilter, TEXTURE_FILTER_POINT);
    ApplyTextureStageDefault(D3D8_TSS_MAX_ANISOTROPY, s_MaxAnisotropy, RP9_MAX_ANISOTROPY);
    decltype(&Rp9SetLogStreamSourceErrors) const logStreamSource =
        FindSetter<decltype(&Rp9SetLogStreamSourceErrors)>("RP9.dll",
                                                           "Rp9SetLogStreamSourceErrors");
    if (logStreamSource != nullptr)
        logStreamSource(s_LogStreamSourceErrors);
    decltype(&Rp9SetAdapterIndex) const adapterIndex =
        FindSetter<decltype(&Rp9SetAdapterIndex)>("RP9.dll", "Rp9SetAdapterIndex");
    if (adapterIndex != nullptr)
        adapterIndex((unsigned long)s_AdapterIndex);
    decltype(&Rp9SetMultiSampleCount) const multiSampleCount =
        FindSetter<decltype(&Rp9SetMultiSampleCount)>("RP9.dll", "Rp9SetMultiSampleCount");
    if (multiSampleCount != nullptr)
        multiSampleCount((unsigned long)s_MultiSampleCount);
    decltype(&Rp9SetVSync) const vsync = FindSetter<decltype(&Rp9SetVSync)>("RP9.dll", "Rp9SetVSync");
    if (vsync != nullptr)
        vsync(s_VSync);
}
