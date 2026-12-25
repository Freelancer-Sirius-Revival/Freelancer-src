// The picture of the tractor beam from the ship to the loot.
//
// Retail: freelancer.exe, the tractor beam effect (Client\space; no source path survives).

#pragma once

#include "EffectBase.h"
#include "Common/ColorRGB.h"

struct CClientEquip;
struct TexShape;

struct CCliTractorBeam : CEffectBase
{
    CCliTractorBeam();
    float GetWorldPos(Vector* out) override;
    bool IsAlive() const override { return true; }
    bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
    bool TickDraw(float dt, CSpaceCamera* cam) override { return true; }
    bool BuildGeometry(CSpaceCamera* cam) override;

private:
    CClientEquip* m_Owner;   // not owned
    ColorRGB m_Color;        // 0 to 1
    TexShape* m_LineShape;

public:
    // False when a shape is missing.
    bool Init(CClientEquip* owner);

    CClientEquip* GetOwner() const { return m_Owner; }
};
