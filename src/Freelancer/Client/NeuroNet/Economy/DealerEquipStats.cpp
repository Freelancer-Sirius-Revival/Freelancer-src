// The statistics of equipment that the dealers show.
//
// Retail: freelancer.exe.

#include "DealerEquipStats.h"

#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Core/Player.h"

#include "Common/Archetype.h"
#include "Common/Constants.h"
#include "Common/EquipmentArchetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Explosion.h"
#include "Common/DecompExtended.h"
#include "Decomp/DecompStrings.h"
#include "Resources/StringIDs.h"

#include <string>
#include <wchar.h>

namespace
{
    // The top speed that is shown for a thruster is (thrust + bias) * scale.
    const float THRUSTER_SPEED_BIAS = 48000.0f;
    const float THRUSTER_SPEED_SCALE = 0.0016666667f; // 1/600

    // [Inventory] equipment_stats.
    bool s_EquipmentStats = true;
    // [Inventory] extra_equipment_stats: also lines for power plants, engines, scanners, tractor
    // beams and armour.
    bool s_ExtraEquipmentStats = true;

    const DecompExtended::Key EQUIPMENT_STAT_KEYS[] = {
        DecompExtended::Bool("Inventory", "equipment_stats", &s_EquipmentStats, true,
                           DecompExtended::SIDE_CLIENT,
                           "An item's infocard in the inventory and dealer windows lists the "
                           "values of its archetype (damage, range, capacity, ...); false leaves "
                           "them out."),
        DecompExtended::Bool("Inventory", "extra_equipment_stats", &s_ExtraEquipmentStats, true,
                           DecompExtended::SIDE_CLIENT,
                           "With equipment_stats on, the infocards also list values of power "
                           "plants, engines, scanners, tractor beams and armour; the original "
                           "does not. Items with a non-breaking space in the name show n/a. The "
                           "text is English in every language version."),
    };

    DecompExtended::Registration s_EquipmentStatKeysRegistration(EQUIPMENT_STAT_KEYS);

    std::wstring IDsText(unsigned ids)
    {
        wchar_t text[0x100];
        GetIDsStringWWithRawFallback(ids, text, (int)_countof(text));
        return text;
    }

    // Without the fraction.
    std::wstring WholeText(float value)
    {
        return std::to_wstring((int)value);
    }

    std::wstring DecimalText(float value)
    {
        wchar_t text[0x40];
        swprintf(text, _countof(text), L"%0.2f", value);
        return text;
    }

    // Writes one line for each value. The labels and the values can go into two texts, whose lines
    // stay side by side because each line ends with a line break even without its text.
    class StatWriter
    {
    public:
        StatWriter(RenderDisplayList& rdl, bool labels, bool values)
            : m_Rdl(rdl), m_Labels(labels), m_Values(values)
        {
        }

        void Line(const std::wstring& label, const std::wstring& value)
        {
            std::wstring line;
            if (m_Labels)
                line += label;
            if (m_Values)
                line += m_ValuesHidden ? DecompStrings::Get(DecompStrings::STAT_NOT_AVAILABLE) : value;
            line += L"\n";
            AppendTextMaybeXMLRdl(line.c_str(), (unsigned)line.size(), m_Rdl, false);
        }
        void Line(unsigned labelIDs, const std::wstring& value) { Line(IDsText(labelIDs), value); }

        // The next lines show n/a.
        void HideValues() { m_ValuesHidden = true; }

    private:
        RenderDisplayList& m_Rdl;
        bool m_Labels;
        bool m_Values;
        bool m_ValuesHidden = false;
    };

    // A mount type with the classes 1 to 10.
    struct MountClassRange
    {
        HPAttachmentType First;
        HPAttachmentType Last;
        unsigned NameIDs;
    };
    const MountClassRange MOUNT_CLASS_RANGES[] = {
        {HP_TYPE_GUN_SPECIAL1, HP_TYPE_GUN_SPECIAL10, IDS_GUN_MISSILE_CLASS},
        {HP_TYPE_TURRET_SPECIAL1, HP_TYPE_TURRET_SPECIAL10, IDS_TURRET_CLASS},
        {HP_TYPE_FIGHTER_SHIELD_SPECIAL1, HP_TYPE_FIGHTER_SHIELD_SPECIAL10, IDS_FIGHTER_SHIELD_CLASS},
        {HP_TYPE_ELITE_SHIELD_SPECIAL1, HP_TYPE_ELITE_SHIELD_SPECIAL10, IDS_ELITE_SHIELD_CLASS},
        {HP_TYPE_FREIGHTER_SHIELD_SPECIAL1, HP_TYPE_FREIGHTER_SHIELD_SPECIAL10,
         IDS_FREIGHTER_SHIELD_CLASS}};

    // Nothing for a mount type without classes.
    void WriteMountClass(StatWriter& writer, HPAttachmentType hp)
    {
        for (const MountClassRange& range : MOUNT_CLASS_RANGES)
        {
            if (hp >= range.First && hp <= range.Last)
                writer.Line(range.NameIDs, std::to_wstring((int)hp - (int)range.First + 1));
        }
    }

    void LoadExplosionDamage(const IDString& explosionName, float& outHull, float& outEnergy)
    {
        outHull = 0.0f;
        outEnergy = 0.0f;
        if (explosionName.IsEmpty())
            return;
        const Archetype::Explosion* explosion = Archetype::GetExplosion(explosionName);
        if (explosion == nullptr)
            return;
        outHull = explosion->HullDamage;
        outEnergy = explosion->EnergyDamage;
    }

    // Shields take damage from negative hull damage too, which repairs the hull.
    float EnergyFromHullAndEnergy(float hull, float energy)
    {
        return std::fabs(hull) * ShieldEquipConsts::g_HullDamageFactor + energy;
    }

    void BuildShieldGenerator(StatWriter& writer, const Archetype::CShieldGeneratorArchetype* gen)
    {
        WriteMountClass(writer, gen->GetHPType());

        // The shield is offline at offline_threshold, so only the capacity above it counts
        // (CB-173).
        float capacity = gen->MaxCapacity - (float)(long)(gen->OfflineThreshold * gen->MaxCapacity);
        if (capacity < 0.0f)
            capacity = 0.0f;
        writer.Line(IDS_SHIELD_CAPACITY, WholeText(capacity));
        writer.Line(IDS_REGENERATION_RATE, WholeText(gen->RegenerationRate));
        writer.Line(IDS_REGEN_POWER_DRAIN, WholeText(gen->RebuildPowerDraw));
    }

    void BuildThruster(StatWriter& writer, const Archetype::CThrusterArchetype* thruster)
    {
        writer.Line(IDS_THRUSTER_DRAIN, WholeText(thruster->PowerUsage));
        const float speed = (thruster->MaxThrust + THRUSTER_SPEED_BIAS) * THRUSTER_SPEED_SCALE;
        writer.Line(IDS_THRUSTER_TOP_SPEED, DecimalText(speed));
    }

    HPAttachmentType MaxGunHPType(const Archetype::CGunArchetype* gun)
    {
        HPAttachmentType best = HP_TYPE_NONE;
        const int count = gun->GetNumberOfHPTypes();
        for (int index = 0; index < count; ++index)
        {
            const HPAttachmentType hp = gun->GetHPTypeByIndex(index);
            if ((int)best < (int)hp)
                best = hp;
        }
        return best;
    }

    void BuildGun(StatWriter& writer, const Archetype::CGunArchetype* gun)
    {
        WriteMountClass(writer, MaxGunHPType(gun));

        if (gun->ProjectileArchetype.IsEmpty())
            return;
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(gun->ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_MUNITION)
            return;

        const Archetype::CMunitionArchetype* mun = static_cast<Archetype::CMunitionArchetype*>(projEquip);

        float explHull = 0.0f;
        float explEnergy = 0.0f;
        LoadExplosionDamage(mun->ExplosionArch, explHull, explEnergy);

        const float hullTotal = explHull + mun->HullDamage;
        const float energyTotal =
            EnergyFromHullAndEnergy(hullTotal, explEnergy + mun->EnergyDamage);

        writer.Line(IDS_HULL_DAMAGE_PER_SHOT, WholeText(hullTotal));
        writer.Line(IDS_SHIELD_DAMAGE_PER_SHOT, WholeText(energyTotal));

        // A guided projectile shows the range of its seeker and the speed at the end of its motor.
        const float muzzleVelocity = gun->MuzzleVelocity;
        const float simpleRange = mun->Lifetime * muzzleVelocity;

        float firstRange = simpleRange;
        float secondRange = muzzleVelocity;

        if (!mun->Motor.IsEmpty())
        {
            const Archetype::MotorData* motor = Archetype::GetMotor(mun->Motor.ID);
            if (motor != nullptr && motor->Lifetime > 0.0f)
            {
                const float guided = mun->SeekerRange
                                     + (motor->Lifetime - motor->Delay) * motor->Accel
                                     + muzzleVelocity;
                firstRange = mun->SeekerRange;
                secondRange = guided;
            }
        }

        writer.Line(IDS_STAT_RANGE, WholeText(firstRange) + IDsText(IDS_UNIT_METERS));
        writer.Line(IDS_PROJECTILE_SPEED, WholeText(secondRange) + IDsText(IDS_UNIT_METERS_PER_SECOND));

        float refire = 0.0f;
        if (gun->RefireDelay > 0.0f)
            refire = 1.0f / gun->RefireDelay;
        writer.Line(IDS_REFIRE_RATE, DecimalText(refire));

        if (mun->Seeker == 0)
            writer.Line(IDS_ENERGY_USAGE, WholeText(gun->PowerUsage));
        else
            writer.Line(IDS_TURN_RATE, DecimalText(mun->MaxAngularVelocity));
    }

    void BuildMineDropper(StatWriter& writer, const Archetype::CMineDropperArchetype* dropper)
    {
        if (dropper->ProjectileArchetype.IsEmpty())
            return;
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(dropper->ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_MINE)
            return;

        const Archetype::CMineArchetype* mine = static_cast<Archetype::CMineArchetype*>(projEquip);

        float explHull = 0.0f;
        float explEnergy = 0.0f;
        LoadExplosionDamage(mine->ExplosionArch, explHull, explEnergy);

        writer.Line(IDS_HULL_DAMAGE_PER_SHOT, WholeText(explHull));
        writer.Line(IDS_SHIELD_DAMAGE_PER_SHOT, WholeText(EnergyFromHullAndEnergy(explHull, explEnergy)));
        writer.Line(IDS_TOP_SPEED, WholeText(mine->TopSpeed) + IDsText(IDS_UNIT_METERS_PER_SECOND));
    }

    void BuildCounterMeasureStats(StatWriter& writer, const Archetype::CCounterMeasureArchetype* cm)
    {
        writer.Line(IDS_DECOY_RANGE, WholeText(cm->Range) + IDsText(IDS_UNIT_METERS));
        writer.Line(IDS_DECOY_EFFECTIVENESS, std::to_wstring(cm->DiversionPctg) + L"%");
    }

    void BuildCmDropper(StatWriter& writer, const Archetype::CCounterMeasureDropperArchetype* dropper)
    {
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(dropper->ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_COUNTER_MEASURE)
            return;
        BuildCounterMeasureStats(writer, static_cast<Archetype::CCounterMeasureArchetype*>(projEquip));
    }

    // Only the damage of the explosion is shown.
    void BuildExplosionProjectile(StatWriter& writer, const Archetype::CEquipmentArchetype* equip)
    {
        if (equip->ExplosionArch.IsEmpty())
            return;
        const Archetype::Explosion* explosion = Archetype::GetExplosion(equip->ExplosionArch);
        if (explosion == nullptr)
            return;

        writer.Line(IDS_HULL_DAMAGE_PER_SHOT, WholeText(explosion->HullDamage));
        writer.Line(IDS_SHIELD_DAMAGE_PER_SHOT, WholeText(EnergyFromHullAndEnergy(explosion->HullDamage, explosion->EnergyDamage)));
        writer.Line(IDS_EXPLOSION_RANGE, WholeText(explosion->Radius) + IDsText(IDS_UNIT_METERS));
    }

    // A non-breaking space in the name of an item hides its extra statistics.
    bool HidesExtraStats(const Archetype::CEquipmentArchetype* equip)
    {
        wchar_t name[0x100];
        if (GetIDsStringW((unsigned)equip->IDsName, name, (int)_countof(name)) == 0)
            return false;
        return wcschr(name, L'\u00a0') != nullptr;
    }

    // The force of the engine divided by the drag of engine and ship.
    float EngineTopSpeed(const Archetype::CEngineArchetype* engine)
    {
        float drag = engine->LinearDrag;
        const Archetype::CShipArchetype* const ship = Archetype::GetShip(GetPlayerShipArchetypeID());
        if (ship != nullptr)
            drag += ship->LinearDrag;
        if (drag <= 0.0f)
            return 0.0f;
        return engine->ThrustMultiplier / drag;
    }

    // False for a class without extra statistics.
    bool BuildExtraStats(StatWriter& writer, Archetype::CEquipmentArchetype* equip)
    {
        using namespace DecompStrings;
        if (HidesExtraStats(equip))
            writer.HideValues();
        switch (equip->GetClassType())
        {
        case Archetype::A_CLASS_POWER:
        {
            const Archetype::CPowerArchetype* const power =
                static_cast<Archetype::CPowerArchetype*>(equip);
            writer.Line(IDS_ENERGY_CAPACITY, WholeText(power->Capacity));
            writer.Line(Get(STAT_CHARGE_RATE), WholeText(power->ChargeRate) + Get(STAT_UNIT_PER_SECOND));
            writer.Line(Get(STAT_THRUST_CAPACITY), WholeText(power->ThrustCapacity));
            writer.Line(Get(STAT_THRUST_CHARGE_RATE),
                        WholeText(power->ThrustChargeRate) + Get(STAT_UNIT_PER_SECOND));
            return true;
        }
        case Archetype::A_CLASS_ENGINE:
        {
            const Archetype::CEngineArchetype* const engine =
                static_cast<Archetype::CEngineArchetype*>(equip);
            writer.Line(IDS_TOP_SPEED,
                        WholeText(EngineTopSpeed(engine)) + IDsText(IDS_UNIT_METERS_PER_SECOND));
            writer.Line(Get(STAT_CRUISE_CHARGE_TIME),
                        DecimalText(engine->CruiseChargeTime) + Get(STAT_UNIT_SECONDS));
            return true;
        }
        case Archetype::A_CLASS_SCANNER:
        {
            const Archetype::CScannerArchetype* const scanner =
                static_cast<Archetype::CScannerArchetype*>(equip);
            writer.Line(IDS_STAT_RANGE, WholeText(scanner->RadarRange) + IDsText(IDS_UNIT_METERS));
            writer.Line(Get(STAT_CARGO_SCAN_RANGE),
                        WholeText(scanner->CargoScanRange) + IDsText(IDS_UNIT_METERS));
            return true;
        }
        case Archetype::A_CLASS_TRACTOR:
        {
            const Archetype::CTractorArchetype* const tractor =
                static_cast<Archetype::CTractorArchetype*>(equip);
            writer.Line(IDS_STAT_RANGE, WholeText(tractor->MaxLength) + IDsText(IDS_UNIT_METERS));
            writer.Line(Get(STAT_REACH_SPEED),
                        WholeText(tractor->ReachSpeed) + IDsText(IDS_UNIT_METERS_PER_SECOND));
            return true;
        }
        case Archetype::A_CLASS_ARMOR:
        {
            const Archetype::CArmorArchetype* const armor =
                static_cast<Archetype::CArmorArchetype*>(equip);
            // A hit_pts_scale of 1.5 is a bonus of 50 %.
            writer.Line(Get(STAT_HULL_BONUS), WholeText((armor->HitPtsScale - 1.0f) * 100.0f) + L"%");
            return true;
        }
        default:
            return false;
        }
    }
} // namespace

// Retail: 0x00484090
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, unsigned archID, bool emitLabels,
                                  bool emitValues)
{
    if (!s_EquipmentStats)
        return;
    Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(archID);
    if (equip == nullptr)
        return;

    StatWriter writer(outRdl, emitLabels, emitValues);
    switch (equip->GetClassType())
    {
    case Archetype::A_CLASS_SHIELD_GENERATOR:
        BuildShieldGenerator(writer, static_cast<Archetype::CShieldGeneratorArchetype*>(equip));
        break;
    case Archetype::A_CLASS_THRUSTER:
        BuildThruster(writer, static_cast<Archetype::CThrusterArchetype*>(equip));
        break;
    case Archetype::A_CLASS_GUN:
        BuildGun(writer, static_cast<Archetype::CGunArchetype*>(equip));
        break;
    case Archetype::A_CLASS_MINE_DROPPER:
        BuildMineDropper(writer, static_cast<Archetype::CMineDropperArchetype*>(equip));
        break;
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        BuildCmDropper(writer, static_cast<Archetype::CCounterMeasureDropperArchetype*>(equip));
        break;
    case Archetype::A_CLASS_REPAIR_KIT:
        writer.Line(IDS_REPAIR_CAPACITY, WholeText(equip->HitPts));
        break;
    case Archetype::A_CLASS_SHIELD_BATTERY:
        writer.Line(IDS_ENERGY_CAPACITY, WholeText(equip->HitPts));
        break;
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
        BuildExplosionProjectile(writer, equip);
        break;
    case Archetype::A_CLASS_COUNTER_MEASURE:
        BuildCounterMeasureStats(writer, static_cast<Archetype::CCounterMeasureArchetype*>(equip));
        break;
    default:
        if (s_ExtraEquipmentStats && BuildExtraStats(writer, equip))
            break;
        AppendTextMaybeXMLRdl(L"\n", 1, outRdl, false);
        break;
    }
}
