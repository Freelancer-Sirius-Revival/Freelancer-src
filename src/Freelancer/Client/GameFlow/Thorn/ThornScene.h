// The object for a SCENE entity of a Thorn script: ambient colour, fog and reverb of a room.
//
// Retail: freelancer.exe, class Thorn_Scene.

#pragma once

// All scenes share one fog, and one reverb, the EAX preview of DALib::g_Sound. Objects of the
// script use the ambient colour of the last scene (SetScene). thorn.dll has a different class
// ThornScene.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

// r, g and b from 0 to 1. White when the option LIGHTING is off.
void GFSetSceneAmbient(float r, float g, float b);

// The fog of the room. GFFogApply applies it once per frame.
void GFFogReset();
void GFFogSetOn(bool on);
bool GFFogIsActive();
void GFFogSetColor(const int* rgb);
void GFFogGetColor(int* rgb);
void GFFogSetRangeValue(const float* start, const float* end, const float* density);
void GFFogGetRange(float* start, float* end, float* density);
void GFFogSetMode(bool table, unsigned mode);
void GFFogGetMode(bool* table, unsigned* mode);
void GFFogApply();

struct CThornScene : CThornComponent
{
    CThornScene(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc);

    Genresult DACOM_API SetOn(bool on) override;
    Genresult DACOM_API GetOn(bool* outOn) override;
    Genresult DACOM_API SetColor(const int* rgb) override;
    Genresult DACOM_API GetColor(int* outRGB) override;
    Genresult DACOM_API SetRange(float start, float end, float density) override;
    Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                 float* outDensity) override;
    Genresult DACOM_API SetTableMode(bool table, unsigned int mode) override;
    Genresult DACOM_API GetTableMode(bool* outTable,
                                     unsigned int* outMode) override;
    Genresult DACOM_API SetPacked(const ThornFog8* packed) override;
    Genresult DACOM_API GetPacked(ThornFog8* out) override;
    Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                      const float* density) override;

    Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                  float damping) override;
    Genresult DACOM_API GetReverb(unsigned int* outEnvironment, float* outVolume, float* outDecay,
                                  float* outDamping) override;

    InstanceIndex GetEngineInstance() const override;

    virtual Genresult DACOM_API SetAmbient(const int* rgb);
    virtual Genresult DACOM_API GetAmbient(int* outRGB);

    const int* GetAmbientRGB() const { return m_Ambient; }

private:
    // 0..255 each.
    int m_Ambient[3];
};
