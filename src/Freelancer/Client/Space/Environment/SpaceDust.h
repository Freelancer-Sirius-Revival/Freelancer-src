// Space dust follows a point ahead of the camera. The system's [Dust] effect runs alongside
// the current zone's dust and the previous zone's fading effect.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp.

#pragma once

#include "Common/Archetype.h"
#include "Common/Universe.h"

struct ICamera;

// StarSysLoadINI's [Dust] section: remembers the system dust name (pointer copy) and resets the
// zone-dust bookkeeping. No effect is created here; the first SpaceDustUpdate does that.
void SpaceDustSetSystemDust(CacheString const* dust);

// Called by StarSysLeave: releases all three effects and clears both names.
void SpaceDustShutdown();

// Called by StarSysUpdate with the current system and the active camera.
void SpaceDustUpdate(Universe::ISystem const* system, ICamera* camera);
