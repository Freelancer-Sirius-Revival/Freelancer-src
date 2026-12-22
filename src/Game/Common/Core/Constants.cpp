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

#include <cstring>

using CmnGoods::PATH_CHARS;

// Types and helpers local to this file.
namespace
{
    struct FloatKey
    {
        char const* Name;
        float* Dest;
    };

    struct UintKey
    {
        char const* Name;
        unsigned* Dest;
    };

    struct IntKey
    {
        char const* Name;
        int* Dest;
    };

    struct DoubleKey
    {
        char const* Name;
        double* Dest;
    };

    bool ApplyFloatKey(INIReader& reader, FloatKey const* keys, unsigned count)
    {
        for (unsigned index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    *keys[index].Dest = reader.GetValueFloat(0);
                return true;
            }
        }
        return false;
    }

    bool ApplyUintCreateID(INIReader& reader, UintKey const* keys, unsigned count)
    {
        for (unsigned index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    *keys[index].Dest = CreateID(reader.GetValueString());
                return true;
            }
        }
        return false;
    }

    // The value is truncated without a rounding to float.
    bool ApplyIntFtol(INIReader& reader, IntKey const* keys, unsigned count)
    {
        for (unsigned index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    *keys[index].Dest = (int)reader.ValueNum(0);
                return true;
            }
        }
        return false;
    }

    bool ApplyDoubleKey(INIReader& reader, DoubleKey const* keys, unsigned count)
    {
        for (unsigned index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    *keys[index].Dest = reader.ValueNum(0);
                return true;
            }
        }
        return false;
    }

    void DumpUnknownConstant(INIReader& reader, int line)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown Constant definition: %s",
              __FILE__, line, reader.GetLinePtr());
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
float g_MuzzleConeAngle = 90.0f;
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
bool __cdecl ReadConstants(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return false;

    FloatKey constantsFloats[] = {
        {"TestValue", nullptr},
        {"COLLISION_DAMAGE_FACTOR", &g_CollisionDamageFactor},
        {"LOOT_OWNER_SAFE_TIME", &g_LootOwnerSafeTime},
        {"LOOT_UNSEEN_LIFE_TIME", &g_LootUnseenLifeTime},
        {"LOOT_UNSEEN_RADIUS", &g_LootUnseenRadius},
        {"MUSIC_CROSS_FADE_DELAY", &g_MusicCrossFadeDelay},
        {"JETTISONED_CARGO_VELOCITY", &g_JettisonedCargoVelocity},
        {"MUZZLE_CONE_ANGLE", &g_MuzzleConeAngle},
        {"FIRE_FAILED_DELAY", &g_FireFailedDelay},
        {"PLAYER_COLLISION_GROUP_HIT_PTS_SCALE", &g_PlayerCollisionGroupHitPtsScale},
        {"PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE", &g_PlayerAttachedEquipHitPtsScale},
    };
    UintKey constantsIDs[] = {
        {"SND_CARGO_JETTISONED", &g_SndCargoJettisoned.ID},
        {"FIRE_FAILED_SOUND", &g_FireFailedSound.ID},
    };
    IntKey constantsInts[] = {
        {"MAX_PLAYER_AMMO", &g_MaxPlayerAmmo},
    };

    FloatKey engineFloats[] = {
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
    };

    FloatKey shieldFloats[] = {
        {"HULL_DAMAGE_FACTOR", &ShieldEquipConsts::g_HullDamageFactor},
    };

    FloatKey thrusterFloats[] = {
        {"MAX_VOLUME_FORCE", &ThrusterEquipConsts::g_MaxVolumeForce},
        {"MIN_VOLUME_FORCE", &ThrusterEquipConsts::g_MinVolumeForce},
        {"INSIDE_CONE_ANGLE", &ThrusterEquipConsts::g_InsideConeAngle},
        {"OUTSIDE_CONE_ANGLE", &ThrusterEquipConsts::g_OutsideConeAngle},
        {"OUTSIDE_CONE_ATTENUATION", &ThrusterEquipConsts::g_OutsideConeAttenuation},
    };
    UintKey thrusterIDs[] = {
        {"INTERIOR_SOUND_NAME", &ThrusterEquipConsts::g_InteriorSoundName.ID},
        {"EXTERIOR_SOUND_NAME", &ThrusterEquipConsts::g_ExteriorSoundName.ID},
    };

    FloatKey phyFloats[] = {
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
    };
    DoubleKey phyDoubles[] = {
        {"MATERIAL_FRICTION", &PhySys::g_MaterialFriction},
        {"MATERIAL_ELASTICITY", &PhySys::g_MaterialElasticity},
        {"MIN_TIME_BETWEEN_COLLISIONS", &PhySys::g_MinTimeBetweenCollisions},
    };
    IntKey phyInts[] = {
        {"MAX_SPAWNED_MINDIST_COUNT", &PhySys::g_MaxSpawnedMindistCount},
    };

    FloatKey commFloats[] = {
        {"COMM_PLAYER_FAR_DIST", &g_CommPlayerFarDist},
        {"COMM_PLAYER_FAR_DIST_ATTEN", &g_CommPlayerFarDistAtten},
        {"CHATTER_MAX_DIST", &g_ChatterMaxDist},
        {"CHATTER_MAX_DIST_ATTEN", &g_ChatterMaxDistAtten},
        {"CHATTER_START_ATTEN", &g_ChatterStartAtten},
        {"WALLA_MAX_DIST", &g_WallaMaxDist},
        {"WALLA_MAX_DIST_ATTEN", &g_WallaMaxDistAtten},
        {"WALLA_START_ATTEN", &g_WallaStartAtten},
    };
    IntKey commInts[] = {
        {"COMM_CONFLICT_PRIORITY_CUTOFF", &g_CommConflictPriorityCutoff},
        {"WALLA_PRIORITY_CUTOFF", &g_WallaPriorityCutoff},
    };

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Constants"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("TestString"))
                    continue;

                if (ApplyFloatKey(reader, constantsFloats, sizeof(constantsFloats) / sizeof(constantsFloats[0])))
                    continue;
                if (ApplyUintCreateID(reader, constantsIDs, sizeof(constantsIDs) / sizeof(constantsIDs[0])))
                    continue;
                if (ApplyIntFtol(reader, constantsInts, sizeof(constantsInts) / sizeof(constantsInts[0])))
                    continue;
                DumpUnknownConstant(reader, __LINE__);
            }
        }
        else if (reader.IsHeader("EngineEquipConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyFloatKey(reader, engineFloats, sizeof(engineFloats) / sizeof(engineFloats[0])))
                    continue;
                DumpUnknownConstant(reader, __LINE__);
            }
        }
        else if (reader.IsHeader("ShieldEquipConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyFloatKey(reader, shieldFloats, sizeof(shieldFloats) / sizeof(shieldFloats[0])))
                    continue;
                DumpUnknownConstant(reader, __LINE__);
            }
        }
        else if (reader.IsHeader("ThrusterEquipConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyUintCreateID(reader, thrusterIDs, sizeof(thrusterIDs) / sizeof(thrusterIDs[0])))
                    continue;
                if (ApplyFloatKey(reader, thrusterFloats, sizeof(thrusterFloats) / sizeof(thrusterFloats[0])))
                    continue;
                DumpUnknownConstant(reader, __LINE__);
            }
        }
        else if (reader.IsHeader("PhySysConsts"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("DEFAULT_ANGULAR_DAMPING"))
                {
                    PhySys::g_DefaultAngularDamping = reader.GetVector();
                    continue;
                }
                if (reader.IsValue("GOLEM_CHILD_ANGULAR_DAMP"))
                {
                    PhySys::g_GolemChildAngularDamp = reader.GetVector();
                    continue;
                }
                if (reader.IsValue("GOLEM_MAX_TRANSLATION_FORCE"))
                {
                    PhySys::g_GolemMaxTranslationForce = reader.GetVector();
                    continue;
                }
                if (ApplyFloatKey(reader, phyFloats, sizeof(phyFloats) / sizeof(phyFloats[0])))
                    continue;
                if (ApplyDoubleKey(reader, phyDoubles, sizeof(phyDoubles) / sizeof(phyDoubles[0])))
                    continue;
                if (ApplyIntFtol(reader, phyInts, sizeof(phyInts) / sizeof(phyInts[0])))
                    continue;
                DumpUnknownConstant(reader, __LINE__);
            }
        }
        else if (reader.IsHeader("CommConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyFloatKey(reader, commFloats, sizeof(commFloats) / sizeof(commFloats[0])))
                    continue;
                if (ApplyIntFtol(reader, commInts, sizeof(commInts) / sizeof(commInts[0])))
                    continue;
                DumpUnknownConstant(reader, __LINE__);
            }
        }
        else if (reader.IsHeader("CollisionConsts"))
        {
            Collision::Load(reader);
        }
    }

    return true;
}
