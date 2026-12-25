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
        float const twoP1 = p1 * 2.0f;
        float const linear = (-p0 + p2) * t;
        float const quadratic = ((p0 + p0) - p1 * 5.0f + p2 * 4.0f - p3) * t2;
        float const cubic = (p1 * 3.0f + -p0 - p2 * 3.0f + p3) * t3;
        float const rest = linear + (quadratic + cubic);
        return (float)(((double)twoP1 + rest) * 0.5);
    }
} // namespace

// Retail: 0x063327f0
Vector ICRSplineSegment::CalculateSplineVector(float t)
{
    float const t2 = t * t;
    float const t3 = (float)((double)t * t * t);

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
    Vector const a = CalculateSplineVector((float)((double)t - TANGENT_SAMPLE_OFFSET));
    Vector const b = CalculateSplineVector((float)((double)t + TANGENT_SAMPLE_OFFSET));

    double const dx = (double)b.x - a.x;
    double const dy = (double)b.y - a.y;
    double const dz = (double)b.z - a.z;
    float const dzStored = (float)dz;

    float const invLen = (float)(1.0 / std::sqrt(dz * dzStored + dy * dy + dx * dx));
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
    float const step = (float)(1.0 / (double)SampleCount);
    ArcLength = 0.0f;
    for (unsigned i = 1; i <= SampleCount; ++i)
    {
        Vector const v = CalculateSplineVector((float)((double)i * step));
        double const dx = (double)v.x - prevX;
        double const dy = (double)v.y - prevY;
        double const dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        ArcLength = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) * step + ArcLength);
    }
}

// Not the real length: the integer division gives 0 for all parts but the last, so this is the
// distance from P1 to P2.
// Retail: 0x06332d30
float ICRSplineSegment::GetSplineLength()
{
    float prevX = P1.x, prevY = P1.y, prevZ = P1.z;
    float total = 0.0f;
    for (unsigned i = 1; i <= SampleCount; ++i)
    {
        Vector const v = CalculateSplineVector((float)(i / SampleCount));
        double const dx = (double)v.x - prevX;
        double const dy = (double)v.y - prevY;
        double const dz = (double)v.z - prevZ;
        prevX = v.x;
        prevY = v.y;
        prevZ = v.z;
        total = (float)(std::sqrt(dz * dz + dy * dy + dx * dx) + total);
    }
    return total;
}

// Moves t forward while the distance to point does not grow.
// Retail: 0x06332df0
float ICRSplineSegment::GetTFromPoint(Vector const& point, float startT, float stepT)
{
    // A spline without length gives an infinite stepT. The search also ends when t no longer grows.
    if (!(stepT > 0.0f && stepT <= FLT_MAX))
        return startT;
    Vector const start = CalculateSplineVector(startT);
    double const startDx = (double)start.x - point.x;
    double const startDy = (double)start.y - point.y;
    double const startDz = (double)start.z - point.z;
    float bestDistanceSq = (float)(startDx * startDx + startDz * startDz + startDy * startDy);

    float t = startT;
    for (;;)
    {
        float const nextT = t + stepT;
        if (nextT <= t)
            break;
        Vector const v = CalculateSplineVector(nextT);
        double const dx = (double)v.x - point.x;
        double const dy = (double)v.y - point.y;
        double const dz = (double)v.z - point.z;
        double const nextDistanceSq = dz * dz + dy * dy + dx * dx;
        // Also true for NaN, so that the search ends.
        if (!(nextDistanceSq <= bestDistanceSq))
            break;
        bestDistanceSq = (float)nextDistanceSq;
        t = nextT;
    }
    return t;
}
