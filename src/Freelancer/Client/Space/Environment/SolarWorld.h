// Creates the solars of a system, and the detail of the planets.

#pragma once

#include "Common/INIReader.h"

// Creates a solar from an [Object] section in the client object database.

// False without a valid archetype.
bool SpawnWorldSolarFromObjectSection(INIReader& reader);

// 0 to 1. For the moons, planets and suns of the system.
void SolarSpheresApplyDetail(float detail);
