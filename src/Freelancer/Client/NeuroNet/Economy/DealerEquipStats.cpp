// The dealer's item-stat and tip text builder: one branch per archetype kind, each appending its
// lines to the output list. Declared in DealerEquipStats.h, which names the branch table.
//
// Retail: freelancer.exe.

#include "DealerEquipStats.h"

#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/Controls/TextScratch.h"
#include "Core/Player.h"

#include "Common/Archetype.h"
#include "Common/Constants.h"
#include "Common/EquipmentArchetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/Explosion.h"
#include "Common/DecompExtended.h"
#include "Decomp/DecompStrings.h"
#include "Resources/StringIDs.h"

#include <cstdio>
#include <cstring>

// Helpers local to this file.
namespace
{
    // The line and unit-suffix scratch are the shared NeuroNet text buffers (TextScratch.h).
    // This builder writes at most 0xff chars into them.
    wchar_t* const DEALER_STAT_LINE = g_NNTextScratchB;
    wchar_t* const DEALER_STAT_UNIT = g_NNTextScratchA;

    // Thruster speed estimate: (max thrust + bias) * scale.
    const float THRUSTER_SPEED_BIAS = 48000.0f;
    const float THRUSTER_SPEED_SCALE = 0.0016666667f; // 1/600

    // BuildDealerEquipmentStatText writes its lines ([Inventory] equipment_stats).
    bool s_EquipmentStats = true;
    // It also writes lines for power plants, engines, scanners, tractor beams and armour
    // ([Inventory] extra_equipment_stats).
    bool s_ExtraEquipmentStats = false;

    const DecompExtended::Key EQUIPMENT_STAT_KEYS[] = {
        DecompExtended::Bool("Inventory", "equipment_stats", &s_EquipmentStats, true,
                           DecompExtended::SIDE_CLIENT,
                           "An item's info card in the inventory and dealer windows lists the "
                           "values of its archetype (damage, range, capacity, ...); false leaves "
                           "them out."),
        DecompExtended::Bool("Inventory", "extra_equipment_stats", &s_ExtraEquipmentStats, false,
                           DecompExtended::SIDE_CLIENT,
                           "Those info cards also list the values of power plants (capacity, "
                           "charge rates), engines (top speed with the player's ship, cruise "
                           "charge time), scanners (range, cargo scan range), tractor beams "
                           "(range, reach speed) and armour (hull bonus). An item whose name "
                           "holds a non-breaking space shows n/a for them. The text is English "
                           "in every language version of the game."),
    };

    DecompExtended::Registration s_EquipmentStatKeysRegistration(EQUIPMENT_STAT_KEYS);

    // A shield generator's card shows the capacity above its offline threshold ([Fixes]
    // shield_capacity_infocard); off, max_capacity.
    bool s_FixShieldCapacityInfocard = true;

    const DecompExtended::Key SHIELD_CARD_KEYS[] = {
        DecompExtended::Bool("Fixes", "shield_capacity_infocard", &s_FixShieldCapacityInfocard,
                             true, DecompExtended::SIDE_CLIENT,
                             "The original gives a shield generator's max_capacity as its "
                             "capacity in the inventory and dealer windows, while the shield "
                             "goes offline when it falls to its offline_threshold. On, the card "
                             "shows the capacity above that threshold, the part the shield can "
                             "lose before it goes offline."),
    };

    DecompExtended::Registration s_ShieldCardKeysRegistration(SHIELD_CARD_KEYS);

    int FtolTrunc(float value)
    {
        // MSVCRT _ftol: convert toward zero.
        return (int)value;
    }

    void ClearLine()
    {
        DEALER_STAT_LINE[0] = L'\0';
    }

    void FlushLine(RenderDisplayList& outRdl)
    {
        const size_t len = wcslen(DEALER_STAT_LINE);
        AppendTextMaybeXMLRdl(DEALER_STAT_LINE, (unsigned int)len, outRdl, false);
        ClearLine();
    }

    void EmitLabel(unsigned ids, bool emitLabels)
    {
        if (!emitLabels)
            return;
        GetIDsStringWWithRawFallback(ids, DEALER_STAT_LINE, 0xff);
    }

    void EmitNewlineOnly(wchar_t* dest)
    {
        wcscpy(dest, L"\n");
    }

    void EmitIntNewline(wchar_t* dest, int value)
    {
        _snwprintf(dest, 255, L"%d\n", value);
        dest[255] = L'\0';
    }

    void EmitFloat2Newline(wchar_t* dest, float value)
    {
        _snwprintf(dest, 255, L"%0.2f\n", (double)value);
        dest[255] = L'\0';
    }

    void EmitIntNoNewline(wchar_t* dest, int value)
    {
        _snwprintf(dest, 255, L"%d", value);
        dest[255] = L'\0';
    }

    void EmitPercentNewline(wchar_t* dest, int value)
    {
        _snwprintf(dest, 255, L"%d%%\n", value);
        dest[255] = L'\0';
    }

    void AppendUnitSuffix(wchar_t* dest, unsigned unitIDs)
    {
        GetIDsStringWWithRawFallback(unitIDs, DEALER_STAT_UNIT, 0xff);
        wcscat(dest, DEALER_STAT_UNIT);
        wcscat(dest, L"\n");
    }

    // HPAttachmentType band → class IDS; returns 0 if outside the five special bands.
    unsigned ClassIDsForHPType(HPAttachmentType hp)
    {
        const int value = (int)hp;
        if (value >= HP_TYPE_GUN_SPECIAL1 && value <= HP_TYPE_GUN_SPECIAL10)
            return 0x395;
        if (value >= HP_TYPE_TURRET_SPECIAL1 && value <= HP_TYPE_TURRET_SPECIAL10)
            return 0x396;
        if (value >= HP_TYPE_FIGHTER_SHIELD_SPECIAL1 && value <= HP_TYPE_FIGHTER_SHIELD_SPECIAL10)
            return 0x397;
        if (value >= HP_TYPE_ELITE_SHIELD_SPECIAL1 && value <= HP_TYPE_ELITE_SHIELD_SPECIAL10)
            return 0x398;
        if (value >= HP_TYPE_FREIGHTER_SHIELD_SPECIAL1 && value <= HP_TYPE_FREIGHTER_SHIELD_SPECIAL10)
            return 0x399;
        return 0;
    }

    // Tech level 1..10 inside a special band; 0 outside the bands.
    int TechLevelForHPType(HPAttachmentType hp)
    {
        const int value = (int)hp;
        int bandStart = 0;
        if (value >= HP_TYPE_GUN_SPECIAL1 && value <= HP_TYPE_GUN_SPECIAL10)
            bandStart = HP_TYPE_GUN_SPECIAL1;
        else if (value >= HP_TYPE_TURRET_SPECIAL1 && value <= HP_TYPE_TURRET_SPECIAL10)
            bandStart = HP_TYPE_TURRET_SPECIAL1;
        else if (value >= HP_TYPE_FIGHTER_SHIELD_SPECIAL1 && value <= HP_TYPE_FIGHTER_SHIELD_SPECIAL10)
            bandStart = HP_TYPE_FIGHTER_SHIELD_SPECIAL1;
        else if (value >= HP_TYPE_ELITE_SHIELD_SPECIAL1 && value <= HP_TYPE_ELITE_SHIELD_SPECIAL10)
            bandStart = HP_TYPE_ELITE_SHIELD_SPECIAL1;
        else if (value >= HP_TYPE_FREIGHTER_SHIELD_SPECIAL1 && value <= HP_TYPE_FREIGHTER_SHIELD_SPECIAL10)
            bandStart = HP_TYPE_FREIGHTER_SHIELD_SPECIAL1;
        else
            return 0;
        return (value - bandStart) + 1;
    }

    void EmitClassAndLevel(RenderDisplayList& outRdl, HPAttachmentType hp, bool emitLabels,
                           bool emitValues)
    {
        const unsigned classIDs = ClassIDsForHPType(hp);
        if (classIDs == 0)
            return;

        EmitLabel(classIDs, emitLabels);

        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitIntNewline(valueBuf, TechLevelForHPType(hp));

        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    void EmitIntStat(RenderDisplayList& outRdl, unsigned labelIDs, float value, bool emitLabels,
                     bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitIntNewline(valueBuf, FtolTrunc(value));
        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    void EmitIntStatWithUnit(RenderDisplayList& outRdl, unsigned labelIDs, float value,
                             unsigned unitIDs, bool emitLabels, bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
        {
            EmitNewlineOnly(valueBuf);
        }
        else
        {
            EmitIntNoNewline(valueBuf, FtolTrunc(value));
            AppendUnitSuffix(valueBuf, unitIDs);
        }
        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    void EmitFloatStat(RenderDisplayList& outRdl, unsigned labelIDs, float value, bool emitLabels,
                       bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitFloat2Newline(valueBuf, value);
        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    void EmitPercentStat(RenderDisplayList& outRdl, unsigned labelIDs, int value, bool emitLabels,
                         bool emitValues)
    {
        EmitLabel(labelIDs, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
            EmitNewlineOnly(valueBuf);
        else
            EmitPercentNewline(valueBuf, value);
        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    void LoadExplosionDamage(const IDString& explosionName, float& outHull, float& outEnergy)
    {
        outHull = 0.0f;
        outEnergy = 0.0f;
        if (explosionName.IsEmpty())
            return;
        Archetype::Explosion* explosion = Archetype::GetExplosion(explosionName);
        if (explosion == nullptr)
            return;
        outHull = explosion->HullDamage;
        outEnergy = explosion->EnergyDamage;
    }

    float EnergyFromHullAndEnergy(float hull, float energy)
    {
        return hull * ShieldEquipConsts::g_HullDamageFactor + energy;
    }

    void BuildShieldGenerator(RenderDisplayList& outRdl, Archetype::CShieldGeneratorArchetype* gen,
                              bool emitLabels, bool emitValues)
    {
        const HPAttachmentType hp = gen->GetHPType();
        EmitClassAndLevel(outRdl, hp, emitLabels, emitValues);

        // With [Fixes] shield_capacity_infocard the capacity the shield can lose before it goes
        // offline: max_capacity less its offline_threshold part cut to whole points.
        float capacity = gen->MaxCapacity;
        if (s_FixShieldCapacityInfocard)
        {
            capacity = gen->MaxCapacity - (float)(long)(gen->OfflineThreshold * gen->MaxCapacity);
            if (capacity < 0.0f)
                capacity = 0.0f;
        }
        EmitIntStat(outRdl, IDS_SHIELD_CAPACITY, capacity, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_REGENERATION_RATE, gen->RegenerationRate, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_REGEN_POWER_DRAIN, gen->RebuildPowerDraw, emitLabels, emitValues);
    }

    void BuildThruster(RenderDisplayList& outRdl, Archetype::CThrusterArchetype* thruster, bool emitLabels,
                       bool emitValues)
    {
        EmitIntStat(outRdl, IDS_THRUSTER_DRAIN, thruster->PowerUsage, emitLabels, emitValues);

        EmitLabel(IDS_THRUSTER_TOP_SPEED, emitLabels);
        wchar_t valueBuf[256];
        if (!emitValues)
        {
            EmitNewlineOnly(valueBuf);
        }
        else
        {
            const float speed =
                (thruster->MaxThrust + THRUSTER_SPEED_BIAS) * THRUSTER_SPEED_SCALE;
            EmitFloat2Newline(valueBuf, speed);
        }
        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    HPAttachmentType MaxGunHPType(Archetype::CGunArchetype* gun)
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

    void BuildGun(RenderDisplayList& outRdl, Archetype::CGunArchetype* gun, bool emitLabels,
                  bool emitValues)
    {
        EmitClassAndLevel(outRdl, MaxGunHPType(gun), emitLabels, emitValues);

        if (gun->ProjectileArchetype.IsEmpty())
            return;
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(gun->ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_MUNITION)
            return;

        Archetype::CMunitionArchetype* mun = static_cast<Archetype::CMunitionArchetype*>(projEquip);

        float explHull = 0.0f;
        float explEnergy = 0.0f;
        LoadExplosionDamage(mun->ExplosionArch, explHull, explEnergy);

        // The munition's hull damage is added to the explosion's before the energy total uses it.
        const float hullTotal = explHull + mun->HullDamage;
        const float energyTotal =
            EnergyFromHullAndEnergy(hullTotal, explEnergy + mun->EnergyDamage);

        EmitIntStat(outRdl, IDS_HULL_DAMAGE_PER_SHOT, hullTotal, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_SHIELD_DAMAGE_PER_SHOT, energyTotal, emitLabels, emitValues);

        // For a motor with positive lifetime the original shows seeker range and adds
        // that range to the displayed projectile speed.
        const float muzzleVelocity = gun->MuzzleVelocity;
        const float simpleRange = mun->Lifetime * muzzleVelocity;

        float firstRange = simpleRange;
        float secondRange = muzzleVelocity;

        if (emitValues && !mun->Motor.IsEmpty())
        {
            Archetype::MotorData const* motor = Archetype::GetMotor(mun->Motor.ID);
            if (motor != nullptr && motor->Lifetime > 0.0f)
            {
                const float guided = mun->SeekerRange
                                     + (motor->Lifetime - motor->Delay) * motor->Accel
                                     + muzzleVelocity;
                firstRange = mun->SeekerRange;
                secondRange = guided;
            }
        }

        EmitIntStatWithUnit(outRdl, IDS_STAT_RANGE, firstRange, IDS_UNIT_METERS, emitLabels, emitValues);
        EmitIntStatWithUnit(outRdl, IDS_PROJECTILE_SPEED, secondRange, IDS_UNIT_METERS_PER_SECOND, emitLabels, emitValues);

        float refire = 0.0f;
        if (gun->RefireDelay > 0.0f)
            refire = 1.0f / gun->RefireDelay;
        EmitFloatStat(outRdl, IDS_REFIRE_RATE, refire, emitLabels, emitValues);

        if (mun->Seeker == 0)
        {
            EmitIntStat(outRdl, IDS_ENERGY_USAGE, gun->PowerUsage, emitLabels, emitValues);
        }
        else
        {
            EmitFloatStat(outRdl, IDS_TURN_RATE, mun->MaxAngularVelocity, emitLabels, emitValues);
        }
    }

    void BuildMineDropper(RenderDisplayList& outRdl, Archetype::CMineDropperArchetype* dropper,
                          bool emitLabels, bool emitValues)
    {
        if (dropper->ProjectileArchetype.IsEmpty())
            return;
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(dropper->ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_MINE)
            return;

        Archetype::CMineArchetype* mine = static_cast<Archetype::CMineArchetype*>(projEquip);

        float explHull = 0.0f;
        float explEnergy = 0.0f;
        LoadExplosionDamage(mine->ExplosionArch, explHull, explEnergy);

        EmitIntStat(outRdl, IDS_HULL_DAMAGE_PER_SHOT, explHull, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_SHIELD_DAMAGE_PER_SHOT, EnergyFromHullAndEnergy(explHull, explEnergy), emitLabels,
                    emitValues);
        EmitIntStatWithUnit(outRdl, IDS_TOP_SPEED, mine->TopSpeed, IDS_UNIT_METERS_PER_SECOND, emitLabels, emitValues);
    }

    void BuildCounterMeasureStats(RenderDisplayList& outRdl, Archetype::CCounterMeasureArchetype* cm,
                                  bool emitLabels, bool emitValues)
    {
        EmitIntStatWithUnit(outRdl, IDS_DECOY_RANGE, cm->Range, IDS_UNIT_METERS, emitLabels, emitValues);
        EmitPercentStat(outRdl, IDS_DECOY_EFFECTIVENESS, cm->DiversionPctg, emitLabels, emitValues);
    }

    void BuildCmDropper(RenderDisplayList& outRdl, Archetype::CCounterMeasureDropperArchetype* dropper,
                        bool emitLabels, bool emitValues)
    {
        Archetype::CEquipmentArchetype* projEquip = Archetype::GetEquipmentByName(dropper->ProjectileArchetype);
        if (projEquip == nullptr)
            return;
        if (projEquip->GetClassType() != Archetype::A_CLASS_COUNTER_MEASURE)
            return;
        BuildCounterMeasureStats(outRdl, static_cast<Archetype::CCounterMeasureArchetype*>(projEquip),
                                 emitLabels, emitValues);
    }

    void BuildHitPtsConsumable(RenderDisplayList& outRdl, Archetype::CEquipmentArchetype* equip,
                               unsigned labelIDs, bool emitLabels, bool emitValues)
    {
        EmitIntStat(outRdl, labelIDs, equip->HitPts, emitLabels, emitValues);
    }

    // A projectile card lists only the explosion damage, even for a direct hit.
    void BuildExplosionProjectile(RenderDisplayList& outRdl, Archetype::CEquipmentArchetype* equip,
                                  bool emitLabels, bool emitValues)
    {
        if (equip->ExplosionArch.IsEmpty())
            return;
        Archetype::Explosion* explosion = Archetype::GetExplosion(equip->ExplosionArch);
        if (explosion == nullptr)
            return;

        EmitIntStat(outRdl, IDS_HULL_DAMAGE_PER_SHOT, explosion->HullDamage, emitLabels, emitValues);
        EmitIntStat(outRdl, IDS_SHIELD_DAMAGE_PER_SHOT,
                    EnergyFromHullAndEnergy(explosion->HullDamage, explosion->EnergyDamage),
                    emitLabels, emitValues);
        EmitIntStatWithUnit(outRdl, IDS_EXPLOSION_RANGE, explosion->Radius, IDS_UNIT_METERS, emitLabels, emitValues);
    }

    void BuildDefaultNewline(RenderDisplayList& outRdl)
    {
        wcscpy(DEALER_STAT_LINE, L"\n");
        FlushLine(outRdl);
    }

    // One line of the extra stats: the label (a string id, or labelText when that is set) and
    // the value with its unit, or n/a when hidden.
    struct ExtraStatLine
    {
        unsigned LabelIDs;
        wchar_t const* LabelText;
        float Value;
        int Decimals;               // 0 or 2
        unsigned UnitIDs;           // 0: UnitText
        wchar_t const* UnitText;    // may be null
    };

    void EmitExtraStat(RenderDisplayList& outRdl, ExtraStatLine const& line, bool hidden,
                       bool emitLabels, bool emitValues)
    {
        if (line.LabelText == nullptr)
        {
            EmitLabel(line.LabelIDs, emitLabels);
        }
        else if (emitLabels)
        {
            wcsncpy(DEALER_STAT_LINE, line.LabelText, 0xfe);
            DEALER_STAT_LINE[0xfe] = L'\0';
        }

        wchar_t valueBuf[256];
        if (!emitValues)
        {
            EmitNewlineOnly(valueBuf);
        }
        else if (hidden)
        {
            _snwprintf(valueBuf, 255, L"%ls\n",
                       DecompStrings::Get(DecompStrings::STAT_NOT_AVAILABLE));
            valueBuf[255] = L'\0';
        }
        else
        {
            wchar_t unit[0x40];
            unit[0] = L'\0';
            if (line.UnitIDs != 0)
                GetIDsStringWWithRawFallback(line.UnitIDs, unit, 0x40);
            else if (line.UnitText != nullptr)
                wcsncpy(unit, line.UnitText, 0x3f);
            unit[0x3f] = L'\0';
            if (line.Decimals == 0)
                _snwprintf(valueBuf, 255, L"%d%ls\n", FtolTrunc(line.Value), unit);
            else
                _snwprintf(valueBuf, 255, L"%0.2f%ls\n", (double)line.Value, unit);
            valueBuf[255] = L'\0';
        }
        wcscat(DEALER_STAT_LINE, valueBuf);
        FlushLine(outRdl);
    }

    // Whether an item's name holds a non-breaking space, which hides its extra stats.
    bool HidesExtraStats(Archetype::CEquipmentArchetype const* equip)
    {
        wchar_t name[0x100];
        if (GetIDsStringW((unsigned)equip->IDsName, name, 0x100) == 0)
            return false;
        return wcschr(name, L'\u00a0') != nullptr;
    }

    // The engine's top speed: max_force over the drag of the engine and of the player's ship.
    float EngineTopSpeed(Archetype::CEngineArchetype const* engine)
    {
        float drag = engine->LinearDrag;
        Archetype::CShipArchetype const* const ship = Archetype::GetShip(GetPlayerShipArchetypeID());
        if (ship != nullptr)
            drag += ship->LinearDrag;
        if (drag <= 0.0f)
            return 0.0f;
        return engine->ThrustMultiplier / drag;
    }

    // The extra stats of the five classes; false for any other class.
    bool BuildExtraStats(RenderDisplayList& outRdl, Archetype::CEquipmentArchetype* equip,
                         bool emitLabels, bool emitValues)
    {
        using namespace DecompStrings;
        bool const hidden = emitValues && HidesExtraStats(equip);
        switch (equip->GetClassType())
        {
        case Archetype::A_CLASS_POWER:
        {
            Archetype::CPowerArchetype const* const power =
                static_cast<Archetype::CPowerArchetype*>(equip);
            EmitExtraStat(outRdl, {IDS_ENERGY_CAPACITY, nullptr, power->Capacity, 0, 0, nullptr},
                          hidden, emitLabels, emitValues);
            EmitExtraStat(outRdl, {0, Get(STAT_CHARGE_RATE), power->ChargeRate, 0, 0,
                                   Get(STAT_UNIT_PER_SECOND)},
                          hidden, emitLabels, emitValues);
            EmitExtraStat(outRdl, {0, Get(STAT_THRUST_CAPACITY), power->ThrustCapacity, 0, 0,
                                   nullptr},
                          hidden, emitLabels, emitValues);
            EmitExtraStat(outRdl, {0, Get(STAT_THRUST_CHARGE_RATE), power->ThrustChargeRate, 0, 0,
                                   Get(STAT_UNIT_PER_SECOND)},
                          hidden, emitLabels, emitValues);
            return true;
        }
        case Archetype::A_CLASS_ENGINE:
        {
            Archetype::CEngineArchetype const* const engine =
                static_cast<Archetype::CEngineArchetype*>(equip);
            EmitExtraStat(outRdl, {IDS_TOP_SPEED, nullptr, EngineTopSpeed(engine), 0,
                                   IDS_UNIT_METERS_PER_SECOND, nullptr},
                          hidden, emitLabels, emitValues);
            EmitExtraStat(outRdl, {0, Get(STAT_CRUISE_CHARGE_TIME), engine->CruiseChargeTime, 2, 0,
                                   Get(STAT_UNIT_SECONDS)},
                          hidden, emitLabels, emitValues);
            return true;
        }
        case Archetype::A_CLASS_SCANNER:
        {
            Archetype::CScannerArchetype const* const scanner =
                static_cast<Archetype::CScannerArchetype*>(equip);
            EmitExtraStat(outRdl, {IDS_STAT_RANGE, nullptr, scanner->RadarRange, 0,
                                   IDS_UNIT_METERS, nullptr},
                          hidden, emitLabels, emitValues);
            EmitExtraStat(outRdl, {0, Get(STAT_CARGO_SCAN_RANGE), scanner->CargoScanRange, 0,
                                   IDS_UNIT_METERS, nullptr},
                          hidden, emitLabels, emitValues);
            return true;
        }
        case Archetype::A_CLASS_TRACTOR:
        {
            Archetype::CTractorArchetype const* const tractor =
                static_cast<Archetype::CTractorArchetype*>(equip);
            EmitExtraStat(outRdl, {IDS_STAT_RANGE, nullptr, tractor->MaxLength, 0,
                                   IDS_UNIT_METERS, nullptr},
                          hidden, emitLabels, emitValues);
            EmitExtraStat(outRdl, {0, Get(STAT_REACH_SPEED), tractor->ReachSpeed, 0,
                                   IDS_UNIT_METERS_PER_SECOND, nullptr},
                          hidden, emitLabels, emitValues);
            return true;
        }
        case Archetype::A_CLASS_ARMOR:
        {
            Archetype::CArmorArchetype const* const armor =
                static_cast<Archetype::CArmorArchetype*>(equip);
            // hit_pts_scale 1.5 is a bonus of 50 %.
            EmitExtraStat(outRdl, {0, Get(STAT_HULL_BONUS), (armor->HitPtsScale - 1.0f) * 100.0f,
                                   0, 0, L"%"},
                          hidden, emitLabels, emitValues);
            return true;
        }
        default:
            return false;
        }
    }
} // namespace

// Preserve line breaks when the dealer requests labels and values in separate passes.
// Retail: 0x00484090
void BuildDealerEquipmentStatText(RenderDisplayList& outRdl, unsigned archID, bool emitLabels,
                                  bool emitValues)
{
    if (!s_EquipmentStats)
        return;
    Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(archID);
    if (equip == nullptr)
        return;

    ClearLine();

    const Archetype::AClassType classType = equip->GetClassType();
    switch (classType)
    {
    case Archetype::A_CLASS_SHIELD_GENERATOR:
        BuildShieldGenerator(outRdl, static_cast<Archetype::CShieldGeneratorArchetype*>(equip), emitLabels,
                             emitValues);
        break;
    case Archetype::A_CLASS_THRUSTER:
        BuildThruster(outRdl, static_cast<Archetype::CThrusterArchetype*>(equip), emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_GUN:
        BuildGun(outRdl, static_cast<Archetype::CGunArchetype*>(equip), emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_MINE_DROPPER:
        BuildMineDropper(outRdl, static_cast<Archetype::CMineDropperArchetype*>(equip), emitLabels,
                         emitValues);
        break;
    case Archetype::A_CLASS_COUNTER_MEASURE_DROPPER:
        BuildCmDropper(outRdl, static_cast<Archetype::CCounterMeasureDropperArchetype*>(equip), emitLabels,
                       emitValues);
        break;
    case Archetype::A_CLASS_REPAIR_KIT:
        BuildHitPtsConsumable(outRdl, equip, IDS_REPAIR_CAPACITY, emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_SHIELD_BATTERY:
        BuildHitPtsConsumable(outRdl, equip, IDS_ENERGY_CAPACITY, emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
        BuildExplosionProjectile(outRdl, equip, emitLabels, emitValues);
        break;
    case Archetype::A_CLASS_COUNTER_MEASURE:
        BuildCounterMeasureStats(outRdl, static_cast<Archetype::CCounterMeasureArchetype*>(equip),
                                 emitLabels, emitValues);
        break;
    default:
        // extra_equipment_stats: the lines of the five extra classes.
        if (s_ExtraEquipmentStats && BuildExtraStats(outRdl, equip, emitLabels, emitValues))
            break;
        BuildDefaultNewline(outRdl);
        break;
    }
}
