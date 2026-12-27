// The object for a SCENE entity, and the ambient colour and fog of a room.
//
// Retail: freelancer.exe, class Thorn_Scene.

#include "ThornScene.h"
#include "Decomp/BitCast.h"

#include "DALib/DALib.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Common/Graphics/OpenGL.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
#include "SoundManager/SoundManager.h"

#include <math.h>
#include <algorithm>
#include <cstdint>

// Retail: 0x00556f20
void GFSetSceneAmbient(float r, float g, float b)
{
    unsigned char rgb[3];
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        rgb[0] = 0xff;
        rgb[1] = 0xff;
        rgb[2] = 0xff;
        EngineLightSetAmbientRGBBytes(rgb);
        return;
    }
    rgb[0] = (unsigned char)(int)floorf(r * 255.0f + 0.5f);
    rgb[1] = (unsigned char)(int)floorf(g * 255.0f + 0.5f);
    rgb[2] = (unsigned char)(int)floorf(b * 255.0f + 0.5f);
    EngineLightSetAmbientRGBBytes(rgb);
}

namespace
{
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

    GFFogState s_GFFog = {};
} // namespace

// Retail: 0x004546d0
void GFFogReset()
{
    s_GFFog.On = false;
    s_GFFog.Color = 0;
    s_GFFog.Start = 0.0f;
    s_GFFog.End = 0.0f;
    s_GFFog.Density = 0.0f;
    s_GFFog.TableMode = 0;
    s_GFFog.VertexMode = 0;
}

void GFFogSetOn(bool on)
{
    bool const slider = RtcSlider::IsEnabled("fog");
    s_GFFog.On = on && slider;
}

// Fog with a table mode also needs a device with W fog.
// Retail: 0x00454700
bool GFFogIsActive()
{
    if (!s_GFFog.On)
        return false;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return false;
    if (GetGameOption(GAME_OPT_NEBULA) == 0)
        return false;
    if (s_GFFog.TableMode == 0)
        return true;
    unsigned long wFogAbility = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_FOG_W, &wFogAbility);
    return wFogAbility != 0;
}

void GFFogSetColor(int const* rgb3)
{
    unsigned const r = (unsigned)rgb3[0] & 0xff;
    unsigned const g = (unsigned)rgb3[1] & 0xff;
    unsigned const b = (unsigned)rgb3[2] & 0xff;
    s_GFFog.Color = (((r << 8) | g) << 8) | b;
}

void GFFogGetColor(int* rgb3)
{
    rgb3[0] = (int)((s_GFFog.Color >> 16) & 0xff);
    rgb3[1] = (int)((s_GFFog.Color >> 8) & 0xff);
    rgb3[2] = (int)(s_GFFog.Color & 0xff);
}

void GFFogSetRangeValue(const float* start, const float* end, const float* density)
{
    float const newStart = *start;
    float const newEnd = *end;
    float const newDensity = *density;
    s_GFFog.Start = newStart;
    s_GFFog.End = newEnd;
    s_GFFog.Density = newDensity;
}

void GFFogGetRange(float* start, float* end, float* density)
{
    *start = s_GFFog.Start;
    *end = s_GFFog.End;
    *density = s_GFFog.Density;
}

void GFFogSetMode(bool table, unsigned mode)
{
    if (table)
    {
        s_GFFog.TableMode = mode;
        s_GFFog.VertexMode = 0;
        return;
    }
    s_GFFog.TableMode = 0;
    s_GFFog.VertexMode = mode;
}

void GFFogGetMode(bool* table, unsigned* mode)
{
    if (s_GFFog.VertexMode != 0)
    {
        *table = false;
        *mode = s_GFFog.VertexMode;
        return;
    }
    *table = true;
    *mode = s_GFFog.TableMode;
}

// Retail: 0x00454760
void GFFogApply()
{
    if (!GFFogIsActive())
    {
        Win3DDisable(WIN3D_FOG);
        return;
    }
    IRenderPipeline* pipe = DALib::g_Pipeline;
    pipe->SetRenderState(D3DRS_FOGENABLE, TRUE);
    pipe->SetRenderState(D3DRS_FOGCOLOR, (int)s_GFFog.Color);
    pipe->SetRenderState(D3DRS_FOGSTART, BitCast<int>(s_GFFog.Start));
    pipe->SetRenderState(D3DRS_FOGEND, BitCast<int>(s_GFFog.End));
    pipe->SetRenderState(D3DRS_FOGDENSITY, BitCast<int>(s_GFFog.Density));
    pipe->SetRenderState(D3DRS_FOGTABLEMODE, (int)s_GFFog.TableMode);
    pipe->SetRenderState(D3DRS_FOGVERTEXMODE, (int)s_GFFog.VertexMode);
}

// Retail: 0x00454390
CThornScene::CThornScene(Csys const& scriptFrame, GFScript* owner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, owner, desc)
{
    for (int index = 0; index < 3; ++index)
        m_Ambient[index] = desc->Scene.Ambient[index];
}

// Retail: 0x00454450
Genresult DACOM_API CThornScene::SetOn(bool on)
{
    GFFogSetOn(on);
    return GR_OK;
}

// Whether the fog is in effect, not the value of SetOn.
// Retail: 0x00454480
Genresult DACOM_API CThornScene::GetOn(bool* outOn)
{
    *outOn = GFFogIsActive();
    return GR_OK;
}

// Retail: 0x00454500
Genresult DACOM_API CThornScene::SetColor(int const* rgb3)
{
    GFFogSetColor(rgb3);
    return GR_OK;
}

// Retail: 0x00454530
Genresult DACOM_API CThornScene::GetColor(int* outRGB3)
{
    GFFogGetColor(outRGB3);
    return GR_OK;
}

// Retail: 0x00454570
Genresult DACOM_API CThornScene::SetRange(float start, float end, float density)
{
    return SetRangeValue(&start, &end, &density);
}

Genresult DACOM_API CThornScene::SetRangeValue(const float* start, const float* end, const float* density)
{
    GFFogSetRangeValue(start, end, density);
    return GR_OK;
}

// Retail: 0x004545a0
Genresult DACOM_API CThornScene::GetRange(float* outStart, float* outEnd, float* outDensity)
{
    GFFogGetRange(outStart, outEnd, outDensity);
    return GR_OK;
}

// Retail: 0x004545d0
Genresult DACOM_API CThornScene::SetTableMode(bool table, unsigned int mode)
{
    GFFogSetMode(table, mode);
    return GR_OK;
}

// Retail: 0x00454600
Genresult DACOM_API CThornScene::GetTableMode(bool* outTable, unsigned int* outMode)
{
    GFFogGetMode(outTable, outMode);
    return GR_OK;
}

// Retail: 0x00454640
Genresult DACOM_API CThornScene::SetPacked(ThornFog8 const* packed)
{
    IFogControl* const fog = static_cast<IFogControl*>(this);
    fog->SetOn(packed->On);
    fog->SetColor(packed->Color);
    fog->SetRangeValue(&packed->Start, &packed->End, &packed->Density);
    fog->SetTableMode(packed->Table, packed->Mode);
    return GR_OK;
}

// Retail: 0x00454690
Genresult DACOM_API CThornScene::GetPacked(ThornFog8* out)
{
    IFogControl* const fog = static_cast<IFogControl*>(this);
    fog->GetOn(&out->On);
    fog->GetColor(out->Color);
    fog->GetRange(&out->Start, &out->End, &out->Density);
    fog->GetTableMode(&out->Table, &out->Mode);
    return GR_OK;
}

// Retail: 0x00454790
Genresult DACOM_API CThornScene::SetReverb(unsigned int environment, float volume, float decay,
                                           float damping)
{
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->SetEaxPreview((int)environment, volume, decay, damping);
    return GR_OK;
}

// Changes nothing without a sound manager.
// Retail: 0x004547c0
Genresult DACOM_API CThornScene::GetReverb(unsigned int* outEnvironment, float* outVolume,
                                           float* outDecay, float* outDamping)
{
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->GetEaxPreview(outEnvironment, outVolume, outDecay, outDamping);
    return GR_OK;
}

// Retail: 0x00450870
InstanceIndex CThornScene::GetEngineInstance() const
{
    return INVALID_INSTANCE_INDEX;
}

// Retail: 0x00453ec0
Genresult DACOM_API CThornScene::SetAmbient(int const* rgb3)
{
    std::copy_n(rgb3, 3, m_Ambient);
    return GR_OK;
}

// Retail: 0x00454770
Genresult DACOM_API CThornScene::GetAmbient(int* outRGB3)
{
    std::copy_n(m_Ambient, 3, outRGB3);
    return GR_OK;
}
