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
                           "Explosion damage to the hull falls off with distance in three "
                           "steps. Off: every object the blast reaches takes the full hull "
                           "damage; shields, equipment and power keep the falloff."),
        DecompExtended::Bool("Damage", "energy_damage_drains_power", &s_EnergyDamageDrainsPower,
                           true, DecompExtended::SIDE_SERVER,
                           "Energy damage of munitions and explosions drains the target's "
                           "power. Off: power takes no damage."),
    };

    DecompExtended::Registration s_EqObjDamageKeysRegistration(EQ_OBJ_DAMAGE_KEYS);
} // namespace

// Destroyed equipment is always listed.
// Retail: 0x06ceb210
void CSrvEqObj::GetDamageList(DamageList& out, float statusCeiling) const
{
    CSrvGameObject::GetDamageList(out, statusCeiling);

    CEqObj* const owner = Ceqobj();

    EquipTraverser walk((int)ALL_EQUIP_TYPES, true);
    for (;;)
    {
        CEquip* const equip = owner->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;

        if (equip->IsDestroyed())
        {
            out.AddDamageEntry(equip->GetID(), 0.0f,
                                 DamageEntry::SubObjFate::DISAPPEAR);
            continue;
        }

        if (!(equip->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(equip->GetID(), equip->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }

    ArchGrpTraverser groups;
    for (;;)
    {
        ArchGroup* const group = owner->GetArchGroups().Traverse(groups);
        if (group == nullptr)
            break;

        if (!(group->GetRelativeHealth() < statusCeiling))
            continue;

        out.AddDamageEntry(group->GetID(), group->GetHitPoints(),
                             DamageEntry::SubObjFate::NONE);
    }
}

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
bool CSrvEqObj::DestroyGroupByName(char const* groupName, DamageEntry::SubObjFate fate, DamageList& out)
{
    CacheString name;
    name.Value = StringAlloc(groupName, false);
    ArchGroup* const group = Ceqobj()->GetArchGroups().FindByName(name);
    if (group == nullptr)
        return false;
    DestroyGroup(group, fate, out, true);
    return true;
}

// false when there is no such group. Without canKill (damage_type = absolute) the group loses all
// hit points above `damage`, as in Freelancer 1.1. For the hull, InflictHullDamage subtracts
// `damage` in both cases.
// Retail: 0x06ce8d40
bool CSrvEqObj::InflictGroupDamage(char const* groupName, float damage, bool canKill, DamageList& out)
{
    CacheString name;
    name.Value = StringAlloc(groupName, false);
    ArchGroup* const group = Ceqobj()->GetArchGroups().FindByName(name);
    if (group == nullptr)
        return false;

    if (canKill)
    {
        if (damage >= 0.0f)
            DamageGroup(group, damage, out);
        return true;
    }

    float const remainder = group->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageGroup(group, remainder, out);
    return true;
}

// Retail: 0x06ce8e10
bool CSrvEqObj::DestroyEquipByHardpoint(char const* hardpoint, DamageEntry::SubObjFate fate, DamageList& out)
{
    CEqObj* const ce = Ceqobj();
    CacheString name;
    name.Value = StringAlloc(hardpoint, false);
    CExternalEquip* const equip = ce->GetEquipManager().FindByHardpoint(name);
    if (equip == nullptr)
        return false;
    DestroyEquip(equip, fate, out);
    return true;
}

// false when nothing is mounted there. Without canKill (damage_type = absolute) the equipment loses
// all hit points above `damage`, as in Freelancer 1.1.
// Retail: 0x06ce8e90
bool CSrvEqObj::InflictEquipDamage(char const* hardpoint, float damage, bool canKill, DamageList& out)
{
    CEqObj* const ce = Ceqobj();
    CacheString name;
    name.Value = StringAlloc(hardpoint, false);
    CExternalEquip* const equip = ce->GetEquipManager().FindByHardpoint(name);
    if (equip == nullptr)
        return false;

    if (canKill)
    {
        DamageEquip(equip, damage, out);
        return true;
    }

    float const remainder = equip->GetHitPoints() - damage;
    if (remainder > 0.0f)
        DamageEquip(equip, remainder, out);
    return true;
}

// Cargo in pods stays. A player gets nothing from a solar that he has looted already.
// Retail: 0x06ce8f50
bool CSrvEqObj::DumpCargo(char const* hardpoint, DamageList& out)
{
    bool dumped = false;
    EquipTraverser walk(EQUIP_TYPE_CARGO);
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;

        if (static_cast<CECargo*>(equip)->GetContainer() != nullptr)
            continue;

        EquipDesc desc;
        if (!equip->GetEquipDesc(desc))
            continue;

        unsigned int const inflictor = out.InflictorOwner;
        CSolar* const solar = AsSolar();
        if (solar != nullptr && g_Players.IsValid(inflictor))
        {
            if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                continue;
        }

        dumped = true;
        if (hardpoint != nullptr)
        {
            CacheString hp;
            hp.Value = StringAlloc(hardpoint, false);
            desc.SetHardpoint(hp);
        }

        std::vector<FLootRecord> loot;
        if (BuildLoot(desc, loot) != 0)
            GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_DROPPED, loot.data(), (int)loot.size());

        out.AddDamageEntry(equip->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);

        CSolar* const solarAgain = AsSolar();
        unsigned int const inflictorAgain = out.InflictorOwner;
        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
            g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(), solarAgain->GetVisitValue());
    }
    return dumped;
}

// Retail: 0x06ce91e0
bool CSrvEqObj::DrainShields(DamageList& out)
{
    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    for (;;)
    {
        CEquip* const equip = Ceqobj()->GetEquipManager().Traverse(walk);
        if (equip == nullptr)
            break;
        DamageShield(static_cast<CEShield*>(equip), DRAIN_SHIELD_COMPLETELY, out);
    }
    return true;
}

// Retail: 0x06ce9250
void CSrvEqObj::DamageSubObj(SubObjDamage const& hit, DamageList& damage)
{
    CSrvGameObject::DamageSubObj(hit, damage);

    if (hit.SubObjID == SUBOBJ_ID_ROOT)
        return;

    if (SubObjectID::IsArchGroupID(hit.SubObjID))
    {
        ArchGroup* const group = Ceqobj()->GetArchGroups().FindByID(hit.SubObjID);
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
void CSrvEqObj::MunitionHit(MunitionImpact const& hit, DamageList& damage)
{
    CEqObj* const ce = Ceqobj();

    IBehaviorManager* const behavior = ce->GetBehaviorInterface();
    if (behavior != nullptr)
    {
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_MUNITION_HIT;
        event.Data = const_cast<MunitionImpact*>(&hit);
        behavior->OnEvent(&event);
    }

    Archetype::CMunitionArchetype const* const munition = hit.Munition;

    if (hit.SubObjID == SUBOBJ_ID_ROOT || hit.SubObjID == SUBOBJ_ID_NONE)
    {
        DamageHull(munition->HullDamage, damage);
    }
    else if (SubObjectID::IsArchGroupID(hit.SubObjID))
    {
        ArchGroup* const group = ce->GetArchGroups().FindByID(hit.SubObjID);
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

// Retail: 0x06ce94b0
void CSrvEqObj::MunitionHitShield(CEShield* shield, Archetype::CMunitionArchetype const* munition, DamageList& out)
{
    float const total = (float)((double)munition->HullDamage * ShieldEquipConsts::g_HullDamageFactor
                                + munition->EnergyDamage);
    DamageShield(shield, (float)(shield->GetWeaponModifier(munition->WeaponType) * total), out);
}

// A working shield protects hull, equipment, groups and power.
// Retail: 0x06ce9500
void CSrvEqObj::ExplosionHit(ExplosionDamageEvent const& blast, DamageList& damage)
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
    // The distance band of an explosion: 3 within a third of the radius, 2 within two thirds, 1
    // within the radius, 0 outside. distance is the squared distance minus the squared radius of
    // the target.
    int EqObj_ExplosionBand(double distance, float radiusSq, float middle, float inner)
    {
        if (!(distance > 0.0))
            distance = 0.0;
        if (distance < inner)
            return EXPLOSION_FULL_DAMAGE_BAND;
        if (distance < middle)
            return 2;
        if (distance < radiusSq)
            return 1;
        return 0;
    }
} // namespace

// Retail: 0x06ce9550
void CSrvEqObj::ExplosionHitHull(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * EXPLOSION_MIDDLE_RADIUS_SQUARED_SCALE;
    float const inner = radiusSq * EXPLOSION_INNER_RADIUS_SQUARED_SCALE;

    float radius = 0.0f;
    Vector center;
    ce->GetExplosionDmgBoundingSphere(radius, center);

    double const dx = (double)blast.Position.x - center.x;
    double const dy = (double)blast.Position.y - center.y;
    double const dz = (double)blast.Position.z - center.z;
    double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

    int const band = s_ExplosionHullFalloff
                         ? EqObj_ExplosionBand(distance, radiusSq, middle, inner)
                         : EXPLOSION_FULL_DAMAGE_BAND;
    if (band == 0)
        return;

    float const amount = (float)((double)band * EXPLOSION_DAMAGE_PER_BAND *
                                            blast.ExplosionArch->HullDamage);
    DamageHull(ce->GetArchetype()->ExplosionResistance * amount, out);
}

// Retail: 0x06ce9690
void CSrvEqObj::ExplosionHitSubobjs(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * EXPLOSION_MIDDLE_RADIUS_SQUARED_SCALE;
    float const inner = radiusSq * EXPLOSION_INNER_RADIUS_SQUARED_SCALE;

    EquipTraverser walk(EQUIP_MASK_ATTACHED_NO_SHIELD);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        CAttachedEquip const* const attached = static_cast<CAttachedEquip const*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);
        attached->GetCenterOfMass(center);

        double const dx = (double)blast.Position.x - center.x;
        double const dy = (double)blast.Position.y - center.y;
        double const dz = (double)blast.Position.z - center.z;
        double const distance = ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;
        float const amount = (float)((double)band * EXPLOSION_DAMAGE_PER_BAND *
                                            blast.ExplosionArch->HullDamage);
        DamageEquip(const_cast<CEquip*>(equip),
                     attached->AttachedEquipArch()->ExplosionResistance * amount, out);
    }

    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* group = groupManager.Traverse(groups); group != nullptr;
         group = groupManager.Traverse(groups))
    {
        float radius = 0.0f;
        Vector center;
        group->GetRadius(radius);
        group->GetCenterOfMass(center);

        double const dx = (double)blast.Position.x - center.x;
        double const dy = (double)blast.Position.y - center.y;
        double const dz = (double)blast.Position.z - center.z;
        double const distance = ((dz * dz + dy * dy) + dx * dx) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;
        float const amount = (float)((double)band * EXPLOSION_DAMAGE_PER_BAND *
                                            blast.ExplosionArch->HullDamage);
        DamageGroup(const_cast<ArchGroup*>(group), group->ExplosionResistance() * amount, out);
    }
}

// The distance counts here even without explosion_hull_falloff.
// Retail: 0x06ce9940
void CSrvEqObj::ExplosionHitPower(ExplosionDamageEvent const& blast, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    if (ce->GetMaxPower() < 0.0f)
        return;
    if (blast.ExplosionArch->EnergyDamage == 0.0f)
        return;

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * EXPLOSION_MIDDLE_RADIUS_SQUARED_SCALE;
    float const inner = radiusSq * EXPLOSION_INNER_RADIUS_SQUARED_SCALE;

    Vector center;
    float const radius = ce->GetPhysicalRadiusR(center);

    double const dx = (double)blast.Position.x - center.x;
    double const dy = (double)blast.Position.y - center.y;
    double const dz = (double)blast.Position.z - center.z;
    double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

    int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
    if (band == 0)
        return;

    float const resistance = ce->GetArchetype()->ExplosionResistance;
    DamagePower((float)((double)band * EXPLOSION_DAMAGE_PER_BAND *
                                    blast.ExplosionArch->EnergyDamage * resistance), out);
}

// true when the object has a working shield, even when the explosion does not reach it.
// Retail: 0x06ce9a90
bool CSrvEqObj::ExplosionHitShield(ExplosionDamageEvent const& blast, DamageList& out)
{
    bool shielded = false;
    CEqObj* const ce = Ceqobj();

    float const radiusSq = blast.ExplosionArch->Radius * blast.ExplosionArch->Radius;
    float const middle = radiusSq * EXPLOSION_MIDDLE_RADIUS_SQUARED_SCALE;
    float const inner = radiusSq * EXPLOSION_INNER_RADIUS_SQUARED_SCALE;

    EquipTraverser walk(EQUIP_TYPE_SHIELD);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        if (!equip->IsFunctioning())
            continue;
        shielded = true;

        CAttachedEquip const* const attached = static_cast<CAttachedEquip const*>(equip);
        float radius = 0.0f;
        Vector center;
        attached->GetRadius(radius);
        attached->GetCenterOfMass(center);

        double const dx = (double)blast.Position.x - center.x;
        double const dy = (double)blast.Position.y - center.y;
        double const dz = (double)blast.Position.z - center.z;
        double const distance = ((dz * dz + dx * dx) + dy * dy) - (double)radius * radius;

        int const band = EqObj_ExplosionBand(distance, radiusSq, middle, inner);
        if (band == 0)
            continue;

        float const amount = (float)(
            ((double)blast.ExplosionArch->HullDamage * ShieldEquipConsts::g_HullDamageFactor +
             blast.ExplosionArch->EnergyDamage) *
            ((double)band * EXPLOSION_DAMAGE_PER_BAND));
        DamageShield(static_cast<CEShield*>(const_cast<CEquip*>(equip)),
                      attached->AttachedEquipArch()->ExplosionResistance * amount, out);
    }
    return shielded;
}

// Retail: 0x06ce9c50
void CSrvEqObj::DestroyCargo(CEquip* equip, DamageEntry::SubObjFate fate, DamageList& out)
{
    CECargo* const cargo = static_cast<CECargoPod*>(equip)->GetCargo();
    if (cargo != nullptr)
    {
        if (fate != DamageEntry::SubObjFate::LOOT && fate != DamageEntry::SubObjFate::FUSE_LOOT)
        {
            if (fate == DamageEntry::SubObjFate::SEPARATED)
            {
                // the cargo becomes loot
                DestroyEquip(cargo, DamageEntry::SubObjFate::LOOT, out);
            }
            else
            {
                out.AddDamageEntry(cargo->GetID(), 0.0f, DamageEntry::SubObjFate::DESTROYED);
            }
        }
        else
        {
            // A player gets no loot from a solar that he has looted already.
            bool refused = false;
            unsigned int const inflictor = out.InflictorOwner;
            CSolar* const solar = AsSolar();
            if (solar != nullptr && g_Players.IsValid(inflictor))
            {
                if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                    refused = true;
            }

            if (!refused)
            {
                // LOOT: the controllers can change what drops.
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipDropLootMessage event;
                    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                    event.InflictorID = out.InflictorID;
                    event.ObjID = GetID();
                    event.Cause = out.Cause;
                    cargo->GetEquipDesc(event.Desc);
                    Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
                    desc = event.Desc;
                }
                else
                {
                    cargo->GetEquipDesc(desc);
                }

                // nothing left to drop
                if (desc.Count <= 0 || !(desc.Health > 0.0f))
                {
                    fate = DamageEntry::SubObjFate::SEPARATED;
                }
                else
                {
                    FLootRecord record;
                    record.MarkForPlayer = 0;
                    record.NameID = 0;
                    record.CanAITractor = true;
                    if (BuildEquipLoot(static_cast<CAttachedEquip const*>(equip), record))
                    {
                        record.ContentsHitPts = desc.Health * record.ContentsArch->HitPts;
                        record.Count = desc.Count;
                        LootCreateKind const mode = (out.Cause == DamageCause::CARGO_POD_JETTISON)
                            ? LOOT_CREATE_JETTISONED : LOOT_CREATE_DROPPED;
                        GetOwnerSystem()->CreateLoot(GetID(), mode, &record, 1);

                        CSolar* const solarAgain = AsSolar();
                        unsigned int const inflictorAgain = out.InflictorOwner;
                        if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                            g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(),
                                                                solarAgain->GetVisitValue());
                    }
                }
            }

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

    if (fate == DamageEntry::SubObjFate::LOOT || fate == DamageEntry::SubObjFate::FUSE_LOOT)
    {
        if (!equip->IsLootable() || equip->IsDisabled())
        {
            fate = DamageEntry::SubObjFate::SEPARATED;
        }
        else
        {
            // no loot from a solar that the player has looted already
            bool refused = false;
            unsigned int const inflictor = out.InflictorOwner;
            CSolar* const solar = AsSolar();
            if (solar != nullptr && g_Players.IsValid(inflictor))
            {
                if (!g_Players[inflictor].ShouldQueueVisit(solar->GetID(), solar->GetVisitValue()))
                    refused = true;
            }

            if (refused)
            {
                fate = DamageEntry::SubObjFate::SEPARATED;
            }
            else
            {
                EquipDesc desc;
                if (fate == DamageEntry::SubObjFate::LOOT)
                {
                    EquipDropLootMessage event;
                    event.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
                    event.ObjID = GetID();
                    event.InflictorID = out.InflictorID;
                    event.Cause = out.Cause;
                    equip->GetEquipDesc(event.Desc);
                    Server_ControllerDispatch(0, pub::Controller::Message::EQUIP_DROP_LOOT, &event);
                    desc = event.Desc;
                }
                else
                {
                    equip->GetEquipDesc(desc);
                }

                if (desc.Count <= 0 || !(desc.Health > 0.0f))
                {
                    fate = DamageEntry::SubObjFate::SEPARATED;
                }
                else
                {
                    // Equipment that could not be connected has no place on the ship. Its loot
                    // appears like that of internal equipment.
                    CAttachedEquip const* const attached = CAttachedEquip::Cast(equip);
                    if (attached != nullptr && attached->IsConnected())
                    {
                        FLootRecord record;
                        record.MarkForPlayer = 0;
                        record.NameID = 0;
                        record.CanAITractor = true;
                        if (BuildEquipLoot(attached, record))
                        {
                            float const hitPts = desc.Health * record.ContentsArch->HitPts;
                            record.ContentsHitPts = hitPts;
                            record.HitPts = hitPts;
                            LootCreateKind const mode = (out.Cause == DamageCause::CARGO_POD_JETTISON)
                                ? LOOT_CREATE_JETTISONED : LOOT_CREATE_DROPPED;
                            GetOwnerSystem()->CreateLoot(GetID(), mode, &record, 1);
                        }
                    }
                    else
                    {
                        std::vector<FLootRecord> loot;
                        if (BuildLoot(desc, loot) != 0)
                            GetOwnerSystem()->CreateLoot(GetID(), LOOT_CREATE_DROPPED, loot.data(),
                                                     (int)loot.size());
                    }

                    // also when no loot was created
                    CSolar* const solarAgain = AsSolar();
                    unsigned int const inflictorAgain = out.InflictorOwner;
                    if (solarAgain != nullptr && g_Players.IsValid(inflictorAgain))
                        g_Players[inflictorAgain].QueueVisit(solarAgain->GetID(),
                                                            solarAgain->GetVisitValue());
                }
            }
        }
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
    if (amount > 0.0f)
    {
        PlayerData* const player = PlayerOfShip();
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

// true when the equipment is destroyed.
// Retail: 0x06cea4a0
bool CSrvEqObj::DamageEquip(CEquip* equip, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (equip->IsDestroyed())
        return false;

    // earlier entries of the list count
    float current = out.GetHitPtsLeft(equip->GetID());
    if (current < 0.0f)
        current = equip->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        // Equipment of a player divides by PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE; on his present
        // ship the difficulty counts, too.
        double applied = damage;
        if (CAttachedEquip::Cast(equip) != nullptr && Csimple()->GetOwnerPlayer() != 0)
        {
            if (s_PlayerEquipmentFixedDamage > 0.0f)
                damage = s_PlayerEquipmentFixedDamage;
            damage = damage / g_PlayerAttachedEquipHitPtsScale;
            applied = damage;
            PlayerData* const player = PlayerOfShip();
            if (player != nullptr)
                applied = (double)player->DifficultyScale * damage;
        }
        double const left = current - applied;
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        // negative damage destroys it
        newHitPts = 0.0f;
    }

    // A protected object keeps at least (1 - GetMaxHPLoss()) of the hit points.
    if (IsDamageBlocked(out))
    {
        float const floor = 1.0f - GetMaxHPLoss();
        float const maximum = equip->GetMaxHitPoints();
        double const relCurrent = (maximum != 0.0f) ? (double)current / maximum : 0.0;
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
bool CSrvEqObj::DamageShield(CEShield* shield, float damage, DamageList& out)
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
        double applied = damage;
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            applied = (double)player->DifficultyScale * damage;
        double const left = current - applied;
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    // A protected shield takes no damage with GetMaxHPLoss() 0, otherwise it keeps at least (1 -
    // GetMaxHPLoss()).
    if (IsDamageBlocked(out))
    {
        float const maxLoss = GetMaxHPLoss();
        if (!(maxLoss > 0.0f))
        {
            newHitPts = current;
        }
        else
        {
            float const maximum = shield->GetMaxHitPoints();
            double const relNew = (maximum != 0.0f) ? (double)newHitPts / maximum : 0.0;
            float const relCurrent = (maximum != 0.0f) ? current / maximum : 0.0f;
            float const floor = 1.0f - maxLoss;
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

    float const maximum = shield->GetMaxHitPoints();
    float const relNew = (maximum != 0.0f) ? newHitPts / maximum : 0.0f;
    float const threshold = shield->GetOfflineThreshold();
    double const relOld = shield->GetRelativeHealth();
    if (relOld > threshold)
        return relNew < threshold;
    return relNew > threshold;
}

// A group that destroys its parent only marks the object as destroyed.
// Retail: 0x06cea9f0
void CSrvEqObj::DestroyGroup(ArchGroup* group, DamageEntry::SubObjFate fate, DamageList& out,
                          bool withChildren)
{
    if (group->GetState() == ArchGroup::STATE_KILLED || group->GetState() == ArchGroup::STATE_DESTROYED)
        return;

    // An empty group is recorded again only with another fate.
    float const hitPts = group->GetHitPoints();
    if (!(hitPts > 0.0f) && !(hitPts != hitPts) && group->GetFate() == fate)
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
// unscaled damage on to the hull.
// Retail: 0x06ceaa80
bool CSrvEqObj::DamageGroup(ArchGroup* group, float damage, DamageList& out)
{
    if (damage == 0.0f)
        return false;
    if (group->GetState() == ArchGroup::STATE_KILLED || group->GetState() == ArchGroup::STATE_DESTROYED)
        return false;
    if (!(group->GetHitPoints() > 0.0f) && !(group->GetHitPoints() != group->GetHitPoints()))
        return false;

    unsigned short const groupID = group->GetID();
    float current = out.GetHitPtsLeft(groupID);
    if (current < 0.0f)
        current = group->GetHitPoints();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        double scaled = damage;
        CEquip* const armor = Ceqobj()->GetEquipManager().FindFirst(EQUIP_TYPE_ARMOR);
        if (armor != nullptr)
            scaled = (double)damage / static_cast<CEArmor*>(armor)->ArmorArch()->HitPtsScale;

        // Like DamageEquip, but with PLAYER_COLLISION_GROUP_HIT_PTS_SCALE.
        double applied = scaled;
        if (Csimple()->GetOwnerPlayer() != 0)
        {
            float const ownedScaled = (float)(scaled / g_PlayerCollisionGroupHitPtsScale);
            applied = ownedScaled;
            PlayerData* const player = PlayerOfShip();
            if (player != nullptr)
                applied = (double)player->DifficultyScale * ownedScaled;
        }
        double const left = current - applied;
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    if (IsDamageBlocked(out))
    {
        float const floor = 1.0f - GetMaxHPLoss();
        double const maxExact = group->GetMaxHitPoints();
        float const maximum = (float)maxExact;
        double const relCurrent = (maxExact != 0.0) ? (double)current / maximum : 0.0;
        if (relCurrent < floor)
        {
            newHitPts = current;
        }
        else
        {
            double const relNew = (maximum != 0.0f) ? (double)newHitPts / maximum : 0.0;
            if (relNew < floor)
                newHitPts = maximum * floor;
        }
    }

    bool destroyed = false;
    if (newHitPts != current)
    {
        // A burning death fuse protects the group from causes below DAMAGE_CAUSE_WORLD_END.
        bool const fuseHolds = IsDeathFuseBurning() && (int)out.Cause < DAMAGE_CAUSE_WORLD_END;

        if (!(newHitPts > 0.0f) && !fuseHolds)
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
void CSrvEqObj::DamageLinkedEquipment(ArchGroup* group, DamageList& out)
{
    unsigned int const linkedType = group->LinkedEquipmentType();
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
    EquipManager const& equipment = Ceqobj()->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        float const maximum = equip->GetMaxHitPoints();
        DamageEquip(const_cast<CEquip*>(equip), group->LinkedEquipmentDamage() * maximum, out);
    }
}

// Lights and attached effects stay. Child groups are destroyed without their own contents.
// Retail: 0x06ceaea0
void CSrvEqObj::DestroyGroupContents(ArchGroup* group, DamageList& out)
{
    CEqObj* const ce = Ceqobj();

    EquipTraverser walk(EQUIP_MASK_EXTERNAL);
    EquipManager const& equipment = ce->GetEquipManager();
    for (CEquip const* equip = equipment.Traverse(walk); equip != nullptr; equip = equipment.Traverse(walk))
    {
        long const parent = static_cast<CExternalEquip const*>(equip)->GetParentConnector(false);
        if (!group->IsInstInGroup(parent))
            continue;
        if (equip->GetType() == EQUIP_TYPE_LIGHT || equip->GetType() == EQUIP_TYPE_ATTACHED_FX)
            continue;
        DestroyEquip(const_cast<CEquip*>(equip), DamageEntry::SubObjFate::DESTROYED, out);
    }

    ArchGrpTraverser groups;
    ArchGroupManager const& groupManager = ce->GetArchGroups();
    for (ArchGroup const* child = groupManager.Traverse(groups); child != nullptr;
         child = groupManager.Traverse(groups))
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
    CEqObj* const ce = Ceqobj();
    if (ce->GetMaxPower() <= 0.0f)
        return false;

    float current = out.GetHitPtsLeft(SUBOBJ_ID_POWER);
    if (current < 0.0f)
        current = ce->GetPower();
    float newHitPts = current;

    if (damage > 0.0f)
    {
        double applied = damage;
        PlayerData* const player = PlayerOfShip();
        if (player != nullptr)
            applied = (double)player->DifficultyScale * damage;
        double const left = current - applied;
        newHitPts = (left > 0.0) ? (float)left : 0.0f;
    }
    else if (damage < 0.0f)
    {
        newHitPts = 0.0f;
    }

    if (IsDamageBlocked(out))
    {
        float const maximum = ce->GetMaxPower();
        float const floor = 1.0f - GetMaxHPLoss();
        double const inverse = 1.0 / maximum;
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
bool CSrvEqObj::IsDeathFuseBurning()
{
    for (CServerFuse const& fuse : m_Fuses)
    {
        if (fuse.IsDeathFuse() && !fuse.IsSpent())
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
            unsigned short const id = entry.SubObjID;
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
        CServerPluginsDestroyCause const cause(damage);
        Destroy(DESTROY_FUSE, damage.InflictorID);
    }

    SetInDamageCallback(false);
}

// Damage lights the fuses whose threshold the hit points pass; repair puts them out. readHitPts
// is called again for each fuse, because a fuse can change the hit points.
template <typename FReadHitPtsType>
void CSrvEqObj::SweepFuses(std::vector<Archetype::GroupFuse> const& list, FReadHitPtsType readHitPts,
                        float after, unsigned short subObjID, unsigned int inflictorID)
{
    for (Archetype::GroupFuse const& groupFuse : list)
    {
        if (readHitPts() > after)
        {
            if (!(readHitPts() > groupFuse.HitPointThreshold))
                continue;
            if (!(groupFuse.HitPointThreshold >= after))
                continue;
            LightFuse(inflictorID, groupFuse.Fuse, subObjID, groupFuse.StartOffset, FUSE_KEEP_LIFETIME);
        }
        else
        {
            if (!(groupFuse.HitPointThreshold < after))
                continue;
            if (!(readHitPts() <= groupFuse.HitPointThreshold))
                continue;
            UnlightFuse(groupFuse.Fuse, subObjID, groupFuse.StartOffset);
        }
    }
}

// Helpers local to this file.
namespace
{
    // Tells the behavior about the damage.
    void EqObj_NotifyBehaviorOfDamage(IBehaviorManager* behavior, ObjectDamagedMessage const& ev,
                                      EquipType equipType,
                                      Archetype::CollisionGroup::GroupType collisionGroupType)
    {
        if (behavior == nullptr)
            return;
        BehaviorDamageEvent record;
        record.SystemID = ev.SystemID;
        record.InflictorID = ev.InflictorID;
        record.ObjID = ev.ObjID;
        record.DamagedEquipType = equipType;
        record.CollisionGroupType = collisionGroupType;
        record.Cause = (int)ev.Cause;
        record.Damage = ev.Damage;
        record.RelativeDamage = ev.RelativeDamage;
        record.RelativeHealth = ev.RelativeHealth;
        BehaviorManagerEvent event;
        event.EventType = BehaviorManagerEvent::EVENT_DAMAGE_TAKEN;
        event.Data = &record;
        behavior->OnEvent(&event);
    }
} // namespace

// The events and fuses come before the change of the hit points.
// Retail: 0x06ceb550
void CSrvEqObj::ApplyRootEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    ObjectDamagedMessage ev;
    ev.DamagedEquipType = EQUIP_TYPE_NONE;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.Cause = damage.Cause;
    ev.Damage = ce->GetHitPts() - entry.HitPts;
    ev.RelativeDamage = ev.Damage / ce->GetArchetype()->HitPts;
    ev.RelativeHealth = entry.HitPts / ce->GetArchetype()->HitPts;
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, EQUIP_TYPE_NONE,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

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
void CSrvEqObj::ApplyEquipEntry(DamageList const& damage, DamageEntry const& entry)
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

    ObjectDamagedMessage ev;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.Cause = damage.Cause;
    ev.DamagedEquipType = (EquipType)equip->GetType();
    ev.Damage = equip->GetHitPoints() - entry.HitPts;
    float const maximum = equip->GetMaxHitPoints();
    if (maximum != 0.0f)
    {
        ev.RelativeDamage = ev.Damage / maximum;
        ev.RelativeHealth = entry.HitPts / maximum;
    }
    else
    {
        ev.RelativeDamage = 0.0f;
        ev.RelativeHealth = 0.0f;
    }
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.DamagedEquipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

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
void CSrvEqObj::ApplyGroupEntry(DamageList const& damage, DamageEntry& entry)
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

    ObjectDamagedMessage ev;
    ev.DamagedEquipType = EQUIP_TYPE_NONE;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.CollisionGroupType = (Archetype::CollisionGroup::GroupType)group->GetCollisionGroupType();
    ev.Cause = damage.Cause;
    ev.Damage = group->GetHitPoints() - entry.HitPts;
    double const maximum = group->GetMaxHitPoints();
    if (maximum != 0.0)
    {
        ev.RelativeDamage = (float)(ev.Damage / maximum);
        ev.RelativeHealth = (float)(entry.HitPts / maximum);
    }
    else
    {
        ev.RelativeDamage = 0.0f;
        ev.RelativeHealth = 0.0f;
    }
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, EQUIP_TYPE_NONE, ev.CollisionGroupType);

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
void CSrvEqObj::ApplyPowerEntry(DamageList const& damage, DamageEntry const& entry)
{
    CEqObj* const ce = Ceqobj();

    ObjectDamagedMessage ev;
    ev.CollisionGroupType = Archetype::CollisionGroup::GROUP_TYPE_NONE;
    ev.SystemID = GetOwnerSystem()->GetSystemInfo()->NicknameID;
    ev.InflictorID = damage.InflictorID;
    ev.ObjID = GetID();
    ev.DamagedEquipType = EQUIP_TYPE_POWER;
    ev.Cause = damage.Cause;
    ev.Damage = ce->GetPower() - entry.HitPts;
    ev.RelativeDamage = ev.Damage / ce->GetMaxPower();
    ev.RelativeHealth = entry.HitPts / ce->GetMaxPower();
    Server_ControllerDispatch(0, pub::Controller::Message::OBJECT_DAMAGED, &ev);

    EqObj_NotifyBehaviorOfDamage(ce->GetBehaviorInterface(), ev, ev.DamagedEquipType,
                                 Archetype::CollisionGroup::GROUP_TYPE_NONE);

    ce->SetPower(entry.HitPts);
}
