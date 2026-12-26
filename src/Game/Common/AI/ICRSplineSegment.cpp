// One segment of a Catmull-Rom spline.
//
// Declared in ICRSplineSegment.h. The rounding reaches the movement of the ships.
//
// Retail: Common.dll, class ICRSplineSegment.

#include "Common/AISteer.h"
#include "Common/ICRSplineSegment.h"

#include <cfloat>
#include <cmath>

// Constants local to this file.
namespace
{
    constexpr double TANGENT_SAMPLE_OFFSET = 0.001;
} // namespace

// Helpers local to this file.
namespace
{
    float SplineComponent(float p0, float p1, float p2, float p3, float t, float t2, float t3)
    {
        const float twoP1 = p1 * 2.0f;
        const float linear = (-p0 + p2) * t;
        const float quadratic = ((p0 + p0) - p1 * 5.0f + p2 * 4.0f - p3) * t2;
        const float cubic = (p1 * 3.0f + -p0 - p2 * 3.0f + p3) * t3;
        const float rest = linear + (quadratic + cubic);
        return (float)(((double)twoP1 + rest) * 0.5);
    }
} // namespace

// Retail: 0x063327f0
Vector ICRSplineSegment::CalculateSplineVector(float t)
{
    const float t2 = t * t;
    const float t3 = (float)((double)t * t * t);

    Vector result;
    result.x = SplineComponent(P0.x, P1.x, P2.x, P3.x, t, t2, t3);
    result.y = SplineComponent(P0.y, P1.y, P2.y, P3.y, t, t2, t3);
    result.z = SplineComponent(P0.z, P1.z, P2.z, P3.z, t, t2, t3);
    return result;
}

// A unit vector. Near the ends it uses points outside of the segment.
// Retail: 0x06332bb0
Vector ICRSplineSegment::CalculateSplineTangent(float t)
{
    const Vector a = CalculateSplineVector((float)((double)t - TANGENT_SAMPLE_OFFSET));
    const Vector b = CalculateSplineVector((float)((double)t + TANGENT_SAMPLE_OFFSET));

    const double dx = (double)b.x - a.x;
    const double dy = (double)b.y - a.y;
    const double dz = (double)b.z - a.z;
    const float dzStored = (float)dz;

    const float invLen = (float)(1.0 / std::sqrt(dz * dzStored + dy * dy + dx * dx));
    Vector result;
    result.x = (float)(dx * invLen);
    result.y = (float)(dy * invLen);
    result.z = dzStored * invLen;
    return result;
}

// Not the real length: each part is multiplied by the step, and the first part starts at P0 instead
// of P1.
// Retail: 0x06332c60
void ICRSplineSegment::CalculateArclength()
{
    float prevX = P0.x, prevY = P0.y, prevZ = P0.z;
    const float step = (float)(1.0 / (double)SampleCount);
    ArcLength = 0.0f;
    for (unsigned i = 1; i <= SampleCount; ++i)
    {
        const Vector v = CalculateSplineVector((float)((double)i * step));
        const double dx = (double)v.x - prevX;
        const double dy = (double)v.y - prevY;
        const double dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        ArcLength = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) * step + ArcLength);
    }
}

// Retail: 0x06332d30
float ICRSplineSegment::GetSplineLength()
{
    float prevX = P1.x, prevY = P1.y, prevZ = P1.z;
    float total = 0.0f;
    for (unsigned i = 1; i <= SampleCount; ++i)
    {
        const Vector v = CalculateSplineVector((float)i / SampleCount);
        const double dx = (double)v.x - prevX;
        const double dy = (double)v.y - prevY;
        const double dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        total = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) + total);
    }
    return total;
}

// Moves t forward while the distance to point does not grow.
// Retail: 0x06332df0
float ICRSplineSegment::GetTFromPoint(const Vector& point, float startT, float stepT)
{
    // A spline without length gives an infinite stepT. The search also ends when t no longer grows.
    if (!(stepT > 0.0f && stepT <= FLT_MAX))
        return startT;
    const Vector start = CalculateSplineVector(startT);
    const double startDx = (double)start.x - point.x;
    const double startDy = (double)start.y - point.y;
    const double startDz = (double)start.z - point.z;
    float bestDistanceSq = (float)(startDx * startDx + startDz * startDz + startDy * startDy);

    float t = startT;
    for (;;)
    {
        const float nextT = t + stepT;
        if (nextT <= t)
            break;
        const Vector v = CalculateSplineVector(nextT);
        const double dx = (double)v.x - point.x;
        const double dy = (double)v.y - point.y;
        const double dz = (double)v.z - point.z;
        const double nextDistanceSq = dz * dz + dy * dy + dx * dx;
        // Also true for NaN, so that the search ends.
        if (!(nextDistanceSq <= bestDistanceSq))
            break;
        bestDistanceSq = (float)nextDistanceSq;
        t = nextT;
    }
    return t;
}
