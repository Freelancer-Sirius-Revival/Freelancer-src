// Reads the pilots and their behaviour blocks and puts personalities together.
//
// Retail: Content.dll.

#include "PilotPersonalities.h"

#include "Core/StaticIDs.h"
#include "Common/DecompExtended.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>

bool g_FixNpcLootPreference = true;

// Types and helpers local to this file.
namespace
{
    const DecompExtended::Key PILOT_KEYS[] = {
        DecompExtended::Bool("Fixes", "npc_loot_preference",
                             &g_FixNpcLootPreference, true, DecompExtended::SIDE_SERVER,
                             "NPCs collect the loot that loot_preference of their pilot names, of the "
                             "commodities only the scan_for_cargo goods of their faction if it has "
                             "any. Off, as in the original, only words in upper case count, every "
                             "pilot that wants any loot also takes equipment, and the goods of the "
                             "faction do not count. The stock files name loot in lower case, so NPCs "
                             "then collect nothing."),
    };

    DecompExtended::Registration s_PilotKeysRegistration(PILOT_KEYS);

    typedef pub::AI::Personality Personality;

    // The blocks of a [Pilot], by nickname.
    struct PilotRefs
    {
        IDString Inherit;
        IDString EvadeDodge;
        IDString EvadeBreak;
        IDString BuzzHeadToward;
        IDString BuzzPassBy;
        IDString Trail;
        IDString Strafe;
        IDString EngineKill;
        IDString Repair;
        IDString Gun;
        IDString Mine;
        IDString Missile;
        IDString DamageReaction;
        IDString MissileReaction;
        IDString Countermeasure;
        IDString Formation;
        IDString Job;
    };

    // By nickname.
    template <class Block>
    using PilotBlocks = std::map<unsigned int, Block>;

    std::map<unsigned int, PilotRefs> s_Pilots;
    PilotBlocks<Personality::EvadeDodgeUseStruct> s_EvadeDodgeBlocks;
    PilotBlocks<Personality::EvadeBreakUseStruct> s_EvadeBreakBlocks;
    PilotBlocks<Personality::BuzzHeadTowardUseStruct> s_BuzzHeadTowardBlocks;
    PilotBlocks<Personality::BuzzPassByUseStruct> s_BuzzPassByBlocks;
    PilotBlocks<Personality::TrailUseStruct> s_TrailBlocks;
    PilotBlocks<Personality::StrafeUseStruct> s_StrafeBlocks;
    PilotBlocks<Personality::EngineKillUseStruct> s_EngineKillBlocks;
    PilotBlocks<Personality::RepairUseStruct> s_RepairBlocks;
    PilotBlocks<Personality::GunUseStruct> s_GunBlocks;
    PilotBlocks<Personality::MineUseStruct> s_MineBlocks;
    PilotBlocks<Personality::MissileUseStruct> s_MissileBlocks;
    PilotBlocks<Personality::DamageReactionStruct> s_DamageReactionBlocks;
    PilotBlocks<Personality::MissileReactionStruct> s_MissileReactionBlocks;
    PilotBlocks<Personality::CountermeasureUseStruct> s_CountermeasureBlocks;
    PilotBlocks<Personality::FormationUseStruct> s_FormationBlocks;
    PilotBlocks<Personality::JobStruct> s_JobBlocks;

    typedef Personality::JobStruct JobStruct;

    // The names in attack_order and attack_preference.
    struct ShipClassName
    {
        char const* Name;
        int ClassID;
    };

    int const SHIP_CLASS_NAME_COUNT = 12;
    // Meters.
    constexpr float DEFAULT_ATTACK_PREFERENCE_RANGE = 5000.0f;
    ShipClassName const SHIP_CLASS_NAMES[SHIP_CLASS_NAME_COUNT] = {
        { "FIGHTER", JobStruct::ATTACK_CLASS_FIGHTER },
        { "FREIGHTER", JobStruct::ATTACK_CLASS_FREIGHTER },
        { "TRANSPORT", JobStruct::ATTACK_CLASS_TRANSPORT },
        { "GUNBOAT", JobStruct::ATTACK_CLASS_GUNBOAT },
        { "CRUISER", JobStruct::ATTACK_CLASS_CRUISER },
        { "CAPITAL", JobStruct::ATTACK_CLASS_CAPITAL },
        { "TRADELANE", JobStruct::ATTACK_CLASS_TRADELANE },
        { "JUMPGATE", JobStruct::ATTACK_CLASS_JUMPGATE },
        { "WEAPONS_PLATFORM", JobStruct::ATTACK_CLASS_WEAPONS_PLATFORM },
        { "DESTROYABLE_DEPOT", JobStruct::ATTACK_CLASS_DESTROYABLE_DEPOT },
        { "SOLAR", JobStruct::ATTACK_CLASS_SOLAR },
        { "ANYTHING", JobStruct::ATTACK_CLASS_ANYTHING },
    };

    typedef Personality::JobStruct::AttackPreference AttackPreference;

    // The last record is kept for the end mark.
    int const MAX_ATTACK_PREFERENCES =
        (int)(sizeof(JobStruct::AttackPreferences) / sizeof(AttackPreference)) - 1;

    void ReportFullAttackList(INIReader const* reader, char const* key)
    {
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s:%d: %s: a [JobBlock] can have %d targets; the others are "
                "left out\n",
                __FILE__, __LINE__, reader->GetFileName(), reader->GetLineNum(), key,
                MAX_ATTACK_PREFERENCES);
    }

    // Everything but FALSE is true.
    // Retail: 0x06f3c970
    bool ParseTrueFalse(char const* text)
    {
        if (_stricmp(text, "TRUE") == 0)
            return true;
        return _stricmp(text, "FALSE") != 0;
    }

    // EQUAL for an unknown name.
    int ParseToughness(char const* text)
    {
        if (_stricmp(text, "EASIEST") == 0)
            return Personality::TOUGHNESS_EASIEST;
        if (_stricmp(text, "EASY") == 0)
            return Personality::TOUGHNESS_EASY;
        if (_stricmp(text, "EQUAL") == 0)
            return Personality::TOUGHNESS_EQUAL;
        if (_stricmp(text, "HARD") == 0)
            return Personality::TOUGHNESS_HARD;
        return _stricmp(text, "HARDEST") == 0 ? Personality::TOUGHNESS_HARDEST
                                              : Personality::TOUGHNESS_EQUAL;
    }

    // "<direction>, <weight>". Unknown directions are ignored.
    void ReadDirectionWeight(INIReader* reader, float& right, float& left, float& up, float& down)
    {
        float const weight = reader->GetValueFloat(1);
        char const* const name = reader->GetValueString(0);
        if (_stricmp(name, "RIGHT") == 0)
            right = weight;
        else if (_stricmp(name, "LEFT") == 0)
            left = weight;
        else if (_stricmp(name, "UP") == 0)
            up = weight;
        else if (_stricmp(name, "DOWN") == 0)
            down = weight;
    }

    // Retail: 0x06f3a2d0
    void LoadEvadeDodgeBlock(INIReader* reader, Personality::EvadeDodgeUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_activate_range"))
                out->EvadeActivateRange = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_cone_angle"))
                out->EvadeDodgeConeAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("evade_dodge_cone_angle_variance_percent"))
                out->EvadeDodgeConeAngleVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_waggle_axis_cone_angle"))
                out->EvadeDodgeWaggleAxisConeAngle =
                    reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("evade_dodge_roll_angle"))
                out->EvadeDodgeRollAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("evade_dodge_interval_time"))
                out->EvadeDodgeIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_interval_time_variance_percent"))
                out->EvadeDodgeIntervalTimeVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_distance"))
                out->EvadeDodgeDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_time"))
                out->EvadeDodgeTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_slide_throttle"))
                out->EvadeDodgeSlideThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_turn_throttle"))
                out->EvadeDodgeTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_corkscrew_roll_throttle"))
                out->EvadeDodgeCorkscrewRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_corkscrew_roll_flip_direction"))
                out->EvadeDodgeCorkscrewRollFlipDirection = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("evade_dodge_corkscrew_turn_throttle"))
                out->EvadeDodgeCorkscrewTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_direction_weight"))
            {
                ReadDirectionWeight(reader, out->EvadeDodgeDirectionWeightRight,
                                    out->EvadeDodgeDirectionWeightLeft,
                                    out->EvadeDodgeDirectionWeightUp,
                                    out->EvadeDodgeDirectionWeightDown);
            }
            else if (reader->IsValue("evade_dodge_style_weight"))
            {
                float const weight = reader->GetValueFloat(1);
                char const* const name = reader->GetValueString(0);
                if (_stricmp(name, "WAGGLE") == 0)
                    out->EvadeDodgeStyleWeightWaggle = weight;
                else if (_stricmp(name, "WAGGLE_RANDOM") == 0)
                    out->EvadeDodgeStyleWeightWaggleRandom = weight;
                else if (_stricmp(name, "SLIDE") == 0)
                    out->EvadeDodgeStyleWeightSlide = weight;
                else if (_stricmp(name, "CORKSCREW") == 0)
                    out->EvadeDodgeStyleWeightCorkscrew = weight;
            }
        }
    }

    // Retail: 0x06f3a690
    void LoadEvadeBreakBlock(INIReader* reader, Personality::EvadeBreakUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_time"))
                out->EvadeBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_interval_time"))
                out->EvadeBreakIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_afterburner_delay"))
                out->EvadeBreakAfterburnerDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_afterburner_delay_variance_percent"))
                out->EvadeBreakAfterburnerDelayVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_direction_weight"))
            {
                ReadDirectionWeight(reader, out->EvadeBreakDirectionWeightRight,
                                    out->EvadeBreakDirectionWeightLeft,
                                    out->EvadeBreakDirectionWeightUp,
                                    out->EvadeBreakDirectionWeightDown);
            }
            else if (reader->IsValue("evade_break_roll_throttle"))
                out->EvadeBreakRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_turn_throttle"))
                out->EvadeBreakTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_style_weight"))
            {
                float const weight = reader->GetValueFloat(1);
                char const* const name = reader->GetValueString(0);
                if (_stricmp(name, "SIDEWAYS") == 0)
                    out->EvadeBreakStyleWeightSideways = weight;
                else if (_stricmp(name, "OUTRUN") == 0)
                    out->EvadeBreakStyleWeightOutrun = weight;
                else if (_stricmp(name, "REVERSE") == 0)
                    out->EvadeBreakStyleWeightReverse = weight;
            }
            else if (reader->IsValue("evade_break_attempt_reverse_time"))
                out->EvadeBreakAttemptReverseTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_reverse_distance"))
                out->EvadeBreakReverseDistance = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3a940
    void LoadBuzzHeadTowardBlock(INIReader* reader, Personality::BuzzHeadTowardUseStruct* out,
                                 IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_head_toward_style_weight"))
            {
                float const weight = reader->GetValueFloat(1);
                char const* const name = reader->GetValueString(0);
                if (_stricmp(name, "STRAIGHT_TO") == 0)
                    out->BuzzHeadTowardStyleWeightStraightTo = weight;
                else if (_stricmp(name, "SLIDE") == 0)
                    out->BuzzHeadTowardStyleWeightSlide = weight;
                else if (_stricmp(name, "WAGGLE") == 0)
                    out->BuzzHeadTowardStyleWeightWaggle = weight;
            }
            else if (reader->IsValue("buzz_min_distance_to_head_toward"))
                out->BuzzMinDistanceToHeadToward = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_min_distance_to_head_toward_variance_percent"))
                out->BuzzMinDistanceToHeadTowardVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_max_time_to_head_away"))
                out->BuzzMaxTimeToHeadAway = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_engine_throttle"))
                out->BuzzHeadTowardEngineThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_turn_throttle"))
                out->BuzzHeadTowardTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_roll_throttle"))
                out->BuzzHeadTowardRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_roll_flip_direction"))
                out->BuzzHeadTowardRollFlipDirection = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("buzz_slide_throttle"))
                out->BuzzSlideThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_slide_interval_time"))
                out->BuzzSlideIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_slide_interval_time_variance_percent"))
                out->BuzzSlideIntervalTimeVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_direction_weight"))
            {
                ReadDirectionWeight(reader, out->BuzzDodgeDirectionWeightRight,
                                    out->BuzzDodgeDirectionWeightLeft,
                                    out->BuzzDodgeDirectionWeightUp,
                                    out->BuzzDodgeDirectionWeightDown);
            }
            else if (reader->IsValue("buzz_dodge_turn_throttle"))
                out->BuzzDodgeTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_cone_angle"))
                out->BuzzDodgeConeAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("buzz_dodge_cone_angle_variance_percent"))
                out->BuzzDodgeConeAngleVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_waggle_axis_cone_angle"))
                out->BuzzDodgeWaggleAxisConeAngle =
                    reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("buzz_dodge_roll_angle"))
                out->BuzzDodgeRollAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("buzz_dodge_interval_time"))
                out->BuzzDodgeIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_interval_time_variance_percent"))
                out->BuzzDodgeIntervalTimeVariancePercent = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3ad40
    void LoadBuzzPassByBlock(INIReader* reader, Personality::BuzzPassByUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_pass_by_style_weight"))
            {
                float const weight = reader->GetValueFloat(1);
                char const* const name = reader->GetValueString(0);
                if (_stricmp(name, "BREAK_AWAY") == 0)
                    out->BuzzPassByStyleWeightBreakAway = weight;
                else if (_stricmp(name, "STRAIGHT_BY") == 0)
                    out->BuzzPassByStyleWeightStraightBy = weight;
                else if (_stricmp(name, "ENGINE_KILL") == 0)
                    out->BuzzPassByStyleWeightEngineKill = weight;
            }
            else if (reader->IsValue("buzz_distance_to_pass_by"))
                out->BuzzDistanceToPassBy = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_pass_by_time"))
                out->BuzzPassByTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_break_direction_weight"))
            {
                ReadDirectionWeight(reader, out->BuzzBreakDirectionWeightRight,
                                    out->BuzzBreakDirectionWeightLeft,
                                    out->BuzzBreakDirectionWeightUp,
                                    out->BuzzBreakDirectionWeightDown);
            }
            else if (reader->IsValue("buzz_break_turn_throttle"))
                out->BuzzBreakTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_pass_by_roll_throttle"))
                out->BuzzPassByRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_drop_bomb_on_pass_by"))
                out->BuzzDropBombOnPassBy = ParseTrueFalse(reader->GetValueString());
        }
    }

    // Retail: 0x06f3b030
    void LoadTrailBlock(INIReader* reader, Personality::TrailUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("trail_lock_cone_angle"))
                out->TrailLockConeAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("trail_break_time"))
                out->TrailBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_min_no_lock_time"))
                out->TrailMinNoLockTime = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_break_roll_throttle"))
                out->TrailBreakRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_break_afterburner"))
                out->TrailBreakAfterburner = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("trail_max_turn_throttle"))
                out->TrailMaxTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_distance"))
                out->TrailDistance = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3b190
    void LoadStrafeBlock(INIReader* reader, Personality::StrafeUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("strafe_run_away_distance"))
                out->StrafeRunAwayDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("strafe_attack_throttle"))
                out->StrafeAttackThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("strafe_turn_throttle"))
                out->StrafeTurnThrottle = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3b240
    void LoadEngineKillBlock(INIReader* reader, Personality::EngineKillUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("engine_kill_search_time"))
                out->EngineKillSearchTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_time"))
                out->EngineKillFaceTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_use_afterburner"))
            {
                out->EngineKillUseAfterburner = (float)(ParseTrueFalse(reader->GetValueString()) ? 1 : 0);
            }
            else if (reader->IsValue("engine_kill_afterburner_time"))
                out->EngineKillAfterburnerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_max_target_distance"))
                out->EngineKillMaxTargetDistance = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3b370
    void LoadRepairBlock(INIReader* reader, Personality::RepairUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("use_shield_repair_pre_delay"))
                out->UseShieldRepairPreDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_shield_repair_post_delay"))
                out->UseShieldRepairPostDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_shield_repair_at_damage_percent"))
                out->UseShieldRepairAtDamagePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_pre_delay"))
                out->UseHullRepairPreDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_post_delay"))
                out->UseHullRepairPostDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_at_damage_percent"))
                out->UseHullRepairAtDamagePercent = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3b470
    void LoadGunBlock(INIReader* reader, Personality::GunUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("gun_fire_interval_time"))
                out->GunFireIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_interval_variance_percent"))
                out->GunFireIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_burst_interval_time"))
                out->GunFireBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_burst_interval_variance_percent"))
                out->GunFireBurstIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_burst_interval_variance_percent"))
                out->AutoTurretBurstIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_no_burst_interval_time"))
                out->GunFireNoBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_accuracy_cone_angle"))
                out->GunFireAccuracyConeAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("gun_fire_accuracy_power"))
                out->GunFireAccuracyPower = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_accuracy_power_npc"))
                out->GunFireAccuracyPowerNpc = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_target_point_switch_time"))
                out->GunTargetPointSwitchTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_range_threshold"))
                out->GunRangeThreshold = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_range_threshold_variance_percent"))
                out->GunRangeThresholdVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_interval_time"))
                out->AutoTurretIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_burst_interval_time"))
                out->AutoTurretBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_no_burst_interval_time"))
                out->AutoTurretNoBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_style"))
            {
                if (_stricmp(reader->GetValueString(), "MULTIPLE") == 0)
                    out->GunFireStyle = Personality::GunUseStruct::FIRE_STYLE_MULTIPLE;
                else
                    out->GunFireStyle = Personality::GunUseStruct::FIRE_STYLE_SINGLE;
            }
        }
    }

    // Retail: 0x06f3b6c0
    void LoadMineBlock(INIReader* reader, Personality::MineUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("mine_launch_cone_angle"))
                out->MineLaunchConeAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("mine_launch_range"))
                out->MineLaunchRange = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3b770
    void LoadMissileBlock(INIReader* reader, Personality::MissileUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("missile_launch_range"))
                out->MissileLaunchRange = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_interval_time"))
                out->MissileLaunchIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_interval_variance_percent"))
                out->MissileLaunchIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_cone_angle"))
                out->MissileLaunchConeAngle = reader->GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
            else if (reader->IsValue("anti_cruise_missile_min_distance"))
                out->AntiCruiseMissileMinDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_max_distance"))
                out->AntiCruiseMissileMaxDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_pre_fire_delay"))
                out->AntiCruiseMissilePreFireDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_interval_time"))
                out->AntiCruiseMissileIntervalTime = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3b900
    void LoadDamageReactionBlock(INIReader* reader, Personality::DamageReactionStruct* out,
                                 IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_damage_trigger_percent"))
                out->EvadeBreakDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_more_damage_trigger_percent"))
                out->EvadeDodgeMoreDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("drop_mines_damage_trigger_percent"))
                out->DropMinesDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("drop_mines_damage_trigger_time"))
                out->DropMinesDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_damage_trigger_percent"))
                out->EngineKillFaceDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_damage_trigger_time"))
                out->EngineKillFaceDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("roll_damage_trigger_percent"))
                out->RollDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("roll_damage_trigger_time"))
                out->RollDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("afterburner_damage_trigger_percent"))
                out->AfterburnerDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("afterburner_damage_trigger_time"))
                out->AfterburnerDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("brake_reverse_damage_trigger_percent"))
                out->BrakeReverseDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_guns_damage_trigger_percent"))
                out->FireGunsDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_guns_damage_trigger_time"))
                out->FireGunsDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_missiles_damage_trigger_percent"))
                out->FireMissilesDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_missiles_damage_trigger_time"))
                out->FireMissilesDamageTriggerTime = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3bb00
    void LoadMissileReactionBlock(INIReader* reader, Personality::MissileReactionStruct* out,
                                  IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_missile_distance"))
                out->EvadeMissileDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_missile_reaction_time"))
                out->EvadeBreakMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_slide_missile_reaction_time"))
                out->EvadeSlideMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_afterburn_missile_reaction_time"))
                out->EvadeAfterburnMissileReactionTime = reader->GetValueFloat(0);
        }
    }

    // Retail: 0x06f3bbd0
    void LoadFormationBlock(INIReader* reader, Personality::FormationUseStruct* out, IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("force_attack_formation_active_time"))
                out->ForceAttackFormationActiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("force_attack_formation_unactive_time"))
                out->ForceAttackFormationUnactiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_damage_trigger_percent"))
                out->BreakFormationDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_damage_trigger_time"))
                out->BreakFormationDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_damage_trigger_percent"))
                out->BreakApartFormationDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_damage_trigger_time"))
                out->BreakApartFormationDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_missile_reaction_time"))
                out->BreakFormationMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_missile_reaction_time"))
                out->BreakApartFormationMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_on_buzz_head_toward"))
                out->BreakApartFormationOnBuzzHeadToward = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_buzz_head_toward_time"))
                out->BreakFormationOnBuzzHeadTowardTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_buzz_head_toward"))
                out->RegroupFormationOnBuzzHeadToward = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_buzz_pass_by"))
                out->BreakApartFormationOnBuzzPassBy = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_buzz_pass_by_time"))
                out->BreakFormationOnBuzzPassByTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_buzz_pass_by"))
                out->RegroupFormationOnBuzzPassBy = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_evade_dodge"))
                out->BreakApartFormationOnEvadeDodge = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_evade_dodge_time"))
                out->BreakFormationOnEvadeDodgeTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_evade_dodge"))
                out->RegroupFormationOnEvadeDodge = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_evade_break"))
                out->BreakApartFormationOnEvadeBreak = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_evade_break_time"))
                out->BreakFormationOnEvadeBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_evade_break"))
                out->RegroupFormationOnEvadeBreak = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("formation_exit_mode"))
            {
                // An unknown name leaves the mode as it is.
                if (_stricmp(reader->GetValueString(), "BREAK_AWAY_FROM_CENTER") == 0)
                    out->FormationExitMode = FORMATION_EXIT_BREAK_AWAY_FROM_CENTER;
                else if (_stricmp(reader->GetValueString(), "BREAK_AWAY_FROM_CENTER_AFTERBURNER") == 0)
                    out->FormationExitMode = FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER;
                else if (_stricmp(reader->GetValueString(), "BRAKE_REVERSE") == 0)
                    out->FormationExitMode = FORMATION_EXIT_BRAKE_REVERSE;
                else if (_stricmp(reader->GetValueString(), "OUTRUN") == 0)
                    out->FormationExitMode = FORMATION_EXIT_OUTRUN;
                else if (_stricmp(reader->GetValueString(), "NOTHING") == 0)
                    out->FormationExitMode = FORMATION_EXIT_NOTHING;
            }
            else if (reader->IsValue("formation_exit_top_turn_break_away_throttle"))
                out->FormationExitTopTurnBreakAwayThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("formation_exit_roll_outrun_throttle"))
                out->FormationExitRollOutrunThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("formation_exit_max_time"))
                out->FormationExitMaxTime = reader->GetValueFloat(0);
            else if (reader->IsValue("leader_makes_me_tougher"))
                out->LeaderMakesMeTougher = ParseTrueFalse(reader->GetValueString());
        }
    }

    // "<class>, <range>, <weapon types>". UNGUIDED also sets GUIDED, because the names are
    // searched as parts of the text.
    // Retail: 0x06f3c9b0
    void LoadAttackPreference(Personality::JobStruct* job, INIReader* reader, int index)
    {
        if (index == MAX_ATTACK_PREFERENCES)
            ReportFullAttackList(reader, "attack_preference");
        if (index >= MAX_ATTACK_PREFERENCES)
            return;

        AttackPreference* records = job->AttackPreferences;
        for (int classIndex = 0; classIndex < SHIP_CLASS_NAME_COUNT; ++classIndex)
        {
            if (_stricmp(reader->GetValueString(0), SHIP_CLASS_NAMES[classIndex].Name) != 0)
                continue;

            AttackPreference* record = &records[index];
            record->ShipClass = SHIP_CLASS_NAMES[classIndex].ClassID;
            record->Range = reader->GetValueFloat(1);
            record->WeaponFlags = 0;
            std::string weapons = reader->GetValueString(2);
            _strupr(weapons.data());
            if (std::strstr(weapons.c_str(), "GUNS") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_GUNS;
            if (std::strstr(weapons.c_str(), "GUIDED") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_GUIDED;
            if (std::strstr(weapons.c_str(), "UNGUIDED") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_UNGUIDED;
            if (std::strstr(weapons.c_str(), "TORPEDO") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_TORPEDO;
            break;
        }

        records[index + 1].ShipClass = JobStruct::ATTACK_CLASS_END;
    }

    // The words are searched as parts of the text.
    int32_t ParseLootPreference(char const* value)
    {
        std::string text = value;
        if (g_FixNpcLootPreference)
            _strupr(text.data());

        if (std::strstr(text.c_str(), "LT_ALL") != nullptr)
            return JobStruct::LOOT_PREF_ALL;
        if (std::strstr(text.c_str(), "LT_NONE") != nullptr)
            return 0;

        int32_t flags = 0;
        if (std::strstr(text.c_str(), "LT_COMMODITIES") != nullptr)
            flags |= JobStruct::LOOT_PREF_COMMODITIES;
        if (std::strstr(text.c_str(), "LT_EQUIPMENT") != nullptr)
            flags |= JobStruct::LOOT_PREF_EQUIPMENT;
        if (std::strstr(text.c_str(), "LT_POTIONS") != nullptr)
            flags |= JobStruct::LOOT_PREF_POTIONS;

        // In Freelancer 1.1 LT_COMMODITIES and LT_POTIONS include equipment.
        if (!g_FixNpcLootPreference && flags != 0)
            flags |= JobStruct::LOOT_PREF_EQUIPMENT;
        return flags;
    }

    // attack_order and attack_preference fill the same list, each from its start.
    // Retail: 0x06f3c190
    void LoadJobBlock(INIReader* reader, Personality::JobStruct* out, IDString* outNickname)
    {
        int preferenceIndex = 0;
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("loot_preference"))
                out->LootPreferenceMask = ParseLootPreference(reader->GetValueString());
            else if (reader->IsValue("loot_flee_threshold"))
                out->LootFleeThreshold = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("flee_scene_threat_style"))
                out->FleeSceneThreatStyle = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("flee_when_hull_damaged_percent"))
                out->FleeWhenHullDamagedPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("flee_when_leader_flees_style"))
                out->FleeWhenLeaderFleesStyle = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("flee_no_weapons_style"))
                out->FleeNoWeaponsStyle = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("scene_toughness_threshold"))
                out->SceneToughnessThreshold = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("wait_for_leader_target"))
                out->WaitForLeaderTarget = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("maximum_leader_target_distance"))
                out->MaximumLeaderTargetDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("combat_drift_distance"))
            {
            }
            else if (reader->IsValue("attack_order"))
            {
                char delimiters[] = " ,\t\n";
                AttackPreference* records = out->AttackPreferences;
                int count = 0;
                char const* token = std::strtok(const_cast<char*>(reader->GetValueString()), delimiters);
                while (token != nullptr)
                {
                    // ANYTHING also stands in the table and gets two records. In the last free
                    // record only the one of the table is written, which has a range and weapons.
                    if (_stricmp(token, "ANYTHING") == 0 && count + 1 < MAX_ATTACK_PREFERENCES)
                        records[count++].ShipClass = JobStruct::ATTACK_CLASS_ANYTHING;
                    for (int classIndex = 0; classIndex < SHIP_CLASS_NAME_COUNT; ++classIndex)
                    {
                        if (_stricmp(token, SHIP_CLASS_NAMES[classIndex].Name) != 0)
                            continue;

                        records[count].ShipClass = SHIP_CLASS_NAMES[classIndex].ClassID;
                        records[count].Range = DEFAULT_ATTACK_PREFERENCE_RANGE;
                        records[count].WeaponFlags = JobStruct::ATTACK_WEAPON_GUNS | JobStruct::ATTACK_WEAPON_GUIDED | JobStruct::ATTACK_WEAPON_UNGUIDED | JobStruct::ATTACK_WEAPON_TORPEDO;
                        ++count;
                    }
                    token = std::strtok(nullptr, delimiters);
                    if (token != nullptr && count == MAX_ATTACK_PREFERENCES)
                    {
                        ReportFullAttackList(reader, "attack_order");
                        break;
                    }
                }
                records[count].ShipClass = JobStruct::ATTACK_CLASS_END;
            }
            else if (reader->IsValue("attack_preference"))
            {
                LoadAttackPreference(out, reader, preferenceIndex);
                ++preferenceIndex;
            }
            else if (reader->IsValue("field_targeting"))
            {
                char const* text = reader->GetValueString();
                if (_stricmp(text, "NEVER") == 0)
                    out->FieldTargetingMode = JobStruct::FIELD_TARGETING_NEVER;
                else if (_stricmp(text, "LOW_DENSITY") == 0)
                    out->FieldTargetingMode = JobStruct::FIELD_TARGETING_LOW_DENSITY;
                else if (_stricmp(text, "HIGH_DENSITY") == 0)
                    out->FieldTargetingMode = JobStruct::FIELD_TARGETING_HIGH_DENSITY;
                else
                    out->FieldTargetingMode = _stricmp(text, "ALWAYS") == 0
                                              ? JobStruct::FIELD_TARGETING_ALWAYS
                                              : JobStruct::FIELD_TARGETING_LOW_DENSITY;
            }
            else if (reader->IsValue("force_attack_formation"))
            {
                out->ForceAttackFormation = ParseTrueFalse(reader->GetValueString());
                out->ForceAttackFormationSet = 1;
            }
            else if (reader->IsValue("allow_player_targeting"))
                out->AllowPlayerTargeting = ParseTrueFalse(reader->GetValueString());
        }
    }

    void LoadCountermeasureBlock(INIReader* reader, Personality::CountermeasureUseStruct* out,
                                 IDString* outNickname)
    {
        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("countermeasure_active_time"))
                out->CountermeasureActiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("countermeasure_unactive_time"))
                out->CountermeasureUnactiveTime = reader->GetValueFloat(0);
        }
    }

    // The first block with a nickname counts.
    template <class Block>
    void LoadBlock(INIReader* reader, void (*load)(INIReader*, Block*, IDString*), PilotBlocks<Block>* blocks)
    {
        Block block;
        IDString nickname;
        nickname.Clear();
        load(reader, &block, &nickname);
        if (!nickname.IsEmpty())
            blocks->insert(std::make_pair(nickname.ID, block));
    }

    // An unknown block leaves *out as it is.
    template <class Block>
    void ApplyBlock(PilotBlocks<Block> const& blocks, IDString const& nickname, Block* out)
    {
        if (nickname.IsEmpty())
            return;
        auto const found = blocks.find(nickname.ID);
        if (found != blocks.end())
            *out = found->second;
    }

    void InheritBlock(IDString const& parent, IDString* block)
    {
        if (!parent.IsEmpty())
            *block = parent;
    }

    // Takes over the blocks that the parent has.
    void InheritPilotBlocks(PilotRefs const& parent, PilotRefs* pilot)
    {
        InheritBlock(parent.EvadeDodge, &pilot->EvadeDodge);
        InheritBlock(parent.EvadeBreak, &pilot->EvadeBreak);
        InheritBlock(parent.BuzzHeadToward, &pilot->BuzzHeadToward);
        InheritBlock(parent.BuzzPassBy, &pilot->BuzzPassBy);
        InheritBlock(parent.Trail, &pilot->Trail);
        InheritBlock(parent.Strafe, &pilot->Strafe);
        InheritBlock(parent.EngineKill, &pilot->EngineKill);
        InheritBlock(parent.Repair, &pilot->Repair);
        InheritBlock(parent.Gun, &pilot->Gun);
        InheritBlock(parent.Mine, &pilot->Mine);
        InheritBlock(parent.Missile, &pilot->Missile);
        InheritBlock(parent.DamageReaction, &pilot->DamageReaction);
        InheritBlock(parent.MissileReaction, &pilot->MissileReaction);
        InheritBlock(parent.Countermeasure, &pilot->Countermeasure);
        InheritBlock(parent.Formation, &pilot->Formation);
        InheritBlock(parent.Job, &pilot->Job);
    }

    // Only pilots before this one can be inherited. Keys after inherit replace the inherited
    // blocks.
    // Retail: 0x06f3cc10
    void LoadPilot(INIReader* reader)
    {
        PilotRefs refs{};
        IDString nickname{};

        while (reader->ReadValue())
        {
            if (reader->IsValue("nickname"))
                nickname.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("inherit"))
            {
                refs.Inherit.ID = CreateID(reader->GetValueString());
                std::map<unsigned int, PilotRefs>::const_iterator const parent =
                    s_Pilots.find(refs.Inherit.ID);
                if (!refs.Inherit.IsEmpty() && parent != s_Pilots.end())
                    InheritPilotBlocks(parent->second, &refs);
            }
            else if (reader->IsValue("evade_dodge_id"))
                refs.EvadeDodge.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_id"))
                refs.EvadeBreak.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_head_toward_id"))
                refs.BuzzHeadToward.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_pass_by_id"))
                refs.BuzzPassBy.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("trail_id"))
                refs.Trail.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("strafe_id"))
                refs.Strafe.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("engine_kill_id"))
                refs.EngineKill.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("repair_id"))
                refs.Repair.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("gun_id"))
                refs.Gun.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("mine_id"))
                refs.Mine.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("missile_id"))
                refs.Missile.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("damage_reaction_id"))
                refs.DamageReaction.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("missile_reaction_id"))
                refs.MissileReaction.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("countermeasure_id"))
                refs.Countermeasure.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("formation_id"))
                refs.Formation.ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("job_id"))
                refs.Job.ID = CreateID(reader->GetValueString());
        }

        if (!nickname.IsEmpty())
            s_Pilots.insert(std::make_pair(nickname.ID, refs));
    }
} // namespace

// Retail: 0x06f3d400
void __cdecl LoadPilotPersonalities(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("EvadeDodgeBlock"))
            LoadBlock(reader, LoadEvadeDodgeBlock, &s_EvadeDodgeBlocks);
        else if (reader->IsHeader("EvadeBreakBlock"))
            LoadBlock(reader, LoadEvadeBreakBlock, &s_EvadeBreakBlocks);
        else if (reader->IsHeader("BuzzHeadTowardBlock"))
            LoadBlock(reader, LoadBuzzHeadTowardBlock, &s_BuzzHeadTowardBlocks);
        else if (reader->IsHeader("BuzzPassByBlock"))
            LoadBlock(reader, LoadBuzzPassByBlock, &s_BuzzPassByBlocks);
        else if (reader->IsHeader("TrailBlock"))
            LoadBlock(reader, LoadTrailBlock, &s_TrailBlocks);
        else if (reader->IsHeader("StrafeBlock"))
            LoadBlock(reader, LoadStrafeBlock, &s_StrafeBlocks);
        else if (reader->IsHeader("EngineKillBlock"))
            LoadBlock(reader, LoadEngineKillBlock, &s_EngineKillBlocks);
        else if (reader->IsHeader("RepairBlock"))
            LoadBlock(reader, LoadRepairBlock, &s_RepairBlocks);
        else if (reader->IsHeader("GunBlock"))
            LoadBlock(reader, LoadGunBlock, &s_GunBlocks);
        else if (reader->IsHeader("MineBlock"))
            LoadBlock(reader, LoadMineBlock, &s_MineBlocks);
        else if (reader->IsHeader("MissileBlock"))
            LoadBlock(reader, LoadMissileBlock, &s_MissileBlocks);
        else if (reader->IsHeader("DamageReactionBlock"))
            LoadBlock(reader, LoadDamageReactionBlock, &s_DamageReactionBlocks);
        else if (reader->IsHeader("MissileReactionBlock"))
            LoadBlock(reader, LoadMissileReactionBlock, &s_MissileReactionBlocks);
        else if (reader->IsHeader("CountermeasureBlock"))
            LoadBlock(reader, LoadCountermeasureBlock, &s_CountermeasureBlocks);
        else if (reader->IsHeader("FormationBlock"))
            LoadBlock(reader, LoadFormationBlock, &s_FormationBlocks);
        else if (reader->IsHeader("JobBlock"))
            LoadBlock(reader, LoadJobBlock, &s_JobBlocks);
        else if (reader->IsHeader("Pilot"))
            LoadPilot(reader);
    }
}

// Retail: 0x06f3a040
void __cdecl ClearPilotPersonalities()
{
    s_EvadeDodgeBlocks.clear();
    s_EvadeBreakBlocks.clear();
    s_BuzzHeadTowardBlocks.clear();
    s_BuzzPassByBlocks.clear();
    s_TrailBlocks.clear();
    s_StrafeBlocks.clear();
    s_EngineKillBlocks.clear();
    s_RepairBlocks.clear();
    s_GunBlocks.clear();
    s_MineBlocks.clear();
    s_MissileBlocks.clear();
    s_DamageReactionBlocks.clear();
    s_MissileReactionBlocks.clear();
    s_CountermeasureBlocks.clear();
    s_FormationBlocks.clear();
    s_JobBlocks.clear();
    s_Pilots.clear();
}

// force_attack_formation stays as it is when the job does not have the key.
// Retail: 0x06f3df10
bool __cdecl ApplyPilotJob(IDString const* jobID, pub::AI::Personality* outPersonality)
{
    if (jobID->IsEmpty())
        return false;

    std::map<unsigned int, Personality::JobStruct>::iterator found = s_JobBlocks.find(jobID->ID);
    if (found == s_JobBlocks.end())
        return false;

    Personality::JobStruct job = found->second;
    if (job.ForceAttackFormationSet == 0)
        job.ForceAttackFormation = outPersonality->JobParams.ForceAttackFormation;
    outPersonality->JobParams = job;
    return true;
}

bool IsPilotKnown(unsigned int pilotID)
{
    return s_Pilots.count(pilotID) != 0;
}

// Blocks that are unknown leave the personality as it is. The job of the inherited pilot comes
// before the pilot's own.
// Retail: 0x06f3e020
bool __cdecl GetPilotPersonality(unsigned int pilotID, pub::AI::Personality* outPersonality)
{
    std::map<unsigned int, PilotRefs>::iterator pilot = s_Pilots.find(pilotID);
    if (pilot == s_Pilots.end())
        return false;

    PilotRefs refs = pilot->second;

    ApplyBlock(s_EvadeDodgeBlocks, refs.EvadeDodge, &outPersonality->EvadeDodgeParams);
    ApplyBlock(s_EvadeBreakBlocks, refs.EvadeBreak, &outPersonality->EvadeBreakParams);
    ApplyBlock(s_BuzzHeadTowardBlocks, refs.BuzzHeadToward, &outPersonality->BuzzHeadParams);
    ApplyBlock(s_BuzzPassByBlocks, refs.BuzzPassBy, &outPersonality->BuzzPassParams);
    ApplyBlock(s_TrailBlocks, refs.Trail, &outPersonality->TrailParams);
    ApplyBlock(s_StrafeBlocks, refs.Strafe, &outPersonality->StrafeParams);
    ApplyBlock(s_EngineKillBlocks, refs.EngineKill, &outPersonality->EngineKillParams);
    ApplyBlock(s_RepairBlocks, refs.Repair, &outPersonality->RepairParams);
    ApplyBlock(s_GunBlocks, refs.Gun, &outPersonality->GunParams);
    ApplyBlock(s_MineBlocks, refs.Mine, &outPersonality->MineParams);
    ApplyBlock(s_MissileBlocks, refs.Missile, &outPersonality->MissileParams);
    ApplyBlock(s_DamageReactionBlocks, refs.DamageReaction, &outPersonality->DamageReaction);
    ApplyBlock(s_MissileReactionBlocks, refs.MissileReaction, &outPersonality->MissileReaction);
    ApplyBlock(s_CountermeasureBlocks, refs.Countermeasure, &outPersonality->CMParams);
    ApplyBlock(s_FormationBlocks, refs.Formation, &outPersonality->FormationParams);

    if (refs.Job.IsEmpty())
        return true;

    if (!refs.Inherit.IsEmpty())
    {
        std::map<unsigned int, PilotRefs>::iterator parent = s_Pilots.find(refs.Inherit.ID);
        if (parent != s_Pilots.end())
        {
            PilotRefs parentRefs = parent->second;
            ApplyPilotJob(&parentRefs.Job, outPersonality);
        }
    }
    ApplyPilotJob(&refs.Job, outPersonality);
    return true;
}

// Retail: 0x06f3dfd0
bool __cdecl GetPilotPersonalityWithJob(unsigned int pilotID, IDString const* jobID,
                                        pub::AI::Personality* outPersonality)
{
    if (!GetPilotPersonality(pilotID, outPersonality))
        return false;
    if (jobID->IsEmpty())
        return true;
    return ApplyPilotJob(jobID, outPersonality);
}
