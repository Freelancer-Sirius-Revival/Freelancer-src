// Geometry for the AI: rays against spheres, boxes and capsules, the time until two spheres meet,
// and angles to objects.
//
// See AISteerInternal.h.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "Decomp/BitCast.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    constexpr double CAPSULE_PARALLEL_COSINE = 0.999999999999;
    // The squared relative movement, squared once more, must reach this.
    constexpr float SWEEP_MIN_RELATIVE_MOTION = 0.01f;
    constexpr float NO_COLLISION_TIME = -1.0f;
    // A shorter direction becomes zero.
    constexpr float MIN_DIRECTION_LENGTH = 0.01f;
} // namespace

// Helpers local to this file.
namespace
{
    // The test with the 15 separating axes of two boxes.
    // Retail: 0x062e04c0
    bool OBBIntersect(const OrientedBox* a, const OrientedBox* b)
    {
        const Vector& AX = a->axisX;
        const Vector& AY = a->axisY;
        const Vector& AZ = a->axisZ;
        const Vector& BX = b->axisX;
        const Vector& BY = b->axisY;
        const Vector& BZ = b->axisZ;
        const Vector& AH = a->halfExtent;
        const Vector& BH = b->halfExtent;

        const float tx = b->center.x - a->center.x;
        const float ty = b->center.y - a->center.y;
        const float tz = b->center.z - a->center.z;

        const float r00 = (float)(((double)AX.z * BX.z + (double)BX.x * AX.x) + (double)AX.y * BX.y);
        const float r01 = (float)(((double)BY.z * AX.z + (double)BY.y * AX.y) + (double)BY.x * AX.x);
        const float r02 = (float)(((double)BZ.z * AX.z + (double)BZ.y * AX.y) + (double)BZ.x * AX.x);
        const float ta0 = (float)(((double)ty * AX.y + (double)tx * AX.x) + (double)tz * AX.z);
        const float absR00 = std::fabs(r00);
        const float absR01 = std::fabs(r01);
        const float absR02 = std::fabs(r02);
        if ((((double)absR00 * BH.x + (double)absR02 * BH.z) + (double)absR01 * BH.y) + AH.x < std::fabs(ta0))
            return false;

        const float r10 = (float)(((double)AY.y * BX.y + (double)AY.z * BX.z) + (double)AY.x * BX.x);
        const float r11 = (float)(((double)AY.z * BY.z + (double)AY.y * BY.y) + (double)BY.x * AY.x);
        const float r12 = (float)(((double)AY.z * BZ.z + (double)AY.y * BZ.y) + (double)AY.x * BZ.x);
        const float ta1 = (float)(((double)tz * AY.z + (double)ty * AY.y) + (double)tx * AY.x);
        const float absR10 = std::fabs(r10);
        const float absR11 = std::fabs(r11);
        const float absR12 = std::fabs(r12);
        if ((((double)absR10 * BH.x + (double)absR12 * BH.z) + (double)absR11 * BH.y) + AH.y < std::fabs(ta1))
            return false;

        const float r20 = (float)(((double)AZ.y * BX.y + (double)AZ.z * BX.z) + (double)BX.x * AZ.x);
        const float r21 = (float)(((double)AZ.z * BY.z + (double)AZ.y * BY.y) + (double)BY.x * AZ.x);
        const float r22 = (float)(((double)AZ.z * BZ.z + (double)AZ.y * BZ.y) + (double)AZ.x * BZ.x);
        const float ta2 = (float)(((double)tz * AZ.z + (double)ty * AZ.y) + (double)tx * AZ.x);
        const float absR20 = std::fabs(r20);
        const float absR21 = std::fabs(r21);
        const float absR22 = std::fabs(r22);
        if ((((double)absR22 * BH.z + (double)absR21 * BH.y) + (double)absR20 * BH.x) + AH.z < std::fabs(ta2))
            return false;

        if ((((double)absR20 * AH.z + (double)absR00 * AH.x) + (double)absR10 * AH.y) + BH.x <
            std::fabs(((double)tz * BX.z + (double)tx * BX.x) + (double)ty * BX.y))
            return false;
        if ((((double)absR21 * AH.z + (double)absR01 * AH.x) + (double)absR11 * AH.y) + BH.y <
            std::fabs(((double)tz * BY.z + (double)ty * BY.y) + (double)tx * BY.x))
            return false;
        if ((((double)absR22 * AH.z + (double)absR02 * AH.x) + (double)absR12 * AH.y) + BH.z <
            std::fabs(((double)tz * BZ.z + (double)ty * BZ.y) + (double)tx * BZ.x))
            return false;

        if (((double)absR02 * BH.y + (double)absR01 * BH.z) + ((double)absR10 * AH.z + (double)absR20 * AH.y) <
            std::fabs((double)ta2 * r10 - (double)r20 * ta1))
            return false;
        if (((double)absR11 * AH.z + (double)absR21 * AH.y) + ((double)absR02 * BH.x + (double)absR00 * BH.z) <
            std::fabs((double)ta2 * r11 - (double)r21 * ta1))
            return false;
        if (((double)absR12 * AH.z + (double)absR22 * AH.y) + ((double)absR01 * BH.x + (double)absR00 * BH.y) <
            std::fabs((double)ta2 * r12 - (double)r22 * ta1))
            return false;
        if (((double)absR20 * AH.x + (double)absR00 * AH.z) + ((double)absR12 * BH.y + (double)absR11 * BH.z) <
            std::fabs((double)r20 * ta0 - (double)ta2 * r00))
            return false;
        if (((double)absR21 * AH.x + (double)absR01 * AH.z) + ((double)absR12 * BH.x + (double)absR10 * BH.z) <
            std::fabs((double)r21 * ta0 - (double)ta2 * r01))
            return false;
        if (((double)absR22 * AH.x + (double)absR02 * AH.z) + ((double)absR11 * BH.x + (double)absR10 * BH.y) <
            std::fabs((double)r22 * ta0 - (double)ta2 * r02))
            return false;
        if (((double)absR10 * AH.x + (double)absR00 * AH.y) + ((double)absR22 * BH.y + (double)absR21 * BH.z) <
            std::fabs((double)ta1 * r00 - (double)r10 * ta0))
            return false;
        if (((double)absR11 * AH.x + (double)absR01 * AH.y) + ((double)absR20 * BH.z + (double)absR22 * BH.x) <
            std::fabs((double)ta1 * r01 - (double)r11 * ta0))
            return false;
        if (((double)absR12 * AH.x + (double)absR02 * AH.y) + ((double)absR20 * BH.y + (double)absR21 * BH.x) <
            std::fabs((double)ta1 * r02 - (double)r12 * ta0))
            return false;

        return true;
    }

    // aabbMinMax is min and max for x, y and z, in the space of xform.
    OrientedBox BuildOBBFromTransformAndAABB(const Transform& xform, const float* aabbMinMax)
    {
        OrientedBox box;
        box.axisX = MatrixColumn0(xform.rotation);
        box.axisY = MatrixColumn1(xform.rotation);
        box.axisZ = MatrixColumn2(xform.rotation);
        box.halfExtent.x = (float)(std::fabs((double)aabbMinMax[AABB_MAX_X] - aabbMinMax[AABB_MIN_X]) * 0.5);
        box.halfExtent.y = (float)(std::fabs((double)aabbMinMax[AABB_MAX_Y] - aabbMinMax[AABB_MIN_Y]) * 0.5);
        box.halfExtent.z = (float)(std::fabs((double)aabbMinMax[AABB_MAX_Z] - aabbMinMax[AABB_MIN_Z]) * 0.5);
        const Vector localMin{ aabbMinMax[AABB_MIN_X], aabbMinMax[AABB_MIN_Y], aabbMinMax[AABB_MIN_Z] };
        const Vector localCenter = Add(localMin, box.halfExtent);
        box.center = TransformPoint(xform, localCenter);
        return box;
    }
} // namespace

// Retail: 0x062e0a60
bool TransformedBoxesIntersect(const Transform& xformA, const float* aabbA, const Transform& xformB, const float* aabbB)
{
    const OrientedBox boxA = BuildOBBFromTransformAndAABB(xformA, aabbA);
    const OrientedBox boxB = BuildOBBFromTransformAndAABB(xformB, aabbB);
    return OBBIntersect(&boxA, &boxB);
}

// Helpers local to this file.
namespace
{
    // Cuts the range at one side of the box. False if the ray misses this side.
    bool ClipHalfSpace(float denom, float numer, float& tMin, float& tMax)
    {
        if (denom > 0.0f)
        {
            if ((double)denom * tMax < numer)
                return false;
            if ((double)denom * tMin < numer)
                tMin = (float)((double)numer / denom);
        }
        else if (denom < 0.0f)
        {
            if ((double)denom * tMin < numer)
                return false;
            if ((double)denom * tMax < numer)
                tMax = (float)((double)numer / denom);
        }
        else // the ray is parallel to the side
        {
            if (numer > 0.0f)
                return false;
        }
        return true;
    }
} // namespace

// rayDir is a unit vector. outT is the nearest hit ahead, and can be null.
// Retail: 0x062df830
bool RaySphereIntersect(const Vector& rayOrigin, const Vector& rayDir, const Vector& sphereCenter, const float& radius, float* outT)
{
    const double lx = (double)sphereCenter.x - rayOrigin.x;
    const double ly = (double)sphereCenter.y - rayOrigin.y;
    const double lz = (double)sphereCenter.z - rayOrigin.z;
    const float b = (float)((lz * rayDir.z + ly * rayDir.y) + lx * rayDir.x);
    const double disc = ((double)b * b - ((lx * lx + lz * lz) + ly * ly)) + (double)radius * radius;
    // Also true for NaN, from a ray between two equal points.
    if (!(disc >= 0.0))
        return false;

    const double sq = std::sqrt(disc);
    const float t0 = (float)(b - sq);
    const float t1 = (float)(sq + b);

    if (t0 < 0.0f)
    {
        if (t1 < 0.0f)
            return false;
        if (outT)
            *outT = t1;
        return true;
    }
    if (t1 < 0.0f)
    {
        if (outT)
            *outT = t0;
        return true;
    }
    if (outT)
        *outT = (t0 < t1) ? t0 : t1;
    return true;
}

// A range that the box does not change counts as a miss.
// Retail: 0x062df940
bool RayAABBIntersect(const Vector& localOrigin, const Vector& localDir, const Vector& halfExtent, float& tMin, float& tMax)
{
    const float inTMin = tMin;
    const float inTMax = tMax;

    if (!ClipHalfSpace(localDir.x, -(localOrigin.x + halfExtent.x), tMin, tMax))
        return false;
    if (!ClipHalfSpace(-localDir.x, localOrigin.x - halfExtent.x, tMin, tMax))
        return false;
    if (!ClipHalfSpace(localDir.y, -(localOrigin.y + halfExtent.y), tMin, tMax))
        return false;
    if (!ClipHalfSpace(-localDir.y, localOrigin.y - halfExtent.y, tMin, tMax))
        return false;
    if (!ClipHalfSpace(localDir.z, -(localOrigin.z + halfExtent.z), tMin, tMax))
        return false;
    if (!ClipHalfSpace(-localDir.z, localOrigin.z - halfExtent.z, tMin, tMax))
        return false;

    return tMin != inTMin || tMax != inTMax;
}

// Inside the box there is only the exit, in outPoints[0]. outPoints[1] then stays as it is.
// Retail: 0x062dfd80
bool RayOrientedBoxIntersect(const Vector& rayOrigin, const Vector& rayDir, const OrientedBox& box, int* outHitType, Vector* outPoints)
{
    const Vector o = Sub(rayOrigin, box.center);

    const Vector localOrigin{
        (float)(((double)o.z * box.axisX.z + (double)o.y * box.axisX.y) + (double)o.x * box.axisX.x),
        (float)(((double)o.z * box.axisY.z + (double)o.y * box.axisY.y) + (double)o.x * box.axisY.x),
        (float)(((double)o.z * box.axisZ.z + (double)o.y * box.axisZ.y) + (double)o.x * box.axisZ.x),
    };
    const Vector localDir{
        (float)(((double)box.axisX.y * rayDir.y + (double)box.axisX.z * rayDir.z) + (double)box.axisX.x * rayDir.x),
        (float)(((double)box.axisY.y * rayDir.y + (double)box.axisY.z * rayDir.z) + (double)box.axisY.x * rayDir.x),
        (float)(((double)box.axisZ.y * rayDir.y + (double)box.axisZ.z * rayDir.z) + (double)rayDir.x * box.axisZ.x),
    };

    float tMin = 0.0f;
    float tMax = FLT_MAX;
    if (!RayAABBIntersect(localOrigin, localDir, box.halfExtent, tMin, tMax))
    {
        *outHitType = RAY_BOX_MISS;
        return false;
    }

    const float exitZProduct = tMax * rayDir.z;
    const Vector exit{
        (float)((double)tMax * rayDir.x + rayOrigin.x),
        (float)((double)tMax * rayDir.y + rayOrigin.y),
        exitZProduct + rayOrigin.z };

    if (tMin > 0.0f)
    {
        *outHitType = RAY_BOX_ENTER;
        const Vector scaled{ tMin * rayDir.x, tMin * rayDir.y, tMin * rayDir.z };
        outPoints[0] = Vector{ scaled.x + rayOrigin.x, scaled.y + rayOrigin.y, scaled.z + rayOrigin.z };
        outPoints[1] = exit;
        return true;
    }

    *outHitType = RAY_BOX_INSIDE;
    outPoints[0] = exit;
    return true;
}

// The nearest point of the box on the ray. outStartsInside can be null.
// Retail: 0x062dffd0
bool RayTransformedBoxNearestHit(const Vector& rayOrigin, const Vector& rayDir,
                                            const Transform& xform, const float* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside)
{
    const OrientedBox box = BuildOBBFromTransformAndAABB(xform, aabbMinMax);

    if (outStartsInside != nullptr)
        *outStartsInside = false;

    const Vector diff{ rayOrigin.x - box.center.x,
                       rayOrigin.y - box.center.y,
                       rayOrigin.z - box.center.z };

    // Six separating axes: the three of the box, then their cross products with the ray.

    const double wdU0 = ((double)box.axisX.z * rayDir.z + (double)box.axisX.y * rayDir.y) + (double)box.axisX.x * rayDir.x;
    const float aWdU0 = (float)std::fabs(wdU0);
    const double ddU0 = ((double)diff.z * box.axisX.z + (double)diff.y * box.axisX.y) + (double)diff.x * box.axisX.x;
    if (std::fabs(ddU0) > box.halfExtent.x && ddU0 * wdU0 >= 0.0)
        return false;

    const double wdU1 = ((double)box.axisY.x * rayDir.x + (double)box.axisY.y * rayDir.y) + (double)box.axisY.z * rayDir.z;
    const float aWdU1 = (float)std::fabs(wdU1);
    const double ddU1 = ((double)box.axisY.z * diff.z + (double)box.axisY.y * diff.y) + (double)box.axisY.x * diff.x;
    if (std::fabs(ddU1) > box.halfExtent.y && ddU1 * wdU1 >= 0.0)
        return false;

    const double wdU2 = ((double)box.axisZ.x * rayDir.x + (double)box.axisZ.y * rayDir.y) + (double)box.axisZ.z * rayDir.z;
    const float aWdU2 = (float)std::fabs(wdU2);
    const double ddU2 = ((double)box.axisZ.z * diff.z + (double)box.axisZ.y * diff.y) + (double)box.axisZ.x * diff.x;
    if (std::fabs(ddU2) > box.halfExtent.z && ddU2 * wdU2 >= 0.0)
        return false;

    const float wxDx = (float)((double)diff.z * rayDir.y - (double)diff.y * rayDir.z);
    const float wxDy = (float)((double)diff.x * rayDir.z - (double)diff.z * rayDir.x);
    const double wxDzExact = (double)diff.y * rayDir.x - (double)diff.x * rayDir.y;
    const float wxDz = (float)wxDzExact;

    const double aWxDdU0 = std::fabs((wxDzExact * box.axisX.z + (double)wxDy * box.axisX.y) + (double)wxDx * box.axisX.x);
    if (aWxDdU0 > (double)aWdU2 * box.halfExtent.y + (double)box.halfExtent.z * aWdU1)
        return false;

    const double aWxDdU1 = std::fabs(((double)box.axisY.z * wxDz + (double)box.axisY.y * wxDy) + (double)box.axisY.x * wxDx);
    if (aWxDdU1 > (double)aWdU2 * box.halfExtent.x + (double)box.halfExtent.z * aWdU0)
        return false;

    const double aWxDdU2 = std::fabs(((double)box.axisZ.z * wxDz + (double)box.axisZ.y * wxDy) + (double)box.axisZ.x * wxDx);
    if ((double)box.halfExtent.y * aWdU0 + (double)aWdU1 * box.halfExtent.x < aWxDdU2)
        return false;

    int hitType = RAY_BOX_MISS;
    // RayOrientedBoxIntersect can miss although the test above passes, for example with a direction
    // of NaN. The result is then the origin.
    Vector hitPoints[2] = { Vector{ 0.0f, 0.0f, 0.0f }, Vector{ 0.0f, 0.0f, 0.0f } };
    RayOrientedBoxIntersect(rayOrigin, rayDir, box, &hitType, hitPoints);

    if (hitType == RAY_BOX_INSIDE)
    {
        if (outStartsInside != nullptr)
            *outStartsInside = true;
        *outPoint = hitPoints[0];
        return true;
    }

    const double d0X = (double)hitPoints[0].x - rayOrigin.x;
    const double d0Y = (double)hitPoints[0].y - rayOrigin.y;
    const double d0Z = (double)hitPoints[0].z - rayOrigin.z;
    const double d1X = (double)hitPoints[1].x - rayOrigin.x;
    const double d1Y = (double)hitPoints[1].y - rayOrigin.y;
    const float d1Z = (float)((double)hitPoints[1].z - rayOrigin.z);
    const double dist0Sq = (d0Z * d0Z + d0Y * d0Y) + d0X * d0X;
    const double dist1Sq = ((double)d1Z * d1Z + d1Y * d1Y) + d1X * d1X;

    *outPoint = dist1Sq <= dist0Sq ? hitPoints[1] : hitPoints[0];
    return true;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x062df7f0
    double FastInvSqrtX87(float x)
    {
        const double half = (double)x * 0.5f;
        unsigned bits = BitCast<unsigned>(x);
        bits = FAST_INV_SQRT_SEED - (bits >> 1);
        const float y = BitCast<float>(bits);
        return 1.5f * (double)y - (half * y) * ((double)y * y);
    }
} // namespace

// dir and the two results are at right angles to each other.
// Retail: 0x062e0cf0
void BuildPerpendicularBasis(Vector* out1, Vector* out2, Vector* dir, bool alreadyNormalized)
{
    if (!alreadyNormalized)
    {
        const double invLen = 1.0 / std::sqrt(((double)dir->x * dir->x + (double)dir->y * dir->y) +
                                              (double)dir->z * dir->z);
        dir->x = (float)(invLen * dir->x);
        dir->y = (float)(invLen * dir->y);
        dir->z = (float)(invLen * dir->z);
    }

    if (std::fabs(dir->y) > std::fabs(dir->x))
    {
        const double scale = FastInvSqrtX87((float)((double)dir->y * dir->y + (double)dir->z * dir->z));
        out1->x = 0.0f;
        out1->y = (float)(scale * dir->z);
        out1->z = (float)(-(scale * dir->y));
    }
    else
    {
        const double scale = FastInvSqrtX87((float)((double)dir->x * dir->x + (double)dir->z * dir->z));
        out1->y = 0.0f;
        out1->x = (float)(-(scale * dir->z));
        out1->z = (float)(scale * dir->x);
    }

    const float x = (float)((double)out1->z * dir->y - (double)out1->y * dir->z);
    const float y = (float)((double)out1->x * dir->z - (double)out1->z * dir->x);
    const float z = (float)((double)out1->y * dir->x - (double)out1->x * dir->y);
    out2->x = x;
    out2->y = y;
    out2->z = z;
}

// Hits on the side of the capsule come before those on its ends. Up to two values go to outT.
// Retail: 0x062e0e10
int RaySegmentCapsuleIntersect(const Vector& rayOrigin, const Vector& rayDir, float radius,
                                           const Vector& segStart, const Vector& segDir, float* outT)
{
    const double axisLenSqExact = ((double)segDir.x * segDir.x + (double)segDir.y * segDir.y) +
                                  (double)segDir.z * segDir.z;
    const float height = (float)InlineFastLength(axisLenSqExact);
    const double invAxisLen = 1.0 / std::sqrt(axisLenSqExact);
    Vector unitAxis{ (float)(segDir.x * invAxisLen), (float)(segDir.y * invAxisLen), (float)(segDir.z * invAxisLen) };

    Vector basis1, basis2;
    BuildPerpendicularBasis(&basis1, &basis2, &unitAxis, true);

    const float d1 = (float)(((double)basis1.x * rayDir.x + (double)basis1.z * rayDir.z) + (double)basis1.y * rayDir.y);
    const float d2 = (float)(((double)basis2.x * rayDir.x + (double)basis2.z * rayDir.z) + (double)basis2.y * rayDir.y);
    const float d3 = (float)(((double)unitAxis.x * rayDir.x + (double)unitAxis.z * rayDir.z) + (double)unitAxis.y * rayDir.y);

    const float d2Sq = d2 * d2;
    const float d1Sq = d1 * d1;
    const double dirLenSqExact = ((double)d3 * d3 + d2Sq) + d1Sq;
    const float invDirLen = (float)(1.0 / InlineFastLength(dirLenSqExact));

    const double rx = (double)rayOrigin.x - segStart.x;
    const double ry = (double)rayOrigin.y - segStart.y;
    const double rz = (double)rayOrigin.z - segStart.z;
    const float o1 = (float)(((double)basis1.z * rz + ry * basis1.y) + rx * basis1.x);
    const float o2 = (float)(((double)basis2.z * rz + ry * basis2.y) + rx * basis2.x);
    const float o3 = (float)((rz * unitAxis.z + ry * unitAxis.y) + rx * unitAxis.x);

    const double radiusSqExact = (double)radius * radius;

    if (std::fabs(d3) >= CAPSULE_PARALLEL_COSINE)
    {
        const double disc = (radiusSqExact - (double)o1 * o1) - (double)o2 * o2;
        if (disc < 0.0)
            return 0;
        const double sqrtDisc = std::sqrt(disc);
        outT[0] = (float)(-((o3 + sqrtDisc) * invDirLen));
        outT[1] = (float)((((double)height - o3) + sqrtDisc) * invDirLen);
        return 2;
    }

    const float a = d2Sq + d1Sq;
    float b = (float)((double)d2 * o2 + (double)d1 * o1);
    float c = (float)(((double)o2 * o2 + (double)o1 * o1) - radiusSqExact);
    const double cylDiscExact = (double)b * b - (double)c * a;
    if (cylDiscExact < 0.0)
        return 0;
    const float cylDisc = (float)cylDiscExact;

    int count = 0;
    if (cylDisc > 0.0f)
    {
        const double sqrtCylDisc = std::sqrt((double)cylDisc);
        const double invA = 1.0f / (double)a;
        const double t0Exact = (-(double)b - sqrtCylDisc) * invA;
        const float t0 = (float)t0Exact;
        const double axisCoord0 = t0Exact * d3 + o3;
        if (axisCoord0 >= 0.0 && axisCoord0 <= height)
            outT[count++] = t0 * invDirLen;

        const float t1 = (float)((sqrtCylDisc - b) * invA);
        const double axisCoord1 = (double)t1 * d3 + o3;
        if (axisCoord1 >= 0.0 && axisCoord1 <= height)
            outT[count++] = t1 * invDirLen;

        if (count == 2)
            return 2;
    }
    else
    {
        const double tExact = -((double)b / a);
        const float t = (float)tExact;
        const double axisCoord = tExact * d3 + o3;
        if (axisCoord >= 0.0 && axisCoord <= height)
        {
            outT[0] = t * invDirLen;
            return 1;
        }
    }

    // The end at segStart.
    b = (float)((double)o3 * d3 + b);
    c = (float)((double)o3 * o3 + c);
    const double discApex = (double)b * b - c;
    bool apexRoots = false;
    double tApexNear = 0.0;
    double tApexFar = 0.0;
    if (discApex > 0.0)
    {
        const double sqrtDiscApex = std::sqrt(discApex);
        tApexNear = -(double)b - sqrtDiscApex;
        tApexFar = sqrtDiscApex - b;
        apexRoots = true;
        if ((double)d3 * tApexNear + o3 <= 0.0)
        {
            outT[count++] = (float)(tApexNear * invDirLen);
            if (count == 2)
                return 2;
        }
    }
    else if (discApex == 0.0)
    {
        tApexFar = -(double)b;
        apexRoots = true;
    }
    if (apexRoots)
    {
        if ((double)d3 * tApexFar + o3 <= 0.0)
        {
            outT[count++] = (float)(tApexFar * invDirLen);
            if (count == 2)
                return 2;
        }
    }

    // The end at segStart + segDir.
    const double bTopExact = (double)b - (double)d3 * height;
    b = (float)bTopExact;
    const double cTop = ((double)height - ((double)o3 + o3)) * height + c;
    const double discTop = bTopExact * b - cTop;
    bool topRoots = false;
    double tTopFar = 0.0;
    if (discTop > 0.0)
    {
        const double sqrtDiscTop = std::sqrt(discTop);
        const double tTopNear = -(double)b - sqrtDiscTop;
        tTopFar = sqrtDiscTop - b;
        topRoots = true;
        if ((double)d3 * tTopNear + o3 >= height)
        {
            outT[count++] = (float)(tTopNear * invDirLen);
            if (count == 2)
                return 2;
        }
    }
    else if (discTop == 0.0)
    {
        tTopFar = -(double)b;
        topRoots = true;
    }
    if (!topRoots)
        return count;

    if ((double)d3 * tTopFar + o3 >= height)
    {
        outT[count++] = (float)(tTopFar * invDirLen);
        if (count == 2)
            return 2;
    }

    return count;
}

// The first hit ahead in the order of RaySegmentCapsuleIntersect, even if the other one is nearer.
// Retail: 0x062e1330
bool RaySegmentCapsuleFirstHit(const Vector& rayOrigin, const Vector& rayDir, float radius,
                                           const Vector& segStart, const Vector& segDir, Vector* outPoint)
{
    float ts[2];
    const int hitCount = RaySegmentCapsuleIntersect(rayOrigin, rayDir, radius, segStart, segDir, ts);

    Vector points[2] = { Vector{ 0.0f, 0.0f, 0.0f }, Vector{ 0.0f, 0.0f, 0.0f } };
    int validCount = 0;
    for (int i = 0; i < hitCount; ++i)
    {
        if (ts[i] < 0.0f)
            continue;

        const float t = ts[i];
        const float ty = t * rayDir.y;
        const float tz = t * rayDir.z;
        points[validCount] = Vector{ (float)((double)t * rayDir.x + rayOrigin.x),
                                     ty + rayOrigin.y,
                                     tz + rayOrigin.z };
        ++validCount;
    }
    *outPoint = points[0];
    return validCount > 0;
}

// Retail: 0x062e1410
bool PointInCapsule(const Vector& point, float radius, const Vector& segStart, const Vector& segDir)
{
    double ox = (double)point.x - segStart.x;
    double oy = (double)point.y - segStart.y;
    double oz = (double)point.z - segStart.z;

    const double dotExact = (oz * segDir.z + oy * segDir.y) + ox * segDir.x;
    const float dot = (float)dotExact;
    if (dotExact > 0.0)
    {
        const float segLenSq = (float)(((double)segDir.x * segDir.x + (double)segDir.y * segDir.y) +
                                       (double)segDir.z * segDir.z);
        if (dot < segLenSq)
        {
            const double t = (double)dot / segLenSq;
            ox -= (float)(t * segDir.x);
            oy -= (float)(t * segDir.y);
            oz -= t * segDir.z;
        }
        else
        {
            ox -= segDir.x;
            oy -= segDir.y;
            oz -= segDir.z;
        }
    }

    const double distSq = (oz * oz + ox * ox) + oy * oy;
    return (double)radius * radius >= distSq;
}

// Retail: 0x062e1630
double ClampedDot3(const Vector& a, const Vector& b)
{
    const double dot = ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    if (dot > 1.0)
        return 1.0;
    if (dot < -1.0)
        return -1.0;
    return dot;
}

// Spheres move from a0 to a1 and from b0 to b1. outT is the part of the way until they touch, and
// can be above 1. 0 if they touch already.
// Retail: 0x062e18f0
bool SweptSphereCollisionTime(float radiusA, const Vector& a0, const Vector& a1,
                                          float radiusB, const Vector& b0, const Vector& b1, float* outT)
{
    const double dAx = (double)a1.x - a0.x;
    const double dAy = (double)a1.y - a0.y;
    const float dAz = a1.z - a0.z;
    const double dBx = (double)b1.x - b0.x;
    const float dBy = b1.y - b0.y;
    const float dBz = b1.z - b0.z;
    const float px = b0.x - a0.x;
    const float py = b0.y - a0.y;
    const float pz = b0.z - a0.z;
    const float vx = (float)(dBx - dAx);
    const double vy = dBy - dAy;
    const double vz = (double)dBz - dAz;
    const float radiusSum = radiusA + radiusB;

    const float a = (float)((vz * vz + vy * vy) + (double)vx * vx);
    const double bHalf = (vz * pz + vy * py) + (double)vx * px;
    const float b = (float)(bHalf + bHalf);
    const double c0 = ((double)pz * pz + (double)py * py) + (double)px * px;
    const double combinedRadiusSq = (double)radiusSum * radiusSum;

    if (c0 <= combinedRadiusSq)
    {
        *outT = 0.0f;
        return true;
    }

    const float disc = (float)((double)b * b - ((c0 - combinedRadiusSq) * a) * 4.0f);
    if (disc >= 0.0f && (double)a * a >= SWEEP_MIN_RELATIVE_MOTION)
    {
        const double sqrtDisc = std::sqrt((double)disc);
        const double invTwoA = 1.0f / ((double)a + a);
        const float root2 = (float)((sqrtDisc - b) * invTwoA);
        const double root1 = (-(double)b - sqrtDisc) * invTwoA;
        const float t = (root2 > root1) ? (float)root1 : root2;
        *outT = t;
        return t >= 0.0f;
    }

    *outT = NO_COLLISION_TIME;
    return false;
}

// Helpers local to this file.
namespace
{
    double BearingClampedAcos(float dot)
    {
        if (dot > 1.0f)
        {
            dot = 1.0f;
        }
        else if (dot < -1.0f)
        {
            dot = -1.0f;
        }
        return std::fabs(X87Acos((double)dot));
    }
} // namespace

// The angle between the forward direction of self and the direction to target, in radians.
// Retail: 0x062e1aa0
double BearingAngleToIface(const IObjInspect* self, const IObjInspect* target)
{
    if (self == nullptr || target == nullptr)
    {
        return 0.0;
    }

    Vector posTarget;
    GetIfacePositionOrZero(&posTarget, target);
    Vector posSelf;
    GetIfacePositionOrZero(&posSelf, self);

    const Matrix& m = self->GetTransform().rotation;

    const float dx = posSelf.x - posTarget.x;
    const float dy = posSelf.y - posTarget.y;
    const float dz = posSelf.z - posTarget.z;

    const double len = std::sqrt(((double)dz * dz + (double)dy * dy)
                                 + (double)dx * dx);

    float nx;
    float ny;
    double nz;
    if (len > (double)MIN_DIRECTION_LENGTH)
    {
        const double inv = 1.0 / len;
        nx = (float)(dx * inv);
        ny = (float)(dy * inv);
        nz = dz * inv;
    }
    else
    {
        nx = 0.0f;
        ny = 0.0f;
        nz = 0.0;
    }

    const float dot = (float)((nz * m.e[2][2] + (double)ny * m.e[1][2])
                                         + (double)m.e[0][2] * nx);
    return BearingClampedAcos(dot);
}

// Rounds differently from BearingAngleToIface.
// Retail: 0x062e1c90
double BearingAngleToPoint(const IObjInspect* self, const Vector& comparisonPoint)
{
    if (self == nullptr)
    {
        return 0.0;
    }

    Vector posSelf;
    GetIfacePositionOrZero(&posSelf, self);

    const Matrix& m = self->GetTransform().rotation;

    const float dx = posSelf.x - comparisonPoint.x;
    const float dy = posSelf.y - comparisonPoint.y;
    const float dz = posSelf.z - comparisonPoint.z;

    const double len = std::sqrt(((double)dz * dz + (double)dy * dy)
                                 + (double)dx * dx);

    double nx;
    double ny;
    double nz;
    if (len > (double)MIN_DIRECTION_LENGTH)
    {
        const float inv = (float)(1.0 / len);
        nx = (double)inv * dx;
        ny = (double)dy * inv;
        nz = (double)dz * inv;
    }
    else
    {
        nx = 0.0;
        ny = 0.0;
        nz = 0.0;
    }

    const float dot = (float)((nz * m.e[2][2] + ny * m.e[1][2]) + nx * m.e[0][2]);
    return BearingClampedAcos(dot);
}
