// Length, normalization and scaling with double intermediates in a fixed order of the terms, for callers
// that need the unrounded result.

#pragma once

#include <cmath>

#include "Math/Math3D.h"

inline double LengthSquaredX87(const Vector& v)
{
    return ((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z;
}

inline double LengthX87(const Vector& v)
{
    return std::sqrt(LengthSquaredX87(v));
}

// Each component is rounded once.
inline Vector ScaleByDouble(const Vector& v, double s)
{
    return {(float)(v.x * s), (float)(v.y * s), (float)(v.z * s)};
}

// v must not be the zero vector. Each component is rounded once.
inline void NormalizeX87(Vector& v)
{
    const double inv = 1.0 / LengthX87(v);
    v.x = (float)(inv * v.x);
    v.y = (float)(inv * v.y);
    v.z = (float)(inv * v.z);
}
