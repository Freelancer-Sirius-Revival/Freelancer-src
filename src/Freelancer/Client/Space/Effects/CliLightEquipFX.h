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
    bool IsAlive() override;
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
    bool TickDraw(float dt, CSpaceCamera* cam) override;
    bool BuildGeometry(CSpaceCamera* cam) override;

private:
    Archetype::ICliObj* m_Companion;      // the light archetype
    float m_BlinkDuty;
    float m_BlinkRate;
    float m_BlinkPhase;
    float m_BlinkBrightness;
    bool m_LightSource;                  // also lights its surroundings
    TextureFrame m_TexFrame;             // of the texture "shine"
    bool m_HasShine = false;              // false when the texture is missing
    CCliEquipGameLight* m_EngineLight;    // null without a real light

public:
    // Creates the real light for a light source with an intensity above 0.
    bool Init(Archetype::ICliObj* companion);

private:
    bool DrawFlare(CSpaceCamera* cam);
};

// Lights the surroundings and follows the light equipment.
struct CCliEquipGameLight : CGameLight
{
    void Tick(float dt) override;

    void SetOwner(CCliEquipLight* value) { m_Owner = value; }

private:
    CCliEquipLight* m_Owner;
};

// The light equipment.
struct CCliLightEquipFX : CClientEquip
{
    CCliLightEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliLightEquipFX() override;

    void Notify(Event code, void* param) override;
    // Adds a new light to the effects of the host.
    bool Activate();

private:
    // Only the effect is set.
    EffectCompanion m_Companion = {};
};
