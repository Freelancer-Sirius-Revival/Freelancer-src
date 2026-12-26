// The object for a SCENE entity of a Thorn script: ambient colour, fog and reverb of a room.
//
// Retail: freelancer.exe, class Thorn_Scene.

#pragma once

// The fog functions change g_GFFog and the reverb functions the EAX preview of DALib::g_Sound,
// whichever scene is called. Objects of the script use the ambient colour of the last scene
// (SetScene). thorn.dll has a different class ThornScene.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

// r, g and b from 0 to 1. White when the option LIGHTING is off.
void GFSetSceneAmbient(float r, float g, float b);

// The fog of the room. GFFogApply applies it once per frame.
struct GFFogState
{
    bool On;
    unsigned Color;          // 0x00RRGGBB
    float Start;
    float End;
    float Density;
    unsigned TableMode;
    unsigned VertexMode;
};

extern GFFogState g_GFFog;

void GFFogReset();
void GFFogSetOn(bool on);
bool GFFogIsActive();
void GFFogSetColor(const int* rgb3);
void GFFogGetColor(int* rgb3);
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
    Genresult DACOM_API SetColor(const int* rgb3) override;
    Genresult DACOM_API GetColor(int* outRGB3) override;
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

    virtual Genresult DACOM_API SetAmbient(const int* rgb3);
    virtual Genresult DACOM_API GetAmbient(int* outRGB3);

    const int* GetAmbientRGB() const { return m_Ambient; }

private:
    // 0..255 each.
    int m_Ambient[3];
};
