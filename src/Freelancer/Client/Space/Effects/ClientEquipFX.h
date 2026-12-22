// The equipment effect wrapper base (CClientEquip) and the entry points the other effect files
// use to reach the per-type wrappers.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp (factory) and FlashLight.cpp (light arm).

#pragma once

#include "Common/Equip.h"
#include "Common/Explosion.h"

class CClientGameobj;
struct ClientCollisionRecord; // Objects/GameObj.h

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

    CClientEquip(CClientEquip const&) = delete;
    CClientEquip& operator=(CClientEquip const&) = delete;

protected:
    CEquip* m_Equip;
    CClientGameobj* m_Host;
    Archetype::Explosion* m_SeparationExplosion;

public:
    CEquip* GetEquip() const { return m_Equip; }
    CClientGameobj* GetHost() const { return m_Host; }
};

// Undoes the appearance that was set for the engine instance key. False when there was none.
bool RemoveAppearanceInstanceValue(int key);

// The loot lootID loses units; the tractor lets go of it when nothing is left. In single player
// only for the player's ship. wrapper can belong to other equipment, then nothing happens.
void CliTractorEquipFXDropLoot(CClientEquip* wrapper, unsigned lootID, int units);

// Something hits a shield. wrapper must belong to a shield. The effect depends on the mass of other
// times COLLISION_DAMAGE_FACTOR times the closing speed. otherSubObjID is not used.
void CliShieldEquipFXCollisionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                  CClientGameobj* other, void const* otherSubObjID);
// A shot hits a shield. The effect depends on hull_damage * ShieldEquipConsts::HULL_DAMAGE_FACTOR +
// energy_damage.
void CliShieldEquipFXMunitionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                 CClientGameobj* munition);

// wrapper must belong to a trade lane ring. How many shields of the ring are offline.
int CliTradeLaneEquipFXDisruptionCount(CClientEquip* wrapper);
// A shield of the ring went offline or online.
void CliTradeLaneEquipFXStepDisruptionCount(CClientEquip* wrapper, bool shieldOnline);
// Starts the effects of the lane and of the shield again.
void CliTradeLaneEquipFXAttachLaneEffects(CClientEquip* wrapper);
