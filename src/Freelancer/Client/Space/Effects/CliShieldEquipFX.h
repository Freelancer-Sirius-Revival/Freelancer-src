// The effects of a shield and of its generator.
//
// Retail: freelancer.exe (the source file name is not known).

#pragma once

#include "ClientEquipFX.h"

namespace Archetype
{
    struct ISound;
}

// The shield generator.
struct CCliShieldGenEquipFX : CClientEquip
{
    CCliShieldGenEquipFX(CEquip* equip, CClientGameobj* host);
    void Notify(Event code, void* param) override;
};

// The shield.
struct CCliShieldEquipFX : CClientEquip
{
    CCliShieldEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliShieldEquipFX() override;
    void Notify(Event code, void* param) override;
    // The sounds of the shield generator. Holds references to them.
    virtual void ReloadSounds();
    // The pointers are not cleared.
    virtual void ReleaseSounds();
    // Something hits the shield.
    virtual void OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj const* other,
                                unsigned short otherSubObjID);
    // A shot hits the shield.
    virtual void OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj const* munition);

    void LoadSounds();

private:
    Archetype::ISound* m_CollapseSound; // of the shield generator; null without one
    Archetype::ISound* m_RebuiltSound;  // of the shield generator; null without one
};
