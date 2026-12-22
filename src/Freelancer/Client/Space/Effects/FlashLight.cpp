// The blinking light a light equipment item carries: update, shine and bulb draw, and the set
// of lights on an object.
//
// The classes are declared in FlashLight.h.
//
// Retail: freelancer.exe, Client\supt\LightsCamera.cpp (neighbourhood).

#include "FlashLight.h"

#include "Common/CliArch.h"
#include "Core/GameOptions.h"
#include "Common/MiscUtil.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Hardpoint.h"
#include "Common/CmnMisc.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Shading/Shading.h"

#include <algorithm>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// The "bulb" and "shine" textures of fx\efx.txm, the ITextureLibrary2 records
// FindTextureByCRC hands out. Written by LoadFlashlightTextures / ReleaseFlashlightTextures,
// read by the flare passes of DrawFlashlightFlares.
void* g_FlashlightBulbTexture = nullptr;
void* g_FlashlightShineTexture = nullptr;

// Helpers local to this file.
namespace
{
    // The most lights FlashLightSet::Draw hands to DrawFlashlightFlares.
    constexpr int FLASHLIGHT_DRAW_MAX = 32;

    // 1/(RAND_MAX + 1), the rand() scale.
    float const RAND_SCALE = 1.0f / (RAND_MAX + 1);
    float const JITTER_SPAN = 0.2f;
    float const JITTER_BASE = 0.9f;

    // The camera-facing quad both flare passes emit.
    void EmitFlareQuad(ICamera* camera, Vector const& center, float halfSize)
    {
        Matrix const& view = *camera->GetOrientation();
        Vector const right = GetMatrixColumn(view, 0) * halfSize;
        Vector const up = GetMatrixColumn(view, 1) * halfSize;
        auto const emitVertex = [](float u, float v, Vector const& point)
        {
            Win3DTexCoord2f(u, v);
            Win3DVertex3f(point.x, point.y, point.z);
        };
        emitVertex(0.0f, 0.0f, center - right + up);
        emitVertex(1.0f, 0.0f, center + right + up);
        emitVertex(1.0f, 1.0f, center + right - up);
        emitVertex(0.0f, 1.0f, center - right - up);
    }
} // namespace

// Retail: 0x00557700
FlashLight::FlashLight(Archetype::ICliObj* companion)
{
    MatrixSetIdentity(m_Orient);
    m_Pos = {0.0f, 0.0f, 0.0f};

    // The CliEQLight companion's colours, sizes and cone.
    Archetype::CCliEQLightArchetype const* const light =
        static_cast<Archetype::CCliEQLightArchetype const*>(companion);
    m_Color = {light->Color.r, light->Color.g, light->Color.b};
    m_MinColor = {light->MinColor.r, light->MinColor.g, light->MinColor.b};
    m_BulbSize = light->BulbSize;
    m_GlowSize = light->GlowSize;
    m_FlareConeOuterCos = light->FlareConeCos[0];
    m_FlareConeInnerCos = light->FlareConeCos[1];
    m_Rate = 0.0f;
    m_BlinkFraction = 1.0f;

    // Randomize the interval from 90% to 110% of avg_delay.
    float const period =
        ((float)rand() * RAND_SCALE * JITTER_SPAN + JITTER_BASE) * light->AvgDelay;
    // Only a positive period sets the rate and the lit fraction (blink_duration).
    if (period > 0.0f)
    {
        m_Rate = 1.0f / period;
        m_BlinkFraction = std::min<float>(light->BlinkDuration, period) / period;
    }

    m_Phase = (float)rand() * RAND_SCALE;

    // m_BlendColor / m_GlowColor are not written by the constructor; Update sets both before
    // anything reads them.
}

// Retail: 0x00557630
FlashLight::FlashLight(Vector const* color, Vector const* minColor, float period,
                         float phase, float blinkDuration, float bulbSize, float glowSize)
{
    MatrixSetIdentity(m_Orient);
    m_Pos = {0.0f, 0.0f, 0.0f};

    m_Color = *color;
    m_MinColor = *minColor;
    m_Phase = phase;
    m_BulbSize = bulbSize;
    m_GlowSize = glowSize;
    m_FlareConeInnerCos = 0.0f;
    m_FlareConeOuterCos = 0.0f;
    m_Rate = 0.0f;
    m_BlinkFraction = 1.0f;

    if (period > 0.0f)
    {
        m_Rate = 1.0f / period;
        m_BlinkFraction = std::min<float>(blinkDuration, period) / period;
    }

    // m_BlendColor / m_GlowColor are not written, as in the companion constructor.
}

// Retail: 0x00557810
void FlashLight::SetFrame(Csys const& frame)
{
    m_Orient = frame.Orient;
    m_Pos = frame.Pos;
}

// Blink the glow down to black while the bulb fades only to its minimum colour.
// Retail: 0x00557860
void FlashLight::Update(float delta)
{
    m_BlendColor = m_Color;
    m_GlowColor = m_Color;
    if (m_Rate == 0.0f)
        return;

    m_Phase += delta * m_Rate;
    m_Phase -= floorf(m_Phase);

    // A triangle over the lit fraction of the period, 0 outside it.
    float level = 0.0f;
    if (m_Phase <= m_BlinkFraction)
    {
        level = m_Phase * (2.0f / m_BlinkFraction);
        if (level > 1.0f)
            level = 2.0f - level;
    }

    m_GlowColor = m_Color * level;
    m_BlendColor = m_MinColor + (m_Color - m_MinColor) * level;
}

// Retail: 0x005579b0
void FlashLight::DrawShine(ICamera* camera)
{
    // Nothing for a black m_GlowColor.
    if (m_GlowColor.x == 0.0f && m_GlowColor.y == 0.0f && m_GlowColor.z == 0.0f)
        return;

    // The cone fades the flare as the camera leaves the light's axis.
    float level = 1.0f;
    if (m_FlareConeOuterCos > m_FlareConeInnerCos)
    {
        Vector const direction = Normalize(m_Pos - *camera->GetPosition());
        float const cosAngle = Dot(direction, GetMatrixColumn(m_Orient, 2));
        level = std::clamp((cosAngle - m_FlareConeInnerCos) /
                               (m_FlareConeOuterCos - m_FlareConeInnerCos), 0.0f, 1.0f);
    }

    Vector const shade = m_GlowColor * level;
    Win3DColor3f(shade.x, shade.y, shade.z);
    EmitFlareQuad(camera, m_Pos, m_GlowSize);
}

// Retail: 0x00557d70
void FlashLight::DrawBulb(ICamera* camera)
{
    // Nothing for a black m_BlendColor.
    if (m_BlendColor.x == 0.0f && m_BlendColor.y == 0.0f && m_BlendColor.z == 0.0f)
        return;

    Win3DColor3f(m_BlendColor.x, m_BlendColor.y, m_BlendColor.z);
    EmitFlareQuad(camera, m_Pos, m_BulbSize);
}

// Retail: 0x00558310
void FlashLightSet::Add(Archetype::ICliObj* companion, int hardpointIndex)
{
    // The constructor leaves the light on an identity frame.
    m_Lights.push_back({FlashLight(companion), hardpointIndex});
}

// Retail: 0x00558470
void FlashLightSet::Update(CHardpointSummary const* hardpoints, float delta)
{
    for (PlacedLight& placedLight : m_Lights)
    {
        Csys const world = DALibEngineGetCsys(hardpoints->GetInstance(placedLight.HardpointIndex));
        HardpointInfo const& info = hardpoints->GetInfo(placedLight.HardpointIndex);
        Csys local;
        local.Pos = info.Position;
        local.Orient = info.Orient;
        Csys const placed = world.TransFromFrame(local);
        placedLight.Light.SetOrient(placed.Orient);
        placedLight.Light.SetPos(placed.Pos);
        placedLight.Light.Update(delta);
    }
}

// Retail: 0x00558580
void FlashLightSet::Draw(ICamera* camera)
{
    // At most FLASHLIGHT_DRAW_MAX lights in a local array; the rest are not drawn.
    FlashLight* batch[FLASHLIGHT_DRAW_MAX];
    int count = 0;
    for (PlacedLight& placedLight : m_Lights)
    {
        if (count >= FLASHLIGHT_DRAW_MAX)
            break;
        batch[count] = &placedLight.Light;
        ++count;
    }
    if (count > 0)
        DrawFlashlightFlares(batch, count, camera);
}

// Draw all glows before the bulbs so each pass binds its texture only once.
// Retail: 0x00558000
void DrawFlashlightFlares(FlashLight* const* lights, int count, ICamera* camera)
{
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_FLASHLIGHTS) == 0)
        return;
    if (count == 0)
        return;

    Win3DSetViewport(camera, __FILE__, __LINE__);
    Win3DApplyCamera(camera);
    // Additive, depth-tested (LESSEQUAL) without depth write, no culling, no fog.
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);
    Win3DSetDepthWrite(false);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthFunc(D3DCMP_LESSEQUAL);
    Win3DDisable(WIN3D_FOG);

    // The "shine" frame is bound without testing the result; its out buffer starts zeroed.
    TextureFrame shineFrame = {};
    DALib::g_TextureLib->GetTextureFrame(g_FlashlightShineTexture, 0, &shineFrame);
    Win3DBindTexture(shineFrame.Handle);
    Win3DBegin(WIN3D_QUADS);
    for (int index = 0; index < count; ++index)
        lights[index]->DrawShine(camera);
    Win3DEnd();

    TextureFrame bulbFrame = {};
    DALib::g_TextureLib->GetTextureFrame(g_FlashlightBulbTexture, 0, &bulbFrame);
    Win3DBindTexture(bulbFrame.Handle);
    Win3DBegin(WIN3D_QUADS);
    for (int index = 0; index < count; ++index)
        lights[index]->DrawBulb(camera);
    Win3DEnd();

    Win3DSetDepthFunc(D3DCMP_LESS);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
}

// Retail: 0x00557550
void LoadFlashlightTextures()
{
    // The texture group is loaded, the two records taken by {name, CRC} through
    // FindTextureByCRC, and the group released straight away with GarbageCollect.
    int const group = MiscUtilLoadTextureLibrary("fx\\efx.txm");

    NameKey query;
    query.Name = "bulb";
    query.CRC = DACOM_CRC::GetCRC32("bulb");
    DALib::g_TextureLib->FindTextureByCRC(&query, &g_FlashlightBulbTexture);

    query.Name = "shine";
    query.CRC = DACOM_CRC::GetCRC32("shine");
    DALib::g_TextureLib->FindTextureByCRC(&query, &g_FlashlightShineTexture);

    DALib::g_TextureLib->GarbageCollect(group);
}

// Retail: 0x005575e0
void ReleaseFlashlightTextures()
{
    // ReleaseTextureRecord on each record that is set, then clear it.
    if (g_FlashlightBulbTexture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(g_FlashlightBulbTexture);
        g_FlashlightBulbTexture = nullptr;
    }
    if (g_FlashlightShineTexture != nullptr)
    {
        DALib::g_TextureLib->ReleaseTextureRecord(g_FlashlightShineTexture);
        g_FlashlightShineTexture = nullptr;
    }
}
