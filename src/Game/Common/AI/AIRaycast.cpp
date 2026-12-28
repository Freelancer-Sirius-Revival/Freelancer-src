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
    bool OBBIntersect(OrientedBox const* a, OrientedBox const* b)
    {
        Vector const& AX = a->axisX;
        Vector const& AY = a->axisY;
        Vector const& AZ = a->axisZ;
        Vector const& BX = b->axisX;
        Vector const& BY = b->axisY;
        Vector const& BZ = b->axisZ;
        Vector const& AH = a->halfExtent;
        Vector const& BH = b->halfExtent;

        float const tx = b->center.x - a->center.x;
        float const ty = b->center.y - a->center.y;
        float const tz = b->center.z - a->center.z;

        float const r00 = (float)(((double)AX.z * BX.z + (double)BX.x * AX.x) + (double)AX.y * BX.y);
        float const r01 = (float)(((double)BY.z * AX.z + (double)BY.y * AX.y) + (double)BY.x * AX.x);
        float const r02 = (float)(((double)BZ.z * AX.z + (double)BZ.y * AX.y) + (double)BZ.x * AX.x);
        float const ta0 = (float)(((double)ty * AX.y + (double)tx * AX.x) + (double)tz * AX.z);
        float const absR00 = std::fabs(r00);
        float const absR01 = std::fabs(r01);
        float const absR02 = std::fabs(r02);
        if ((((double)absR00 * BH.x + (double)absR02 * BH.z) + (double)absR01 * BH.y) + AH.x < std::fabs(ta0))
            return false;

        float const r10 = (float)(((double)AY.y * BX.y + (double)AY.z * BX.z) + (double)AY.x * BX.x);
        float const r11 = (float)(((double)AY.z * BY.z + (double)AY.y * BY.y) + (double)BY.x * AY.x);
        float const r12 = (float)(((double)AY.z * BZ.z + (double)AY.y * BZ.y) + (double)AY.x * BZ.x);
        float const ta1 = (float)(((double)tz * AY.z + (double)ty * AY.y) + (double)tx * AY.x);
        float const absR10 = std::fabs(r10);
        float const absR11 = std::fabs(r11);
        float const absR12 = std::fabs(r12);
        if ((((double)absR10 * BH.x + (double)absR12 * BH.z) + (double)absR11 * BH.y) + AH.y < std::fabs(ta1))
            return false;

        float const r20 = (float)(((double)AZ.y * BX.y + (double)AZ.z * BX.z) + (double)BX.x * AZ.x);
        float const r21 = (float)(((double)AZ.z * BY.z + (double)AZ.y * BY.y) + (double)BY.x * AZ.x);
        float const r22 = (float)(((double)AZ.z * BZ.z + (double)AZ.y * BZ.y) + (double)AZ.x * BZ.x);
        float const ta2 = (float)(((double)tz * AZ.z + (double)ty * AZ.y) + (double)tx * AZ.x);
        float const absR20 = std::fabs(r20);
        float const absR21 = std::fabs(r21);
        float const absR22 = std::fabs(r22);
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
    OrientedBox BuildOBBFromTransformAndAABB(Transform const& xform, float const* aabbMinMax)
    {
        OrientedBox box;
        box.axisX = MatrixColumn0(xform.rotation);
        box.axisY = MatrixColumn1(xform.rotation);
        box.axisZ = MatrixColumn2(xform.rotation);
        box.halfExtent.x = (float)(std::fabs((double)aabbMinMax[AABB_MAX_X] - aabbMinMax[AABB_MIN_X]) * 0.5);
        box.halfExtent.y = (float)(std::fabs((double)aabbMinMax[AABB_MAX_Y] - aabbMinMax[AABB_MIN_Y]) * 0.5);
        box.halfExtent.z = (float)(std::fabs((double)aabbMinMax[AABB_MAX_Z] - aabbMinMax[AABB_MIN_Z]) * 0.5);
        Vector const localMin{ aabbMinMax[AABB_MIN_X], aabbMinMax[AABB_MIN_Y], aabbMinMax[AABB_MIN_Z] };
        Vector const localCenter = Add(localMin, box.halfExtent);
        box.center = TransformPoint(xform, localCenter);
        return box;
    }
} // namespace

// Retail: 0x062e0a60
bool TransformedBoxesIntersect(Transform const& xformA, float const* aabbA, Transform const& xformB, float const* aabbB)
{
    OrientedBox const boxA = BuildOBBFromTransformAndAABB(xformA, aabbA);
    OrientedBox const boxB = BuildOBBFromTransformAndAABB(xformB, aabbB);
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
bool RaySphereIntersect(Vector const& rayOrigin, Vector const& rayDir, Vector const& sphereCenter, float const& radius, float* outT)
{
    double const lx = (double)sphereCenter.x - rayOrigin.x;
    double const ly = (double)sphereCenter.y - rayOrigin.y;
    double const lz = (double)sphereCenter.z - rayOrigin.z;
    float const b = (float)((lz * rayDir.z + ly * rayDir.y) + lx * rayDir.x);
    double const disc = ((double)b * b - ((lx * lx + lz * lz) + ly * ly)) + (double)radius * radius;
    // Also true for NaN, from a ray between two equal points.
    if (!(disc >= 0.0))
        return false;

    double const sq = std::sqrt(disc);
    float const t0 = (float)(b - sq);
    float const t1 = (float)(sq + b);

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
bool RayAABBIntersect(Vector const& localOrigin, Vector const& localDir, Vector const& halfExtent, float& tMin, float& tMax)
{
    float const inTMin = tMin;
    float const inTMax = tMax;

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
bool RayOrientedBoxIntersect(Vector const& rayOrigin, Vector const& rayDir, OrientedBox const& box, int* outHitType, Vector* outPoints)
{
    Vector const o = Sub(rayOrigin, box.center);

    Vector const localOrigin{
        (float)(((double)o.z * box.axisX.z + (double)o.y * box.axisX.y) + (double)o.x * box.axisX.x),
        (float)(((double)o.z * box.axisY.z + (double)o.y * box.axisY.y) + (double)o.x * box.axisY.x),
        (float)(((double)o.z * box.axisZ.z + (double)o.y * box.axisZ.y) + (double)o.x * box.axisZ.x),
    };
    Vector const localDir{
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

    float const exitZProduct = tMax * rayDir.z;
    Vector const exit{
        (float)((double)tMax * rayDir.x + rayOrigin.x),
        (float)((double)tMax * rayDir.y + rayOrigin.y),
        exitZProduct + rayOrigin.z };

    if (tMin > 0.0f)
    {
        *outHitType = RAY_BOX_ENTER;
        Vector const scaled{ tMin * rayDir.x, tMin * rayDir.y, tMin * rayDir.z };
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
bool RayTransformedBoxNearestHit(Vector const& rayOrigin, Vector const& rayDir,
                                            Transform const& xform, float const* aabbMinMax,
                                            Vector* outPoint, bool* outStartsInside)
{
    OrientedBox const box = BuildOBBFromTransformAndAABB(xform, aabbMinMax);

    if (outStartsInside != nullptr)
        *outStartsInside = false;

    Vector const diff{ rayOrigin.x - box.center.x,
                       rayOrigin.y - box.center.y,
                       rayOrigin.z - box.center.z };

    // Six separating axes: the three of the box, then their cross products with the ray.

    double const wdU0 = ((double)box.axisX.z * rayDir.z + (double)box.axisX.y * rayDir.y) + (double)box.axisX.x * rayDir.x;
    float const aWdU0 = (float)std::fabs(wdU0);
    double const ddU0 = ((double)diff.z * box.axisX.z + (double)diff.y * box.axisX.y) + (double)diff.x * box.axisX.x;
    if (std::fabs(ddU0) > box.halfExtent.x && ddU0 * wdU0 >= 0.0)
        return false;

    double const wdU1 = ((double)box.axisY.x * rayDir.x + (double)box.axisY.y * rayDir.y) + (double)box.axisY.z * rayDir.z;
    float const aWdU1 = (float)std::fabs(wdU1);
    double const ddU1 = ((double)box.axisY.z * diff.z + (double)box.axisY.y * diff.y) + (double)box.axisY.x * diff.x;
    if (std::fabs(ddU1) > box.halfExtent.y && ddU1 * wdU1 >= 0.0)
        return false;

    double const wdU2 = ((double)box.axisZ.x * rayDir.x + (double)box.axisZ.y * rayDir.y) + (double)box.axisZ.z * rayDir.z;
    float const aWdU2 = (float)std::fabs(wdU2);
    double const ddU2 = ((double)box.axisZ.z * diff.z + (double)box.axisZ.y * diff.y) + (double)box.axisZ.x * diff.x;
    if (std::fabs(ddU2) > box.halfExtent.z && ddU2 * wdU2 >= 0.0)
        return false;

    float const wxDx = (float)((double)diff.z * rayDir.y - (double)diff.y * rayDir.z);
    float const wxDy = (float)((double)diff.x * rayDir.z - (double)diff.z * rayDir.x);
    double const wxDzExact = (double)diff.y * rayDir.x - (double)diff.x * rayDir.y;
    float const wxDz = (float)wxDzExact;

    double const aWxDdU0 = std::fabs((wxDzExact * box.axisX.z + (double)wxDy * box.axisX.y) + (double)wxDx * box.axisX.x);
    if (aWxDdU0 > (double)aWdU2 * box.halfExtent.y + (double)box.halfExtent.z * aWdU1)
        return false;

    double const aWxDdU1 = std::fabs(((double)box.axisY.z * wxDz + (double)box.axisY.y * wxDy) + (double)box.axisY.x * wxDx);
    if (aWxDdU1 > (double)aWdU2 * box.halfExtent.x + (double)box.halfExtent.z * aWdU0)
        return false;

    double const aWxDdU2 = std::fabs(((double)box.axisZ.z * wxDz + (double)box.axisZ.y * wxDy) + (double)box.axisZ.x * wxDx);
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

    double const d0X = (double)hitPoints[0].x - rayOrigin.x;
    double const d0Y = (double)hitPoints[0].y - rayOrigin.y;
    double const d0Z = (double)hitPoints[0].z - rayOrigin.z;
    double const d1X = (double)hitPoints[1].x - rayOrigin.x;
    double const d1Y = (double)hitPoints[1].y - rayOrigin.y;
    float const d1Z = (float)((double)hitPoints[1].z - rayOrigin.z);
    double const dist0Sq = (d0Z * d0Z + d0Y * d0Y) + d0X * d0X;
    double const dist1Sq = ((double)d1Z * d1Z + d1Y * d1Y) + d1X * d1X;

    *outPoint = dist1Sq <= dist0Sq ? hitPoints[1] : hitPoints[0];
    return true;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x062df7f0
    double FastInvSqrtX87(float x)
    {
        double const half = (double)x * 0.5f;
        unsigned bits = BitCast<unsigned>(x);
        bits = FAST_INV_SQRT_SEED - (bits >> 1);
        float const y = BitCast<float>(bits);
        return 1.5f * (double)y - (half * y) * ((double)y * y);
    }

    // The coordinate of a ray along the axis of a capsule is Start + t * Rate.
    struct AxisRay
    {
        float Start;
        float Rate;
        float InvDirLen;
    };

    // The hits of the ray on the sphere at one end of a capsule, from t * t + 2 * b * t + c = 0 with
    // the discriminant disc. Only hits from minAxis to maxAxis count. Returns the new count.
    int AddCapsuleEndHits(AxisRay const& ray, float b, double disc, double minAxis, double maxAxis,
                          float* outT, int count)
    {
        if (!(disc >= 0.0))
            return count;

        double const sqrtDisc = std::sqrt(disc);
        double const tNear = -(double)b - sqrtDisc;
        double const tFar = sqrtDisc - b;

        double const nearAxis = (double)ray.Rate * tNear + ray.Start;
        if (disc > 0.0 && nearAxis >= minAxis && nearAxis <= maxAxis)
        {
            outT[count++] = (float)(tNear * ray.InvDirLen);
            if (count == 2)
                return count;
        }

        double const farAxis = (double)ray.Rate * tFar + ray.Start;
        if (farAxis >= minAxis && farAxis <= maxAxis)
            outT[count++] = (float)(tFar * ray.InvDirLen);
        return count;
    }
} // namespace

// dir and the two results are at right angles to each other.
// Retail: 0x062e0cf0
void BuildPerpendicularBasis(Vector* outTangent, Vector* outBitangent, Vector* dir, bool alreadyNormalized)
{
    if (!alreadyNormalized)
    {
        double const invLen = 1.0 / std::sqrt(((double)dir->x * dir->x + (double)dir->y * dir->y) +
                                              (double)dir->z * dir->z);
        dir->x = (float)(invLen * dir->x);
        dir->y = (float)(invLen * dir->y);
        dir->z = (float)(invLen * dir->z);
    }

    if (std::fabs(dir->y) > std::fabs(dir->x))
    {
        double const scale = FastInvSqrtX87((float)((double)dir->y * dir->y + (double)dir->z * dir->z));
        outTangent->x = 0.0f;
        outTangent->y = (float)(scale * dir->z);
        outTangent->z = (float)(-(scale * dir->y));
    }
    else
    {
        double const scale = FastInvSqrtX87((float)((double)dir->x * dir->x + (double)dir->z * dir->z));
        outTangent->y = 0.0f;
        outTangent->x = (float)(-(scale * dir->z));
        outTangent->z = (float)(scale * dir->x);
    }

    float const x = (float)((double)outTangent->z * dir->y - (double)outTangent->y * dir->z);
    float const y = (float)((double)outTangent->x * dir->z - (double)outTangent->z * dir->x);
    float const z = (float)((double)outTangent->y * dir->x - (double)outTangent->x * dir->y);
    outBitangent->x = x;
    outBitangent->y = y;
    outBitangent->z = z;
}

// Hits on the side of the capsule come before those on its ends. Up to two values go to outT.
// Retail: 0x062e0e10
int RaySegmentCapsuleIntersect(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, float* outT)
{
    double const axisLenSqExact = ((double)segDir.x * segDir.x + (double)segDir.y * segDir.y) +
                                  (double)segDir.z * segDir.z;
    float const height = (float)InlineFastLength(axisLenSqExact);
    double const invAxisLen = 1.0 / std::sqrt(axisLenSqExact);
    Vector unitAxis{ (float)(segDir.x * invAxisLen), (float)(segDir.y * invAxisLen), (float)(segDir.z * invAxisLen) };

    Vector tangent, bitangent;
    BuildPerpendicularBasis(&tangent, &bitangent, &unitAxis, true);

    float const dirTangent = (float)(((double)tangent.x * rayDir.x + (double)tangent.z * rayDir.z) + (double)tangent.y * rayDir.y);
    float const dirBitangent = (float)(((double)bitangent.x * rayDir.x + (double)bitangent.z * rayDir.z) + (double)bitangent.y * rayDir.y);
    float const dirAxis = (float)(((double)unitAxis.x * rayDir.x + (double)unitAxis.z * rayDir.z) + (double)unitAxis.y * rayDir.y);

    float const dirBitangentSq = dirBitangent * dirBitangent;
    float const dirTangentSq = dirTangent * dirTangent;
    double const dirLenSqExact = ((double)dirAxis * dirAxis + dirBitangentSq) + dirTangentSq;
    float const invDirLen = (float)(1.0 / InlineFastLength(dirLenSqExact));

    double const rx = (double)rayOrigin.x - segStart.x;
    double const ry = (double)rayOrigin.y - segStart.y;
    double const rz = (double)rayOrigin.z - segStart.z;
    float const originTangent = (float)(((double)tangent.z * rz + ry * tangent.y) + rx * tangent.x);
    float const originBitangent = (float)(((double)bitangent.z * rz + ry * bitangent.y) + rx * bitangent.x);
    float const originAxis = (float)((rz * unitAxis.z + ry * unitAxis.y) + rx * unitAxis.x);

    double const radiusSqExact = (double)radius * radius;

    if (std::fabs(dirAxis) >= CAPSULE_PARALLEL_COSINE)
    {
        double const disc = (radiusSqExact - (double)originTangent * originTangent) - (double)originBitangent * originBitangent;
        if (disc < 0.0)
            return 0;
        double const sqrtDisc = std::sqrt(disc);
        outT[0] = (float)(-((originAxis + sqrtDisc) * invDirLen));
        outT[1] = (float)((((double)height - originAxis) + sqrtDisc) * invDirLen);
        return 2;
    }

    float const a = dirBitangentSq + dirTangentSq;
    float b = (float)((double)dirBitangent * originBitangent + (double)dirTangent * originTangent);
    float c = (float)(((double)originBitangent * originBitangent + (double)originTangent * originTangent) - radiusSqExact);
    double const cylDiscExact = (double)b * b - (double)c * a;
    if (cylDiscExact < 0.0)
        return 0;
    float const cylDisc = (float)cylDiscExact;

    int count = 0;
    if (cylDisc > 0.0f)
    {
        double const sqrtCylDisc = std::sqrt((double)cylDisc);
        double const invA = 1.0f / (double)a;
        double const t0Exact = (-(double)b - sqrtCylDisc) * invA;
        float const t0 = (float)t0Exact;
        double const axisCoord0 = t0Exact * dirAxis + originAxis;
        if (axisCoord0 >= 0.0 && axisCoord0 <= height)
            outT[count++] = t0 * invDirLen;

        float const t1 = (float)((sqrtCylDisc - b) * invA);
        double const axisCoord1 = (double)t1 * dirAxis + originAxis;
        if (axisCoord1 >= 0.0 && axisCoord1 <= height)
            outT[count++] = t1 * invDirLen;

        if (count == 2)
            return 2;
    }
    else
    {
        double const tExact = -((double)b / a);
        float const t = (float)tExact;
        double const axisCoord = tExact * dirAxis + originAxis;
        if (axisCoord >= 0.0 && axisCoord <= height)
        {
            outT[0] = t * invDirLen;
            return 1;
        }
    }

    // The end at segStart.
    AxisRay const axisRay{ originAxis, dirAxis, invDirLen };
    b = (float)((double)originAxis * dirAxis + b);
    c = (float)((double)originAxis * originAxis + c);
    double const discStart = (double)b * b - c;
    count = AddCapsuleEndHits(axisRay, b, discStart, -HUGE_VAL, 0.0, outT, count);
    if (count == 2)
        return 2;

    // The end at segStart + segDir.
    double const bEndExact = (double)b - (double)dirAxis * height;
    b = (float)bEndExact;
    double const cEnd = ((double)height - ((double)originAxis + originAxis)) * height + c;
    double const discEnd = bEndExact * b - cEnd;
    return AddCapsuleEndHits(axisRay, b, discEnd, height, HUGE_VAL, outT, count);
}

// The first hit ahead in the order of RaySegmentCapsuleIntersect, even if the other one is nearer.
// Retail: 0x062e1330
bool RaySegmentCapsuleFirstHit(Vector const& rayOrigin, Vector const& rayDir, float radius,
                                           Vector const& segStart, Vector const& segDir, Vector* outPoint)
{
    float ts[2];
    int const hitCount = RaySegmentCapsuleIntersect(rayOrigin, rayDir, radius, segStart, segDir, ts);

    Vector points[2] = { Vector{ 0.0f, 0.0f, 0.0f }, Vector{ 0.0f, 0.0f, 0.0f } };
    int validCount = 0;
    for (int i = 0; i < hitCount; ++i)
    {
        if (ts[i] < 0.0f)
            continue;

        float const t = ts[i];
        float const ty = t * rayDir.y;
        float const tz = t * rayDir.z;
        points[validCount] = Vector{ (float)((double)t * rayDir.x + rayOrigin.x),
                                     ty + rayOrigin.y,
                                     tz + rayOrigin.z };
        ++validCount;
    }
    *outPoint = points[0];
    return validCount > 0;
}

// Retail: 0x062e1410
bool PointInCapsule(Vector const& point, float radius, Vector const& segStart, Vector const& segDir)
{
    double ox = (double)point.x - segStart.x;
    double oy = (double)point.y - segStart.y;
    double oz = (double)point.z - segStart.z;

    double const dotExact = (oz * segDir.z + oy * segDir.y) + ox * segDir.x;
    float const dot = (float)dotExact;
    if (dotExact > 0.0)
    {
        float const segLenSq = (float)(((double)segDir.x * segDir.x + (double)segDir.y * segDir.y) +
                                       (double)segDir.z * segDir.z);
        if (dot < segLenSq)
        {
            double const t = (double)dot / segLenSq;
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

    double const distSq = (oz * oz + ox * ox) + oy * oy;
    return (double)radius * radius >= distSq;
}

// Retail: 0x062e1630
double ClampedDot3(Vector const& a, Vector const& b)
{
    double const dot = ((double)a.z * b.z + (double)a.y * b.y) + (double)a.x * b.x;
    if (dot > 1.0)
        return 1.0;
    if (dot < -1.0)
        return -1.0;
    return dot;
}

// Spheres move from a0 to a1 and from b0 to b1. outT is the part of the way until they touch, and
// can be above 1. 0 if they touch already.
// Retail: 0x062e18f0
bool SweptSphereCollisionTime(float radiusA, Vector const& a0, Vector const& a1,
                                          float radiusB, Vector const& b0, Vector const& b1, float* outT)
{
    double const dAx = (double)a1.x - a0.x;
    double const dAy = (double)a1.y - a0.y;
    float const dAz = a1.z - a0.z;
    double const dBx = (double)b1.x - b0.x;
    float const dBy = b1.y - b0.y;
    float const dBz = b1.z - b0.z;
    float const px = b0.x - a0.x;
    float const py = b0.y - a0.y;
    float const pz = b0.z - a0.z;
    float const vx = (float)(dBx - dAx);
    double const vy = dBy - dAy;
    double const vz = (double)dBz - dAz;
    float const radiusSum = radiusA + radiusB;

    float const a = (float)((vz * vz + vy * vy) + (double)vx * vx);
    double const bHalf = (vz * pz + vy * py) + (double)vx * px;
    float const b = (float)(bHalf + bHalf);
    double const c0 = ((double)pz * pz + (double)py * py) + (double)px * px;
    double const combinedRadiusSq = (double)radiusSum * radiusSum;

    if (c0 <= combinedRadiusSq)
    {
        *outT = 0.0f;
        return true;
    }

    float const disc = (float)((double)b * b - ((c0 - combinedRadiusSq) * a) * 4.0f);
    if (disc >= 0.0f && (double)a * a >= SWEEP_MIN_RELATIVE_MOTION)
    {
        double const sqrtDisc = std::sqrt((double)disc);
        double const invTwoA = 1.0f / ((double)a + a);
        float const root2 = (float)((sqrtDisc - b) * invTwoA);
        double const root1 = (-(double)b - sqrtDisc) * invTwoA;
        float const t = (root2 > root1) ? (float)root1 : root2;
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
double BearingAngleToIface(IObjInspect const* self, IObjInspect const* target)
{
    if (self == nullptr || target == nullptr)
    {
        return 0.0;
    }

    Vector posTarget;
    GetIfacePositionOrZero(&posTarget, target);
    Vector posSelf;
    GetIfacePositionOrZero(&posSelf, self);

    Matrix const& m = self->GetTransform().rotation;

    float const dx = posSelf.x - posTarget.x;
    float const dy = posSelf.y - posTarget.y;
    float const dz = posSelf.z - posTarget.z;

    double const len = std::sqrt(((double)dz * dz + (double)dy * dy)
                                 + (double)dx * dx);

    float nx;
    float ny;
    double nz;
    if (len > (double)MIN_DIRECTION_LENGTH)
    {
        double const inv = 1.0 / len;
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

    float const dot = (float)((nz * m.e[2][2] + (double)ny * m.e[1][2])
                                         + (double)m.e[0][2] * nx);
    return BearingClampedAcos(dot);
}

// Rounds differently from BearingAngleToIface.
// Retail: 0x062e1c90
double BearingAngleToPoint(IObjInspect const* self, Vector const& comparisonPoint)
{
    if (self == nullptr)
    {
        return 0.0;
    }

    Vector posSelf;
    GetIfacePositionOrZero(&posSelf, self);

    Matrix const& m = self->GetTransform().rotation;

    float const dx = posSelf.x - comparisonPoint.x;
    float const dy = posSelf.y - comparisonPoint.y;
    float const dz = posSelf.z - comparisonPoint.z;

    double const len = std::sqrt(((double)dz * dz + (double)dy * dy)
                                 + (double)dx * dx);

    double nx;
    double ny;
    double nz;
    if (len > (double)MIN_DIRECTION_LENGTH)
    {
        float const inv = (float)(1.0 / len);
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

    float const dot = (float)((nz * m.e[2][2] + ny * m.e[1][2]) + nx * m.e[0][2]);
    return BearingClampedAcos(dot);
}
