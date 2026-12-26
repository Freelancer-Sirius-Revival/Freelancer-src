// The launcher and projectile archetypes.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "Common/Explosion.h"
#include "ArchetypeInternal.h"

#include "Common/Object.h"
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "Math/X87Trig.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <set>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    // Helpers local to this file.
    namespace
    {
        unsigned LookupHPType(const char* name)
        {
            unsigned value = HP_TYPE_GUN;
            if (TryLookupHPType(name, &value))
                return value;
            return HP_TYPE_GUN;
        }

        // The guns whose missing projectile has been logged.
        std::set<unsigned> s_ReportedGunsWithoutProjectile;
    } // namespace

    // Constants local to this file.
    namespace
    {
        // The range of a valid gun_azimuth or gun_elevation.
        constexpr double MIN_GUN_SPAN_DEGREES = 1.0;
        constexpr double MAX_GUN_SPAN_DEGREES = 360.0;
    } // namespace

    // Retail: 0x062f6f90
    CEquipmentArchetype* CProjectileArchetype::GetLootAppearance()
    {
        if (LootAppearance != nullptr)
            return LootAppearance;
        return this;
    }

    CLauncherArchetype::CLauncherArchetype(ICliObj* companion)
        : CAttachedEquipmentArchetype(companion)
        , DamagePerFire(0.0f)
        , PowerUsage(0.0f)
        , RefireDelay(0.0f)
        , MuzzleVelocity(0.0f)
    {
        ProjectileArchetype.Clear();
        UseAnimation.Clear();
    }

    bool CLauncherArchetype::Read(INIReader& reader)
    {
        if (CAttachedEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("damage_per_fire"))
        {
            DamagePerFire = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("power_usage"))
        {
            PowerUsage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("refire_delay"))
        {
            RefireDelay = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("muzzle_velocity"))
        {
            MuzzleVelocity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("projectile_archetype"))
        {
            ProjectileArchetype.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("use_animation"))
        {
            UseAnimation.Value = StringAlloc(reader.GetValueString(), false);
            return true;
        }

        return false;
    }

    // DamagePerFire and UseAnimation stay.
    void CLauncherArchetype::Redefine(const CRootArchetype& other)
    {
        CAttachedEquipmentArchetype::Redefine(other);
        const CLauncherArchetype* donor = static_cast<const CLauncherArchetype*>(&other);
        PowerUsage = donor->PowerUsage;
        MuzzleVelocity = donor->MuzzleVelocity;
        ProjectileArchetype.ID = donor->ProjectileArchetype.ID;
        RefireDelay = donor->RefireDelay;
    }

    AClassType CLauncherArchetype::GetClassType() const
    {
        return A_CLASS_LAUNCHER;
    }

    CGunArchetype::CGunArchetype(ICliObj* companion)
        : CLauncherArchetype(companion)
        , DispersionAngle(0.0f)
        , TurnRate(0.2617994f)  // 15 degrees
        , MuzzleCone(MUZZLE_CONE_DEFAULT)
        , AzimuthMin(0.0f)
        , AzimuthMax(0.0f)
        , ElevationMin(0.0f)
        , ElevationMax(0.0f)
        , AzimuthValid(false)
        , ElevationValid(false)
        , AutoTurret(false)
        , RangeCached(false)
        , CachedMunitionRange(0.0f)
    {
    }

    // The azimuth and elevation limits stay in degrees. Dispersion, turn rate and muzzle cone become
    // radians and are rounded to float once, at the end.
    // Retail: 0x062f63d0
    bool CGunArchetype::Read(INIReader& reader)
    {
        if (CLauncherArchetype::Read(reader))
            return true;

        if (reader.IsValue("dispersion_angle"))
        {
            DispersionAngle = (float)(reader.ValueNum(0) * (double)DEGREES_TO_RADIANS_FLOAT);
            return true;
        }

        if (reader.IsValue("auto_turret"))
        {
            AutoTurret = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("turn_rate"))
        {
            TurnRate = (float)(reader.ValueNum(0) * (double)DEGREES_TO_RADIANS_FLOAT);
            return true;
        }

        if (reader.IsValue("muzzle_cone"))
        {
            MuzzleCone = (float)(reader.ValueNum(0) * (double)DEGREES_TO_RADIANS_FLOAT);
            return true;
        }

        if (reader.IsValue("gun_azimuth"))
        {
            AzimuthMin = reader.GetValueFloat(0);
            const double maxRaw = reader.ValueNum(1);
            AzimuthMax = (float)maxRaw;
            double delta = maxRaw - AzimuthMin;
            if (delta >= 0.0 && delta <= MAX_GUN_SPAN_DEGREES && delta >= MIN_GUN_SPAN_DEGREES)
                AzimuthValid = true;
            return true;
        }

        if (reader.IsValue("gun_elevation"))
        {
            ElevationMin = reader.GetValueFloat(0);
            const double maxRaw = reader.ValueNum(1);
            ElevationMax = (float)maxRaw;
            double delta = maxRaw - ElevationMin;
            if (delta >= 0.0 && delta <= MAX_GUN_SPAN_DEGREES && delta >= MIN_GUN_SPAN_DEGREES)
                ElevationValid = true;
            return true;
        }

        if (!reader.IsValue("hp_gun_type"))
            return false;

        unsigned index = 0;
        while (!reader.IsValueEmpty(index))
        {
            unsigned hpType = 0;
            if (TryLookupHPType(reader.GetValueString(index), &hpType))
                HPGunTypes.push_back(hpType);
            index += 1;
        }
        return true;
    }

    // CachedMunitionRange stays.
    void CGunArchetype::Redefine(const CRootArchetype& other)
    {
        CLauncherArchetype::Redefine(other);
        const CGunArchetype* donor = static_cast<const CGunArchetype*>(&other);
        DispersionAngle = donor->DispersionAngle;
        TurnRate = donor->TurnRate;
        MuzzleCone = donor->MuzzleCone;
    }

    // The type comes from the munition. A turret always has HP_TYPE_TURRET.
    // Retail: 0x062f67f0
    HPAttachmentType CGunArchetype::GetHPType() const
    {
        if (AutoTurret)
            return HP_TYPE_TURRET;
        if (ProjectileArchetype.IsEmpty())
            return HP_TYPE_NONE;
        CEquipmentArchetype* found = g_EquipmentDB.Find(ProjectileArchetype.ID);
        if (found == nullptr)
        {
            if (s_ReportedGunsWithoutProjectile.insert(Nickname.ID).second)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: [Gun] 0x%08x names projectile_archetype 0x%08x, which "
                      "does not exist; the gun fits no hardpoint\n",
                      __FILE__, __LINE__, Nickname.ID, ProjectileArchetype.ID);
            }
            return HP_TYPE_NONE;
        }
        return (HPAttachmentType)(static_cast<CMunitionArchetype*>(found))->HPType;
    }

    // Constants local to this file.
    namespace
    {
        // Without the HP_TYPE_NONE at the end of the table.
        const int DEFAULT_GUN_HP_COUNT = 23;
    } // namespace

    HPAttachmentType CGunArchetype::GetHPTypeByIndex(int index) const
    {
        // For a gun without hp_gun_type.
        static const HPAttachmentType EMPTY_GUN_HP_TYPES[DEFAULT_GUN_HP_COUNT + 1] = {
            HP_TYPE_GUN,            HP_TYPE_GUN_SPECIAL1,    HP_TYPE_GUN_SPECIAL2,    HP_TYPE_GUN_SPECIAL3,
            HP_TYPE_GUN_SPECIAL4,    HP_TYPE_GUN_SPECIAL5,    HP_TYPE_GUN_SPECIAL6,    HP_TYPE_GUN_SPECIAL7,
            HP_TYPE_GUN_SPECIAL8,    HP_TYPE_GUN_SPECIAL9,    HP_TYPE_GUN_SPECIAL10,   HP_TYPE_TURRET_SPECIAL1,
            HP_TYPE_TURRET_SPECIAL2, HP_TYPE_TURRET_SPECIAL3, HP_TYPE_TURRET_SPECIAL4, HP_TYPE_TURRET_SPECIAL5,
            HP_TYPE_TURRET_SPECIAL6, HP_TYPE_TURRET_SPECIAL7, HP_TYPE_TURRET_SPECIAL8, HP_TYPE_TURRET_SPECIAL9,
            HP_TYPE_TURRET_SPECIAL10, HP_TYPE_TORPEDO_SPECIAL1, HP_TYPE_TORPEDO_SPECIAL2,
            HP_TYPE_NONE};

        if (HPGunTypes.empty())
        {
            if (index >= 0 && index < (int)_countof(EMPTY_GUN_HP_TYPES))
                return EMPTY_GUN_HP_TYPES[index];
            return HP_TYPE_NONE;
        }
        if (index >= 0 && (unsigned)index < HPGunTypes.size())
            return (HPAttachmentType)HPGunTypes[index];
        return HP_TYPE_NONE;
    }

    AClassType CGunArchetype::GetClassType() const
    {
        return A_CLASS_GUN;
    }

    CMineDropperArchetype::CMineDropperArchetype(ICliObj* companion)
        : CLauncherArchetype(companion)
    {
    }

    AClassType CMineDropperArchetype::GetClassType() const
    {
        return A_CLASS_MINE_DROPPER;
    }

    // Retail: 0x0626d450
    HPAttachmentType CMineDropperArchetype::GetHPType() const
    {
        return HP_TYPE_MINE_DROPPER;
    }

    CCounterMeasureDropperArchetype::CCounterMeasureDropperArchetype(ICliObj* companion)
        : CLauncherArchetype(companion)
        , AIRangeSq(0.0f)
    {
    }

    // Retail: 0x062f6cd0
    bool CCounterMeasureDropperArchetype::Read(INIReader& reader)
    {
        if (CLauncherArchetype::Read(reader))
            return true;

        if (!reader.IsValue("ai_range"))
            return false;

        // Rounded to float after the square.
        double range = reader.ValueNum(0);
        AIRangeSq = (float)(range * range);
        return true;
    }

    // Retail: 0x062f6d20
    void CCounterMeasureDropperArchetype::Redefine(const CRootArchetype& other)
    {
        CLauncherArchetype::Redefine(other);
        const CCounterMeasureDropperArchetype* donor = static_cast<const CCounterMeasureDropperArchetype*>(&other);
        AIRangeSq = donor->AIRangeSq;
    }

    AClassType CCounterMeasureDropperArchetype::GetClassType() const
    {
        return A_CLASS_COUNTER_MEASURE_DROPPER;
    }

    // Retail: 0x0626db50
    HPAttachmentType CCounterMeasureDropperArchetype::GetHPType() const
    {
        return HP_TYPE_COUNTERMEASURE_DROPPER;
    }

    CProjectileArchetype::CProjectileArchetype(ICliObj* companion)
        : CEquipmentArchetype(companion)
        , Lifetime(0.0f)
        , OwnerSafeTime(-1.0f)
        , RequiresAmmo(false)
        , ForceGunOri(false)
        , AmmoLimit(AMMO_LIMIT_DEFAULT)
        , LootAppearance(nullptr)
    {
    }

    bool CProjectileArchetype::Read(INIReader& reader)
    {
        if (CEquipmentArchetype::Read(reader))
            return true;

        if (reader.IsValue("lifetime"))
        {
            Lifetime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("owner_safe_time"))
        {
            OwnerSafeTime = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("requires_ammo"))
        {
            RequiresAmmo = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("force_gun_ori"))
        {
            ForceGunOri = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("ammo_limit"))
        {
            AmmoLimit = reader.GetValueInt(0);
            return true;
        }

        return ReadLootAppearance(reader, LootAppearance);
    }

    // LootAppearance stays.
    void CProjectileArchetype::Redefine(const CRootArchetype& other)
    {
        CEquipmentArchetype::Redefine(other);
        const CProjectileArchetype* donor = static_cast<const CProjectileArchetype*>(&other);
        Lifetime = donor->Lifetime;
        OwnerSafeTime = donor->OwnerSafeTime;
        RequiresAmmo = donor->RequiresAmmo;
        ForceGunOri = donor->ForceGunOri;
        AmmoLimit = donor->AmmoLimit;
    }

    AClassType CProjectileArchetype::GetClassType() const
    {
        return A_CLASS_PROJECTILE;
    }

    CMunitionArchetype::CMunitionArchetype(ICliObj* companion)
        : CProjectileArchetype(companion)
        , HullDamage(0.0f)
        , EnergyDamage(0.0f)
        , Seeker(SEEKER_NONE)
        , TimeToLock(0.0f)
        , SeekerRange(0.0f)
        , SeekerFovCos(1.0f)
        , MaxAngularVelocity(100.0f)
        , DetonationDistSq(0.0f)
        , HPType(HP_TYPE_GUN)
        , CruiseDisruptor(false)
    {
        WeaponType.Clear();
        Motor.Clear();
        ObjectType = OBJ_BULLET;
    }

    // A seeker makes the munition OBJ_GUIDED. The cosine and the square are rounded to float once,
    // at the end.
    bool CMunitionArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("damage") || reader.IsValue("hull_damage"))
        {
            HullDamage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("energy_damage"))
        {
            EnergyDamage = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("weapon_type"))
        {
            WeaponType.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("motor"))
        {
            Motor.ID = CreateID(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("seeker"))
        {
            const char* kind = reader.GetValueString();
            if (CallDacomStricmp("dumb", kind) == 0)
                Seeker = SEEKER_DUMB;
            else if (CallDacomStricmp("lock", kind) == 0)
                Seeker = SEEKER_LOCK;
            else
                Seeker = SEEKER_NONE;

            if (Seeker != SEEKER_NONE)
                ObjectType = OBJ_GUIDED;
            else
                ObjectType = OBJ_BULLET;
            return true;
        }

        if (reader.IsValue("time_to_lock"))
        {
            TimeToLock = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seeker_range"))
        {
            SeekerRange = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seeker_fov_deg"))
        {
            double deg = reader.ValueNum(0);
            SeekerFovCos = X87CosF(deg * (double)DEGREES_TO_RADIANS_FLOAT);
            return true;
        }

        if (reader.IsValue("max_angular_velocity"))
        {
            MaxAngularVelocity = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("detonation_dist"))
        {
            double dist = reader.ValueNum(0);
            DetonationDistSq = (float)(dist * dist);
            return true;
        }

        if (reader.IsValue("hp_type"))
        {
            HPType = LookupHPType(reader.GetValueString());
            return true;
        }

        if (reader.IsValue("cruise_disruptor"))
        {
            CruiseDisruptor = reader.GetValueBool(0);
            return true;
        }

        return false;
    }

    long CMunitionArchetype::s_BeamArchIndex = INVALID_ARCHETYPE_INDEX;

    void CMunitionArchetype::LoadBeamArchIdx()
    {
        if (s_BeamArchIndex != INVALID_ARCHETYPE_INDEX)
            return;

        NameKey name = MakeNameKey("BEAM_ARCH");
        s_BeamArchIndex = (long)DALib::g_Engine->CreateCompoundArchetype(&name);
    }

    void CMunitionArchetype::FreeBeamArchIdx()
    {
        if (s_BeamArchIndex == INVALID_ARCHETYPE_INDEX)
            return;
        DALib::g_Engine->ReleaseHandle(s_BeamArchIndex);
        s_BeamArchIndex = INVALID_ARCHETYPE_INDEX;
    }

    // Retail: 0x062f7450
    bool CMunitionArchetype::Load()
    {
        if (DAArchetype.Value[0] == '\0')
        {
            EngineIndex = s_BeamArchIndex;
            DALib::g_Engine->AddRefHandle(EngineIndex);
            LoadCount += 1;
            return true;
        }
        return CRootArchetype::Load();
    }

    // Retail: 0x062f7580
    void CMunitionArchetype::FreeResources()
    {
        if (DAArchetype.Value[0] == '\0')
        {
            if (EngineIndex != INVALID_ARCHETYPE_INDEX)
            {
                DALib::g_Engine->ReleaseHandle(EngineIndex);
                EngineIndex = INVALID_ARCHETYPE_INDEX;
            }
            CliObjFreeResources(Companion);
            return;
        }
        CRootArchetype::FreeResources();
    }

    // Seeker and DetonationDistSq stay.
    void CMunitionArchetype::Redefine(const CRootArchetype& other)
    {
        CProjectileArchetype::Redefine(other);
        const CMunitionArchetype* donor = static_cast<const CMunitionArchetype*>(&other);
        HullDamage = donor->HullDamage;
        EnergyDamage = donor->EnergyDamage;
        WeaponType.ID = donor->WeaponType.ID;
        Motor.ID = donor->Motor.ID;
        TimeToLock = donor->TimeToLock;
        SeekerRange = donor->SeekerRange;
        SeekerFovCos = donor->SeekerFovCos;
        MaxAngularVelocity = donor->MaxAngularVelocity;
    }

    AClassType CMunitionArchetype::GetClassType() const
    {
        return A_CLASS_MUNITION;
    }

    // The type for the gun is the field HPType.
    // Retail: 0x0626c9a0
    HPAttachmentType CMunitionArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    CMineArchetype::CMineArchetype(ICliObj* companion)
        : CProjectileArchetype(companion)
        , LinearDrag(0.0f)
        , DetonationDist(0.0f)
        , SeekDist(0.0f)
        , Acceleration(-1.0f)
        , TopSpeed(40.0f)
    {
        RequiresAmmo = true;
        ObjectType = OBJ_MINE;
    }

    bool CMineArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("detonation_dist"))
        {
            DetonationDist = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("seek_dist"))
        {
            SeekDist = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("acceleration"))
        {
            Acceleration = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("top_speed"))
        {
            TopSpeed = reader.GetValueFloat(0);
            return true;
        }

        return false;
    }

    void CMineArchetype::Redefine(const CRootArchetype& other)
    {
        CProjectileArchetype::Redefine(other);
        const CMineArchetype* donor = static_cast<const CMineArchetype*>(&other);
        LinearDrag = donor->LinearDrag;
        DetonationDist = donor->DetonationDist;
        SeekDist = donor->SeekDist;
        TopSpeed = donor->TopSpeed;
        Acceleration = donor->Acceleration;
    }

    AClassType CMineArchetype::GetClassType() const
    {
        return A_CLASS_MINE;
    }

    // Retail: 0x0626c9a0
    HPAttachmentType CMineArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    CCounterMeasureArchetype::CCounterMeasureArchetype(ICliObj* companion)
        : CProjectileArchetype(companion)
        , LinearDrag(0.0f)
        , Range(0.0f)
        , DiversionPctg(0)
    {
        RequiresAmmo = true;
    }

    bool CCounterMeasureArchetype::Read(INIReader& reader)
    {
        if (CProjectileArchetype::Read(reader))
            return true;

        if (reader.IsValue("linear_drag"))
        {
            LinearDrag = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("range"))
        {
            Range = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("diversion_pctg"))
        {
            DiversionPctg = (int)reader.ValueNum(0);
            return true;
        }

        return false;
    }

    void CCounterMeasureArchetype::Redefine(const CRootArchetype& other)
    {
        CProjectileArchetype::Redefine(other);
        const CCounterMeasureArchetype* donor = static_cast<const CCounterMeasureArchetype*>(&other);
        LinearDrag = donor->LinearDrag;
        Range = donor->Range;
        DiversionPctg = donor->DiversionPctg;
    }

    AClassType CCounterMeasureArchetype::GetClassType() const
    {
        return A_CLASS_COUNTER_MEASURE;
    }

    // Retail: 0x0626c9a0
    HPAttachmentType CCounterMeasureArchetype::GetHPType() const
    {
        return HP_TYPE_MUNITION;
    }

    // The way before, during and after the burn of the motor.
    // Retail: 0x062f6910
    float CGunArchetype::GetMunitionRange() const
    {
        if (RangeCached)
            return CachedMunitionRange;

        CachedMunitionRange = 0.0f;

        CEquipmentArchetype* found = g_EquipmentDB.Get(ProjectileArchetype.ID);
        if (found == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Gun::get_munition_range() failed: Couldn't find [Munition] %s for [Gun] %s",
                  __FILE__, __LINE__, ProjectileArchetype.GetLogString(), Nickname.GetLogString());
            return CachedMunitionRange;
        }

        const CMunitionArchetype* muni = static_cast<CMunitionArchetype*>(found);
        if (muni->Motor.IsEmpty())
        {
            CachedMunitionRange = muni->Lifetime * MuzzleVelocity;
            RangeCached = true;
            return CachedMunitionRange;
        }

        const MotorData* motor = g_MotorDB.Get(muni->Motor.ID);
        if (motor == nullptr)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Gun::get_munition_range() failed: Couldn't find [Motor] %s for [Munition] %s for [Gun] %s",
                  __FILE__, __LINE__, muni->Motor.GetLogString(), ProjectileArchetype.GetLogString(),
                  Nickname.GetLogString());
            return CachedMunitionRange;
        }

        // The sum is rounded to float once, at the end.
        const double mv = MuzzleVelocity;
        const double burnTime = motor->Lifetime;
        const double accel = motor->Accel;
        double sum = motor->Delay * mv;
        sum = sum + burnTime * burnTime * accel * 0.5;
        sum = sum + mv * burnTime;
        const double postBurn = (muni->Lifetime - burnTime) * (burnTime * accel + mv);
        CachedMunitionRange = (float)(postBurn + sum);
        RangeCached = true;
        return CachedMunitionRange;
    }

    // Retail: 0x062f68a0
    int CGunArchetype::GetNumberOfHPTypes() const
    {
        return !HPGunTypes.empty() ? (int)HPGunTypes.size() : DEFAULT_GUN_HP_COUNT;
    }
}
