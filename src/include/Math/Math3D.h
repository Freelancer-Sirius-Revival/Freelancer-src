// The 3D types of all modules (Vector, Matrix, Transform, Quaternion), the arithmetic of Vector,
// and constants. The functions on matrices and quaternions are in X86Math/X86Math.h.
//
// Retail: Common.dll, classes Vector, Matrix and Transform.

#pragma once

#include <cmath>

// Most of the code computes with pi rounded to float, also in double expressions. The two are not
// interchangeable where the result reaches physics.
constexpr float PI_FLOAT = 3.14159274f;
constexpr float TWO_PI_FLOAT = 6.28318548f;
constexpr float HALF_PI_FLOAT = 1.57079637f;
constexpr float DEGREES_TO_RADIANS_FLOAT = 0.0174532924f;
constexpr float RADIANS_TO_DEGREES_FLOAT = 57.2957795f;
constexpr double PI_DOUBLE = 3.141592653589793;
constexpr double TWO_PI_DOUBLE = 6.283185307179586;
constexpr double HALF_PI_DOUBLE = 1.5707963267948966;
constexpr double DEGREES_TO_RADIANS_DOUBLE = 0.017453292519943295;

// seed - (bits of x >> 1) are the bits of a first estimate of 1/sqrt(x).
constexpr int FAST_INV_SQRT_SEED = 0x5f3759df;

// Has no constructor, so that `= {1, 2, 3}` and `= {}` work.
class Vector
{
public:
    float x;
    float y;
    float z;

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

    // Multiplies with the reciprocal, which is not rounded to float.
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

// Every result is rounded to float. For unrounded results use Math/VectorX87.h or write the terms
// out: a packet, a file, a conversion to integer or the physics can depend on it.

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

// A zero vector, and one with a NaN, gives the zero vector.
inline Vector Normalize(Vector const& v)
{
    float const length = Length(v);
    return length > 0.0f ? v * (1.0f / length) : Vector{0.0f, 0.0f, 0.0f};
}

class Matrix
{
public:
    // Leaves the floats uninitialized. Defaulted, so that `= {}` still zeroes a struct with a
    // Matrix.
    Matrix() = default;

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

// The rotation by an angle in radians about the x, y or z axis.
inline Matrix RotationX(float angle)
{
    float const c = std::cos(angle);
    float const s = std::sin(angle);
    return Matrix(1.0f, 0.0f, 0.0f,
                  0.0f, c, -s,
                  0.0f, s, c);
}

inline Matrix RotationY(float angle)
{
    float const c = std::cos(angle);
    float const s = std::sin(angle);
    return Matrix(c, 0.0f, s,
                  0.0f, 1.0f, 0.0f,
                  -s, 0.0f, c);
}

inline Matrix RotationZ(float angle)
{
    float const c = std::cos(angle);
    float const s = std::sin(angle);
    return Matrix(c, -s, 0.0f,
                  s, c, 0.0f,
                  0.0f, 0.0f, 1.0f);
}

inline Matrix Transpose(Matrix const& m)
{
    return Matrix(m.e[0][0], m.e[1][0], m.e[2][0],
                  m.e[0][1], m.e[1][1], m.e[2][1],
                  m.e[0][2], m.e[1][2], m.e[2][2]);
}

// Turns two rows of m by an angle, of which cosine and sine are given. Swapped rows turn the other way.
inline void TurnRows(Matrix& m, int first, int second, double cosine, double sine)
{
    for (int col = 0; col < 3; ++col)
    {
        double const a = m.e[first][col];
        double const b = m.e[second][col];
        m.e[first][col] = (float)(cosine * a - sine * b);
        m.e[second][col] = (float)(sine * a + cosine * b);
    }
}

// The same for two columns.
inline void TurnColumns(Matrix& m, int first, int second, double cosine, double sine)
{
    for (int row = 0; row < 3; ++row)
    {
        double const a = m.e[row][first];
        double const b = m.e[row][second];
        m.e[row][first] = (float)(cosine * a - sine * b);
        m.e[row][second] = (float)(sine * a + cosine * b);
    }
}

// Column 0, 1 or 2: the x, y or z axis of the rotated frame.
inline Vector GetMatrixColumn(Matrix const& m, int column)
{
    return {m.e[0][column], m.e[1][column], m.e[2][column]};
}

inline void SetMatrixColumn(Matrix& m, int column, Vector const& v)
{
    m.e[0][column] = v.x;
    m.e[1][column] = v.y;
    m.e[2][column] = v.z;
}

class Transform
{
public:
    Matrix rotation;
    Vector translation;
};

inline void TransformSetIdentity(Transform& out)
{
    MatrixSetIdentity(out.rotation);
    out.translation.x = 0.0f;
    out.translation.y = 0.0f;
    out.translation.z = 0.0f;
}

inline Transform TranslationTransform(Vector const& translation)
{
    Transform transform;
    MatrixSetIdentity(transform.rotation);
    transform.translation = translation;
    return transform;
}

inline Transform IdentityTransform()
{
    return TranslationTransform({0.0f, 0.0f, 0.0f});
}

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
