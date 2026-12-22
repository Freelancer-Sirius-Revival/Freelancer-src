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

// Shifted left by 8 twice, it gives the alpha 0xff of an ARGB colour.
constexpr unsigned OPAQUE_ALPHA_SEED = 0xffffff00;

// The answer is stored in the shape.
bool ShapeHasAlpha(TexShape& shape);
// To a sum of 1.
void NormalizeWeights(float* weights, int count);
