// Private to CliAsteroid.cpp, AsteroidBand.cpp and AsteroidBillboardBatch.cpp: the helpers
// more than one of them uses. Defined in CliAsteroid.cpp.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#pragma once

// The tint clamp the two ApplyTints functions use six times each: only "less" keeps v;
// greater, equal and NaN store 1.0. There is no lower bound.
float ClampTintUpper(float v);

// (int)v: truncation toward zero.
int FloatToIntTrunc(float v);

// The MSVCRT _ftol conversion: truncation toward zero; only the low 32 bits are kept.
int AsteroidFtol(double x);

// SpaceCollectNearbyLights for the band and billboard lighting: the slots and the search
// radius.
constexpr int NEARBY_LIGHT_SLOTS = 16;
constexpr float NEARBY_LIGHT_RADIUS = 100.0f;
