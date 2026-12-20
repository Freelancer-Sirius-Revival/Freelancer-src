// The arithmetic of Thorn's splines, curves and playback: functions of floats, vectors and
// quaternions without state.
//
// Every value keeps the original's order of operations. A value the original stores as a float
// is a float here; a value the original keeps in an x87 register is a double. At the client's
// 24-bit precision a double holds such a value exactly, so the results are the original's
// (docs/deviations.md, "Floating-point edge cases and x87 rounding modes").
//
// tools/harnesses/thorn_tests/thorn_t2.cpp compiles these functions next to the original forms
// and compares their results.

#pragma once

#include "Decomp/BitCast.h"
#include "Math/Math3D.h"
#include "Math/X87Trig.h"
#include "Thorn/Thorn.h"

#include <cmath>

namespace ThornMath
{
    // One coordinate of a Catmull-Rom segment from p1 to p2: the point at u is
    // (2 p1 + Linear u + Quadratic u^2 + Cubic u^3) / 2. Each term is rounded to float.
    struct CatmullRomCoefficients
    {
        float Linear;    // p2 - p0
        float Quadratic; // 2 p0 - 5 p1 + 4 p2 - p3
        float Cubic;     // 3 p1 - p0 - 3 p2 + p3
    };

    inline CatmullRomCoefficients CatmullRomCoefficientsOf(float p0, float p1, float p2, float p3)
    {
        const float twiceP0 = p0 + p0;
        const float fiveP1 = 5.0f * p1;
        const float fourP2 = 4.0f * p2;
        const float threeP1 = 3.0f * p1;
        const float threeP2 = 3.0f * p2;
        float quadratic = twiceP0 - fiveP1;
        quadratic += fourP2;
        quadratic -= p3;
        float cubic = threeP1 - p0;
        cubic -= threeP2;
        cubic += p3;
        return {p2 - p0, quadratic, cubic};
    }

    // Linear u + Quadratic u^2 + Cubic u^3, each product rounded to float.
    inline float CatmullRomPolynomial(const CatmullRomCoefficients& c, float u, float u2, float u3)
    {
        const float linear = c.Linear * u;
        const float quadratic = c.Quadratic * u2;
        const float cubic = c.Cubic * u3;
        const float sum = quadratic + cubic;
        return linear + sum;
    }

    // The point at u of the segment from p1 to p2; p0 and p3 set its end slopes. X and Y halve
    // the unrounded sum, Z halves the sum rounded to float.
    inline Vector CatmullRomPoint(const Vector& p0, const Vector& p1, const Vector& p2,
                                  const Vector& p3, float u)
    {
        const float u2 = u * u;
        const float u3 = u * u * u;
        const float twiceX = p1.x + p1.x;
        const float twiceY = p1.y + p1.y;
        const float twiceZ = p1.z + p1.z;
        const float polynomialX =
            CatmullRomPolynomial(CatmullRomCoefficientsOf(p0.x, p1.x, p2.x, p3.x), u, u2, u3);
        const float polynomialY =
            CatmullRomPolynomial(CatmullRomCoefficientsOf(p0.y, p1.y, p2.y, p3.y), u, u2, u3);
        const float polynomialZ =
            CatmullRomPolynomial(CatmullRomCoefficientsOf(p0.z, p1.z, p2.z, p3.z), u, u2, u3);
        const float sumZ = twiceZ + polynomialZ;
        return {(twiceX + polynomialX) * 0.5f, (twiceY + polynomialY) * 0.5f, sumZ * 0.5f};
    }

    // The derivative of one coordinate at u, halved: (Linear + Quadratic 2u + Cubic 3u^2) / 2.
    inline float CatmullRomSlope(const CatmullRomCoefficients& c, double twiceU, double threeU2)
    {
        const float quadratic = (float)(c.Quadratic * twiceU);
        const float cubic = (float)(c.Cubic * threeU2);
        const float sum = quadratic + cubic;
        const float slope = c.Linear + sum;
        return slope * 0.5f;
    }

    // v divided by its length. The squared length (X^2 + Y^2) + Z^2, its square root and the
    // reciprocal are not rounded before the three products; a zero vector gives NaNs.
    // Retail: 0x06f2ec80
    inline void Normalize(Vector& v)
    {
        const double reciprocal =
            1.0 / std::sqrt((double)v.x * v.x + (double)v.y * v.y + (double)v.z * v.z);
        v.x = (float)(reciprocal * v.x);
        v.y = (float)(reciprocal * v.y);
        v.z = (float)(reciprocal * v.z);
    }

    // The direction of the segment from p1 to p2 at u: its derivative, normalized.
    inline Vector CatmullRomTangent(const Vector& p0, const Vector& p1, const Vector& p2,
                                    const Vector& p3, float u)
    {
        const double twiceU = (double)u + u;
        const double threeU2 = (double)u * u * 3.0f;
        Vector tangent = {
            CatmullRomSlope(CatmullRomCoefficientsOf(p0.x, p1.x, p2.x, p3.x), twiceU, threeU2),
            CatmullRomSlope(CatmullRomCoefficientsOf(p0.y, p1.y, p2.y, p3.y), twiceU, threeU2),
            CatmullRomSlope(CatmullRomCoefficientsOf(p0.z, p1.z, p2.z, p3.z), twiceU, threeU2)};
        Normalize(tangent);
        return tangent;
    }

    // One step of a segment's arc length: the distance from prev to cur, with the squared
    // distance summed (Z^2 + Y^2) + X^2, is added to length. Returns the new length, unrounded,
    // plus offset.
    inline float AddArcStep(const Vector& prev, const Vector& cur, float offset, float& length)
    {
        const double dx = (double)cur.x - prev.x;
        const double dy = (double)cur.y - prev.y;
        const double dz = (double)cur.z - prev.z;
        const double total = std::sqrt(dz * dz + dy * dy + dx * dx) + length;
        length = (float)total;
        return (float)(total + offset);
    }

    // a + (b - a) * fraction per coordinate. X rounds its product to float, Z its difference,
    // Y neither.
    inline Vector LerpVector(const Vector& a, const Vector& b, float fraction)
    {
        const float productX = (b.x - a.x) * fraction;
        const float differenceZ = b.z - a.z;
        return {a.x + productX, a.y + (b.y - a.y) * fraction, a.z + differenceZ * fraction};
    }

    // The curve values below keep every intermediate unrounded (double) and round only the
    // result to float.

    // The Catmull-Rom value between p1 and p2 at u.
    // Retail: 0x06f2f2f0
    inline float CatmullRomValue(float p0, float p1, float p2, float p3, float u)
    {
        const double u2 = (double)u * u;
        const double u3 = u * u2;
        const double quadratic = p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3;
        const double cubic = p1 * 3.0 - p0 - p2 * 3.0 + p3;
        const double linear = (double)p2 - p0;
        return (float)((quadratic * u2 + cubic * u3 + linear * u + p1 * 2.0) * 0.5);
    }

    // The straight line through (t0, v0) and (t1, v1) at t.
    inline float LerpKeys(float t0, float v0, float t1, float v1, float t)
    {
        const double fraction = ((double)t - t0) / ((double)t1 - t0);
        return (float)(v0 + fraction * ((double)v1 - v0));
    }

    // A key of a Hermite curve with its incoming and outgoing tangents.
    struct HermiteKnot
    {
        float Value;
        float t;
        float MIn;
        float MOut;
    };

    // The outgoing tangent bits of a step key (all ones).
    const unsigned int STEP_TANGENT_BITS = 0xFFFFFFFF;

    // The Hermite value between knots a and b at t. The time within the interval, s, is
    // rounded to float. A step knot holds its value up to the next knot.
    // Retail: 0x06f30480
    inline float HermiteValue(const HermiteKnot& a, const HermiteKnot& b, float t)
    {
        if (a.t == t)
        {
            return a.Value;
        }
        if (b.t == t)
        {
            return b.Value;
        }
        const double span = (double)b.t - a.t;
        const float s = (float)(((double)t - a.t) / span);
        if (BitCast<unsigned int>(a.MOut) == STEP_TANGENT_BITS)
        {
            return a.Value;
        }
        const double s2 = (double)s * s;
        const double s3 = s * s2;
        const double outgoing = (s3 - s2 * 2.0 + s) * a.MOut * span;
        const double incoming = (s3 - s2) * b.MIn * span;
        const double start = (s3 * 2.0 - s2 * 3.0 + 1.0) * a.Value;
        const double end = (s2 * 3.0 - s3 * 2.0) * b.Value;
        return (float)(outgoing + incoming + start + end);
    }

    // Below this sine the quaternion log and exp leave the vector part as it is.
    const float QUAT_SIN_EPS = 0.001f;

    // angle / sin(angle), divided by the unrounded sine: the x87 instruction returns 64 bits,
    // and a sine rounded to double first gives another quotient for two values of w in the
    // quaternion log.
    inline double AngleOverSine(double angle)
    {
        double result;
        __asm
        {
            fld qword ptr [angle]
            fld st(0)
            fsin
            fdivp st(1), st(0)
            fstp qword ptr [result]
        }
        return result;
    }

    // The log of a unit quaternion: (0, v * angle / sin(angle)) with angle = acos(w). For
    // |w| >= 1, a NaN w or a sine below QUAT_SIN_EPS the result is (0, v).
    inline void QuatLog(Quaternion& dst, const Quaternion& q)
    {
        Quaternion result = {0.0f, q.x, q.y, q.z};
        if (std::fabs((double)q.w) < 1.0)
        {
            const double angle = std::acos((double)q.w);
            if (X87Sin(angle) >= QUAT_SIN_EPS)
            {
                const double ratio = AngleOverSine(angle);
                result.x = (float)(ratio * q.x);
                result.y = (float)(ratio * q.y);
                result.z = (float)(ratio * q.z);
            }
        }
        dst = result;
    }

    // The exp of a pure quaternion (the w of q is not read): (cos |v|, v * sin |v| / |v|) with
    // |v| rounded to float. Below a sine of QUAT_SIN_EPS the vector part stays v.
    inline void QuatExp(Quaternion& dst, const Quaternion& q)
    {
        const float norm =
            (float)std::sqrt((double)q.x * q.x + (double)q.y * q.y + (double)q.z * q.z);
        Quaternion result = {X87CosF(norm), q.x, q.y, q.z};
        const double sine = X87Sin(norm);
        if (sine >= QUAT_SIN_EPS)
        {
            const double ratio = sine / norm;
            result.x = (float)(ratio * q.x);
            result.y = (float)(ratio * q.y);
            result.z = (float)(ratio * q.z);
        }
        dst = result;
    }

    // The orientation of a path point with this tangent: the third column is the reversed unit
    // tangent (back), the first the unit vector up x back with up (0, 1, 0) (side), the second
    // the unit vector back x side.
    inline Matrix TangentFrame(const Vector& tangent)
    {
        const double reciprocal =
            1.0 / std::sqrt((double)tangent.z * tangent.z + (double)tangent.y * tangent.y +
                            (double)tangent.x * tangent.x);
        const float backX = -(float)(tangent.x * reciprocal);
        const float backY = -(float)(tangent.y * reciprocal);
        const float backZ = -(float)(tangent.z * reciprocal);

        const float sideX = (float)(backZ - (double)backY * 0.0f);
        const float sideY = (float)((double)backX * 0.0f - (double)backZ * 0.0f);
        const double sideZ = (double)backY * 0.0f - backX;
        const float sideZRounded = (float)sideZ;
        const float sideScale = (float)(1.0 / std::sqrt(sideZ * sideZRounded +
                                                        (double)sideY * sideY +
                                                        (double)sideX * sideX));
        const double unitSideX = (double)sideX * sideScale;
        const double unitSideY = (double)sideY * sideScale;
        const float unitSideZ = (float)((double)sideZRounded * sideScale);

        const double upX = (double)backY * unitSideZ - backZ * unitSideY;
        const float upY = (float)((double)backZ * unitSideX - (double)backX * unitSideZ);
        const double upZ = (double)backX * unitSideY - backY * unitSideX;
        const float upZRounded = (float)upZ;
        const float upScale = (float)(1.0 / std::sqrt(upZ * upZRounded + (double)upY * upY +
                                                      upX * upX));
        return Matrix((float)unitSideX, (float)(upX * upScale), backX,
                      (float)unitSideY, (float)((double)upY * upScale), backY,
                      unitSideZ, (float)((double)upZRounded * upScale), backZ);
    }

    // A property value at progress u: (to - from) * u + from.
    inline float LerpFloat(float from, float to, float u)
    {
        return (float)(((double)to - from) * u + from);
    }

    // An integer property at progress u: the 32-bit difference (wrapped, signed) times u plus
    // from, truncated; the low 32 bits are the result.
    inline int LerpInteger(int from, int to, float u)
    {
        const int difference = (int)((unsigned int)to - (unsigned int)from);
        return (int)(long long)(difference * (double)u + from);
    }

    // This tick's share of the change that remains from the last progress to the end:
    // (t - last) / (1 - last). 0 when t equals last, 1 when t is not below 1 (both leave last
    // as it is) or when nothing remains. Otherwise last becomes t.
    inline float WrapShare(float t, float& last)
    {
        const double delta = (double)t - last;
        if (delta == 0.0)
        {
            return 0.0f;
        }
        if (!(t < 1.0f))
        {
            return 1.0f;
        }
        const double remaining = 1.0 - last;
        const float share = remaining == 0.0 ? 1.0f : (float)((float)delta / remaining);
        last = t;
        return share;
    }

    // The rotation by degrees about one axis (kind 0 and 3: X, 1 and 4: Y, 2 and 5: Z; another
    // kind gives the identity). Each element of the two rows that change is computed from the
    // identity's elements a and b as c * a - s * b and s * a + c * b, so a NaN angle gives NaN
    // in all of them.
    inline Matrix AxisRotation(unsigned int kind, float degrees)
    {
        Matrix rotation(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        if (kind > THORN_AXIS_NEG_Z)
        {
            return rotation;
        }
        const double radians = (double)degrees * DEGREES_TO_RADIANS_FLOAT;
        const float c = X87CosF(radians);
        const float s = X87SinF(radians);
        // Rows first and second turn towards each other: first' = c first - s second,
        // second' = s first + c second.
        int first = 0;
        int second = 1;
        if (kind == THORN_AXIS_X || kind == THORN_AXIS_NEG_X)
        {
            first = 1;
            second = 2;
        }
        else if (kind == THORN_AXIS_Y || kind == THORN_AXIS_NEG_Y)
        {
            first = 2;
            second = 0;
        }
        for (int column = 0; column < 3; ++column)
        {
            const float a = rotation.e[first][column];
            const float b = rotation.e[second][column];
            rotation.e[first][column] = (float)((double)c * a - (double)s * b);
            rotation.e[second][column] = (float)((double)s * a + (double)c * b);
        }
        return rotation;
    }
} // namespace ThornMath
