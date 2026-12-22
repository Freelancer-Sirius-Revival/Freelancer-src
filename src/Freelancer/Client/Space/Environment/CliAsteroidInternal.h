// Helpers for the asteroid field, its bands and its billboards.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

int FloatToIntTrunc(float v);

// Rounds toward zero. A larger value keeps its low 32 bits.
int AsteroidFtol(double x);

// For SpaceCollectNearbyLights.
constexpr int NEARBY_LIGHT_SLOTS = 16;
constexpr float NEARBY_LIGHT_RADIUS = 100.0f;
