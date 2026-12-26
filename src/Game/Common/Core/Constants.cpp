// The constants of constants.ini with their defaults, and the reader of the file.
//
// Retail: Common.dll, Common\Constants.cpp.

#include "Common/Constants.h"
#include "Archetypes/GoodsInternal.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

#include <algorithm>
#include <variant>
#include <vector>

using CmnGoods::PATH_CHARS;

// Types and helpers local to this file.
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
            else
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown Constant definition: %s",
                      __FILE__, __LINE__, reader.GetLinePtr());
        }
    }
} // namespace

float g_CollisionDamageFactor = 0.25f;
float g_LootOwnerSafeTime = 1.0f;
float g_LootUnseenLifeTime = 60.0f;
float g_LootUnseenRadius = 2500.0f;
float g_JettisonedCargoVelocity = 10.0f;
float g_MusicCrossFadeDelay = 30.0f;
float g_CommPlayerFarDist = 2000.0f;
float g_CommPlayerFarDistAtten = -15.0f;
float g_ChatterMaxDist = 2000.0f;
float g_ChatterStartAtten = -5.0f;
float g_ChatterMaxDistAtten = -20.0f;
int g_CommConflictPriorityCutoff = -2;
float g_WallaMaxDist = 2500.0f;
float g_WallaMaxDistAtten = -26.0f;
float g_WallaStartAtten = -8.0f;
int g_WallaPriorityCutoff = -4;
float g_MuzzleConeAngle = 90.0f * DEGREES_TO_RADIANS_FLOAT;
float g_FireFailedDelay = 1.0f;
float g_PlayerCollisionGroupHitPtsScale = 1.0f;
float g_PlayerAttachedEquipHitPtsScale = 1.0f;
int g_MaxPlayerAmmo = 50;

namespace EngineEquipConsts
{
    float g_CruisingSpeed = 300.0f;
    float g_CruiseAccelTime = 5.0f;
    float g_CruiseDrag = 3.0f;
    float g_CruiseDisruptTime = 0.0f;
    float g_MaxDeltaFXThrottle = 0.1f;
    float g_MaxEngineFXThrottle = 0.9f;
    float g_ThrottleSteadyTime = 0.0f;
    float g_ThrottleAttenModRange = 0.0f;
    float g_DeltaThrottleAttenModChanging = 0.0f;
    float g_DeltaThrottleAttenModSteady = 0.0f;
    float g_CruiseSteadyTime = 0.0f;
    float g_DeltaCruiseAttenModSteady = 0.0f;
    float g_CruiseAttenModRange = 0.0f;
}

namespace ShieldEquipConsts
{
    float g_HullDamageFactor = 1.0f;
}

namespace ThrusterEquipConsts
{
    IDString g_InteriorSoundName = {CreateID("interior_thruster_sound")};
    IDString g_ExteriorSoundName = {CreateID("exterior_thruster_sound")};
    float g_MaxVolumeForce = 20000.0f;
    float g_MinVolumeForce = 5000.0f;
    float g_InsideConeAngle = 60.0f;
    float g_OutsideConeAngle = 220.0f;
    float g_OutsideConeAttenuation = -10.0f;
}

namespace PhySys
{
    float g_PhysicalSimRate = 16.0f;
    int g_MaxSpawnedMindistCount = 100;
    float g_AnomLimitsMaxVelocity = 1000.0f;
    float g_AnomLimitsMaxAngularVelocityPerPsi = 0.94247788f;
    double g_MaterialFriction = 0.1;
    double g_MaterialElasticity = 0.9;
    double g_MinTimeBetweenCollisions = 0.5;
    float g_RmgrLookAheadTimeWorld = 1.0f;
    float g_RmgrLookAheadMaxRadiusWorld = 5.0f;
    float g_RmgrLookAheadMinDistanceWorld = 100.0f;
    float g_RmgrLookAheadMaxDistanceWorld = 1000.0f;
    float g_RmgrLookAheadMinSecondsWorld = (float)((double)2.1f / g_PhysicalSimRate);
    float g_RmgrLookAheadTimeIntra = 0.5f;
    float g_RmgrLookAheadMaxRadiusIntra = 0.89999998f;
    float g_RmgrLookAheadMinDistanceIntra = 5.0f;
    float g_RmgrLookAheadMaxDistanceIntra = 50.0f;
    float g_RmgrLookAheadMinSecondsIntra = (float)((double)2.1f / g_PhysicalSimRate);
}

// A key that the block does not know is logged. False when the file cannot be opened.
// Retail: 0x06304990
bool __cdecl ReadConstants(const char* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return false;

    const ConstantSection sections[] = {
        {"Constants",
         {
             {"TestString", {}},
             {"TestValue", {}},
             {"COLLISION_DAMAGE_FACTOR", &g_CollisionDamageFactor},
             {"LOOT_OWNER_SAFE_TIME", &g_LootOwnerSafeTime},
             {"LOOT_UNSEEN_LIFE_TIME", &g_LootUnseenLifeTime},
             {"LOOT_UNSEEN_RADIUS", &g_LootUnseenRadius},
             {"MUSIC_CROSS_FADE_DELAY", &g_MusicCrossFadeDelay},
             {"JETTISONED_CARGO_VELOCITY", &g_JettisonedCargoVelocity},
             {"MUZZLE_CONE_ANGLE", AngleDest{&g_MuzzleConeAngle}},
             {"FIRE_FAILED_DELAY", &g_FireFailedDelay},
             {"PLAYER_COLLISION_GROUP_HIT_PTS_SCALE", &g_PlayerCollisionGroupHitPtsScale},
             {"PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE", &g_PlayerAttachedEquipHitPtsScale},
             {"SND_CARGO_JETTISONED", &g_SndCargoJettisoned},
             {"FIRE_FAILED_SOUND", &g_FireFailedSound},
             {"MAX_PLAYER_AMMO", &g_MaxPlayerAmmo},
         }},
        {"EngineEquipConsts",
         {
             {"CRUISING_SPEED", &EngineEquipConsts::g_CruisingSpeed},
             {"CRUISE_ACCEL_TIME", &EngineEquipConsts::g_CruiseAccelTime},
             {"CRUISE_DRAG", &EngineEquipConsts::g_CruiseDrag},
             {"CRUISE_DISRUPT_TIME", &EngineEquipConsts::g_CruiseDisruptTime},
             {"MAX_DELTA_FX_THROTTLE", &EngineEquipConsts::g_MaxDeltaFXThrottle},
             {"MAX_ENGINE_FX_THROTTLE", &EngineEquipConsts::g_MaxEngineFXThrottle},
             {"THROTTLE_STEADY_TIME", &EngineEquipConsts::g_ThrottleSteadyTime},
             {"THROTTLE_ATTEN_MOD_RANGE", &EngineEquipConsts::g_ThrottleAttenModRange},
             {"DELTA_THROTTLE_ATTEN_MOD_CHANGING", &EngineEquipConsts::g_DeltaThrottleAttenModChanging},
             {"DELTA_THROTTLE_ATTEN_MOD_STEADY", &EngineEquipConsts::g_DeltaThrottleAttenModSteady},
             {"CRUISE_STEADY_TIME", &EngineEquipConsts::g_CruiseSteadyTime},
             {"DELTA_CRUISE_ATTEN_MOD_STEADY", &EngineEquipConsts::g_DeltaCruiseAttenModSteady},
             {"CRUISE_ATTEN_MOD_RANGE", &EngineEquipConsts::g_CruiseAttenModRange},
         }},
        {"ShieldEquipConsts",
         {
             {"HULL_DAMAGE_FACTOR", &ShieldEquipConsts::g_HullDamageFactor},
         }},
        {"ThrusterEquipConsts",
         {
             {"MAX_VOLUME_FORCE", &ThrusterEquipConsts::g_MaxVolumeForce},
             {"MIN_VOLUME_FORCE", &ThrusterEquipConsts::g_MinVolumeForce},
             {"INSIDE_CONE_ANGLE", &ThrusterEquipConsts::g_InsideConeAngle},
             {"OUTSIDE_CONE_ANGLE", &ThrusterEquipConsts::g_OutsideConeAngle},
             {"OUTSIDE_CONE_ATTENUATION", &ThrusterEquipConsts::g_OutsideConeAttenuation},
             {"INTERIOR_SOUND_NAME", &ThrusterEquipConsts::g_InteriorSoundName},
             {"EXTERIOR_SOUND_NAME", &ThrusterEquipConsts::g_ExteriorSoundName},
         }},
        {"PhySysConsts",
         {
             {"PHYSICAL_SIM_RATE", &PhySys::g_PhysicalSimRate},
             {"ANOM_LIMITS_MAX_VELOCITY", &PhySys::g_AnomLimitsMaxVelocity},
             {"ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI", &PhySys::g_AnomLimitsMaxAngularVelocityPerPsi},
             {"RMGR_LOOK_AHEAD_TIME_WORLD", &PhySys::g_RmgrLookAheadTimeWorld},
             {"RMGR_LOOK_AHEAD_MAX_RADIUS_WORLD", &PhySys::g_RmgrLookAheadMaxRadiusWorld},
             {"RMGR_LOOK_AHEAD_MIN_DISTANCE_WORLD", &PhySys::g_RmgrLookAheadMinDistanceWorld},
             {"RMGR_LOOK_AHEAD_MAX_DISTANCE_WORLD", &PhySys::g_RmgrLookAheadMaxDistanceWorld},
             {"RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD", &PhySys::g_RmgrLookAheadMinSecondsWorld},
             {"RMGR_LOOK_AHEAD_TIME_INTRA", &PhySys::g_RmgrLookAheadTimeIntra},
             {"RMGR_LOOK_AHEAD_MAX_RADIUS_INTRA", &PhySys::g_RmgrLookAheadMaxRadiusIntra},
             {"RMGR_LOOK_AHEAD_MIN_DISTANCE_INTRA", &PhySys::g_RmgrLookAheadMinDistanceIntra},
             {"RMGR_LOOK_AHEAD_MAX_DISTANCE_INTRA", &PhySys::g_RmgrLookAheadMaxDistanceIntra},
             {"RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA", &PhySys::g_RmgrLookAheadMinSecondsIntra},
             {"DEFAULT_LINEAR_DAMPING", &PhySys::g_DefaultLinearDamping},
             {"GOLEM_CHILD_MASS", &PhySys::g_GolemChildMass},
             {"GOLEM_CHILD_LINEAR_DAMP", &PhySys::g_GolemChildLinearDamp},
             {"GOLEM_MAX_DELTA_POSITION", &PhySys::g_GolemMaxDeltaPosition},
             {"GOLEM_DELTA_ORIENTATION", &PhySys::g_GolemDeltaOrientation},
             {"GOLEM_MAX_TORQUE", &PhySys::g_GolemMaxTorque},
             {"GOLEM_FORCE_FACTOR", &PhySys::g_GolemForceFactor},
             {"GOLEM_DAMP_FACTOR", &PhySys::g_GolemDampFactor},
             {"GOLEM_TORQUE_FACTOR", &PhySys::g_GolemTorqueFactor},
             {"GOLEM_ANGULAR_DAMP_FACTOR", &PhySys::g_GolemAngularDampFactor},
             {"RC_MAX_DELTA_POSITION", &PhySys::g_RcMaxDeltaPosition},
             {"RC_MAX_DELTA_ORIENTATION", &PhySys::g_RcMaxDeltaOrientation},
             {"DEFAULT_ANGULAR_DAMPING", &PhySys::g_DefaultAngularDamping},
             {"GOLEM_CHILD_ANGULAR_DAMP", &PhySys::g_GolemChildAngularDamp},
             {"GOLEM_MAX_TRANSLATION_FORCE", &PhySys::g_GolemMaxTranslationForce},
             {"MATERIAL_FRICTION", &PhySys::g_MaterialFriction},
             {"MATERIAL_ELASTICITY", &PhySys::g_MaterialElasticity},
             {"MIN_TIME_BETWEEN_COLLISIONS", &PhySys::g_MinTimeBetweenCollisions},
             {"MAX_SPAWNED_MINDIST_COUNT", &PhySys::g_MaxSpawnedMindistCount},
         }},
        {"CommConsts",
         {
             {"COMM_PLAYER_FAR_DIST", &g_CommPlayerFarDist},
             {"COMM_PLAYER_FAR_DIST_ATTEN", &g_CommPlayerFarDistAtten},
             {"CHATTER_MAX_DIST", &g_ChatterMaxDist},
             {"CHATTER_MAX_DIST_ATTEN", &g_ChatterMaxDistAtten},
             {"CHATTER_START_ATTEN", &g_ChatterStartAtten},
             {"WALLA_MAX_DIST", &g_WallaMaxDist},
             {"WALLA_MAX_DIST_ATTEN", &g_WallaMaxDistAtten},
             {"WALLA_START_ATTEN", &g_WallaStartAtten},
             {"COMM_CONFLICT_PRIORITY_CUTOFF", &g_CommConflictPriorityCutoff},
             {"WALLA_PRIORITY_CUTOFF", &g_WallaPriorityCutoff},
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
