// The constants of constants.ini with their defaults, and the reader of the file.
//
// Retail: Common.dll, Common\Constants.cpp.

#include "Common/Constants.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "INI/CommonFileNames.h"

#include <algorithm>
#include <variant>
#include <vector>

namespace
{
    // A value in degrees that is stored in radians.
    struct AngleDest
    {
        float* Radians;
    };

    // The type of Dest decides how the value is read. std::monostate: the key is known but not used.
    struct ConstantKey
    {
        const char* Name;
        std::variant<std::monostate, float*, double*, int*, IDString*, Vector*, AngleDest> Dest;
    };

    struct ConstantSection
    {
        const char* Header;
        std::vector<ConstantKey> Keys;
    };

    void SetConstant(INIReader&, std::monostate) {}
    void SetConstant(INIReader& reader, float* dest) { *dest = reader.GetValueFloat(0); }
    void SetConstant(INIReader& reader, double* dest) { *dest = reader.ValueNum(0); }
    // The value is truncated without a rounding to float.
    void SetConstant(INIReader& reader, int* dest) { *dest = (int)reader.ValueNum(0); }
    void SetConstant(INIReader& reader, IDString* dest) { dest->ID = CreateID(reader.GetValueString()); }
    void SetConstant(INIReader& reader, Vector* dest) { *dest = reader.GetVector(); }
    void SetConstant(INIReader& reader, AngleDest dest)
    {
        *dest.Radians = reader.GetValueFloat(0) * DEGREES_TO_RADIANS_FLOAT;
    }

    void ReadSection(INIReader& reader, const std::vector<ConstantKey>& keys)
    {
        while (reader.ReadValue())
        {
            const auto key = std::find_if(keys.begin(), keys.end(),
                [&reader](const ConstantKey& candidate) { return reader.IsValue(candidate.Name); });
            if (key != keys.end())
                std::visit([&reader](auto dest) { SetConstant(reader, dest); }, key->Dest);
        }
    }
} // namespace

GameConsts g_GameConsts;
EngineEquipConsts g_EngineEquipConsts;
ShieldEquipConsts g_ShieldEquipConsts;
ThrusterEquipConsts g_ThrusterEquipConsts;
PhySysConsts g_PhySysConsts;
CommConsts g_CommConsts;

// False when the file cannot be opened.
// Retail: 0x06304990
bool __cdecl ReadConstants(const char* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return false;
    reader.WarnUnknownNames(CONSTANTS_NAMES);

    const ConstantSection sections[] = {
        {"Constants",
         {
             {"TestString", {}},
             {"TestValue", {}},
             {"COLLISION_DAMAGE_FACTOR", &g_GameConsts.CollisionDamageFactor},
             {"LOOT_OWNER_SAFE_TIME", &g_GameConsts.LootOwnerSafeTime},
             {"LOOT_UNSEEN_LIFE_TIME", &g_GameConsts.LootUnseenLifeTime},
             {"LOOT_UNSEEN_RADIUS", &g_GameConsts.LootUnseenRadius},
             {"MUSIC_CROSS_FADE_DELAY", &g_GameConsts.MusicCrossFadeDelay},
             {"JETTISONED_CARGO_VELOCITY", &g_GameConsts.JettisonedCargoVelocity},
             {"MUZZLE_CONE_ANGLE", AngleDest{&g_GameConsts.MuzzleConeAngle}},
             {"FIRE_FAILED_DELAY", &g_GameConsts.FireFailedDelay},
             {"PLAYER_COLLISION_GROUP_HIT_PTS_SCALE", &g_GameConsts.PlayerCollisionGroupHitPtsScale},
             {"PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE", &g_GameConsts.PlayerAttachedEquipHitPtsScale},
             {"SND_CARGO_JETTISONED", &g_GameConsts.SndCargoJettisoned},
             {"FIRE_FAILED_SOUND", &g_GameConsts.FireFailedSound},
             {"MAX_PLAYER_AMMO", &g_GameConsts.MaxPlayerAmmo},
         }},
        {"EngineEquipConsts",
         {
             {"CRUISING_SPEED", &g_EngineEquipConsts.CruisingSpeed},
             {"CRUISE_ACCEL_TIME", &g_EngineEquipConsts.CruiseAccelTime},
             {"CRUISE_DRAG", &g_EngineEquipConsts.CruiseDrag},
             {"CRUISE_DISRUPT_TIME", &g_EngineEquipConsts.CruiseDisruptTime},
             {"MAX_DELTA_FX_THROTTLE", &g_EngineEquipConsts.MaxDeltaFXThrottle},
             {"MAX_ENGINE_FX_THROTTLE", &g_EngineEquipConsts.MaxEngineFXThrottle},
             {"THROTTLE_STEADY_TIME", &g_EngineEquipConsts.ThrottleSteadyTime},
             {"THROTTLE_ATTEN_MOD_RANGE", &g_EngineEquipConsts.ThrottleAttenModRange},
             {"DELTA_THROTTLE_ATTEN_MOD_CHANGING", &g_EngineEquipConsts.DeltaThrottleAttenModChanging},
             {"DELTA_THROTTLE_ATTEN_MOD_STEADY", &g_EngineEquipConsts.DeltaThrottleAttenModSteady},
             {"CRUISE_STEADY_TIME", &g_EngineEquipConsts.CruiseSteadyTime},
             {"DELTA_CRUISE_ATTEN_MOD_STEADY", &g_EngineEquipConsts.DeltaCruiseAttenModSteady},
             {"CRUISE_ATTEN_MOD_RANGE", &g_EngineEquipConsts.CruiseAttenModRange},
         }},
        {"ShieldEquipConsts",
         {
             {"HULL_DAMAGE_FACTOR", &g_ShieldEquipConsts.HullDamageFactor},
         }},
        {"ThrusterEquipConsts",
         {
             {"MAX_VOLUME_FORCE", &g_ThrusterEquipConsts.MaxVolumeForce},
             {"MIN_VOLUME_FORCE", &g_ThrusterEquipConsts.MinVolumeForce},
             {"INSIDE_CONE_ANGLE", &g_ThrusterEquipConsts.InsideConeAngle},
             {"OUTSIDE_CONE_ANGLE", &g_ThrusterEquipConsts.OutsideConeAngle},
             {"OUTSIDE_CONE_ATTENUATION", &g_ThrusterEquipConsts.OutsideConeAttenuation},
             {"INTERIOR_SOUND_NAME", &g_ThrusterEquipConsts.InteriorSoundName},
             {"EXTERIOR_SOUND_NAME", &g_ThrusterEquipConsts.ExteriorSoundName},
         }},
        {"PhySysConsts",
         {
             {"PHYSICAL_SIM_RATE", &g_PhySysConsts.PhysicalSimRate},
             {"ANOM_LIMITS_MAX_VELOCITY", &g_PhySysConsts.AnomLimitsMaxVelocity},
             {"ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI", &g_PhySysConsts.AnomLimitsMaxAngularVelocityPerPsi},
             {"RMGR_LOOK_AHEAD_TIME_WORLD", &g_PhySysConsts.RmgrLookAheadTimeWorld},
             {"RMGR_LOOK_AHEAD_MAX_RADIUS_WORLD", &g_PhySysConsts.RmgrLookAheadMaxRadiusWorld},
             {"RMGR_LOOK_AHEAD_MIN_DISTANCE_WORLD", &g_PhySysConsts.RmgrLookAheadMinDistanceWorld},
             {"RMGR_LOOK_AHEAD_MAX_DISTANCE_WORLD", &g_PhySysConsts.RmgrLookAheadMaxDistanceWorld},
             {"RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD", &g_PhySysConsts.RmgrLookAheadMinSecondsWorld},
             {"RMGR_LOOK_AHEAD_TIME_INTRA", &g_PhySysConsts.RmgrLookAheadTimeIntra},
             {"RMGR_LOOK_AHEAD_MAX_RADIUS_INTRA", &g_PhySysConsts.RmgrLookAheadMaxRadiusIntra},
             {"RMGR_LOOK_AHEAD_MIN_DISTANCE_INTRA", &g_PhySysConsts.RmgrLookAheadMinDistanceIntra},
             {"RMGR_LOOK_AHEAD_MAX_DISTANCE_INTRA", &g_PhySysConsts.RmgrLookAheadMaxDistanceIntra},
             {"RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA", &g_PhySysConsts.RmgrLookAheadMinSecondsIntra},
             {"DEFAULT_LINEAR_DAMPING", &g_PhySysConsts.DefaultLinearDamping},
             {"GOLEM_CHILD_MASS", &g_PhySysConsts.GolemChildMass},
             {"GOLEM_CHILD_LINEAR_DAMP", &g_PhySysConsts.GolemChildLinearDamp},
             {"GOLEM_MAX_DELTA_POSITION", &g_PhySysConsts.GolemMaxDeltaPosition},
             {"GOLEM_DELTA_ORIENTATION", &g_PhySysConsts.GolemDeltaOrientation},
             {"GOLEM_MAX_TORQUE", &g_PhySysConsts.GolemMaxTorque},
             {"GOLEM_FORCE_FACTOR", &g_PhySysConsts.GolemForceFactor},
             {"GOLEM_DAMP_FACTOR", &g_PhySysConsts.GolemDampFactor},
             {"GOLEM_TORQUE_FACTOR", &g_PhySysConsts.GolemTorqueFactor},
             {"GOLEM_ANGULAR_DAMP_FACTOR", &g_PhySysConsts.GolemAngularDampFactor},
             {"RC_MAX_DELTA_POSITION", &g_PhySysConsts.RcMaxDeltaPosition},
             {"RC_MAX_DELTA_ORIENTATION", &g_PhySysConsts.RcMaxDeltaOrientation},
             {"DEFAULT_ANGULAR_DAMPING", &g_PhySysConsts.DefaultAngularDamping},
             {"GOLEM_CHILD_ANGULAR_DAMP", &g_PhySysConsts.GolemChildAngularDamp},
             {"GOLEM_MAX_TRANSLATION_FORCE", &g_PhySysConsts.GolemMaxTranslationForce},
             {"MATERIAL_FRICTION", &g_PhySysConsts.MaterialFriction},
             {"MATERIAL_ELASTICITY", &g_PhySysConsts.MaterialElasticity},
             {"MIN_TIME_BETWEEN_COLLISIONS", &g_PhySysConsts.MinTimeBetweenCollisions},
             {"MAX_SPAWNED_MINDIST_COUNT", &g_PhySysConsts.MaxSpawnedMindistCount},
         }},
        {"CommConsts",
         {
             {"COMM_PLAYER_FAR_DIST", &g_CommConsts.CommPlayerFarDist},
             {"COMM_PLAYER_FAR_DIST_ATTEN", &g_CommConsts.CommPlayerFarDistAtten},
             {"CHATTER_MAX_DIST", &g_CommConsts.ChatterMaxDist},
             {"CHATTER_MAX_DIST_ATTEN", &g_CommConsts.ChatterMaxDistAtten},
             {"CHATTER_START_ATTEN", &g_CommConsts.ChatterStartAtten},
             {"WALLA_MAX_DIST", &g_CommConsts.WallaMaxDist},
             {"WALLA_MAX_DIST_ATTEN", &g_CommConsts.WallaMaxDistAtten},
             {"WALLA_START_ATTEN", &g_CommConsts.WallaStartAtten},
             {"COMM_CONFLICT_PRIORITY_CUTOFF", &g_CommConsts.CommConflictPriorityCutoff},
             {"WALLA_PRIORITY_CUTOFF", &g_CommConsts.WallaPriorityCutoff},
         }},
    };

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("CollisionConsts"))
        {
            Collision::Load(reader);
            continue;
        }
        for (const ConstantSection& section : sections)
        {
            if (reader.IsHeader(section.Header))
            {
                ReadSection(reader, section.Keys);
                break;
            }
        }
    }

    return true;
}
