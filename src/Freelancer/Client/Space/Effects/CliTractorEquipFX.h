// The effect of a tractor beam equipment. CliTractorBeam.h has the beam.
//
// Retail: freelancer.exe (the source file name is not known).

#pragma once

#include "EffectCompanion.h"
#include "ClientEquipFX.h"
#include "EffectBase.h"

namespace Archetype
{
    struct ISound;
}

// The tractor beam.
struct CCliTractorEquipFX : CClientEquip
{
    CCliTractorEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliTractorEquipFX() override;
    void Notify(Event code, void* param) override;
    // Adds a new beam to the effects of the host.
    bool StartBeam();
    void DropLoot(WorldObjectID lootID, int units);

private:
    OwnedEffectCompanion m_BeamCompanion; // the beam
    // operating_effect while the tractor works
    OwnedEffectCompanion m_OperatingCompanion;
    EffectArch* m_OperatingEffect; // holds a reference
    // tractor_complete_snd, holds a reference
    Archetype::ISound* m_CompleteSound;
};
