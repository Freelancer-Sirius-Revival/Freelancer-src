// The equipment archetypes.
//
// Retail: Common.dll, class Archetype::Equipment and its subclasses.

#pragma once

#include "Common/Archetype.h"

namespace Archetype
{
    // The base of all equipment.
    struct COMMON_API CEquipmentArchetype : public CRootArchetype  // retail: Equipment
    {
    public:
        explicit CEquipmentArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // The equipment that shows this item as loot. By default it is the item itself.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // Null for none.
        virtual CCargoPodArchetype* GetPodAppearance() const;  // retail: get_pod_appearance
        virtual bool IsAttached() const;  // retail: is_attached

        // The HPAttachmentType with the name of HPType, HP_TYPE_NONE without one. Not in
        // the original.
        HPAttachmentType GetBuiltInHPType() const;
        // Whether a player can only mount the item on a hardpoint of its hp_type: weapons, shield
        // generators, thrusters and the internal equipment of the ship. Not in the original.
        bool NeedsHardpoint() const;

        float Volume;
        bool UseCount;
        int UnitsPerContainer;
        IDString TractoredExplosion;
        bool Lootable;
        // hp_type, a name of HardpointTypeFind, empty without one. Classes that mount on no hardpoint
        // ignore it. The original reads the key only for shield generators and munitions.
        IDString HPType;
    };

    // A loot crate.
    struct COMMON_API CLootCrateArchetype : public CEquipmentArchetype  // retail: LootCrate
    {
    public:
        explicit CLootCrateArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // Equipment on a hardpoint.
    // retail: AttachedEquipment
    struct COMMON_API CAttachedEquipmentArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedEquipmentArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool IsAttached() const;  // retail: is_attached

        IDString SeparationExplosion;
        IDString DebrisType;
        float ChildImpulse;
        float ParentImpulse;
        CacheString HPChild;           // HP_child
        int Toughness;
    };

    // The base of guns, mine droppers and counter-measure droppers.
    struct COMMON_API CLauncherArchetype : public CAttachedEquipmentArchetype  // retail: Launcher
    {
    public:
        explicit CLauncherArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        float DamagePerFire;
        float PowerUsage;
        float RefireDelay;
        float MuzzleVelocity;
        IDString ProjectileArchetype;
        CacheString UseAnimation;
    };

    // A power plant.
    struct COMMON_API CPowerArchetype : public CEquipmentArchetype  // retail: Power
    {
    public:
        explicit CPowerArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float Capacity;
        float ChargeRate;
        float ThrustCapacity;
        float ThrustChargeRate;
    };

    struct COMMON_API CEngineArchetype : public CEquipmentArchetype  // retail: Engine
    {
    public:
        explicit CEngineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float ThrustMultiplier;           // max_force
        float LinearDrag;
        float PowerDrawFactor;            // power_usage, for full throttle
        float CruisePowerUsage;
        float CruiseChargeTime;
        bool Indestructible;
        float ReverseFraction;            // the part of the thrust for a negative throttle
    };

    struct COMMON_API CArmorArchetype : public CEquipmentArchetype  // retail: Armor
    {
    public:
        explicit CArmorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // [Equipment] armor_is_attached of decomp_extended.ini.
        virtual bool IsAttached() const;

        float HitPtsScale;
    };

    struct COMMON_API CShieldArchetype : public CAttachedEquipmentArchetype  // retail: Shield
    {
    public:
        explicit CShieldArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // A shield generator.
    // retail: ShieldGenerator
    struct COMMON_API CShieldGeneratorArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CShieldGeneratorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        IDString ShieldType;
        float RegenerationRate;
        float MaxCapacity;
        float ConstantPowerDraw;
        float RebuildPowerDraw;
        float OfflineThreshold;
        float OfflineRebuildTime;
    };

    struct COMMON_API CThrusterArchetype : public CAttachedEquipmentArchetype  // retail: Thruster
    {
    public:
        explicit CThrusterArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float PowerUsage;
        float MaxThrust;
    };

    // MuzzleCone of a gun without muzzle_cone. Any negative value means MUZZLE_CONE_ANGLE.
    const float MUZZLE_CONE_DEFAULT = -1.0f;

    struct COMMON_API CGunArchetype : public CLauncherArchetype  // retail: Gun
    {
    public:
        explicit CGunArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Only the kind of the gun: gun, turret or torpedo. Its hardpoint type is HPType.
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetMunitionRange() const;  // retail: get_munition_range

        float DispersionAngle;            // radians
        float TurnRate;                   // radians
        float MuzzleCone;                 // radians, not in the original; negative: g_MuzzleConeAngle
        float AzimuthMin;
        float AzimuthMax;
        float ElevationMin;
        float ElevationMax;
        bool AzimuthValid;
        bool ElevationValid;
        bool AutoTurret;
        mutable bool RangeCached;
        mutable float CachedMunitionRange;      // the result of GetMunitionRange()
    };

    struct COMMON_API CMineDropperArchetype : public CLauncherArchetype  // retail: MineDropper
    {
    public:
        explicit CMineDropperArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
    };

    // A counter-measure dropper.
    // retail: CounterMeasureDropper
    struct COMMON_API CCounterMeasureDropperArchetype : public CLauncherArchetype
    {
    public:
        explicit CCounterMeasureDropperArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float AIRangeSq;   // the square of ai_range
    };

    struct COMMON_API CScannerArchetype : public CEquipmentArchetype  // retail: Scanner
    {
    public:
        explicit CScannerArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float PowerThreshold;         // power_usage, for a cargo scan
        float RadarRange;             // range
        float CargoScanRange;
    };

    struct COMMON_API CLightArchetype : public CEquipmentArchetype  // retail: Light
    {
    public:
        explicit CLightArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // [Equipment] light_hp_type of decomp_extended.ini.
        virtual HPAttachmentType GetHPType() const;

        bool AlwaysOn;
        bool DockingLight;
    };

    struct COMMON_API CTractorArchetype : public CEquipmentArchetype  // retail: Tractor
    {
    public:
        explicit CTractorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float MaxLength;
        float ReachSpeed;
    };

    struct COMMON_API CCargoPodArchetype : public CAttachedEquipmentArchetype  // retail: CargoPod
    {
    public:
        explicit CCargoPodArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
    };

    // An effect on a hardpoint.
    // retail: AttachedFXEquip
    struct COMMON_API CAttachedFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedFXEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // [Equipment] attached_fx_hp_type of decomp_extended.ini.
        virtual HPAttachmentType GetHPType() const;
    };

    // An effect inside the ship.
    // retail: InternalFXEquip
    struct COMMON_API CInternalFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        explicit CInternalFXEquipArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        CacheString UseAnimation;
    };

    struct COMMON_API CRepairDroidArchetype : public CEquipmentArchetype  // retail: RepairDroid
    {
    public:
        explicit CRepairDroidArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float RepairRate;
    };

    // A cloaking device.
    // retail: CloakingDevice
    struct COMMON_API CCloakingDeviceArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CCloakingDeviceArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // [Equipment] cloaking_device_hp_type of decomp_extended.ini.
        virtual HPAttachmentType GetHPType() const;

        float PowerUsage;
        float CloakInTime;
        float CloakOutTime;
        unsigned CloakInFX;
        unsigned CloakOutFX;
    };

    // A commodity.
    struct COMMON_API CCommodityArchetype : public CEquipmentArchetype  // retail: Commodity
    {
    public:
        explicit CCommodityArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetDecayPerSecond() const;  // retail: get_decay_per_second
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        virtual CCargoPodArchetype* GetPodAppearance() const;  // retail: get_pod_appearance

        float DecayPerSecond;
        CEquipmentArchetype* LootAppearance;
        CCargoPodArchetype* PodAppearance;          // a cargo pod or null
    };

    // A repair kit.
    struct COMMON_API CRepairKitArchetype : public CEquipmentArchetype  // retail: RepairKit
    {
    public:
        explicit CRepairKitArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* LootAppearance;
    };

    struct COMMON_API CShieldBatteryArchetype : public CEquipmentArchetype  // retail: ShieldBattery
    {
    public:
        explicit CShieldBatteryArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* LootAppearance;
    };

    // Trade lane equipment.
    // retail: TradeLaneEquip
    struct COMMON_API CTradeLaneEquipArchetype : public CEquipmentArchetype
    {
    public:
        explicit CTradeLaneEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    // AmmoLimit of a projectile without ammo_limit: MAX_PLAYER_AMMO applies.
    const int AMMO_LIMIT_DEFAULT = -1;

    // The base of munitions, mines and counter-measures.
    struct COMMON_API CProjectileArchetype : public CEquipmentArchetype  // retail: Projectile
    {
    public:
        explicit CProjectileArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        float Lifetime;
        float OwnerSafeTime;
        bool RequiresAmmo;
        bool ForceGunOri;
        int AmmoLimit;                    // not in the original; GetAmmoLimit resolves the default
        CEquipmentArchetype* LootAppearance;
    };

    // A munition. Without a DA_archetype it uses the shared engine archetype "BEAM_ARCH".
    struct COMMON_API CMunitionArchetype : public CProjectileArchetype  // retail: Munition
    {
    public:
        explicit CMunitionArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual bool Load();  // retail: load
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // s_BeamArchIndex is the handle of "BEAM_ARCH", -1 while it is not loaded.
        static void LoadBeamArchIdx();
        static void FreeBeamArchIdx();

        // The values of the "seeker" key.
        enum : unsigned
        {
            SEEKER_NONE = 0,
            SEEKER_DUMB = 1,
            SEEKER_LOCK = 2,
        };

        bool IsGuided() const { return Seeker != SEEKER_NONE; }  // retail: is_guided

        float HullDamage;                 // damage or hull_damage
        float EnergyDamage;
        IDString WeaponType;
        IDString Motor;
        unsigned Seeker;
        float TimeToLock;
        float SeekerRange;
        float SeekerFovCos;               // the cosine of seeker_fov_deg
        float MaxAngularVelocity;
        float DetonationDistSq;           // the square of detonation_dist
        bool CruiseDisruptor;

    protected:
        virtual void FreeResources();  // retail: free_resources
        static long s_BeamArchIndex;  // retail: BEAM_ARCH_INDEX
    };

    struct COMMON_API CMineArchetype : public CProjectileArchetype  // retail: Mine
    {
    public:
        explicit CMineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float LinearDrag;
        float DetonationDist;             // not squared
        float SeekDist;
        float Acceleration;
        float TopSpeed;
    };

    // A counter-measure.
    // retail: CounterMeasure
    struct COMMON_API CCounterMeasureArchetype : public CProjectileArchetype
    {
    public:
        explicit CCounterMeasureArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(const CRootArchetype& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float LinearDrag;
        float Range;
        int DiversionPctg;                // percent
    };
}
