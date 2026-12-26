// The lights of the objects in space.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp and Gameobj.cpp.

#pragma once

#include "Math/Math3D.h"

struct ICamera;
struct CNebulaEffect;
struct CEngineLight;

// 1 minus the effect setting of the performance options.
double EffectPerfOneMinus();

// Up to maxSlots lights, the longest range first.
int CollectNearbyLights(CEngineLight** outSlots, int maxSlots, const float* pos3, float radius,
                        bool includeDynamicLights);

// Sets the ambient light, the fog of nebula (can be null) and the nearby lights. fogFactor is the
// part of the nebula's ambient colour.
void StarSysApplyObjectLighting(const Vector* pos, float radius, ICamera* camera, CNebulaEffect* nebula,
                                float fogFactor, bool includeDynamicLights);
