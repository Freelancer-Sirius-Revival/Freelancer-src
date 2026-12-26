// The base class of the equipment effects (CClientEquip), and the effects of the equipment that needs
// only a few lines: cloaking devices, attached particles, repair droids and equipment with a sound.

#pragma once

#include "EffectCompanion.h"
#include "Common/Equip.h"
#include "Common/Explosion.h"
#include "Common/Object.h"
#include "EffectBase.h"

class CClientGameobj;
struct ClientCollisionRecord; // Objects/GameObj.h
struct ISoundSource;

// One equipment of a ship or solar with its effects and sounds, in CClientEquippedObj::EquipFX.
struct CClientEquip : INotify
{
    // Connects to equip. An attached equipment also gets its separation explosion.
    CClientEquip(CEquip* equip, CClientGameobj* host);
    // Disconnects from the equipment and releases the explosion.
    virtual ~CClientEquip();
    // False when the equipment is gone; the owner then deletes this.
    virtual bool Update(float dt);
    // EQUIP_DESTROYING clears m_Equip.
    void Notify(Event code, void* param) override;

    CClientEquip(const CClientEquip&) = delete;
    CClientEquip& operator=(const CClientEquip&) = delete;

protected:
    CEquip* m_Equip;
    CClientGameobj* m_Host;
    Archetype::Explosion* m_SeparationExplosion;

    // The client part of the archetype. ClientArchetype: the class that belongs to the class of the
    // equipment. Every equipment archetype has one. Not after EQUIP_DESTROYING.
    template <class ClientArchetype>
    const ClientArchetype* ClientArch() const
    {
        return static_cast<const ClientArchetype*>(m_Equip->EquipArch()->Companion);
    }

    // The host is the player's ship while it is alive.
    bool HostIsPlayer() const;
    // HostIsPlayer, and the hit points are above 0. objectClass: a class that the object of the host
    // has.
    bool HostIsLivePlayer(CObject::Class objectClass) const;

public:
    CEquip* GetEquip() const { return m_Equip; }
    CClientGameobj* GetHost() const { return m_Host; }
};

// The cloaking device.
struct CCliCloakEquipFX : CClientEquip
{
    CCliCloakEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliCloakEquipFX() override;
    void Notify(Event code, void* param) override;
};

// Equipment with attached particles.
struct CCliAttachedFXEquipFX : CClientEquip
{
    CCliAttachedFXEquipFX(CEquip* equip, CClientGameobj* host);
    void Notify(Event code, void* param) override;
    bool Update(float dt) override;

private:
    OwnedEffectCompanion m_Companion;
};

// The repair droid.
struct CCliRepairDroidEquipFX : CClientEquip
{
    CCliRepairDroidEquipFX(CEquip* equip, CClientGameobj* host);
    void Notify(Event code, void* param) override;

private:
    // Runs while the droid repairs.
    OwnedEffectCompanion m_Companion;
};

// Equipment that only has a sound.
struct CCliInternalFXEquipFX : CClientEquip
{
    CCliInternalFXEquipFX(CEquip* equip, CClientGameobj* host);
    ~CCliInternalFXEquipFX() override;
    void Notify(Event code, void* param) override;

private:
    ISoundSource* m_Voice; // plays use_sound in a loop
};

// Undoes the appearance that was set for the engine instance key. False when there was none.
bool RemoveAppearanceInstanceValue(int key);
