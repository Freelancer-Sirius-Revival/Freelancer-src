// The effect of a trade lane ring: its two turning rings and its effects.
//
// Retail: freelancer.exe, Client\Space\tradelane.cpp.

#pragma once

#include "ClientEquipFX.h"
#include "Common/AnimDB.h"
#include "EngBase/EngBase.h"

struct CCliTradeLaneEquipFX;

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
    void AddDisruption() { ++m_DisruptionCount; }
    void RemoveDisruption() { --m_DisruptionCount; }

private:
    CTradeLaneRingChannel m_TlrLeft;
    CTradeLaneRingChannel m_TlrRight;
    float m_SpinAngle;                        // degrees
    float m_SpinSpeed;                        // degrees per second
    // How many shields of the ring are offline. The rings turn only at 0.
    int m_DisruptionCount;

public:
    // The joints TLR_Left and TLR_Right.
    void FindTlrHardpoints();
    // The effects of the lane and of the shield.
    void AttachLaneEffects();
};
