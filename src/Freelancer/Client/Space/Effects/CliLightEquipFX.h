// The effect of a light equipment: a blinking light with its flare, and a real light.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp and FlashLight.cpp.

#pragma once

#include "EffectCompanion.h"
#include "ClientEquipFX.h"
#include "EffectBase.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/ShapeDB.h"
#include "DALib/DALib.h"
#include "Shading/Shading.h"

struct CCliEquipGameLight;

// The blinking light of a light equipment. The effect list of the owner sets EFFECT_FLAG_LIVE
// every frame.
struct CCliEquipLight : CEffectBase
{
    explicit CCliEquipLight(bool lightSource);
    ~CCliEquipLight() override;
    float GetWorldPos(Vector* out) override;
    bool IsAlive() const override;
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
    bool TickDraw(float dt, CSpaceCamera* cam) override;
    bool BuildGeometry(CSpaceCamera* cam) override;

private:
    Archetype::ICliObj* m_Companion = nullptr; // the light archetype
    float m_BlinkDuty = 1.0f;
    float m_BlinkRate = 0.0f;
    float m_BlinkPhase = 0.0f;
    float m_BlinkBrightness = 1.0f;
    bool m_LightSource;                  // also lights its surroundings
    TextureFrame m_TexFrame = {};        // of the texture "shine"
    bool m_HasShine = false;              // false when the texture is missing
    CCliEquipGameLight* m_EngineLight = nullptr; // null without a real light

public:
    // Once. Creates the real light for a light source with an intensity above 0.
    bool Init(Archetype::ICliObj* companion);

private:
    bool DrawFlare(CSpaceCamera* cam);
};

// Lights the surroundings and follows the light equipment.
struct CCliEquipGameLight : CGameLight
{
    explicit CCliEquipGameLight(CCliEquipLight* owner) : m_Owner(owner) {}
    void Tick(float dt) override;

private:
    CCliEquipLight* m_Owner;
};

// The light equipment.
struct CCliLightEquipFX : CClientEquip
{
    CCliLightEquipFX(CEquip* equip, CClientGameobj* host);

    void Notify(Event code, void* param) override;
    // Adds a new light to the effects of the host.
    bool Activate();

private:
    // Only the effect is set.
    OwnedEffectCompanion m_Companion;
};
