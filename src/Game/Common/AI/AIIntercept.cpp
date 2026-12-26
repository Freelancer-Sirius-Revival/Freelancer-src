// Distances and directions between an AI ship and other objects.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/IObjDB.h"

#include <cmath>

namespace
{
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

        const float dist = (float)FastDistance(elemPos, targetPos);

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

    Vector dir = targetPos - elemPos;

    NormalizeZyx(dir);

    const float radius = self->Radius();
    const Vector offset = dir * radius;
    const Vector rayOrigin = elemPos + offset;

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
        return FastDistance(centre, elemPos);
    }

    if (startsInside)
        return 0.0;
    return FastDistance(hitPoint, rayOrigin);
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

    const float dist = (float)FastDistance(elemPos, targetPos);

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

    Vector dir = point - centre;
    VecNormalize3(&dir, &dir);

    Vector heading{ 0.0f, 0.0f, 0.0f };
    if (iface != nullptr)
        heading = ForwardDirection(iface->GetTransform().rotation);

    const double dot = ClampedDot3(dir, heading);

    return dot < cosThreshold;
}

// Whether both look in the same half of space and elem is outside the cone of the target.
// Retail: 0x062e5190
bool IsAlignedAndOutsideHeadingCone(AITarget* elem, const IObjInspect* targetIface, float cosThreshold)
{
    const IObjInspect* const target = targetIface;

    const Vector targetHeading = ForwardDirectionOrZero(target);
    const Vector ownerHeading = ForwardDirection(elem->Iface->GetTransform().rotation);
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

    Vector dir = elemCentre - targetCentre;
    DivideByLengthOrZero(dir, std::sqrt(LengthSquaredZyx(dir)));

    const double dot = ClampedDot3(dir, targetHeading);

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
    const float dist = (float)Distance3(&elemPos, &point);

    return (double)dist - elem->Radius();
}

// Whether target looks in the same half of space as reference and is outside the cone ahead of it.
// Retail: 0x062e4f60
bool IsTargetCoAlignedAndBehind(AITarget* target, AITarget* reference, float cosThreshold)
{
    const Vector referenceHeading = ForwardDirection(reference->Iface->GetTransform().rotation);
    const Vector targetHeading = ForwardDirection(target->Iface->GetTransform().rotation);
    const float headingDot = (float)DotZyx(referenceHeading, targetHeading);

    Vector direction = target->Position() - reference->Position();
    VecNormalize3(&direction, &direction);
    const double cosine = ClampedDot3(direction, referenceHeading);

    if (headingDot <= 0.0f)
    {
        return false;
    }
    return cosine < cosThreshold;
}

// Retail: 0x062e6150
Vector ForwardDirectionOrZero(const IObjInspect* iface)
{
    if (iface == nullptr)
        return Vector{ 0.0f, 0.0f, 0.0f };
    return ForwardDirection(iface->GetTransform().rotation);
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
    const double localLenSq = LengthSquaredX87(localPos);
    if (FastLength(localLenSq) < AVOID_MIN_LOCAL_DISTANCE)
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

    const double lenSq = LengthSquaredZyx(toPoint);
    const float lenSqF = (float)lenSq;
    const double dist = FastLength(lenSq);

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
    const float distRight = (float)FastLength(LengthSquaredZyx(toRight));

    Vector toLeft = point - leftCentre;
    const double distLeft = FastLength(LengthSquaredZyx(toLeft));

    const double minCentreDist = ((double)distRight < distLeft) ? distRight : distLeft;
    // Also true for NaN, from the infinite radius of a ship that cannot turn.
    if (!(minCentreDist < (double)turnRadius))
        return defaultResult;

    const float scaled = (float)(minCentreDist * angularSpeed);

    const Vector forward = ForwardDirection(frame.rotation);
    const double facingD = DotZyx(toPoint, forward);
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
