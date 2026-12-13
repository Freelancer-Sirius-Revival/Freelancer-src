// The decomp_extended.ini keys of values the engine DLLs keep (RP9, RendComp, SoundManager,
// SoundStreamer, Shading, alchemy). The engine DLLs do not link Common.dll, so their keys are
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
    bool s_LoadSoundEffects = true;
    float s_SingleLodDrawDistance = 1000000.0f;
    bool s_SphereDetailByDistance = false;
    int s_TextureMagFilter = TEXTURE_FILTER_ANISOTROPIC;
    int s_TextureMinFilter = TEXTURE_FILTER_ANISOTROPIC;
    // The mip filter is g_RenderMipFilter (RenderMgr.cpp), which the frame start also sets on
    // the first texture stage.
    int s_MaxAnisotropy = DEFAULT_MAX_ANISOTROPY;
    bool s_LogStreamSourceErrors = true;
    bool s_Tga24BitSourceFormat = true;
    int s_AdapterIndex = 0;
    int s_MultiSampleCount = 4;
    bool s_WindowGamma = true;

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
                           "Sound effects and music fall silent while the game window is not "
                           "active."),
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
        DecompExtended::Bool("Graphics", "sphere_detail_by_distance", &s_SphereDetailByDistance,
                           false, DecompExtended::SIDE_CLIENT,
                           "Planets and suns are tessellated less finely the farther away they "
                           "are; false always uses the finest level."),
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
        DecompExtended::Bool("Graphics", "tga_24bit_source_format", &s_Tga24BitSourceFormat, true,
                           DecompExtended::SIDE_CLIENT,
                           "24-bit TGA textures get the texture format the renderer picks for "
                           "24-bit images; false gives them the 32-bit one."),
        DecompExtended::Int("Graphics", "adapter", &s_AdapterIndex, 0, DecompExtended::SIDE_CLIENT,
                          "adapter number",
                          "Display adapter (monitor) the game renders on, 0 the main one; a "
                          "number without an adapter uses 0. Full screen and the borderless "
                          "window show on that monitor; a framed window stays where Windows "
                          "places it. The video memory check at "
                          "start-up measures the main adapter whatever this says.")
            .AtLeast(0.0),
        DecompExtended::Int("Graphics", "multisample_count", &s_MultiSampleCount, 4,
                          DecompExtended::SIDE_CLIENT, "samples per pixel",
                          "Anti-aliasing: the picture is drawn with this many samples per pixel "
                          "(2, 4, 8 or 16 on most cards); 0 or 1 draws without. A count the card "
                          "does not offer for the display mode is logged, and the highest lower "
                          "count it offers is used, or none. Takes effect when the display mode "
                          "is set.")
            .Range(0.0, 16.0),
        DecompExtended::Bool("Display", "window_gamma", &s_WindowGamma, true,
                           DecompExtended::SIDE_CLIENT,
                           "The gamma slider of the options takes effect in a window too: the "
                           "picture is drawn through the gamma ramp before it is shown. Full "
                           "screen uses the display's gamma ramp either way. false leaves a "
                           "window without gamma, as the original does. Needs pixel shader 2.0; "
                           "without it the renderer logs one line and the window stays without."),
    };

    DecompExtended::Registration s_EngineKeysRegistration(ENGINE_KEYS, SendEngineSettings);

    // The fixes in alchemy.dll; each starts at the value alchemy.dll holds.
    bool s_FixEffectColourRampBlend = true;
    bool s_FixEffectTransformAllKeys = true;

    const DecompExtended::Key EFFECT_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "effect_colour_ramp_blend", &s_FixEffectColourRampBlend,
                             true, DecompExtended::SIDE_CLIENT,
                             "The original blends the colour keys of an effect's colour ramp by "
                             "the particle's age instead of the effect's time. On, the effect's "
                             "time decides: the engine glow of the Kusari battleship takes one "
                             "colour set by the throttle, where each puff of the original turns "
                             "from white to orange as it ages. Other stock effects look the "
                             "same."),
        DecompExtended::Bool("Fixes", "effect_transform_all_keys", &s_FixEffectTransformAllKeys,
                             true, DecompExtended::SIDE_CLIENT,
                             "The original examines only the first key of each channel of an "
                             "effect's animated transform, so a channel whose later keys move "
                             "it stays still. On, every key is examined: the smoke of the "
                             "Rheinland gunboat, cruiser and battleship engines starts farther "
                             "behind the ship as the throttle rises."),
    };

    DecompExtended::Registration s_EffectFixKeysRegistration(EFFECT_FIX_KEYS,
                                                             SendEngineSettings);
} // namespace

// Hands every value to its engine DLL; a DLL that is not loaded yet is skipped.
void SendEngineSettings()
{
    decltype(&SoundManagerSetGlobalFocus) const soundFocus =
        FindSetter<decltype(&SoundManagerSetGlobalFocus)>("SoundManager.dll",
                                                          "SoundManagerSetGlobalFocus");
    if (soundFocus != nullptr)
        soundFocus(!s_MuteWhenInactive);
    decltype(&SoundStreamerSetGlobalFocus) const streamFocus =
        FindSetter<decltype(&SoundStreamerSetGlobalFocus)>("SoundStreamer.dll",
                                                           "SoundStreamerSetGlobalFocus");
    if (streamFocus != nullptr)
        streamFocus(!s_MuteWhenInactive);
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
    decltype(&RendCompSetSphereDetailByDistance) const sphereDetail =
        FindSetter<decltype(&RendCompSetSphereDetailByDistance)>(
            "RendComp.dll", "RendCompSetSphereDetailByDistance");
    if (sphereDetail != nullptr)
        sphereDetail(s_SphereDetailByDistance);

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
    decltype(&Rp9SetWindowGamma) const windowGamma =
        FindSetter<decltype(&Rp9SetWindowGamma)>("RP9.dll", "Rp9SetWindowGamma");
    if (windowGamma != nullptr)
        windowGamma(s_WindowGamma);

    decltype(&ShadingSetTga24BitSourceFormat) const tgaFormat =
        FindSetter<decltype(&ShadingSetTga24BitSourceFormat)>(
            "Shading.dll", "ShadingSetTga24BitSourceFormat");
    if (tgaFormat != nullptr)
        tgaFormat(s_Tga24BitSourceFormat);

    decltype(&AlchemySetColourRampBlend) const colourRampBlend =
        FindSetter<decltype(&AlchemySetColourRampBlend)>("alchemy.dll",
                                                         "AlchemySetColourRampBlend");
    if (colourRampBlend != nullptr)
        colourRampBlend(s_FixEffectColourRampBlend);
    decltype(&AlchemySetTransformAllKeys) const transformAllKeys =
        FindSetter<decltype(&AlchemySetTransformAllKeys)>("alchemy.dll",
                                                          "AlchemySetTransformAllKeys");
    if (transformAllKeys != nullptr)
        transformAllKeys(s_FixEffectTransformAllKeys);
}
