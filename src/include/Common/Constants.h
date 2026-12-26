// The values of constants.ini. Client and server read the same file and must have the same values.
//
// Retail: Common.dll.

#pragma once

#include "Common/INIReader.h"

#include "Exports.h"
#include "FLIDMaker.h"
#include "Math/Math3D.h"

class INIReader;

COMMON_API bool __cdecl ReadConstants(const char* relPath);

// There is one struct per section of the file, with the defaults. Each field has the name of its key.
// The original exports each value as a variable of that name. PhySysConsts is in PhySys.h.

// [Constants]
struct GameConsts
{
    float CollisionDamageFactor = 0.25f;
    float LootOwnerSafeTime = 1.0f;
    float LootUnseenLifeTime = 60.0f;
    float LootUnseenRadius = 2500.0f;
    float MusicCrossFadeDelay = 30.0f;
    float JettisonedCargoVelocity = 10.0f;
    float MuzzleConeAngle = 90.0f * DEGREES_TO_RADIANS_FLOAT;  // radians; degrees in the file
    float FireFailedDelay = 1.0f;
    float PlayerCollisionGroupHitPtsScale = 1.0f;
    float PlayerAttachedEquipHitPtsScale = 1.0f;
    IDString SndCargoJettisoned = {CreateID("cargo_jettison")};
    IDString FireFailedSound = {CreateID("fire_dry")};
    int MaxPlayerAmmo = 50;
};
COMMON_API extern GameConsts g_GameConsts;

// [EngineEquipConsts]
struct EngineEquipConsts
{
    float CruisingSpeed = 300.0f;
    float CruiseAccelTime = 5.0f;
    float CruiseDrag = 3.0f;
    float CruiseDisruptTime = 0.0f;
    float MaxDeltaFXThrottle = 0.1f;
    float MaxEngineFXThrottle = 0.9f;
    float ThrottleSteadyTime = 0.0f;
    float ThrottleAttenModRange = 0.0f;
    float DeltaThrottleAttenModChanging = 0.0f;
    float DeltaThrottleAttenModSteady = 0.0f;
    float CruiseSteadyTime = 0.0f;
    float DeltaCruiseAttenModSteady = 0.0f;
    float CruiseAttenModRange = 0.0f;
};
COMMON_API extern EngineEquipConsts g_EngineEquipConsts;

// [ShieldEquipConsts]
struct ShieldEquipConsts
{
    float HullDamageFactor = 1.0f;
};
COMMON_API extern ShieldEquipConsts g_ShieldEquipConsts;

// [ThrusterEquipConsts]
struct ThrusterEquipConsts
{
    float MaxVolumeForce = 20000.0f;
    float MinVolumeForce = 5000.0f;
    float InsideConeAngle = 60.0f;
    float OutsideConeAngle = 220.0f;
    float OutsideConeAttenuation = -10.0f;
    IDString InteriorSoundName = {CreateID("interior_thruster_sound")};
    IDString ExteriorSoundName = {CreateID("exterior_thruster_sound")};
};
COMMON_API extern ThrusterEquipConsts g_ThrusterEquipConsts;

// [CommConsts]
struct CommConsts
{
    float CommPlayerFarDist = 2000.0f;
    float CommPlayerFarDistAtten = -15.0f;
    float ChatterMaxDist = 2000.0f;
    float ChatterMaxDistAtten = -20.0f;
    float ChatterStartAtten = -5.0f;
    float WallaMaxDist = 2500.0f;
    float WallaMaxDistAtten = -26.0f;
    float WallaStartAtten = -8.0f;
    int CommConflictPriorityCutoff = -2;
    int WallaPriorityCutoff = -4;
};
COMMON_API extern CommConsts g_CommConsts;
