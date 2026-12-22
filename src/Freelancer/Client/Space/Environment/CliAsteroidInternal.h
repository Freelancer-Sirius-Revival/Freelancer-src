// Private to CliAsteroid.cpp, AsteroidBand.cpp and AsteroidBillboardBatch.cpp: the helpers
// more than one of them uses. Defined in CliAsteroid.cpp.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

// (int)v: truncation toward zero.
int FloatToIntTrunc(float v);

// The MSVCRT _ftol conversion: truncation toward zero; only the low 32 bits are kept.
int AsteroidFtol(double x);

// SpaceCollectNearbyLights for the band and billboard lighting: the slots and the search
// radius.
constexpr int NEARBY_LIGHT_SLOTS = 16;
constexpr float NEARBY_LIGHT_RADIUS = 100.0f;
