// Helpers for the nebula, its clouds and the planetary ring.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp, SpaceTerrainRenderComp.cpp and
// PlanetRing.cpp.

#pragma once

#include <stdlib.h>

struct TexShape; // ShapeDB.h

// rand() * RAND_SCALE is at least 0 and below 1.
constexpr float RAND_SCALE = 3.0517578125e-05f;
inline float RandomFraction()
{
    return (float)rand() * RAND_SCALE;
}
// rand() is below this.
constexpr int RAND_RANGE = 32768;

// The answer is stored in the shape.
bool ShapeHasAlpha(TexShape& shape);
