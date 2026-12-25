// The blinking lights of equipment in rooms.

#pragma once

#include "Common/Csys.h"

#include <list>

struct ICamera;
class CHardpointSummary;

namespace Archetype
{
    struct ICliObj;
}

// A light with a glow (texture "shine") and a bulb (texture "bulb").
struct FlashLight
{
    explicit FlashLight(Archetype::ICliObj const* companion);

    // A light without a flare cone. The period is in seconds, phase is 0 to 1.
    FlashLight(Vector const* color, Vector const* minColor, float period, float phase,
                float blinkDuration, float bulbSize, float glowSize);

    void SetFrame(Csys const& frame);

    // delta is in seconds.
    void Update(float delta);

    // The glow. It gets weaker outside the flare cone.
    void DrawShine(ICamera const* camera);
    // The bulb.
    void DrawBulb(ICamera const* camera);

private:
    Vector m_Color;
    Vector m_MinColor;
    Vector m_BlendColor;         // of the bulb, between m_MinColor and m_Color
    Vector m_GlowColor;          // of the glow, between black and m_Color
    float m_Rate;                // periods per second
    float m_Phase;               // 0 to 1
    float m_BulbSize;            // half the side of the square, metres
    float m_GlowSize;            // half the side of the square, metres
    float m_BlinkFraction;       // the part of the period in which the light is lit
    float m_FlareConeInnerCos;   // flare_cone, second value
    float m_FlareConeOuterCos;   // flare_cone, first value
    Matrix m_Orient;
    Vector m_Pos;

public:
    void SetOrient(Matrix const& orient) { m_Orient = orient; }
    void SetPos(Vector const& pos) { m_Pos = pos; }
};

// The lights of one object, each at a hardpoint.
struct FlashLightSet
{
    void Clear() { m_Lights.clear(); }
    void Add(Archetype::ICliObj const* companion, int hardpointIndex);
    // Moves the lights to their hardpoints. delta is in seconds.
    void Update(CHardpointSummary const* hardpoints, float delta);
    // Draws at most FLASHLIGHT_DRAW_MAX lights.
    void Draw(ICamera* camera);

private:
    struct PlacedLight
    {
        FlashLight Light;
        int HardpointIndex;
    };

    std::list<PlacedLight> m_Lights;
};

// Draws nothing when the options for effects or flash lights are off.
void DrawFlashlightFlares(FlashLight* const* lights, int count, ICamera* camera);

// Textures of fx\efx.txm. Null outside a base.
extern void* g_FlashlightBulbTexture;
extern void* g_FlashlightShineTexture;

void LoadFlashlightTextures();
void ReleaseFlashlightTextures();
