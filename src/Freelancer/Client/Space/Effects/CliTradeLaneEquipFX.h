// The effect of a trade lane ring: its two turning rings and its effects.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#pragma once

#include "ClientEquipFX.h"
#include "Common/AnimDB.h"
#include "EngBase/EngBase.h"

namespace Archetype
{
    class CCliTradeLaneArchetype;
}
struct CCliTradeLaneEquipFX;
struct IDString;

// Turns one ring of a trade lane ring.
struct CTradeLaneRingChannel : AnimDB::CVChannel
{
    // Sets the angle of the joint. dt is not used.
    void Tick(float dt) override;
    int GetID() const override;

    int ChildIndex = INVALID_INSTANCE_INDEX;
    CCliTradeLaneEquipFX* Owner = nullptr;  // null until FindTlrHardpoints
};

// The trade lane ring: its two turning rings and its effects.
struct CCliTradeLaneEquipFX : CClientEquip
{
    CCliTradeLaneEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliTradeLaneEquipFX() override;
    bool Update(float dt) override;

    float GetSpinAngle() const { return m_SpinAngle; }
    int GetDisruptionCount() const { return m_DisruptionCount; }
    // The effects of the lane and of the shield end with the first disruption and start again after
    // the last one.
    void AddDisruption();
    void RemoveDisruption();

private:
    // The joints TLR_Left and TLR_Right.
    void FindTlrHardpoints();
    // The effects of the lane and of the shield.
    void AttachLaneEffects();
    void RemoveLaneEffects();
    // outEffect stays empty without the effect or the hardpoint.
    void AttachAtHardpoint(IDString const& effectID, char const* hardpoint,
                           EffectCompanion& outEffect);

    Archetype::CCliTradeLaneArchetype* const m_LaneArch;
    CTradeLaneRingChannel m_TlrLeft;
    CTradeLaneRingChannel m_TlrRight;
    float m_SpinAngle;                        // degrees
    float m_SpinSpeed;                        // degrees per second
    // How many shields of the ring are offline. The rings turn only at 0.
    int m_DisruptionCount;
    // tl_ring_tube on both sides, tl_ring_shield in the middle. Also in the effect list of the host.
    OwnedEffectCompanion m_RightTube;
    OwnedEffectCompanion m_LeftTube;
    OwnedEffectCompanion m_RingShield;
};
