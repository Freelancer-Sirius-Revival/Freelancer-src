// The setters the engine DLLs export for their decomp_extended.ini keys, and one query of
// RP9.dll for the client's window layout.
//
// The engine DLLs do not link Common.dll, which holds the loader. freelancer.exe declares their
// keys (Client/Core/EngineSettings.cpp) and, when the file changes a value, finds the setter in
// the DLL DACOM has loaded with GetProcAddress (the names are not decorated) and calls it. A DLL
// that is not loaded is left alone. Every value starts inside its DLL at the original's value,
// a [Fixes] value at its key's default; a setter takes effect for the work the DLL does after
// the call.
//
// A DLL that defines setters defines ENGINE_SETTINGS_EXPORTS before including this header.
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
    // RP9.dll: the default of a texture stage state (a D3D8 D3DTEXTURESTAGESTATETYPE number) on
    // every stage. Written to the current device now and after every device reset.
    ENGINE_SETTINGS_API void __cdecl Rp9SetTextureStageDefault(unsigned long d3d8Type,
                                                               unsigned long value);
    // RP9.dll: whether a failed SetStreamSource in the vertex shader flush is logged.
    ENGINE_SETTINGS_API void __cdecl Rp9SetLogStreamSourceErrors(bool log);
    // RP9.dll: the display adapter (Direct3D adapter number) the pipeline starts on, from its
    // next Startup; a number without an adapter starts on adapter 0.
    ENGINE_SETTINGS_API void __cdecl Rp9SetAdapterIndex(unsigned long index);
    // RP9.dll: the samples per pixel of the back buffer (2 to 16; 0 or 1 none), from the next
    // device creation or reset.
    ENGINE_SETTINGS_API void __cdecl Rp9SetMultiSampleCount(unsigned long count);
    // RP9.dll: whether a game in a window draws its picture through the gamma ramp before it is
    // presented (Direct3D applies the device ramp in exclusive full screen only).
    ENGINE_SETTINGS_API void __cdecl Rp9SetWindowGamma(bool enable);
    // RP9.dll, a query: the monitor of the adapter the pipeline started on (an HMONITOR), null
    // before the first Startup.
    ENGINE_SETTINGS_API struct HMONITOR__* __cdecl Rp9GetAdapterMonitor();

    // RendComp.dll: the far end of the one LOD range an archetype claimed by a plugin gets
    // (sphere planets and suns), for archetypes registered after the call.
    ENGINE_SETTINGS_API void __cdecl RendCompSetSingleLodDistance(float distance);
    // RendComp.dll: false tessellates sphere meshes at their highest level at any distance.
    ENGINE_SETTINGS_API void __cdecl RendCompSetSphereDetailByDistance(bool byDistance);

    // SoundManager.dll: DSBCAPS_GLOBALFOCUS in the flags of the sound buffers created after the
    // call (audible while the window is inactive).
    ENGINE_SETTINGS_API void __cdecl SoundManagerSetGlobalFocus(bool globalFocus);
    // SoundManager.dll: false makes every .wav load fail (effects, voices, interface sounds).
    ENGINE_SETTINGS_API void __cdecl SoundManagerSetLoadWaves(bool load);

    // SoundStreamer.dll: DSBCAPS_GLOBALFOCUS in the flags of the stream buffers created after
    // the call.
    ENGINE_SETTINGS_API void __cdecl SoundStreamerSetGlobalFocus(bool globalFocus);

    // Shading.dll: false gives a 24-bit TGA texture the GPU format of a 32-bit source.
    ENGINE_SETTINGS_API void __cdecl ShadingSetTga24BitSourceFormat(bool keep);

    // alchemy.dll: true blends the outer keys of an effect's ramp of colour ramps by the eased
    // segment position of the outer time; false by the particle's age, as the original does.
    ENGINE_SETTINGS_API void __cdecl AlchemySetColourRampBlend(bool fix);
    // alchemy.dll: true examines every key of an animated transform channel when its channel
    // flags are updated; false only the first, as the original does.
    ENGINE_SETTINGS_API void __cdecl AlchemySetTransformAllKeys(bool fix);
}
