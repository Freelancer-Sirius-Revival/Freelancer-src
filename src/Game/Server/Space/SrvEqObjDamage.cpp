// The damage of CSrvEqObj: hits and explosions on hull, groups, equipment, cargo, shields and
// power, destruction, and applying a finished damage list.
//
// Retail: Server.dll, Server\Space\EqObj.cpp, class EqObj.

#include "SrvGameObject.h"
#include "../ServerPluginEvents.h"
#include "Common/Constants.h"
#include "Common/Timing.h"
#include "Server/StarSystem.h"
#include "Server/CreateInfo.h"
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/PlayerData.h"
#include "Common/EShield.h"
#include "Common/Solar.h"
#include "Common/DecompExtended.h"
#include <cmath>
#include <list>
#include <vector>

// Constants and settings local to this file.
namespace
{
    constexpr float DRAIN_SHIELD_COMPLETELY = -1.0f;

    // [Damage] explosion_hull_falloff. Off: full damage at any distance.
    bool s_ExplosionHullFalloff = false;

    // [Damage] energy_damage_drains_power
    bool s_EnergyDamageDrainsPower = true;

    // [Damage] player_equipment_fixed_damage. 0 keeps the damage of the hit.
    float s_PlayerEquipmentFixedDamage = 0.0f;

    const DecompExtended::Key EQ_OBJ_DAMAGE_KEYS[] = {
        DecompExtended::Float("Damage", "player_equipment_fixed_damage",
                            &s_PlayerEquipmentFixedDamage, 0.0f, DecompExtended::SIDE_SERVER,
                            "hit points",
                            "Above 0, every hit on mounted equipment of a player's ship deals "
                            "this damage divided by PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE and "
                            "scaled by the difficulty. 0: the damage of the hit.")
            .AtLeast(0.0),
        DecompExtended::Bool("Damage", "explosion_hull_falloff", &s_ExplosionHullFalloff, false,
                           DecompExtended::SIDE_SERVER,
                           "Explosion damage to the hull falls off with distance in three steps, "
                           "as in the original. Off: every object the blast reaches takes the "
                           "full hull damage; shields, equipment and power keep the falloff."),
        DecompExtended::Bool("Damage", "energy_damage_drains_power", &s_EnergyDamageDrainsPower,
                           true, DecompExtended::SIDE_SERVER,
                           "Energy damage of munitions and explosions drains the target's "
                           "power. Off: power takes no damage."),
    };

    DecompExtended::Registration s_EqObjDamageKeysRegistration(EQ_OBJ_DAMAGE_KEYS);
} // namespace

// Destroyed parts are always listed. In the original, a destroyed group gets no fate, so a client
// that joins later keeps it.
// Retail: 0x06ceb210
void CSrvEqObj::GetDamageList(DamageList& out, float statusCeiling) const
{
    CSrvGameObject::GetDamageList(out, statusCeiling);

    const CEqObj* const owner = Ceqobj();

    EquipTraverser walk((int)ALL_EQUIP_TYPES, true);
    while (const CEquip* const equip = owner->GetEquipManager().Traverse(walk))
    {
        if (equip->IsDestroyed())
        {
            out.AddDamageEntry(equip->GetID(), 0.0f,
                                 DamageEntry::SubObjFate::DISAPPEAR);
            continue;
        }

        // Also true for NaN.
        if (!(equip->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(equip->GetID(), equip->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }

    ArchGrpTraverser groups;
    while (const ArchGroup* const group = owner->GetArchGroups().Traverse(groups))
    {
        if (group->IsDestroyed())
        {
            out.AddDamageEntry(group->GetID(), 0.0f, DamageEntry::SubObjFate::DISAPPEAR);
            continue;
        }

        // Also true for NaN, from a group whose archetype has 0 hit points.
        if (!(group->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(group->GetID(), group->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }
}

// Helpers local to this file.
namespace
{
    CacheString ToCacheString(const char* text)
    {
        CacheString cached;
        cached.Value = StringAlloc(text, false);
        return cached;
    }

    // Not below 0.
    float SubtractDamage(float hitPts, double damage)
    {
        const double left = hitPts - damage;
        return (left > 0.0) ? (float)left : 0.0f;
    }
} // namespace

// Without canKill, a hit that would destroy the hull does nothing.
// Retail: 0x06ce8c50
void CSrvEqObj::InflictHullDamage(float damage, bool canKill, DamageList& out)
{
    if (canKill)
    {
        if (damage >= 0.0f)
            DamageHull(damage, out);
        return;
    }
    if (Ceqobj()->GetHitPts() - damage > 0.0f)
        DamageHull(damage, out);
}

// Retail: 0x06ce8cd0
bool CSrvEqObj::DestroyGroupByName(const char* groupName, DamageEntry::SubObjFate fate, DamageList& out)
{
    const ArchGroup* const group = Ceqobj()->GetArchGroups().FindByName(ToCacheString(groupName));
    if (group == nullptr)
        return false;
    DestroyGroup(group, fate, out, true);
    return true;
}

// false when there is no such group. Without canKill (damage_type = absolute) the group loses all
// hit points above `damage`, as in Freelancer 1.1. For the hull, InflictHullDamage subtracts
// `damage` in both cases.
// Retail: 0x06ce8d40
bool CSrvEqObj::InflictGroupDamage(const char* groupName, float damage, bool canKill, DamageList& out)
{
    const ArchGroup* const group = Ceqobj()->GetArchGroups().FindByName(ToCacheString(groupName));
    if (group == nullptr)
        return false;

    if (canKill)
    {
        if (damage >= 0.0f)
            DamageGroup(group, damage, out);
        return true;
    }

    const float remainder = group->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageGroup(group, remainder, out);
    return true;
}

// Retail: 0x06ce8e10
bool CSrvEqObj::DestroyEquipByHardpoint(const char* hardpoint, DamageEntry::SubObjFate fate, DamageList& out)
{
    CExternalEquip* const equip = Ceqobj()->GetEquipManager().FindByHardpoint(ToCacheString(hardpoint));
    if (equip == nullptr)
        return false;
    DestroyEquip(equip, fate, out);
    return true;
}

// false when nothing is mounted there. Without canKill (damage_type = absolute) the equipment loses
// all hit points above `damage`, as in Freelancer 1.1.
// Retail: 0x06ce8e90
bool CSrvEqObj::InflictEquipDamage(const char* hardpoint, float damage, bool canKill, DamageList& out)
{
    CExternalEquip* const equip = Ceqobj()->GetEquipManager().FindByHardpoint(ToCacheString(hardpoint));
    if (equip == nullptr)
        return false;

    if (canKill)
    {
        DamageEquip(equip, damage, out);
        return true;
    }

    const float remainder = equip->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageEquip(equip, remainder, out);
    return true;
}

// Cargo in pods stays. A player gets nothing from a solar that he has looted already.
// Retail: 0x06ce8f50
bool CSrvEqObj::DumpCargo(const char* hardpoint, DamageList& out)
{
    bool dumped = false;
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    while (CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk))
    {
        if (static_cast<CECargo*>(equip)->GetContainer() != nullptr)
            continue;

        EquipDesc desc;
        if (!equip->GetEquipDesc(desc))
            continue;

        if (!CanBeLooted(out))
            continue;

        dumped = true;
        if (hardpoint != nullptr)
            desc.SetHardpoint(ToCacheString(hardpoint));

        std::vector<FLootRecord> loot;
        if (BuildLoot(desc, loot) != 0)
            GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_DROPPED, loot.data(), (int)loot.size());

        out.AddDamageEntry(equip->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);
        QueueLootVisit(out);
    }
    return dumped;
}

// Retail: 0x06ce91e0
bool CSrvEqObj::DrainShields(DamageList& out)
{
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    while (CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk))
    {
        DamageShield(static_cast<CEShield*>(equip), DRAIN_SHIELD_COMPLETELY, out);
    }
    return true;
}

// Retail: 0x06ce9250
void CSrvEqObj::DamageSubObj(const SubObjDamage& hit, DamageList& damage)
{
    CSrvGameObject::DamageSubObj(hit, damage);

    if (hit.SubObjID == SUBOBJ_ID_ROOT)
        return;

    if (SubObjectID::IsArchGroupID(hit.SubObjID))
    {
        const ArchGroup* const group = Ceqobj()->GetArchGroups().FindByID(hit.SubObjID);
        if (group != nullptr)
            DamageGroup(group, hit.Damage, damage);
        return;
    }

    if (!SubObjectID::IsEquipID(hit.SubObjID))
        return;

    CEquip* const equip = Ceqobj()->GetEquipManager().FindByID(hit.SubObjID);
    if (equip == nullptr)
        return;
    if (equip->GetType() == EQUIP_TYPE_SHIELD)
        DamageShield(static_cast<CEShield*>(equip), hit.Damage, damage);
    else
        DamageEquip(equip, hit.Damage, damage);
}

// A hit on the shield does no other damage. Other hits also drain power.
// Retail: 0x06ce9350
void CSrvEqObj::MunitionHit(const MunitionImpact& hit, DamageList& damage)
{
    CEqObj* const ce = Ceqobj();

    SendBehaviorEvent(m_Object, BehaviorManagerEvent::EVENT_MUNITION_HIT, &hit);

    const Archetype::CMunitionArchetype* const munition = hit.Munition;

    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
    {
        DamageHull(munition->HullDamage, damage);
    }
    else if (SubObjectID::IsArchGroupID(hit.SubObjID))
    {
        const ArchGroup* const group = ce->GetArchGroups().FindByID(hit.SubObjID);
        if (group == nullptr)
            return;
        DamageGroup(group, munition->HullDamage, damage);
    }
    else if (SubObjectID::IsEquipID(hit.SubObjID))
    {
        CEquip* const equip = ce->GetEquipManager().FindByID(hit.SubObjID);
        if (equip == nullptr)
            return;
        if (equip->GetType() == EQUIP_TYPE_SHIELD)
        {
            MunitionHitShield(static_cast<CEShield*>(equip), munition, damage);
            return;
        }
        DamageEquip(equip, munition->HullDamage, damage);
    }
    else
    {
        return;
    }

    DamagePower(munition->EnergyDamage, damage);
}

// The shield takes damage from a munition that repairs the hull, too.
// Retail: 0x06ce94b0
void CSrvEqObj::MunitionHitShield(const CEShield* shield, const Archetype::CMunitionArchetype* munition,
                                  DamageList& out)
{
    const float total = (float)(std::fabs((double)munition->HullDamage) * ShieldEquipConsts::g_HullDamageFactor
                                + munition->EnergyDamage);
    DamageShield(shield, (float)(shield->GetWeaponModifier(munition->WeaponType) * total), out);
}

// A working shield protects hull, equipment, groups and power.
// Retail: 0x06ce9500
void CSrvEqObj::ExplosionHit(const ExplosionDamageEvent& blast, DamageList& damage)
{
    if (ServerPluginsExplosionHit(*this, damage))
        return;
    if (ExplosionHitShield(blast, damage))
        return;
    ExplosionHitHull(blast, damage);
    ExplosionHitSubobjs(blast, damage);
    ExplosionHitPower(blast, damage);
}

// Helpers local to this file.
namespace
{
    // The hull damage of an explosion in this band, without the resistance of the target.
    float GetBandHullDamage(const ExplosionDamageEvent& blast, int band)
    {
        return (float)((double)band * EXPLOSION_DAMAGE_PER_BAND * blast.ExplosionArch->HullDamage);
    }
} // namespace

// Retail: 0x06ce9550
void CSrvEqObj::ExplosionHitHull(const ExplosionDamageEvent& blast, DamageList& out)
{
    const CEqObj* const ce = Ceqobj();

    float radius = 0.0f;
    Vector center;
    ce->GetExplosionDmgBoundingSphere(radius, center);

    const int band = s_ExplosionHullFalloff
                         ? GetExplosionBand(blast, center, radius)
                         : EXPLOSION_FULL_DAMAGE_BAND;
    if (band == 0)
        return;

    DamageHull(ce->GetArchetype()->ExplosionResistance * GetBandHullDamage(blast, band), out);
}

// Helpers local to this file.
namespace
{
    // GetExplosionBand with another order of the additions. The rounding differs in the last bit.
    int GetPartExplosionBand(const ExplosionDamageEvent& blast, const Vector& center, float radius)
    {
        const double dx = (double)blast.Position.x - center.x;
        const double dy = (double)blast.Position.y - center.y;
        const double dz = (double)blast.Position.z - center.z;
        return GetExplosionBandAt(blast, ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius);
    }
} // namespace

// Retail: 0x06ce9690
void CSrvEqObj::ExplosionHitSubobjs(const ExplosionDamageEvent& blast, DamageList& out)
{
    const CEqObj* const ce = Ceqobj();

    EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
    const EquipManager& equipment = ce->GetEquipManager();
    while (const CEquip* equip = equipment.Traverse(walk))
    {
        const CAttachedEquip* const attached = static_cast<const CAttachedEquip*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);
        attached->GetCenterOfMass(center);

        const int band = GetPartExplosionBand(blast, center, radius);
        if (band == 0)
            continue;
        DamageEquip(const_cast<CEquip*>(equip),
                     attached->AttachedEquipArch()->ExplosionResistance * GetBandHullDamage(blast, band), out);
    }

    ArchGrpTraverser groups;
    const ArchGroupManager& groupManager = ce->GetArchGroups();
    while (const ArchGroup* group = groupManager.Traverse(groups))
    {
        float radius = 0.0f;
        Vector center;
        group->GetRadius(radius);
        group->GetCenterOfMass(center);

        const int band = GetPartExplosionBand(blast, center, radius);
        if (band == 0)
            continue;
        DamageGroup(const_cast<ArchGroup*>(group), group->ExplosionResistance() * GetBandHullDamage(blast, band),
                    out);
    }
}

// The distance counts here even without explosion_hull_falloff.
// Retail: 0x06ce9940
void CSrvEqObj::ExplosionHitPower(const ExplosionDamageEvent& blast, DamageList& out)
{
    const CEqObj* const ce = Ceqobj();

    if (ce->GetMaxPower() < 0.0f)
        return;
    if (blast.ExplosionArch->EnergyDamage == 0.0f)
        return;

    Vector center;
    const float radius = ce->GetPhysicalRadiusR(center);

    const int band = GetExplosionBand(blast, center, radius);
    if (band == 0)
        return;

    const float resistance = ce->GetArchetype()->ExplosionResistance;
    DamagePower((float)((double)band * EXPLOSION_DAMAGE_PER_BAND *
                                    blast.ExplosionArch->EnergyDamage * resistance), out);
}

// true when the object has a working shield, even when the explosion does not reach it.
// Retail: 0x06ce9a90
bool CSrvEqObj::ExplosionHitShield(const ExplosionDamageEvent& blast, DamageList& out)
{
    bool shielded = false;
    const CEqObj* const ce = Ceqobj();

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    const EquipManager& equipment = ce->GetEquipManager();
    while (const CEquip* equip = equipment.Traverse(walk))
    {
        if (!equip->IsFunctioning())
            continue;
        shielded = true;

        const CAttachedEquip* const attached = static_cast<const CAttachedEquip*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);
        attached->GetCenterOfMass(center);

        const int band = GetExplosionBand(blast, center, radius);
        if (band == 0)
            continue;

        const float amount = (float)(
            (std::fabs((double)blast.ExplosionArch->HullDamage) * ShieldEquipConsts::g_HullDamageFactor +
             blast.ExplosionArch->EnergyDamage) *
            ((double)band * EXPLOSION_DAMAGE_PER_BAND));
        DamageShield(static_cast<CEShield*>(const_cast<CEquip*>(equip)),
                      attached->AttachedEquipArch()->ExplosionResistance * amount, out);
    }
    return shielded;
}

// Helpers local to this file.
namespace
{
    bool IsLootFate(DamageEntry::SubObjFate fate)
    {
        return fate == DamageEntry::SubObjFate::LOOT || fate == DamageEntry::SubObjFate::FUSE_LOOT;
    }

    LootCreateKind GetLootCreateKind(DamageCause cause)
    {
        return cause == DamageCause::CARGO_POD_JETTISON ? LOOT_CREATE_JETTISONED : LOOT_CREATE_DROPPED;
    }
} // namespace

// false for a solar that the player who does the damage has looted already.
bool CSrvEqObj::CanBeLooted(const DamageList& damage) const
{
    const CSolar* const solar = AsSolar();
    if (solar == nullptr || !g_Players.IsValid(damage.InflictorOwner))
        return true;
    return g_Players[damage.InflictorOwner].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue());
}

// Remembers that the player who does the damage has looted this solar.
void CSrvEqObj::QueueLootVisit(const DamageList& damage)
{
    const CSolar* const solar = AsSolar();
    if (solar != nullptr && g_Players.IsValid(damage.InflictorOwner))
        g_Players[damage.InflictorOwner].QueueVisit(solar->GetID(), solar->GetVisitValue());
}

// What drops for the equipment. With the fate LOOT the controllers can change it. false when nothing
// is left to drop.
bool CSrvEqObj::GetDroppedDesc(const CEquip* equip, DamageEntry::SubObjFate fate, const DamageList& damage,
                               EquipDesc& outDesc)
{
    if (fate == DamageEntry::SubObjFate::LOOT)
    {
        EquipDropLootMessage event;
        event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
        event.ObjID = GetID();
        event.InflictorID = damage.InflictorID;
        event.Cause = damage.Cause;
        equip->GetEquipDesc(event.Desc);
        Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
        outDesc = event.Desc;
    }
    else
    {
        equip->GetEquipDesc(outDesc);
    }
    return outDesc.Count > 0 && outDesc.Health > 0.0f;
}

// Creates a loot object for the pod and its cargo. false when nothing is left to drop.
bool CSrvEqObj::DropCargoPod(const CEquip* pod, const CECargo* cargo, DamageEntry::SubObjFate fate,
                             const DamageList& damage)
{
    EquipDesc desc;
    if (!GetDroppedDesc(cargo, fate, damage, desc))
        return false;

    FLootRecord record;
    if (BuildEquipLoot(static_cast<const CAttachedEquip*>(pod), record))
    {
        record.ContentsHitPts = desc.Health * record.ContentsArch->HitPts;
        record.Count = desc.Count;
        GetOwnerSystem()->CreateLoot(GetID(), GetLootCreateKind(damage.Cause), &record, 1);
        QueueLootVisit(damage);
    }
    return true;
}

// Creates loot objects for the equipment. false when nothing is left to drop.
bool CSrvEqObj::DropEquip(const CEquip* equip, DamageEntry::SubObjFate fate, const DamageList& damage)
{
    EquipDesc desc;
    if (!GetDroppedDesc(equip, fate, damage, desc))
        return false;

    // Equipment that could not be connected has no place on the ship. Its loot appears like that of
    // internal equipment.
    const CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
    if (attached != nullptr && attached->IsConnected())
    {
        FLootRecord record;
        if (BuildEquipLoot(attached, record))
        {
            const float hitPts = desc.Health * record.ContentsArch->HitPts;
            record.ContentsHitPts = hitPts;
            record.HitPts = hitPts;
            GetOwnerSystem()->CreateLoot(GetID(), GetLootCreateKind(damage.Cause), &record, 1);
        }
    }
    else
    {
        std::vector<FLootRecord> loot;
        if (BuildLoot(desc, loot) != 0)
            GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_DROPPED, loot.data(), (int)loot.size());
    }

    // also when no loot was created
    QueueLootVisit(damage);
    return true;
}

// Retail: 0x06ce9c50
void CSrvEqObj::DestroyCargo(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    CECargo* const cargo = static_cast<CECargoPod*>(equip)->GetCargo();
    if (cargo != nullptr)
    {
        if (fate == DamageEntry::SubObjFate::SEPARATED)
        {
            // the cargo becomes loot
            DestroyEquip(cargo, DamageEntry::SubObjFate::LOOT, out);
        }
        else
        {
            if (IsLootFate(fate) && CanBeLooted(out) && !DropCargoPod(equip, cargo, fate, out))
                fate = DamageEntry::SubObjFate::SEPARATED;
            out.AddDamageEntry(cargo->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);
        }
    }

    out.AddDamageEntry(equip->GetID(), 0.0f, fate);
}

// Equipment that cannot drop as loot is only separated.
// Retail: 0x06ce9f70
void CSrvEqObj::DestroyEquip(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    if (equip->IsDestroyed())
        return;

    if (equip->GetType() == EQUIP_TYPE_CARGO_POD)
    {
        DestroyCargo(equip, fate, out);
        return;
    }

    if (IsLootFate(fate))
    {
        const bool lootable = equip->IsLootable() && !equip->IsDisabled() && CanBeLooted(out);
        if (!lootable || !DropEquip(equip, fate, out))
            fate = DamageEntry::SubObjFate::SEPARATED;
    }

    out.AddDamageEntry(equip->GetID(), 0.0f, fate);
}

// Retail: 0x06cea3a0
bool CSrvEqObj::DamageHull(float amount, DamageList& damage)
{
    return DamageHullScaled(amount, true, damage);
}

// The present ship of a player takes his difficulty scale. Armour divides by its HitPtsScale.
bool CSrvEqObj::DamageHullScaled(float amount, bool armorReduces, DamageList& damage)
{
    if (amount < 0.0f && IsRepairBlocked())
        return false;

    if (amount != 0.0f)
    {
        const PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            amount = player->DifficultyScale * amount;

        if (armorReduces)
        {
            CEquip* const armor = Ceqobj()->GetEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
            if (armor != nullptr)
                amount = amount / static_cast<CEArmor*>(armor)->ArmorArch()->HitPtsScale;
        }
    }

    return CSrvGameObject::DamageHull(amount, damage);
}

// Only the present ship of a player has a difficulty.
double CSrvEqObj::ScaleByDifficulty(float damage) const
{
    const PlayerData* const player = PlayerOfShip();
    return player != nullptr ? (double)player->DifficultyScale * damage : damage;
}

// true when the equipment is destroyed. In the original, negative damage destroys it; here it
// repairs.
// Retail: 0x06cea4a0
bool CSrvEqObj::DamageEquip(CEquip* equip, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (equip->IsDestroyed())
        return false;
    if (damage < 0.0f && IsRepairBlocked())
        return false;

    // earlier entries of the list count
    float current = out.GetHitPtsLeft(equip->GetID());
    if (current < 0.0f)
        current = equip->GetHitPoints();
    float newHitPts = current;

    // Equipment of a player divides by PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE; on his present ship the
    // difficulty counts, too.
    double applied = damage;
    if (CAttachedEquip::Cast(equip) != nullptr && Csimple()->GetOwnerPlayer() != 0)
    {
        if (damage > 0.0f && s_PlayerEquipmentFixedDamage > 0.0f)
            damage = s_PlayerEquipmentFixedDamage;
        applied = ScaleByDifficulty(damage / g_PlayerAttachedEquipHitPtsScale);
    }

    if (damage > 0.0f)
        newHitPts = SubtractDamage(current, applied);
    else if (damage < 0.0f)
        newHitPts = RepairedHitPts(current, applied, equip->GetMaxHitPoints());

    // A protected object keeps at least (1 - GetMaxHPLoss()) of the hit points.
    if (IsDamageBlocked(out))
    {
        const float floor = 1.0f - GetMaxHPLoss();
        const float maximum = equip->GetMaxHitPoints();
        const double relCurrent = (maximum != 0.0f) ? (double)current / maximum : 0.0;
        if (relCurrent < floor)
        {
            newHitPts = current;
        }
        else if ((double)newHitPts / maximum < floor)
        {
            newHitPts = maximum * floor;
        }
    }

    if (newHitPts == current)
        return false;

    if (damage < 0.0f)
    {
        out.AddRepairEntry(equip->GetID(), newHitPts);
        return false;
    }

    if (newHitPts > 0.0f)
    {
        out.AddDamageEntry(equip->GetID(), newHitPts, DamageEntry::SubObjFate::NONE);
        return false;
    }

    // In multiplayer a launcher of an object whose weapons are only offline stays mounted.
    DamageEntry::SubObjFate deathFate = DamageEntry::SubObjFate::SEPARATED;
    if (!SinglePlayer() && Ceqobj()->GetWeaponsOffline() && CELauncher::Cast(equip) != nullptr)
        deathFate = DamageEntry::SubObjFate::NONE;
    DestroyEquip(equip, deathFate, out);
    return true;
}

// true when the shield goes offline or comes back.
// Retail: 0x06cea740
bool CSrvEqObj::DamageShield(const CEShield* shield, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (shield->IsDestroyed())
        return false;

    float current = out.GetHitPtsLeft(shield->GetID());
    if (current < 0.0f)
        current = shield->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        newHitPts = SubtractDamage(current, ScaleByDifficulty(damage));
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    // A protected shield takes no damage with GetMaxHPLoss() 0, otherwise it keeps at least (1 -
    // GetMaxHPLoss()).
    if (IsDamageBlocked(out))
    {
        const float maxLoss = GetMaxHPLoss();
        if (maxLoss <= 0.0f)
        {
            newHitPts = current;
        }
        else
        {
            const float maximum = shield->GetMaxHitPoints();
            const double relNew = (maximum != 0.0f) ? (double)newHitPts / maximum : 0.0;
            const float relCurrent = (maximum != 0.0f) ? current / maximum : 0.0f;
            const float floor = 1.0f - maxLoss;
            if (relNew < floor)
            {
                if (relCurrent < floor)
                    newHitPts = current;
                else
                    newHitPts = shield->GetMaxHitPoints() * floor;
            }
        }
    }

    if (newHitPts == current)
        return false;

    if (!ServerPluginsAddDamageEntry(*this, out, shield->GetID(), current, newHitPts))
        return false;

    const float maximum = shield->GetMaxHitPoints();
    const float relNew = (maximum != 0.0f) ? newHitPts / maximum : 0.0f;
    const float threshold = shield->GetOfflineThreshold();
    const double relOld = shield->GetRelativeHealth();
    if (relOld > threshold)
        return relNew < threshold;
    return relNew > threshold;
}

// A group that destroys its parent only marks the object as destroyed.
// Retail: 0x06cea9f0
void CSrvEqObj::DestroyGroup(const ArchGroup* group, DamageEntry::SubObjFate fate, DamageList& out,
                          bool withChildren)
{
    if (group->IsDead())
        return;

    // An empty group is recorded again only with another fate.
    const float hitPts = group->GetHitPoints();
    if (hitPts <= 0.0f && group->GetFate() == fate)
        return;

    if (group->DestroysParent())
    {
        out.Destroyed = true;
        return;
    }

    DamageLinkedEquipment(group, out);
    if (withChildren)
        DestroyGroupContents(group, out);

    out.AddDamageEntry(group->GetID(), 0.0f, fate);
}

// true when the group or the hull is destroyed. A group with IsRootHealthProxy passes the
// unscaled damage on to the hull. In the original, negative damage empties the group; here it
// repairs.
// Retail: 0x06ceaa80
bool CSrvEqObj::DamageGroup(const ArchGroup* group, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (group->IsDead())
        return false;
    if (group->GetHitPoints() <= 0.0f)
        return false;
    if (damage < 0.0f && IsRepairBlocked())
        return false;

    const unsigned short groupID = group->GetID();
    float current = out.GetHitPtsLeft(groupID);
    if (current < 0.0f)
        current = group->GetHitPoints();
    float newHitPts = current;

    double scaled = damage;
    CEquip* const armor = Ceqobj()->GetEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
    if (armor != nullptr)
        scaled = (double)damage / static_cast<CEArmor*>(armor)->ArmorArch()->HitPtsScale;

    // Like DamageEquip, but with PLAYER_COLLISION_GROUP_HIT_PTS_SCALE.
    double applied = scaled;
    if (Csimple()->GetOwnerPlayer() != 0)
    {
        applied = ScaleByDifficulty((float)(scaled / g_PlayerCollisionGroupHitPtsScale));
    }

    if (damage > 0.0f)
        newHitPts = SubtractDamage(current, applied);
    else if (damage < 0.0f)
        newHitPts = RepairedHitPts(current, applied, (float)group->GetMaxHitPoints());

    if (IsDamageBlocked(out))
    {
        const float floor = 1.0f - GetMaxHPLoss();
        const double maxExact = group->GetMaxHitPoints();
        const float maximum = (float)maxExact;
        const double relCurrent = (maxExact != 0.0) ? (double)current / maximum : 0.0;
        if (relCurrent < floor)
        {
            newHitPts = current;
        }
        else
        {
            const double relNew = (maximum != 0.0f) ? (double)newHitPts / maximum : 0.0;
            if (relNew < floor)
                newHitPts = maximum * floor;
        }
    }

    bool destroyed = false;
    if (newHitPts != current && damage < 0.0f)
    {
        out.AddRepairEntry(groupID, newHitPts);
    }
    else if (newHitPts != current)
    {
        // A burning death fuse protects the group from causes below DAMAGE_CAUSE_WORLD_END.
        const bool fuseHolds = IsDeathFuseBurning() && (int)out.Cause < DAMAGE_CAUSE_WORLD_END;

        if (newHitPts <= 0.0f && !fuseHolds)
        {
            DestroyGroup(group, DamageEntry::SubObjFate::SEPARATED, out, true);
            destroyed = true;
        }
        else
        {
            out.AddDamageEntry(groupID, newHitPts, DamageEntry::SubObjFate::NONE);
            destroyed = (newHitPts <= 0.0f);
        }
    }

    if (group->IsRootHealthProxy() && DamageHull(damage, out))
        return true;
    return destroyed;
}

// Linked shields are not supported: they only write an error.
// Retail: 0x06ceadc0
void CSrvEqObj::DamageLinkedEquipment(const ArchGroup* group, DamageList& out)
{
    const unsigned int linkedType = group->LinkedEquipmentType();
    if (linkedType == EQUIP_TYPE_NONE)
        return;

    if (linkedType == EQUIP_TYPE_SHIELD)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              __FILE__, __LINE__,
              "Implement me!  Linked shield damage!");
        return;
    }

    EquipTraverser walk((int)linkedType);
    const EquipManager& equipment = Ceqobj()->GetEquipManager();
    while (const CEquip* equip = equipment.Traverse(walk))
    {
        const float maximum = equip->GetMaxHitPoints();
        DamageEquip(const_cast<CEquip*>(equip), group->LinkedEquipmentDamage() * maximum, out);
    }
}

// Lights and attached effects stay. Child groups are destroyed without their own contents.
// Retail: 0x06ceaea0
void CSrvEqObj::DestroyGroupContents(const ArchGroup* group, DamageList& out)
{
    const CEqObj* const ce = Ceqobj();

    EquipTraverser walk(EQUIP_MASK_EXTERNAL);
    const EquipManager& equipment = ce->GetEquipManager();
    while (const CEquip* equip = equipment.Traverse(walk))
    {
        const long parent = static_cast<const CExternalEquip*>(equip)->GetParentConnector(false);
        if (!group->IsInstInGroup(parent))
            continue;
        if (equip->GetType() == EQUIP_TYPE_LIGHT || equip->GetType() == EQUIP_TYPE_ATTACHED_FX)
            continue;
        DestroyEquip(const_cast<CEquip*>(equip), DamageEntry::SubObjFate::DESTROYED, out);
    }

    ArchGrpTraverser groups;
    const ArchGroupManager& groupManager = ce->GetArchGroups();
    while (const ArchGroup* child = groupManager.Traverse(groups))
    {
        if (group->GetID() == child->GetID())
            continue;
        if (!group->IsInstInGroup(child->GetRootIndex()))
            continue;
        DestroyGroup(const_cast<ArchGroup*>(child), DamageEntry::SubObjFate::DESTROYED, out, false);
    }
}

// true when no power is left.
// Retail: 0x06ceafc0
bool CSrvEqObj::DamagePower(float damage, DamageList& out)
{
    if (!s_EnergyDamageDrainsPower)
        return false;
    if (damage == 0.0f)
        return false;

    // no power plant
    const CEqObj* const ce = Ceqobj();
    if (ce->GetMaxPower() <= 0.0f)
        return false;

    float current = out.GetHitPtsLeft(SUBOBJ_ID_POWER);
    if (current < 0.0f)
        current = ce->GetPower();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        newHitPts = SubtractDamage(current, ScaleByDifficulty(damage));
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    if (IsDamageBlocked(out))
    {
        const float maximum = ce->GetMaxPower();
        const float floor = 1.0f - GetMaxHPLoss();
        const double inverse = 1.0 / maximum;
        if (current * inverse < floor)
            newHitPts = current;
        else if (newHitPts * inverse < floor)
            newHitPts = floor * maximum;
    }

    if (newHitPts == current)
        return false;

    out.AddDamageEntry(SUBOBJ_ID_POWER, newHitPts, DamageEntry::SubObjFate::NONE);
    return newHitPts <= 0.0f;
}

// Retail: 0x06cec8d0
bool CSrvEqObj::IsDeathFuseBurning() const
{
    for (const CServerFuse& fuse : m_Fuses)
    {
        if (fuse.IsDeathFuse() && !fuse.IsSpent())
            return true;
    }
    return false;
}

// Unlike IsDeathFuseBurning, this leaves out a fuse that was put out.
bool CSrvEqObj::IsRepairBlocked() const
{
    for (const CServerFuse& fuse : m_Fuses)
    {
        if ((fuse.IsDeathFuse() || fuse.HasDestroyRoot()) && fuse.IsBurning() && !fuse.IsSpent())
            return true;
    }
    return false;
}

// A call inside a damage callback works, but writes an error. The clients are told before the
// object is destroyed.
// Retail: 0x06ceb330
void CSrvEqObj::ApplyDamageList(DamageList& damage)
{
    if (IsInDamageCallback())
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: ID(0x%X) Arch(%s): Tried to apply damage of type %s within another damage callback.",
              __FILE__, __LINE__,
              GetID(), m_Object->GetArchetype()->Nickname.GetLogString(),
              DamageList::DmgCauseToString(damage.Cause));
    }

    SetInDamageCallback(true);

    if (Ceqobj()->GetRelativeHealth() > 0.0)
        m_LastDamageTime = Timing::Read();

    if (damage.Count != 0)
    {
        for (DamageEntry& entry : damage.Entries)
        {
            const unsigned short id = entry.SubObjID;
            if (id == SUBOBJ_ID_ROOT)
                ApplyRootEntry(damage, entry);
            else if (id == SUBOBJ_ID_POWER)
                ApplyPowerEntry(damage, entry);
            else if (SubObjectID::IsArchGroupID(id))
                ApplyGroupEntry(damage, entry);
            else if (SubObjectID::IsEquipID(id))
                ApplyEquipEntry(damage, entry);
        }

        if (!SinglePlayer())
        {
            CEqObj* const ce = Ceqobj();
            ce->DestroySubObjs(damage, false);
            ce->GetEquipManager().CleanUp();
        }

        GetOwnerSystem()->DamageObject(this, &damage);
    }

    // A burning death fuse destroys the object itself later.
    if (damage.Destroyed &&
        !IsDamageBlocked(damage) &&
        !(IsDeathFuseBurning() && (int)damage.Cause < DAMAGE_CAUSE_WORLD_END) &&
        !IsDestroyed() &&
        !Ceqobj()->GetWeaponsOffline())
    {
        const CServerPluginsDestroyCause cause(damage);
        Destroy(DESTROY_FUSE, damage.InflictorID);
    }

    SetInDamageCallback(false);
}

// Damage lights the fuses whose threshold the hit points pass; repair puts them out. readHitPts
// is called again for each fuse, because a fuse can change the hit points.
template <typename FReadHitPtsType>
void CSrvEqObj::SweepFuses(const std::vector<Archetype::GroupFuse>& list, FReadHitPtsType readHitPts,
                        float after, unsigned short subObjID, unsigned int inflictorID)
{
    for (const Archetype::GroupFuse& groupFuse : list)
    {
        if (readHitPts() > after)
        {
            if (readHitPts() <= groupFuse.HitPointThreshold)
                continue;
            if (groupFuse.HitPointThreshold < after)
                continue;
            LightFuse(inflictorID, groupFuse.Fuse, subObjID, groupFuse.StartOffset, FUSE_KEEP_LIFETIME);
        }
        else
        {
            if (groupFuse.HitPointThreshold >= after)
                continue;
            if (readHitPts() > groupFuse.HitPointThreshold)
                continue;
            UnlightFuse(groupFuse.Fuse, subObjID, groupFuse.StartOffset);
        }
    }
}

// Tells the controllers and the AI about the damage of a part. hitPts are its present hit points.
void CSrvEqObj::ReportDamage(const DamageList& damage, const DamageEntry& entry, EquipType equipType,
                             Archetype::CollisionGroup::GroupType groupType, float hitPts, double maxHitPts)
{
    ObjectDamagedMessage ev;
    ev.DamagedEquipType = equipType;
    ev.CollisionGroupType = groupType;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.Cause = damage.Cause;
    ev.Damage = hitPts - entry.HitPts;
    ev.RelativeDamage = maxHitPts != 0.0 ? (float)(ev.Damage / maxHitPts) : 0.0f;
    ev.RelativeHealth = maxHitPts != 0.0 ? (float)(entry.HitPts / maxHitPts) : 0.0f;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    BehaviorDamageEvent record;
    record.SystemID = ev.SystemID;
    record.InflictorID = ev.InflictorID;
    record.ObjID = ev.ObjID;
    record.DamagedEquipType = equipType;
    record.CollisionGroupType = groupType;
    record.Cause = (int)ev.Cause;
    record.Damage = ev.Damage;
    record.RelativeDamage = ev.RelativeDamage;
    record.RelativeHealth = ev.RelativeHealth;
    SendBehaviorEvent(m_Object, BehaviorManagerEvent::EVENT_DAMAGE_TAKEN, &record);
}

// The events and fuses come before the change of the hit points.
// Retail: 0x06ceb550
void CSrvEqObj::ApplyRootEntry(const DamageList& damage, const DamageEntry& entry)
{
    const CEqObj* const ce = Ceqobj();

    ReportDamage(damage, entry, EQUIP_TYPE_NONE, Archetype::CollisionGroup::GROUP_TYPE_NONE,
                 ce->GetHitPts(), ce->GetArchetype()->HitPts);

    if (ce->GetHitPts() != entry.HitPts)
    {
        SweepFuses(Ceqobj()->Eqobjarch()->Fuses,
                    [ce]() { return ce->GetHitPts(); },
                    entry.HitPts, SUBOBJ_ID_ROOT, damage.InflictorID);
    }

    CSrvGameObject::ApplyRootDamage(entry);
}

// The event comes before the change. A stack of cargo loses one unit when its hit points reach 0.
// Retail: 0x06ceb7b0
void CSrvEqObj::ApplyEquipEntry(const DamageList& damage, const DamageEntry& entry)
{
    CEqObj* const ce = Ceqobj();

    CEquip* const equip = ce->GetEquipManager().FindByID(entry.SubObjID);
    if (equip == nullptr || equip->IsDestroyed())
        return;

    // for the repair of offline weapons
    if (equip->GetRelativeHealth() > 0.0 && CELauncher::Cast(equip) != nullptr)
    {
        for (CServerEquip* serverEquip : m_ServerEquips)
        {
            if (serverEquip->GetEquip() != equip)
                continue;
            CSrvLauncher* const launcher = static_cast<CSrvLauncher*>(serverEquip);
            launcher->LastDamageTime = Timing::Read();
            break;
        }
    }

    ReportDamage(damage, entry, (EquipType)equip->GetType(), Archetype::CollisionGroup::GROUP_TYPE_NONE,
                 equip->GetHitPoints(), equip->GetMaxHitPoints());

    // A battery also brings an offline shield back.
    if (damage.Cause == DamageCause::SHIELD_BATTERY)
    {
        static_cast<CEShield*>(equip)->ShieldBatteryBoost(entry.HitPts);
        return;
    }

    if (equip->GetType() == EQUIP_TYPE_CARGO && static_cast<CECargo*>(equip)->GetCount() > 1 &&
        entry.HitPts == 0.0f)
        static_cast<CECargo*>(equip)->RemoveFromStack(1);
    else
        equip->SetHitPoints(entry.HitPts);
}

// A lost group clears the dock queue, even when a death fuse keeps the group attached.
// Retail: 0x06ceba40
void CSrvEqObj::ApplyGroupEntry(const DamageList& damage, DamageEntry& entry)
{
    CEqObj* const ce = Ceqobj();

    ArchGroup* const group = ce->GetArchGroups().FindByID(entry.SubObjID);

    if (entry.Fate != DamageEntry::SubObjFate::NONE)
    {
        if (Ceqobj() != nullptr)
            m_DockQueue.clear();
        if (entry.Fate == DamageEntry::SubObjFate::LOOT)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
                  __FILE__, __LINE__,
                  "Persistent CArchGroups not supported.");
        }
    }

    // The group can be gone when an event handler has damaged the object again in the middle of
    // this list.
    if (group == nullptr)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Object 0x%08x (archetype %s) no longer has collision group %u "
              "for its damage entry; the entry is skipped\n",
              __FILE__, __LINE__, GetID(), ce->GetArchetype()->Nickname.GetLogString(),
              (unsigned int)entry.SubObjID);
        return;
    }

    ReportDamage(damage, entry, EQUIP_TYPE_NONE,
                 (Archetype::CollisionGroup::GroupType)group->GetCollisionGroupType(),
                 group->GetHitPoints(), group->GetMaxHitPoints());

    if (group->GetHitPoints() != entry.HitPts)
    {
        SweepFuses(group->FuseIgnitions(),
                    [group]() { return group->GetHitPoints(); },
                    entry.HitPts, group->GetID(), damage.InflictorID);
    }

    // A burning death fuse keeps the group attached.
    if (IsDeathFuseBurning() && (int)damage.Cause < DAMAGE_CAUSE_WORLD_END)
        entry.Fate = DamageEntry::SubObjFate::NONE;

    group->SetHitPoints(entry.HitPts);
}

// The event comes before the change.
// Retail: 0x06cebd40
void CSrvEqObj::ApplyPowerEntry(const DamageList& damage, const DamageEntry& entry)
{
    CEqObj* const ce = Ceqobj();

    ReportDamage(damage, entry, EQUIP_TYPE_POWER, Archetype::CollisionGroup::GROUP_TYPE_NONE,
                 ce->GetPower(), ce->GetMaxPower());

    ce->SetPower(entry.HitPts);
}
