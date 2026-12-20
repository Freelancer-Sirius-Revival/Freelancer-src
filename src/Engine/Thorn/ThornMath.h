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

#include "Math/Math3D.h"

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
} // namespace ThornMath
