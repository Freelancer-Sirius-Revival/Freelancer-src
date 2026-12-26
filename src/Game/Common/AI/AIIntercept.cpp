// Distances and directions between an AI ship and other objects.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/IObjDB.h"

#include <cmath>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    // A shorter direction becomes zero.
    constexpr float MIN_DIRECTION_LENGTH = 0.01f;
    // At a shorter distance the direction is the x axis of the ship.
    constexpr double AVOID_MIN_LOCAL_DISTANCE = 1e-5;
    // An obstacle is flat or tall if one side is this many times longer than the other.
    constexpr double OBSTACLE_SHAPE_RATIO = 2.0;
    // How much the direction along the long side counts.
    constexpr float OBSTACLE_AXIS_DAMPING = 0.3f;
    // For EstimateTurnCircleApproachCost. Only a point between the minimum and max(radius *
    // APPROACH_RANGE_RADII, APPROACH_MIN_RANGE) can have a result below 1.
    constexpr float APPROACH_MIN_DISTANCE = 0.01f;
    constexpr float APPROACH_RANGE_RADII = 5.0f;
    constexpr double APPROACH_MIN_RANGE = 100.0;
    constexpr float APPROACH_MIN_TURN_RADIUS = 0.01f;
} // namespace

namespace
{
    // The distance between the two spheres, at least 0.
    double ComputeCachedRadialClearance(AITarget* elem, AITarget* target)
    {
        const Vector targetPos = target->Position();
        const float targetRadius = target->Radius();

        const Vector& elemPos = elem->Position();

        const double dx = (double)elemPos.x - targetPos.x;
        const double dy = (double)elemPos.y - targetPos.y;
        const double dz = (double)elemPos.z - targetPos.z;
        const double distSq = (dz * dz + dy * dy) + dx * dx;
        const float dist = (float)InlineFastLength(distSq);

        const double clearance = dist - ((double)elem->Radius() + targetRadius);
        if (clearance < 0.0)
            return 0.0;
        return clearance;
    }
} // namespace

// From the sphere of the ship to the box of the target, 0 inside of it. If the ray misses, the
// distance to the centre of the target.
// Retail: 0x062e4660
double EstimateLeadInterceptDistance(AITarget* self, const IObjInspect* target)
{
    const Vector& elemPos = self->Iface->GetTransform().translation;
    const Vector& targetPos = target->GetPosition();

    Vector dir{ targetPos.x - elemPos.x, targetPos.y - elemPos.y, targetPos.z - elemPos.z };

    const double invLen = 1.0f / std::sqrt(((double)dir.z * dir.z +
                                            (double)dir.y * dir.y) +
                                           (double)dir.x * dir.x);
    dir.x = (float)(dir.x * invLen);
    dir.y = (float)(dir.y * invLen);
    dir.z = (float)(dir.z * invLen);

    const float radius = self->Radius();
    const Vector offset{ dir.x * radius, dir.y * radius, dir.z * radius };
    const Vector rayOrigin{ elemPos.x + offset.x, elemPos.y + offset.y, elemPos.z + offset.z };

    Vector boxMin;
    Vector boxMax;
    target->GetArchetypeExtents(boxMin, boxMax);
    const float aabb[6] = { boxMin.x, boxMax.x, boxMin.y, boxMax.y, boxMin.z, boxMax.z };

    bool startsInside = false;
    Vector hitPoint;
    if (!RayTransformedBoxNearestHit(rayOrigin, dir, target->GetTransform(), aabb, &hitPoint, &startsInside))
    {
        float unusedRadius;
        Vector centre;
        target->GetPhysicalRadius(unusedRadius, centre);
        const double dx = (double)centre.x - elemPos.x;
        const double dy = (double)centre.y - elemPos.y;
        const double dz = (double)centre.z - elemPos.z;
        return InlineFastLength((dz * dz + dy * dy) + dx * dx);
    }

    const double dx = (double)hitPoint.x - rayOrigin.x;
    const double dy = (double)hitPoint.y - rayOrigin.y;
    const double dz = (double)hitPoint.z - rayOrigin.z;
    const double hitDistSq = (dz * dz + dy * dy) + dx * dx;
    if (startsInside)
        return 0.0;
    return InlineFastLength(hitDistSq);
}

// Between fighters and freighters the distance of the spheres counts, otherwise the box of the
// target.
// Retail: 0x062e4350
bool IsWithinInterceptRange(AITarget* elem, AITarget* target, float threshold)
{
    return GetInterceptClearance(elem, target) <= threshold;
}

// Retail: 0x062e4d00
double GetInterceptClearance(AITarget* elem, AITarget* target)
{
    bool useRadii = false;
    if ((elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
        useRadii = (target->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;

    return useRadii
        ? ComputeCachedRadialClearance(elem, target)
        : EstimateLeadInterceptDistance(elem, target->Iface);
}

// Reads the target anew each time. For planets, suns and waypoints the distance of the spheres
// counts, too.
// Retail: 0x062e4500
bool IsWithinInterceptRangeOfIface(AITarget* elem, const IObjInspect* targetIface, float threshold)
{
    return GetInterceptClearanceOfIface(elem, targetIface) <= threshold;
}

// Retail: 0x062e4bb0
double GetInterceptClearanceOfIface(AITarget* elem, const IObjInspect* targetIface)
{
    unsigned targetFlags = 0;
    targetIface->GetType(targetFlags);

    const bool ownerIsFighterOrFreighter = (elem->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0;
    const bool useRadii = (ownerIsFighterOrFreighter && (targetFlags & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0) ||
                          (targetFlags & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_WAYPOINT)) != 0;

    if (!useRadii)
    {
        return EstimateLeadInterceptDistance(elem, targetIface);
    }

    float targetRadius = 0.0f;
    Vector targetPos{};
    targetIface->GetPhysicalRadius(targetRadius, targetPos);

    const Vector& elemPos = elem->Position();

    const double dx = (double)elemPos.x - targetPos.x;
    const double dy = (double)elemPos.y - targetPos.y;
    const double dz = (double)elemPos.z - targetPos.z;
    const double distSq = (dz * dz + dy * dy) + dx * dx;
    const float dist = (float)InlineFastLength(distSq);

    const double clearance = dist - ((double)elem->Radius() + targetRadius);
    if (clearance < 0.0)
        return 0.0;
    return clearance;
}

// Retail: 0x062e53e0
bool IsPointOutsideHeadingCone(const Vector& point, const IObjInspect* iface,
                                          float cosThreshold)
{
    Vector centre{ 0.0f, 0.0f, 0.0f };
    if (iface != nullptr)
    {
        float radius = 0.0f;
        if (iface->GetPhysicalRadius(radius, centre) != 0)
        {
            // An unknown radius gives the origin as the centre.
            centre = Vector{ 0.0f, 0.0f, 0.0f };
        }
    }

    Vector dir{ point.x - centre.x, point.y - centre.y, point.z - centre.z };

    const double length = std::sqrt(((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x);
    if (length > MIN_DIRECTION_LENGTH)
    {
        const double inv = 1.0 / length;
        dir.x = (float)(dir.x * inv);
        dir.y = (float)(dir.y * inv);
        dir.z = (float)(dir.z * inv);
    }
    else
    {
        dir = Vector{ 0.0f, 0.0f, 0.0f };
    }

    Vector heading{ 0.0f, 0.0f, 0.0f };
    if (iface != nullptr)
    {
        const Vector col2 = MatrixColumn2(iface->GetTransform().rotation);
        Vec3Assign(&heading, -col2.x, -col2.y, -col2.z);
    }

    const double dot = ClampCos11(DotZyx(dir, heading));

    return dot < cosThreshold;
}

// Whether both look in the same half of space and elem is outside the cone of the target.
// Retail: 0x062e5190
bool IsAlignedAndOutsideHeadingCone(AITarget* elem, const IObjInspect* targetIface, float cosThreshold)
{
    const IObjInspect* const target = targetIface;

    Vector targetHeading{ 0.0f, 0.0f, 0.0f };
    if (target != nullptr)
    {
        const Vector col2 = MatrixColumn2(target->GetTransform().rotation);
        targetHeading = -col2;
    }

    Vector ownerHeading{ 0.0f, 0.0f, 0.0f };
    {
        const Vector col2 = MatrixColumn2(elem->Iface->GetTransform().rotation);
        ownerHeading = -col2;
    }

    const float headingAlignment = (float)DotZyx(targetHeading, ownerHeading);

    // An unknown radius gives the origin as the centre.
    Vector targetCentre{ 0.0f, 0.0f, 0.0f };
    if (target != nullptr)
    {
        float radius = 0.0f;
        Vector centre{ 0.0f, 0.0f, 0.0f };
        if (target->GetPhysicalRadius(radius, centre) == 0)
        {
            targetCentre = centre;
        }
    }

    const Vector& elemCentre = elem->Position();

    Vector dir{ elemCentre.x - targetCentre.x,
                elemCentre.y - targetCentre.y,
                elemCentre.z - targetCentre.z };
    const double distance = std::sqrt(((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x);
    if (distance > MIN_DIRECTION_LENGTH)
    {
        dir /= (float)distance;
    }
    else
    {
        Vec3Assign(&dir, 0.0f, 0.0f, 0.0f);
    }

    Vector heading{ 0.0f, 0.0f, 0.0f };
    if (target != nullptr)
    {
        const Vector col2 = MatrixColumn2(target->GetTransform().rotation);
        heading = -col2;
    }
    else
    {
        Vec3Assign(&heading, 0.0f, 0.0f, 0.0f);
    }

    const double dot = ClampCos11(DotZyx(dir, heading));

    if (headingAlignment <= 0.0f)
    {
        return false;
    }
    return dot < cosThreshold;
}

// Negative inside the sphere.
// Retail: 0x062e4ea0
double GetSignedRadialClearanceToPoint(AITarget* elem, const Vector& point)
{
    const Vector& elemPos = elem->Position();
    const double dx = (double)elemPos.x - point.x;
    const double dy = (double)elemPos.y - point.y;
    const double dz = (double)elemPos.z - point.z;
    const float dist = (float)std::sqrt((dx * dx + dz * dz) + dy * dy);

    return (double)dist - elem->Radius();
}

// Whether target looks in the same half of space as reference and is outside the cone ahead of it.
// Retail: 0x062e4f60
bool IsTargetCoAlignedAndBehind(AITarget* target, AITarget* reference, float cosThreshold)
{
    const Vector referenceZ = MatrixColumn2(reference->Iface->GetTransform().rotation);
    const Vector targetZ = MatrixColumn2(target->Iface->GetTransform().rotation);
    const float headingDot = (float)DotZyx(referenceZ, targetZ);

    Vector direction = target->Position() - reference->Position();

    const double length = std::sqrt(((double)direction.z * direction.z +
                                     (double)direction.y * direction.y) +
                                    (double)direction.x * direction.x);
    if (length > MIN_DIRECTION_LENGTH)
    {
        const double invLength = 1.0 / length;
        direction.x = (float)(direction.x * invLength);
        direction.y = (float)(direction.y * invLength);
        direction.z = (float)(direction.z * invLength);
    }
    else
    {
        direction = {0.0f, 0.0f, 0.0f};
    }

    const Vector referenceZAgain = MatrixColumn2(reference->Iface->GetTransform().rotation);
    const Vector refHeading{ -referenceZAgain.x, -referenceZAgain.y, -referenceZAgain.z };
    const double cosine = ClampCos11(DotZyx(direction, refHeading));

    if (headingDot <= 0.0f)
    {
        return false;
    }
    return cosine < cosThreshold;
}

// The forward direction.
// Retail: 0x062e6150
void GetNegatedIfaceDirection(Vector* outDir, const IObjInspect* iface)
{
    if (iface != nullptr)
    {
        const Matrix& basis = iface->GetTransform().rotation;
        outDir->x = -basis.e[0][2];
        outDir->y = -basis.e[1][2];
        outDir->z = -basis.e[2][2];
        return;
    }
    *outDir = Vector{ 0.0f, 0.0f, 0.0f };
}

// Retail: 0x062e61a0
double GetIfaceSpeed(const IObjInspect* iface)
{
    if (iface == nullptr)
        return 0.0f;

    const Vector v = iface->GetVelocity();
    const double x = v.x;
    const double y = v.y;
    const double z = v.z;
    return std::sqrt((x * x + y * y) + z * z);
}

// The direction away from target, across the way of the ship. For a flat or tall obstacle it leads
// over the short side. In world space.
// Retail: 0x062e55b0
Vector* ComputeShapeBiasedAvoidDirection(Vector* out, const AITarget* elem, const IObjInspect* target)
{
    Vector direction{ 0.0f, 0.0f, 0.0f };

    if (target == nullptr)
    {
        *out = direction;
        return out;
    }

    float radius;
    Vector targetCentre;
    target->GetPhysicalRadius(radius, targetCentre);

    const Vector localPos = InverseTransformPoint(elem->Iface->GetTransform(), targetCentre);

    const float workX = localPos.x;
    float workY = localPos.y;
    float workZ = localPos.z;
    const double localLenSq = ((double)localPos.x * localPos.x +
                               (double)localPos.y * localPos.y) +
                              (double)localPos.z * localPos.z;
    if (InlineFastLength(localLenSq) < AVOID_MIN_LOCAL_DISTANCE)
    {
        out->x = 1.0f;
        out->y = 0.0f;
        out->z = 0.0f;
        return out;
    }

    Vector extentsMin;
    Vector extentsMax;
    target->GetArchetypeExtents(extentsMin, extentsMax);
    const double horizontalHalf = (((double)extentsMax.z - extentsMin.z) +
                                   ((double)extentsMax.x - extentsMin.x)) * 0.5;
    const double verticalExtent = (double)extentsMax.y - extentsMin.y;
    const bool flatObstacle = (horizontalHalf / verticalExtent) > OBSTACLE_SHAPE_RATIO;
    const bool tallObstacle = (verticalExtent / horizontalHalf) > OBSTACLE_SHAPE_RATIO;

    double axial;
    if (flatObstacle)
    {
        const double scaled = (double)localPos.x * OBSTACLE_AXIS_DAMPING;
        const double inv = 1.0 / std::sqrt(((double)workZ * workZ + (double)workY * workY) +
                                           scaled * scaled);
        const float invF = (float)inv;
        axial = scaled * inv;
        workY = (float)((double)invF * workY);
        workZ = (float)((double)workZ * invF);
    }
    else
    {
        axial = workX;
    }

    if (tallObstacle)
    {
        const double scaled = (double)workY * OBSTACLE_AXIS_DAMPING;
        const double inv = 1.0 / std::sqrt(((double)workZ * workZ + scaled * scaled) + axial * axial);
        axial = axial * inv;
        workY = (float)(inv * scaled);
    }

    const double negAxial = -axial;
    const double negY = -(double)workY;
    const double inv2 = 1.0 / std::sqrt(negY * negY + negAxial * negAxial);
    const float inv2F = (float)inv2;
    direction.x = (float)(inv2 * negAxial);
    direction.y = (float)(negY * inv2F);
    direction.z = (float)((double)inv2F * 0.0f);

    *out = RotateVector(elem->Iface->GetTransform().rotation, direction);
    return out;
}

// 0 to 1. Below 1 only for a near point inside a circle in which the ship turns.
// Retail: 0x062e5c00
double EstimateTurnCircleApproachCost(const IObjInspect* iface, const Vector& point,
                                      float angularSpeed, float linearSpeed)
{
    const float defaultResult = 1.0f;

    float radius = 0.0f;
    Vector center;
    iface->GetPhysicalRadius(radius, center);

    Transform frame = iface->GetTransform();
    frame.translation = center;
    Vector toPoint = point - frame.translation;

    const double lenSq = ((double)toPoint.z * toPoint.z + (double)toPoint.y * toPoint.y) +
                         (double)toPoint.x * toPoint.x;
    const float lenSqF = (float)lenSq;
    const double dist = InlineFastLength(lenSq);

    double maxRange = (double)radius * APPROACH_RANGE_RADII;
    if (maxRange <= APPROACH_MIN_RANGE)
        maxRange = APPROACH_MIN_RANGE;
    // Also true for NaN.
    if (!(dist > (double)APPROACH_MIN_DISTANCE))
        return defaultResult;
    if (dist >= maxRange)
        return defaultResult;

    const double inv = 1.0 / std::sqrt((double)lenSqF);
    toPoint.x = (float)(toPoint.x * inv);
    toPoint.y = (float)(toPoint.y * inv);
    toPoint.z = (float)(toPoint.z * inv);

    // A speed of 0 takes the largest one of the ship.
    if (angularSpeed == 0.0f)
        angularSpeed = iface->GetAngularSpeedXY(0.0f, 1.0f);
    if (linearSpeed == 0.0f)
        linearSpeed = iface->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);

    const double turnRadiusD = (double)linearSpeed / angularSpeed;
    const float turnRadius = (float)turnRadiusD;
    // Also true for NaN, when both speeds are 0.
    if (!(turnRadiusD > (double)APPROACH_MIN_TURN_RADIUS))
        return defaultResult;

    // The centres of the turn circles to both sides.
    const Vector offsetRight{ turnRadius, 0.0f, 0.0f };
    const Vector rightCentre = TransformPoint(frame, offsetRight);
    const Vector offsetLeft{ -turnRadius, 0.0f, 0.0f };
    const Vector leftCentre = TransformPoint(frame, offsetLeft);

    Vector toRight = point - rightCentre;
    const float distRight = (float)InlineFastLength(
        ((double)toRight.z * toRight.z + (double)toRight.y * toRight.y) +
        (double)toRight.x * toRight.x);

    Vector toLeft = point - leftCentre;
    const double distLeft = InlineFastLength(
        ((double)toLeft.z * toLeft.z + (double)toLeft.y * toLeft.y) +
        (double)toLeft.x * toLeft.x);

    const double minCentreDist = ((double)distRight < distLeft) ? distRight : distLeft;
    // Also true for NaN, from the infinite radius of a ship that cannot turn.
    if (!(minCentreDist < (double)turnRadius))
        return defaultResult;

    const float scaled = (float)(minCentreDist * angularSpeed);

    Vector forward;
    forward.x = -frame.rotation.e[0][2];
    forward.y = -frame.rotation.e[1][2];
    forward.z = -frame.rotation.e[2][2];
    const double facingD = ((double)toPoint.z * forward.z + (double)toPoint.y * forward.y) +
                           (double)forward.x * toPoint.x;
    float facing = (float)facingD;
    if (facingD < 0.0)
        facing = 0.0f;

    return std::pow((double)facing, 2.0) * scaled / linearSpeed;
}

// Retail: 0x062e6200
unsigned GetObjectTypeOrZero(const IObjInspect* iface)
{
    if (iface == nullptr)
        return 0;

    unsigned type = 0;
    if (iface->GetType(type) != 0) // an error
        return 0;
    return type;
}

// Retail: 0x062e60e0
void GetIfacePositionOrZero(Vector* outPos, const IObjInspect* iface)
{
    if (iface != nullptr)
    {
        // The centre of the sphere, which can differ from the position.
        float unusedRadius = 0.0f;
        const int status = iface->GetPhysicalRadius(unusedRadius, *outPos);
        if (status == 0)
            return;
    }
    *outPos = Vector{ 0.0f, 0.0f, 0.0f };
}
