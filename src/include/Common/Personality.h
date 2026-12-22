// pub::AI::Personality: how a pilot flies and fights, from pilots_population.ini.
//
// Retail: Common.dll, class pub::AI::Personality.

#pragma once

#include "PubTypes.h"

namespace pub { namespace AI {

class COMMON_API Personality
{
public:
    // "EASIEST" to "HARDEST".
    enum ToughnessType  // retail: TOUGHNESS_TYPE
    {
        TOUGHNESS_EASIEST = 0,
        TOUGHNESS_EASY = 1,
        TOUGHNESS_EQUAL = 2,
        TOUGHNESS_HARD = 3,
        TOUGHNESS_HARDEST = 4,
    };

    // The fields have the names of their INI keys. Angles are in radians, in degrees in the file.
    // Several keys take a name with a weight, for example "evade_dodge_style_weight = WAGGLE, 0.5".

    // [EvadeDodgeBlock]
    struct COMMON_API EvadeDodgeUseStruct
    {
        float   EvadeActivateRange;
        float   EvadeDodgeStyleWeightWaggle;
        float   EvadeDodgeStyleWeightWaggleRandom;
        float   EvadeDodgeStyleWeightSlide;
        float   EvadeDodgeStyleWeightCorkscrew;
        float   EvadeDodgeConeAngle;                     // pi / 4
        float   EvadeDodgeConeAngleVariancePercent;
        float   EvadeDodgeWaggleAxisConeAngle;
        float   EvadeDodgeRollAngle;
        float   EvadeDodgeIntervalTime;
        float   EvadeDodgeIntervalTimeVariancePercent;
        float   EvadeDodgeDistance;
        float   EvadeDodgeTime;
        float   EvadeDodgeSlideThrottle;
        float   EvadeDodgeTurnThrottle;
        float   EvadeDodgeCorkscrewTurnThrottle;
        float   EvadeDodgeCorkscrewRollThrottle;
        uint8_t EvadeDodgeCorkscrewRollFlipDirection;
        float   EvadeDodgeDirectionWeightLeft;
        float   EvadeDodgeDirectionWeightRight;
        float   EvadeDodgeDirectionWeightUp;
        float   EvadeDodgeDirectionWeightDown;

        EvadeDodgeUseStruct();
    };

    // [EvadeBreakBlock]
    struct COMMON_API EvadeBreakUseStruct
    {
        float EvadeBreakTime;
        float EvadeBreakIntervalTime;
        float EvadeBreakAfterburnerDelay;
        float EvadeBreakAfterburnerDelayVariancePercent;
        float EvadeBreakDirectionWeightLeft;
        float EvadeBreakDirectionWeightRight;
        float EvadeBreakDirectionWeightUp;
        float EvadeBreakDirectionWeightDown;
        float EvadeBreakRollThrottle;
        float EvadeBreakTurnThrottle;
        float EvadeBreakStyleWeightSideways;
        float EvadeBreakStyleWeightOutrun;
        float EvadeBreakStyleWeightReverse;
        float EvadeBreakAttemptReverseTime;
        float EvadeBreakReverseDistance;

        EvadeBreakUseStruct();
    };

    // [BuzzHeadTowardBlock]
    struct COMMON_API BuzzHeadTowardUseStruct
    {
        float   BuzzMaxTimeToHeadAway;
        float   BuzzHeadTowardStyleWeightStraightTo;
        float   BuzzHeadTowardStyleWeightSlide;
        float   BuzzHeadTowardStyleWeightWaggle;
        float   BuzzMinDistanceToHeadToward;
        float   BuzzMinDistanceToHeadTowardVariancePercent;
        float   BuzzHeadTowardEngineThrottle;
        float   BuzzHeadTowardTurnThrottle;
        float   BuzzHeadTowardRollThrottle;
        uint8_t BuzzHeadTowardRollFlipDirection;
        float   BuzzDodgeDirectionWeightLeft;
        float   BuzzDodgeDirectionWeightRight;
        float   BuzzDodgeDirectionWeightUp;
        float   BuzzDodgeDirectionWeightDown;
        float   BuzzDodgeTurnThrottle;
        float   BuzzDodgeConeAngle;                          // pi / 4
        float   BuzzDodgeConeAngleVariancePercent;
        float   BuzzDodgeWaggleAxisConeAngle;
        float   BuzzDodgeRollAngle;
        float   BuzzDodgeIntervalTime;
        float   BuzzDodgeIntervalTimeVariancePercent;
        float   BuzzSlideThrottle;
        float   BuzzSlideIntervalTime;
        float   BuzzSlideIntervalTimeVariancePercent;

        BuzzHeadTowardUseStruct();
    };

    // [BuzzPassByBlock]
    struct COMMON_API BuzzPassByUseStruct
    {
        float   BuzzPassByStyleWeightStraightBy;
        float   BuzzPassByStyleWeightBreakAway;
        float   BuzzPassByStyleWeightEngineKill;
        float   BuzzDistanceToPassBy;
        float   BuzzPassByTime;
        uint8_t BuzzDropBombOnPassBy;
        float   BuzzBreakDirectionWeightLeft;
        float   BuzzBreakDirectionWeightRight;
        float   BuzzBreakDirectionWeightUp;
        float   BuzzBreakDirectionWeightDown;
        float   BuzzBreakTurnThrottle;
        float   BuzzPassByRollThrottle;

        BuzzPassByUseStruct();
    };

    // [TrailBlock]
    struct COMMON_API TrailUseStruct
    {
        float   TrailLockConeAngle;       // pi / 6
        float   TrailBreakTime;
        float   TrailMinNoLockTime;
        float   TrailBreakRollThrottle;
        uint8_t TrailBreakAfterburner;
        float   TrailMaxTurnThrottle;
        float   TrailDistance;

        TrailUseStruct();
    };

    // [StrafeBlock]
    struct COMMON_API StrafeUseStruct
    {
        float StrafeRunAwayDistance;
        float StrafeAttackThrottle;
        float StrafeTurnThrottle;

        StrafeUseStruct();
    };

    // [EngineKillBlock]
    struct COMMON_API EngineKillUseStruct
    {
        float EngineKillSearchTime;
        float EngineKillFaceTime;
        float EngineKillUseAfterburner;      // 1 for TRUE, 0 for FALSE
        float EngineKillAfterburnerTime;
        float EngineKillMaxTargetDistance;

        EngineKillUseStruct();
    };

    // [RepairBlock]
    struct COMMON_API RepairUseStruct
    {
        float UseShieldRepairPreDelay;
        float UseShieldRepairAtDamagePercent;
        float UseShieldRepairPostDelay;
        float UseHullRepairPreDelay;
        float UseHullRepairAtDamagePercent;
        float UseHullRepairPostDelay;

        RepairUseStruct();
    };

    // [GunBlock]
    struct COMMON_API GunUseStruct
    {
        enum FireStyle
        {
            FIRE_STYLE_MULTIPLE = 0,
            FIRE_STYLE_SINGLE = 1,
        };
        int32_t GunFireStyle;                                // "fire_style": SINGLE for anything but MULTIPLE
        float   GunFireIntervalTime;
        float   GunFireIntervalVariancePercent;
        float   GunFireBurstIntervalTime;
        float   GunFireBurstIntervalVariancePercent;
        float   GunFireNoBurstIntervalTime;
        float   GunFireAccuracyConeAngle;
        float   GunFireAccuracyPower;
        float   GunFireAccuracyPowerNpc;
        float   GunRangeThreshold;
        float   GunRangeThresholdVariancePercent;
        float   GunTargetPointSwitchTime;
        float   AutoTurretIntervalTime;
        float   AutoTurretBurstIntervalTime;
        float   AutoTurretNoBurstIntervalTime;
        float   AutoTurretBurstIntervalVariancePercent;

        GunUseStruct();
    };

    // [MineBlock]
    struct COMMON_API MineUseStruct
    {
        float MineLaunchConeAngle;   // pi / 8
        float MineLaunchRange;

        MineUseStruct();
    };

    // [MissileBlock]
    struct COMMON_API MissileUseStruct
    {
        float   MissileLaunchRange;
        float   MissileLaunchIntervalTime;
        float   MissileLaunchIntervalVariancePercent;
        float   MissileLaunchConeAngle;                 // pi / 8
        float   AntiCruiseMissileMinDistance;
        float   AntiCruiseMissileMaxDistance;
        float   AntiCruiseMissilePreFireDelay;
        float   AntiCruiseMissileIntervalTime;

        MissileUseStruct();
    };

    // [DamageReactionBlock]. Field_0x3c and Field_0x40 have no effect.
    struct COMMON_API DamageReactionStruct
    {
        float EvadeBreakDamageTriggerPercent;
        float EvadeDodgeMoreDamageTriggerPercent;
        float DropMinesDamageTriggerPercent;
        float DropMinesDamageTriggerTime;
        float EngineKillFaceDamageTriggerPercent;
        float EngineKillFaceDamageTriggerTime;
        float RollDamageTriggerPercent;
        float RollDamageTriggerTime;
        float AfterburnerDamageTriggerPercent;
        float AfterburnerDamageTriggerTime;
        float BrakeReverseDamageTriggerPercent;
        float FireMissilesDamageTriggerPercent;
        float FireMissilesDamageTriggerTime;
        float FireGunsDamageTriggerPercent;
        float FireGunsDamageTriggerTime;
        float Field_0x3c;
        float Field_0x40;

        DamageReactionStruct();
    };

    // [MissileReactionBlock]
    struct COMMON_API MissileReactionStruct
    {
        float EvadeBreakMissileReactionTime;
        float EvadeSlideMissileReactionTime;
        float EvadeAfterburnMissileReactionTime;
        float EvadeMissileDistance;

        MissileReactionStruct();
    };

    // [CountermeasureBlock]
    struct COMMON_API CountermeasureUseStruct
    {
        float CountermeasureActiveTime;
        float CountermeasureUnactiveTime;

        CountermeasureUseStruct();
    };

    // [FormationBlock]
    struct COMMON_API FormationUseStruct
    {
        float    ForceAttackFormationActiveTime;
        float    ForceAttackFormationUnactiveTime;
        float    BreakFormationDamageTriggerPercent;
        float    BreakFormationDamageTriggerTime;
        float    BreakApartFormationDamageTriggerPercent;
        float    BreakApartFormationDamageTriggerTime;
        float    BreakFormationMissileReactionTime;
        float    BreakApartFormationMissileReactionTime;
        uint8_t  BreakApartFormationOnBuzzHeadToward;
        float    BreakFormationOnBuzzHeadTowardTime;
        uint8_t  RegroupFormationOnBuzzHeadToward;
        uint8_t  BreakApartFormationOnBuzzPassBy;
        float    BreakFormationOnBuzzPassByTime;
        uint8_t  RegroupFormationOnBuzzPassBy;
        uint8_t  BreakApartFormationOnEvadeDodge;
        float    BreakFormationOnEvadeDodgeTime;
        uint8_t  RegroupFormationOnEvadeDodge;
        uint8_t  BreakApartFormationOnEvadeBreak;
        float    BreakFormationOnEvadeBreakTime;
        uint8_t  RegroupFormationOnEvadeBreak;
        // 0 BREAK_AWAY_FROM_CENTER, 1 BREAK_AWAY_FROM_CENTER_AFTERBURNER, 2 BRAKE_REVERSE, 3
        // OUTRUN, 5 NOTHING.
        int32_t  FormationExitMode;
        float    FormationExitTopTurnBreakAwayThrottle;
        float    FormationExitRollOutrunThrottle;
        float    FormationExitMaxTime;
        uint8_t  LeaderMakesMeTougher;

        FormationUseStruct();
    };

    // [JobBlock]. The toughness fields are ToughnessType, EQUAL for an unknown name.
    struct COMMON_API JobStruct
    {
        // "loot_preference": LT_COMMODITIES, LT_EQUIPMENT, LT_POTIONS, LT_ALL or LT_NONE.
        enum LootPreference
        {
            LOOT_PREF_COMMODITIES = 1,
            LOOT_PREF_EQUIPMENT = 2,
            LOOT_PREF_POTIONS = 4,
            LOOT_PREF_ALL = 7,
        };

        // The classes of "attack_preference".
        enum AttackClass
        {
            ATTACK_CLASS_FIGHTER = 0,
            ATTACK_CLASS_FREIGHTER = 1,
            ATTACK_CLASS_TRANSPORT = 2,
            ATTACK_CLASS_GUNBOAT = 3,
            ATTACK_CLASS_CRUISER = 4,
            ATTACK_CLASS_CAPITAL = 5,
            ATTACK_CLASS_TRADELANE = 6,
            ATTACK_CLASS_JUMPGATE = 7,
            ATTACK_CLASS_WEAPONS_PLATFORM = 8,
            ATTACK_CLASS_DESTROYABLE_DEPOT = 9,
            ATTACK_CLASS_SOLAR = 10,
            ATTACK_CLASS_ANYTHING = 11,
            ATTACK_CLASS_END = 12,
        };

        // The weapons of "attack_preference".
        enum AttackWeapon
        {
            ATTACK_WEAPON_GUNS = 1,
            ATTACK_WEAPON_GUIDED = 2,
            ATTACK_WEAPON_UNGUIDED = 4,
            ATTACK_WEAPON_TORPEDO = 8,
        };

        // "field_targeting": the densest field in which the ship still looks for targets. An
        // unknown name gives LOW_DENSITY.
        enum FieldTargeting
        {
            FIELD_TARGETING_NEVER = 0,
            FIELD_TARGETING_LOW_DENSITY = 1,
            FIELD_TARGETING_HIGH_DENSITY = 2,
            FIELD_TARGETING_ALWAYS = 3,
        };
        // The list ends with ATTACK_CLASS_END. WeaponFlags are AttackWeapon bits.
        struct AttackPreference
        {
            int32_t  ShipClass;
            float    Range;
            uint32_t WeaponFlags;
        };

        // How far away the ship looks for targets: 1 is 2/3 of the range, 2 is 1/3, any other value
        // all of it. No INI key sets it.
        int32_t  RangeThreshold;
        int32_t  SceneToughnessThreshold;
        // How far the ship may leave the place where a fight has started. The key
        // "combat_drift_distance" has no effect, the default always counts.
        float    CombatDriftDistance;
        // Up to twelve and the end. The default attacks everything within 5000 metres with all
        // weapons.
        AttackPreference AttackPreferences[13];
        uint8_t  WaitForLeaderTarget;
        float    MaximumLeaderTargetDistance;
        int32_t  FieldTargetingMode;            // a FieldTargeting
        int32_t  LootPreferenceMask;            // LootPreference bits
        int32_t  LootFleeThreshold;
        // The goods that a pirate wants, "scan_for_cargo".
        int32_t  ScanForCargoCount;
        uint32_t ScanForCargo[16];
        int32_t  FleeSceneThreatStyle;
        float    FleeWhenHullDamagedPercent;
        uint8_t  FleeWhenLeaderFleesStyle;
        uint8_t  FleeNoWeaponsStyle;
        uint8_t  AllowPlayerTargeting;
        // SCAN_CHANCE_DEFAULT if the key is missing.
        float    ScanChance;
        uint8_t  ForceAttackFormation;
        uint8_t  ForceAttackFormationSet;  // whether the key was in the file

        JobStruct();
    };

    EvadeDodgeUseStruct     EvadeDodgeParams;
    EvadeBreakUseStruct     EvadeBreakParams;
    BuzzHeadTowardUseStruct BuzzHeadParams;
    BuzzPassByUseStruct     BuzzPassParams;
    TrailUseStruct          TrailParams;
    StrafeUseStruct         StrafeParams;
    EngineKillUseStruct     EngineKillParams;
    RepairUseStruct         RepairParams;
    GunUseStruct            GunParams;
    MineUseStruct           MineParams;
    MissileUseStruct        MissileParams;
    DamageReactionStruct    DamageReaction;
    MissileReactionStruct   MissileReaction;
    CountermeasureUseStruct CMParams;
    FormationUseStruct      FormationParams;
    JobStruct               JobParams;

    Personality();

    // The part of hostile power that this value stands for, 0.5 for any other value.
    static float GetToughnessRatio(int toughness);  // retail: get_toughness_ratio
    float GetRangeThresholdValue();  // retail: get_range_threshold_value

    static float const SCAN_CHANCE_DEFAULT;
};

constexpr int RANGE_THRESHOLD_TWO_THIRDS = 1;
constexpr int RANGE_THRESHOLD_ONE_THIRD = 2;

}} // namespace pub::AI
