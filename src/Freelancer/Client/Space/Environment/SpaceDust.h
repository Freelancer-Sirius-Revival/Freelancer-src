// Space dust ahead of the camera: the dust of the system ([Dust]), of the current zone, and of the
// zone before, which fades out.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp.

#pragma once

#include "Common/Archetype.h"
#include "Common/Universe.h"

struct ICamera;

// The first SpaceDustUpdate creates the effect.
void SpaceDustSetSystemDust(CacheString const* dust);

// When the system is left.
void SpaceDustShutdown();

void SpaceDustUpdate(Universe::ISystem const* system, ICamera const* camera);
