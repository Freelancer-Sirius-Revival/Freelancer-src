// Vector functions for the AI and the archetypes. Their results reach the physics: the order of the
// operations and the places where a value is rounded to float decide the last bit.
//
// Retail: Common.dll.

#pragma once

#include "Math/X87Trig.h"

constexpr float VECTOR_NORMALIZE_MIN_LENGTH = 0.01f;

inline void Vec3Assign(Vector* dst, float x, float y, float z)
{
    dst->x = x;
    dst->y = y;
    dst->z = z;
}

// a x b. out can be a or b.
inline Vector* VecCross3(Vector* out, const Vector* a, const Vector* b)
{
    const double x = (double)a->y * b->z - (double)a->z * b->y;
    const double y = (double)a->z * b->x - (double)a->x * b->z;
    const double z = (double)a->x * b->y - (double)a->y * b->x;
    out->x = (float)x;
    out->y = (float)y;
    out->z = (float)z;
    return out;
}

// A vector of 0.01 or shorter gives zero.
inline Vector* VecNormalize3(const Vector* src, Vector* out)
{
    float x = src->x;
    float y = src->y;
    float z = src->z;
    const double len = std::sqrt(((double)z * z + (double)y * y) + (double)x * x);
    if (len > VECTOR_NORMALIZE_MIN_LENGTH)
    {
        const double inv = 1.0 / len;
        x = (float)(x * inv);
        y = (float)(y * inv);
        z = (float)(z * inv);
    }
    else
    {
        x = 0.0f;
        y = 0.0f;
        z = 0.0f;
    }
    out->x = x;
    out->y = y;
    out->z = z;
    return out;
}

inline double Distance3(const Vector* a, const Vector* b)
{
    const double DX = (double)a->x - b->x;
    const double DY = (double)a->y - b->y;
    const double DZ = (double)a->z - b->z;
    return std::sqrt((DX * DX + DZ * DZ) + DY * DY);
}

// A box with its axes in world space. halfExtent is half its size.
struct OrientedBox
{
    Vector center;
    Vector axisX;
    Vector axisY;
    Vector axisZ;
    Vector halfExtent;
};

// The length of a, times the cosine of the angle between a and b, in the direction of b.
inline Vector* VecCosineProject3(Vector* out, const Vector* a, const Vector* b)
{
    Vector normA;
    VecNormalize3(a, &normA);

    const float bx = b->x;
    const float by = b->y;
    const float bz = b->z;
    const double lenB = std::sqrt(((double)by * by + (double)bz * bz) + (double)bx * bx);
    double dirBx = 0.0;
    double dirBy = 0.0;
    float dirBz = 0.0f;
    if (lenB > VECTOR_NORMALIZE_MIN_LENGTH)
    {
        const float invB = (float)(1.0 / lenB);
        dirBx = (double)invB * bx;
        dirBy = (double)by * invB;
        dirBz = (float)((double)bz * invB);
    }

    double dot = ((double)normA.y * dirBy + (double)dirBz * normA.z) + dirBx * normA.x;
    if (dot > 1.0)
        dot = 1.0;
    else if (dot < -1.0)
        dot = -1.0;

    const float magA =
        (float)std::sqrt(((double)a->x * a->x + (double)a->y * a->y) + (double)a->z * a->z);
    const float scale = (float)((double)magA * dot);
    out->x = (float)(dirBx * scale);
    out->y = (float)(dirBy * scale);
    out->z = (float)((double)dirBz * scale);
    return out;
}

// The angle in radians between the z axis of basis and the direction from b to a.
inline double AngleToBasisZColumn3(const Matrix* basis, const Vector* a, const Vector* b)
{
    const float dx = a->x - b->x;
    const float dy = a->y - b->y;
    const float dz = a->z - b->z;
    const double len = std::sqrt(((double)dz * dz + (double)dx * dx) + (double)dy * dy);
    double nx = 0.0;
    double ny = 0.0;
    double nz = 0.0;
    if (len > (double)VECTOR_NORMALIZE_MIN_LENGTH)
    {
        const float inv = (float)(1.0 / len);
        nx = (double)inv * dx;
        ny = (double)dy * inv;
        nz = (double)dz * inv;
    }

    float dot = (float)((nz * basis->e[2][2] + ny * basis->e[1][2]) + nx * basis->e[0][2]);
    if (dot > 1.0f)
        dot = 1.0f;
    else if (dot < -1.0f)
        dot = -1.0f;

    return std::fabs(X87Acos((double)dot));
}
