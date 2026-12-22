// Functions that the engine DLLs export for the settings in decomp_extended.ini, and two queries
// of RP9.dll. The engine DLLs do not link Common.dll, which loads the file. The client finds each
// function with GetProcAddress and calls it when a value changes (Client/Core/EngineSettings.cpp).
// Until then a DLL uses the value of Freelancer 1.1, or the default of a [Fixes] key. A new value
// applies to the work that the DLL does after the call. A DLL that defines such functions defines
// ENGINE_SETTINGS_EXPORTS before it includes this header.
//
// Decomp-only: no retail counterpart.

#pragma once

#ifdef ENGINE_SETTINGS_EXPORTS
#define ENGINE_SETTINGS_API __declspec(dllexport)
#else
#define ENGINE_SETTINGS_API
#endif

extern "C"
{
    // The default of a texture stage state on every stage; d3d8Type is its Direct3D 8 number.
    // Applies at once and after every reset of the device.
    ENGINE_SETTINGS_API void __cdecl Rp9SetTextureStageDefault(unsigned long d3d8Type,
                                                               unsigned long value);
    // Logs errors of SetStreamSource.
    ENGINE_SETTINGS_API void __cdecl Rp9SetLogStreamSourceErrors(bool log);
    // The Direct3D number of the display adapter, from the next Startup on. Adapter 0 when there
    // is no such adapter.
    ENGINE_SETTINGS_API void __cdecl Rp9SetAdapterIndex(unsigned long index);
    // Samples per pixel: 2 to 16, or 0 or 1 for none. From the next creation or reset of the
    // device on.
    ENGINE_SETTINGS_API void __cdecl Rp9SetMultiSampleCount(unsigned long count);
    // Waits for the vertical blank of the monitor. From the next creation or reset of the device
    // on.
    ENGINE_SETTINGS_API void __cdecl Rp9SetVSync(bool enabled);
    // The monitor (HMONITOR) of the adapter in use; null before the first Startup.
    ENGINE_SETTINGS_API struct HMONITOR__* __cdecl Rp9GetAdapterMonitor();
    // The number of lights that can be active at once; 0 before the first Startup.
    ENGINE_SETTINGS_API unsigned long __cdecl Rp9GetMaxActiveLights();

    // How far planets and suns made of spheres are visible, for archetypes loaded after the call.
    ENGINE_SETTINGS_API void __cdecl RendCompSetSingleLodDistance(float distance);

    // Sounds created after the call play on while the window is inactive.
    ENGINE_SETTINGS_API void __cdecl SoundManagerSetGlobalFocus(bool globalFocus);
    // false: no .wav file is loaded.
    ENGINE_SETTINGS_API void __cdecl SoundManagerSetLoadWaves(bool load);

    // Streams created after the call play on while the window is inactive.
    ENGINE_SETTINGS_API void __cdecl SoundStreamerSetGlobalFocus(bool globalFocus);

    // Added to every volume, in hundredths of a decibel; 0 or less.
    ENGINE_SETTINGS_API void __cdecl SoundManagerSetFocusOffset(long offset);
    ENGINE_SETTINGS_API void __cdecl SoundStreamerSetFocusOffset(long offset);
}
