// The effect of a thruster.
//
// Retail: freelancer.exe, Client\Space\CliThruster.cpp.

#pragma once

#include "EffectCompanion.h"
#include "ClientEquipFX.h"
#include "EffectBase.h"

// The thruster.
struct CCliThrusterEquipFX : CClientEquip
{
    CCliThrusterEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliThrusterEquipFX() override;
    void Notify(Event code, void* param) override;

    // The particles of the exhaust.
    EffectCompanion Companion = {};
};
