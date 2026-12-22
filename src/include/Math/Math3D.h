// The 3D math types every module shares (Vector, Matrix, Transform and Quaternion), the
// arithmetic of Vector, the angle constants and the seed of the fast inverse square root.
//
// The functions of x86math.dll (X86Math.h), the engine and render interfaces and Common's exported
// classes are all spelled in terms of them. Matrix is 3x3 row-major, Transform is Matrix then
// translation, Quaternion is (w, x, y, z).
//
// Retail: Common.dll, classes Vector, Matrix and Transform.

#pragma once

#include <cmath>

// Angle constants, one per value and type. Most of the code computes with pi rounded to float,
// also inside double expressions, where the float constant is widened; the double constants are
// pi and its fractions to double precision.
constexpr float PI_FLOAT = 3.14159274f;
constexpr float TWO_PI_FLOAT = 6.28318548f;
constexpr float HALF_PI_FLOAT = 1.57079637f;
constexpr float DEGREES_TO_RADIANS_FLOAT = 0.0174532924f;
constexpr float RADIANS_TO_DEGREES_FLOAT = 57.2957795f;
constexpr double PI_DOUBLE = 3.141592653589793;
constexpr double TWO_PI_DOUBLE = 6.283185307179586;
constexpr double HALF_PI_DOUBLE = 1.5707963267948966;
constexpr double DEGREES_TO_RADIANS_DOUBLE = 0.017453292519943295;

// The seed of the fast inverse square root: the bits of x shifted right by one, subtracted
// from it, give the bits of a first estimate of 1/sqrt(x).
constexpr int FAST_INV_SQRT_SEED = 0x5f3759df;

// An aggregate (no constructor): `Vector V = {1, 2, 3};` and `= {}` are used everywhere. The
// three-float initialisation is Vec3Assign in INIReader.h for that reason.
class Vector
{
public:
    float x;
    float y;
    float z;

    // The member operators are not exported. The assignment operators return this.

    Vector& operator-=(Vector const& v)
    {
        x -= v.x;
        y -= v.y;
        z -= v.z;
        return *this;
    }

    Vector& operator+=(Vector const& v)
    {
        x = v.x + x;
        y = v.y + y;
        z = v.z + z;
        return *this;
    }

    Vector& operator*=(float s)
    {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }

    // 1/s once, kept unrounded (double) for the three multiplies so that only the stores round,
    // then this times that reciprocal.
    Vector& operator/=(float s)
    {
        double const inv = 1.0 / (double)s;
        x = (float)(x * inv);
        y = (float)(y * inv);
        z = (float)(z * inv);
        return *this;
    }

    Vector operator-() const
    {
        Vector r;
        r.x = -x;
        r.y = -y;
        r.z = -z;
        return r;
    }
};

// Vector arithmetic with every result rounded to float. Where a packet, a file, an integer
// conversion or the physics needs unrounded results or a fixed order of the terms, use
// Math/VectorX87.h or write the terms out.

inline Vector operator+(Vector const& a, Vector const& b)
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vector operator-(Vector const& a, Vector const& b)
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vector operator*(Vector const& v, float s)
{
    return {v.x * s, v.y * s, v.z * s};
}

inline float Dot(Vector const& a, Vector const& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vector Cross(Vector const& a, Vector const& b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float Length(Vector const& v)
{
    return std::sqrt(Dot(v, v));
}

// v with length 1. A zero vector, and one with a NaN, gives the zero vector.
inline Vector Normalize(Vector const& v)
{
    float const length = Length(v);
    return length > 0.0f ? v * (1.0f / length) : Vector{0.0f, 0.0f, 0.0f};
}

class Matrix
{
public:
    // Leaves the nine floats alone. Defaulted rather than written out, so
    // that a struct holding a Matrix is still zeroed as a whole by `= {}`.
    Matrix() = default;

    // Not exported by Common.dll, Server.dll or freelancer.exe: every module compiles its own
    // copy of this header body, storing the arguments row-major.
    Matrix(float m00, float m01, float m02,
           float m10, float m11, float m12,
           float m20, float m21, float m22)
    {
        e[0][0] = m00;
        e[0][1] = m01;
        e[0][2] = m02;
        e[1][0] = m10;
        e[1][1] = m11;
        e[1][2] = m12;
        e[2][0] = m20;
        e[2][1] = m21;
        e[2][2] = m22;
    }

    float e[3][3];
};

// Writes the identity.
inline void MatrixSetIdentity(Matrix& out)
{
    out.e[0][0] = 1.0f;
    out.e[0][1] = 0.0f;
    out.e[0][2] = 0.0f;
    out.e[1][0] = 0.0f;
    out.e[1][1] = 1.0f;
    out.e[1][2] = 0.0f;
    out.e[2][0] = 0.0f;
    out.e[2][1] = 0.0f;
    out.e[2][2] = 1.0f;
}

class Transform
{
public:
    Matrix rotation;
    Vector translation;
};

// Writes the identity rotation and a zero translation (twelve plain stores, inlined).
inline void TransformSetIdentity(Transform& out)
{
    MatrixSetIdentity(out.rotation);
    out.translation.x = 0.0f;
    out.translation.y = 0.0f;
    out.translation.z = 0.0f;
}

// Four floats (w, x, y, z).
class Quaternion
{
public:
    float w;
    float x;
    float y;
    float z;
};

static_assert(sizeof(Quaternion) == 0x10, "Quaternion 4 floats");

static_assert(sizeof(Vector) == 0xC, "Vector is three floats");
static_assert(sizeof(Matrix) == 0x24, "Matrix is nine floats");
static_assert(sizeof(Transform) == 0x30, "Transform is Matrix + Vector");
