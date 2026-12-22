// [DamageIndicator]: four arrows that flash at the side of the screen that a hit comes from.
//
// Retail: freelancer.exe, Client\Space\HUD_DamageIndicator.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "HUD.h"
#include "Interface/WinControl.h"

class INIReader;
class Vector;

// One arrow.
struct HUDDamageIndicatorPart
{
    // Turns the mesh by degrees around the view axis.
    HUDDamageIndicatorPart(char const* path, float degrees);
    ~HUDDamageIndicatorPart();

    CClientMeshHolder Holder;
    float Flash;               // 0 to 1, counts down in seconds.

private:
    HUDDamageIndicatorPart(HUDDamageIndicatorPart const&) = delete;
    HUDDamageIndicatorPart& operator=(HUDDamageIndicatorPart const&) = delete;
};

class CHUD_DamageIndicator : public CHUDItem, public CWinControl
{
public:
    explicit CHUD_DamageIndicator(INIReader& reader);
    ~CHUD_DamageIndicator() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;

    // worldPos is the source of the hit.
    void FlashFromPosition(Vector const* worldPos);
    // A hit with this direction.
    void FlashAlongRay(Vector const* origin, Vector const* direction);
    // radius is not used.
    void FlashTowardsPoint(Vector const* point, float radius);
    // point is the source of the hit. A hit from the front flashes all four arrows.
    void FlashTowards(Vector const* point);

private:
    // Flash the arrow of the quadrant around the ship's nose axis that local, a point in the
    // ship's frame, lies in.
    void FlashQuadrant(Vector const& local);

    HUDDamageIndicatorPart m_PartDeg180;
    HUDDamageIndicatorPart m_PartDeg0;
    HUDDamageIndicatorPart m_PartDegMinus90;
    HUDDamageIndicatorPart m_PartDeg90;

private:
    CHUD_DamageIndicator(CHUD_DamageIndicator const&) = delete;
    CHUD_DamageIndicator& operator=(CHUD_DamageIndicator const&) = delete;
};

// Null when there is none.
CHUD_DamageIndicator* GetHUDDamageIndicator();
