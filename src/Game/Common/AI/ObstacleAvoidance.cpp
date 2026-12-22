// How AI ships fly around obstacles.
//
// See AISteer.h.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "Common/Geometry.h"
#include "AISteerInternal.h"
#include "Decomp/BitCast.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/PhySys.h"
#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Behavior.h"
#include "Common/SystemManager.h"
#include "Common/PathfindManager.h"
#include "Common/IObjDB.h"
#include "Common/Spatial.h"
#include "Math/X87Trig.h"
#include "Common/DecompExtended.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    constexpr float DEFAULT_MAX_CIRCUMVENT_RADIUS = 20000.0f;
    constexpr float DEFAULT_CIRCUMVENT_MARGIN_SCALE = 0.15f;
    // For GetContactTimeScale. The times are in seconds.
    constexpr double CONTACT_TIME_NEAR = 1.0;
    constexpr double CONTACT_TIME_FAR = 5.0;
    constexpr float CONTACT_SCALE_NEAR = 0.4f;
    constexpr float CONTACT_SCALE_FAR = 0.8f;
    // In metres and in rad/s.
    constexpr float SPIRAL_PROBE_LENGTH = 900.0f;
    constexpr float SPIRAL_ANGULAR_SPEED = 6.89f;
    // In metres.
    constexpr float LOOK_AHEAD_NOSE_DISTANCES = 50.0f;
    constexpr float MAX_LOOK_AHEAD = 750.0f;
    // In m/s. A slower ship does not avoid anything.
    constexpr float MIN_AVOID_SPEED = 1.0f;
    constexpr double MIN_TARGET_LENGTH_SQUARED = 1.0;
    // For SteerTowardTarget. The distance is in metres.
    constexpr double TARGET_PARALLEL_COSINE = 0.98;
    constexpr float TARGET_AVOID_POINT_DISTANCE = 1000.0f;
    constexpr float LOWEST_SLOT_TIMER_START = 100000000.0f;
    constexpr int NO_SLOT_STEP = -1;
    // The lifetime is in seconds.
    constexpr int CONE_RAY_COUNT = 3;
    constexpr float CONE_HIT_LIFETIME = 1.0f;
    // For SteerAlongEscape. The time is in seconds.
    constexpr float CONTACT_HOLD_TIME = 1.0f;
    constexpr double ESCAPE_PARALLEL_COSINE = 0.999;
    constexpr float ESCAPE_TURN_GAIN = 0.2f;
    constexpr float ESCAPE_AVOID_POINT_LOOK_AHEADS = 10.0f;
    constexpr double MIN_ESCAPE_LENGTH_SQUARED = 1e-05;
    constexpr double SLERP_PARALLEL_COSINE = 0.999;
    // For NudgeObstaclePathPoint. The distances are in metres, the angle is in radians.
    constexpr double MIN_NUDGE_DISTANCE = 1.0;
    constexpr float NUDGE_ALIGNED_COSINE = 0.9f;
    constexpr float NUDGE_FACING_COSINE = 0.85f;
    constexpr float NUDGE_CLEARANCE_FACTOR = 1.2f;
    constexpr float NUDGE_KEEP_DESTINATION_RANGE = 100.0f;
    constexpr float NUDGE_SWING_ANGLE = 0.3f;
    // In metres above the surface or the atmosphere.
    constexpr float ATMOSPHERE_CLEARANCE = 200.0f;
    // For FindDeflectionObstacle, in metres.
    constexpr float CELESTIAL_QUERY_RADIUS = 20000.0f;
    constexpr float MIN_CIRCUMVENT_RADIUS = 100.0f;
    constexpr float MIN_CELESTIAL_MARGIN = 750.0f;
    constexpr float MIN_OBSTACLE_MARGIN = 250.0f;
    // In metres. The ship flies straight to a target further away.
    constexpr double CELESTIAL_PURSUE_DISTANCE = 500.0;
    // A turn of more than 60 degrees blocks the cruise engine.
    constexpr double DEFLECTION_CRUISE_BLOCK_COSINE = 0.5;
    // For ClassifyObstaclePhase. The distances are in metres.
    constexpr float LOOK_AHEAD_TARGET_DISTANCE = 2000.0f;
    constexpr double MIN_AVOID_THROTTLE = 0.1;
    constexpr double GOTO_ON_OBSTACLE_DISTANCE = 1.0;
    // The time is in seconds.
    constexpr float HEADING_BLEND_TIME = 4.0f;
    constexpr double BLEND_PARALLEL_COSINE = 0.999;
} // namespace

// Helpers local to this file.
namespace
{
    int const MAX_SPIRAL_HITS = 8;
    unsigned const CELESTIAL_BODY_MASK = OBJ_MOON | OBJ_PLANET | OBJ_SUN;

    bool s_FirstTickRandomsDrawn = false;

    // In metres, and as a part of the radius.
    float s_MaxCircumventRadius = DEFAULT_MAX_CIRCUMVENT_RADIUS;
    float s_CircumventMarginScale = DEFAULT_CIRCUMVENT_MARGIN_SCALE;

    const DecompExtended::Key AVOIDANCE_KEYS[] = {
        DecompExtended::Float("AI", "max_circumvent_radius", &s_MaxCircumventRadius,
                            DEFAULT_MAX_CIRCUMVENT_RADIUS,
                            DecompExtended::SIDE_BOTH, "m",
                            "Largest radius (physical radius or atmosphere range) of an object "
                            "that NPCs and the player's autopilot fly around; larger planets "
                            "and suns are not avoided. Objects below 100 m are never avoided.")
            .AtLeast(100.0),
        DecompExtended::Float("AI", "circumvent_margin_scale", &s_CircumventMarginScale,
                            DEFAULT_CIRCUMVENT_MARGIN_SCALE,
                            DecompExtended::SIDE_BOTH, "factor of the obstacle radius",
                            "Clearance around obstacles as a fraction of their radius. The "
                            "minimum is 750 m for planets and suns and 250 m for other objects.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_AvoidanceKeysRegistration(AVOIDANCE_KEYS);

    // The scanner finds these. Moons, planets and suns come from a query of their own.
    unsigned const OBSTACLE_SOLAR_TYPE_MASK = OBJ_BLACKHOLE | OBJ_SATELLITE | OBJ_JUMP_GATE | OBJ_STATION |
                                            OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_WEAPONS_PLATFORM |
                                            OBJ_DESTROYABLE_DEPOT | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE;

    float s_AvoidTurnGain = 2.0f;
} // namespace

ObstacleAvoidance::ObstacleAvoidance()
{
    for (int index = 0; index < ObstacleAvoidance::SLOT_COUNT; ++index)
    {
        Slots[index].Timer = 0.0f;
    }
    CursorIndex = 0;
    ResetContact();
}

// Retail: 0x062db780
void ObstacleAvoidance::ResetContact()
{
    Active = 0;
    HasContact = 0;
    ContactObjectID = 0;
    ContactTimeEstimate = 0.0f;
    ContactTimer = 0.0f;
}

// Retail: 0x062de220
void ObstacleAvoidance::AttachOwner(IBehaviorManager* newOwner)
{
    Owner = newOwner;
    ElapsedTime = 0.0f;

    Vector minimum;
    Vector maximum;
    newOwner->OwnerObject()->GetArchetypeExtents(minimum, maximum);

    NoseDistance = -minimum.z;

    float const spanX = std::fabs(maximum.x - minimum.x);
    float const spanY = std::fabs(maximum.y - minimum.y);
    Breadth = (spanX > spanY) ? spanX : spanY;
}

// From CONTACT_SCALE_NEAR to CONTACT_SCALE_FAR, by the time until the contact. 1 without an
// obstacle.
// Retail: 0x062df2d0
float ObstacleAvoidance::GetContactTimeScale() const
{
    if (Active == 0)
    {
        return 1.0f;
    }
    if (Owner->GetOwnerWatcher().Target() == nullptr || Owner->OwnerObject() == nullptr)
    {
        return 1.0f;
    }
    if (ContactTimeEstimate > CONTACT_TIME_FAR)
    {
        return CONTACT_SCALE_FAR;
    }
    if (ContactTimeEstimate < CONTACT_TIME_NEAR)
    {
        return CONTACT_SCALE_NEAR;
    }
    double const excess = ((double)ContactTimeEstimate - CONTACT_TIME_NEAR) *
                          (1.0 / (CONTACT_TIME_FAR - CONTACT_TIME_NEAR));
    return (float)(std::pow(excess, 2.0) * (CONTACT_SCALE_FAR - CONTACT_SCALE_NEAR) +
                   CONTACT_SCALE_NEAR);
}

// Retail: 0x062df360
bool ObstacleAvoidance::GetAvoidDirection(Vector* outDirection, unsigned* outObjectID) const
{
    if (Active == 0)
    {
        return false;
    }
    *outDirection = AvoidDirection;
    *outObjectID = ContactObjectID;
    return true;
}

// Retail: 0x062df3a0
bool ObstacleAvoidance::GetAvoidPoint(Vector* outPoint, unsigned* outObjectID) const
{
    if (Active == 0)
    {
        return false;
    }
    *outPoint = AvoidPoint;
    *outObjectID = ContactObjectID;
    return true;
}

// Types and helpers local to this file.
namespace
{
    // The ship during one update.
    struct ProbeFrame
    {
        Vector Forward;
        Vector Nose;            // the front end of the ship
        Matrix Rotation;
        float LookAhead;        // in metres
    };

    enum ProbeResult
    {
        PROBE_CLEAR,
        PROBE_BLOCKED,        // an obstacle within LookAhead
        PROBE_TARGET_FIRST,   // the target is nearer than the obstacle
    };

    void AgeTimers(ObstacleAvoidance& avoidance, float dt)
    {
        for (int index = 0; index < ObstacleAvoidance::SLOT_COUNT; ++index)
        {
            ObstacleAvoidance::Slot& entry = avoidance.Slots[index];
            if (!(entry.Timer > 0.0f))
                continue;

            double const left = (double)entry.Timer - dt;
            entry.Timer = (float)left;
            if (left < 0.0)
            {
                entry.Timer = 0.0f;
            }
        }

        avoidance.ElapsedTime = dt + avoidance.ElapsedTime;

        double const left = (double)avoidance.ContactTimer - dt;
        avoidance.ContactTimer = (float)left;
        if (left < 0.0)
        {
            avoidance.ContactTimer = 0.0f;
        }
    }

    // The ray moves around the forward direction in a cone. At the distance LookAhead its radius is
    // Breadth.
    int CastSpiralProbe(ObstacleAvoidance const& avoidance, ProbeFrame const& frame, float spiralAngle,
                        PhySys::RayHit* hits)
    {
        double const spiralRadius = SPIRAL_PROBE_LENGTH / (double)frame.LookAhead * avoidance.Breadth;
        Vector const probeLocal{ (float)(X87Cos((double)spiralAngle) * spiralRadius),
                                 (float)(X87Sin((double)spiralAngle) * spiralRadius),
                                 -SPIRAL_PROBE_LENGTH };

        Vector const probeOffset = RotateVector(frame.Rotation, probeLocal);
        Vector const probeEnd{ frame.Nose.x + probeOffset.x, frame.Nose.y + probeOffset.y,
                               frame.Nose.z + probeOffset.z };

        return PhySys::FindRayCollisions(avoidance.PhysSystemID, frame.Nose, probeEnd, hits, MAX_SPIRAL_HITS);
    }

    // Nothing reads these numbers, but they change the random numbers that follow.
    void DrawFirstTickRandoms()
    {
        if (s_FirstTickRandomsDrawn)
            return;

        for (int round = 0; round < ObstacleAvoidance::SLOT_COUNT; ++round)
        {
            (void)std::rand();
            (void)std::rand();
        }
        s_FirstTickRandomsDrawn = true;
    }

    // Ignores objects of the same type as the ship.
    ProbeResult ScanProbeHits(ObstacleAvoidance& avoidance, ProbeFrame const& frame,
                              PhySys::RayHit const* hits, int hitCount, unsigned ownType,
                              Vector const& target, bool haveTarget)
    {
        bool blocked = false;
        avoidance.HasContact = 0;
        for (int hitIndex = 0; hitIndex < hitCount; ++hitIndex)
        {
            PhySys::RayHit const& hit = hits[hitIndex];
            CObject* const hitObject = hit.Object;
            if (hitObject == nullptr)
            {
                continue;
            }
            if (!IsObjectClass(hitObject, CObject::CLASS_SIMPLE))
            {
                continue;
            }
            CSimple const* const hitSimple = static_cast<CSimple const*>(hitObject);
            unsigned const hitType = hitSimple->GetType();
            if ((hitType & (OBJ_SATELLITE | OBJ_JUMP_GATE | OBJ_STATION | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE | OBJ_CAPITAL)) == 0 || hitType == ownType)
            {
                continue;
            }

            Vector const& nose = frame.Nose;
            Vector const toHit{ hit.Point.x - nose.x, hit.Point.y - nose.y, hit.Point.z - nose.z };
            float const hitDistance = (float)(InlineFastLength(
                (double)toHit.z * toHit.z + (double)toHit.y * toHit.y
                + (double)toHit.x * toHit.x));

            if (haveTarget)
            {
                Vector const toTarget{ target.x - nose.x, target.y - nose.y, target.z - nose.z };
                double const targetDistance = InlineFastLength(
                    (double)toTarget.z * toTarget.z + (double)toTarget.y * toTarget.y
                    + (double)toTarget.x * toTarget.x);
                if (targetDistance < hitDistance)
                    return PROBE_TARGET_FIRST;
            }

            avoidance.HasContact = 1;
            avoidance.ContactObjectID = hitSimple->GetID();
            if (hitDistance < frame.LookAhead)
            {
                avoidance.ContactPoint = hit.Point;
                blocked = true;
            }
        }
        return blocked ? PROBE_BLOCKED : PROBE_CLEAR;
    }

    // Turns forward by twice halfAngle.
    Vector TurnAboutAxis(Vector const& axis, double halfAngle, Vector const& forward)
    {
        Quaternion turn;
        turn.w = X87CosF(halfAngle);
        float const axisScale = (float)(X87Sin(halfAngle) / std::sqrt(
            (double)axis.z * axis.z + (double)axis.y * axis.y
            + (double)axis.x * axis.x));
        turn.x = axis.x * axisScale;
        turn.y = axis.y * axisScale;
        turn.z = axis.z * axisScale;
        Matrix const turnMatrix = QuaternionToMatrix(turn);
        return RotateVector(turnMatrix, forward);
    }

    // Clears Active. The part that steers never runs, because ContactTimer is never below 0.
    void SteerTowardTarget(ObstacleAvoidance& avoidance, ProbeFrame const& frame, Vector const& target,
                           bool haveTarget)
    {
        if (!(avoidance.ContactTimer < 0.0f) || !haveTarget)
        {
            avoidance.Active = 0;
            return;
        }

        Vector const& nose = frame.Nose;
        PhySys::RayHit targetHit[1];
        if (PhySys::FindRayCollisions(avoidance.PhysSystemID, nose, target, targetHit, 1) <= 0)
        {
            avoidance.Active = 0;
            return;
        }

        Vector toTarget{ target.x - nose.x, target.y - nose.y, target.z - nose.z };
        double const invLength = 1.0f / std::sqrt((double)toTarget.z * toTarget.z
                                                  + (double)toTarget.y * toTarget.y
                                                  + (double)toTarget.x * toTarget.x);
        toTarget.x = (float)(toTarget.x * invLength);
        toTarget.y = (float)(toTarget.y * invLength);
        toTarget.z = (float)(toTarget.z * invLength);

        Vector const& forward = frame.Forward;
        Vector const axis{
            (float)((double)toTarget.z * forward.y - (double)forward.z * toTarget.y),
            (float)((double)forward.z * toTarget.x - (double)toTarget.z * forward.x),
            (float)((double)toTarget.y * forward.x - (double)forward.y * toTarget.x) };
        double const dot = (double)toTarget.z * forward.z + (double)forward.y * toTarget.y
                           + (double)forward.x * toTarget.x;

        Vector heading;
        if (std::fabs(dot) > TARGET_PARALLEL_COSINE)
        {
            heading = toTarget;
        }
        else
        {
            double const halfAngle = (1.0 - dot) * s_AvoidTurnGain * 0.5f;
            heading = TurnAboutAxis(axis, halfAngle, forward);
        }

        avoidance.AvoidDirection = heading;
        Vector const reach{ heading.x * TARGET_AVOID_POINT_DISTANCE, heading.y * TARGET_AVOID_POINT_DISTANCE,
                            heading.z * TARGET_AVOID_POINT_DISTANCE };
        avoidance.AvoidPoint = Vector{ reach.x + nose.x, reach.y + nose.y, reach.z + nose.z };
    }

    // A slot whose time is over, otherwise the one with the lowest timer. CursorIndex and
    // lowestStep count from the last cursor, but are used as if they counted from slot 0.
    ObstacleAvoidance::Slot* ChooseSlot(ObstacleAvoidance& avoidance)
    {
        float lowest = LOWEST_SLOT_TIMER_START;
        int lowestStep = NO_SLOT_STEP;
        int cursor = avoidance.CursorIndex;
        for (int step = 0; step < ObstacleAvoidance::SLOT_COUNT; ++step, ++cursor)
        {
            ObstacleAvoidance::Slot& candidate = avoidance.Slots[cursor % ObstacleAvoidance::SLOT_COUNT];
            if (candidate.Timer <= 0.0f)
            {
                avoidance.CursorIndex = step;
                return &candidate;
            }
            if (lowest > candidate.Timer)
            {
                lowest = candidate.Timer;
                lowestStep = step;
            }
        }
        return avoidance.Slots + lowestStep;
    }

    // Casts random rays into a cone ahead of the ship. Each hit goes into a slot.
    void CastConeRays(ObstacleAvoidance& avoidance, ProbeFrame const& frame)
    {
        Vector const& nose = frame.Nose;
        float const coneRadius = (float)(frame.LookAhead * 0.5);
        float const coneDepth = -frame.LookAhead;
        for (int attempt = CONE_RAY_COUNT; attempt != 0; --attempt)
        {
            float const radius = (float)((double)(std::rand()) * RAND_UNIT_SCALE * coneRadius);
            double const angle = (double)(std::rand()) * RAND_UNIT_SCALE * (double)TWO_PI_FLOAT;
            Vector const coneLocal{ (float)(X87Cos(angle) * radius),
                                    (float)(X87Sin(angle) * radius), coneDepth };

            Vector const coneOffset = RotateVector(frame.Rotation, coneLocal);
            Vector const coneEnd{ coneOffset.x + nose.x, coneOffset.y + nose.y, coneOffset.z + nose.z };

            PhySys::RayHit coneHit[1];
            if (PhySys::FindRayCollisions(avoidance.PhysSystemID, nose, coneEnd, coneHit, 1) <= 0)
            {
                continue;
            }

            ObstacleAvoidance::Slot* const chosen = ChooseSlot(avoidance);
            if (chosen != nullptr)
            {
                chosen->Point = coneHit[0].Point;
                chosen->Direction = coneHit[0].Normal;
                chosen->Timer = CONE_HIT_LIFETIME;
            }
        }
    }

    // Turns away from the obstacle, and estimates the time until the contact.
    void SteerAlongEscape(ObstacleAvoidance& avoidance, ProbeFrame const& frame, Vector const& escape,
                          float speed)
    {
        Vector const& nose = frame.Nose;
        Vector const& forward = frame.Forward;

        avoidance.AvoidDirection = escape;
        avoidance.ContactTimer = CONTACT_HOLD_TIME;

        Vector const toContact{ avoidance.ContactPoint.x - nose.x, avoidance.ContactPoint.y - nose.y,
                                avoidance.ContactPoint.z - nose.z };
        double const contactLengthSq = (double)toContact.z * toContact.z
                                       + (double)toContact.y * toContact.y
                                       + (double)toContact.x * toContact.x;
        if (speed > MIN_AVOID_SPEED)
        {
            avoidance.ContactTimeEstimate = (float)(InlineFastLength(contactLengthSq) / speed);
        }
        else
        {
            avoidance.ContactTimeEstimate = 0.0f;
        }

        Vector const& direction = avoidance.AvoidDirection;
        double const escapeDotExt = (double)forward.z * direction.z
                                    + (double)forward.y * direction.y
                                    + (double)forward.x * direction.x;
        float const escapeDot = (float)escapeDotExt;
        Vector heading;
        if (std::fabs(escapeDotExt) <= ESCAPE_PARALLEL_COSINE)
        {
            Vector const axis{
                (float)((double)forward.y * direction.z - (double)forward.z * direction.y),
                (float)((double)forward.z * direction.x - (double)forward.x * direction.z),
                (float)((double)forward.x * direction.y - (double)forward.y * direction.x) };

            double turnAngle = (1.0 - escapeDot) * ESCAPE_TURN_GAIN;
            if (escapeDot > 0.0)
            {
                turnAngle = 0.0f;
            }
            double const halfAngle = turnAngle * 0.5f;
            heading = TurnAboutAxis(axis, halfAngle, forward);
        }
        else
        {
            heading = forward;
        }

        avoidance.AvoidDirection = heading;
        float const reachX = (float)((double)heading.x * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS);
        double const reachY = (double)heading.y * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS;
        float const reachZScaled = (float)((double)heading.z * frame.LookAhead);
        avoidance.AvoidPoint = Vector{ reachX + nose.x,
                                       (float)(reachY + nose.y),
                                       (float)((double)reachZScaled * ESCAPE_AVOID_POINT_LOOK_AHEADS + nose.z) };
    }
} // namespace

// One ray looks ahead. If it hits something, more rays look for a way out.
// Retail: 0x062de490
void ObstacleAvoidance::Update(float dt)
{
    IObjRW* const ship = Owner->OwnerObject();

    AgeTimers(*this, dt);

    if (PhysSystemID == 0)
    {
        ResetContact();
        return;
    }

    Vector const velocity = ship->GetVelocity();
    double const speedExt = InlineFastLength((double)velocity.x * velocity.x
                                             + (double)velocity.y * velocity.y
                                             + (double)velocity.z * velocity.z);
    float const speed = (float)speedExt;
    if (speedExt < MIN_AVOID_SPEED)
    {
        ResetContact();
        return;
    }

    float const spiralAngle = (float)(
        std::fmod((double)SPIRAL_ANGULAR_SPEED * ElapsedTime, (double)TWO_PI_FLOAT));

    Transform const& shipXform = ship->GetTransform();

    ProbeFrame frame;
    frame.Forward = Vector{ -shipXform.rotation.e[0][2], -shipXform.rotation.e[1][2],
                            -shipXform.rotation.e[2][2] };

    Vector const noseOffset{ frame.Forward.x * NoseDistance, frame.Forward.y * NoseDistance,
                             frame.Forward.z * NoseDistance };
    frame.Nose = Vector{ shipXform.translation.x + noseOffset.x, shipXform.translation.y + noseOffset.y,
                         shipXform.translation.z + noseOffset.z };

    frame.Rotation = shipXform.rotation;

    double const lookAheadExt = LOOK_AHEAD_NOSE_DISTANCES * (double)NoseDistance;
    frame.LookAhead = (float)lookAheadExt;
    if (lookAheadExt == 0.0)
    {
        ResetContact();
        return;
    }

    if (frame.LookAhead > MAX_LOOK_AHEAD)
    {
        frame.LookAhead = MAX_LOOK_AHEAD;
    }

    PhySys::RayHit hits[MAX_SPIRAL_HITS];
    int const hitCount = CastSpiralProbe(*this, frame, spiralAngle, hits);

    unsigned ownType = 0;
    ship->GetType(ownType);

    DrawFirstTickRandoms();

    Vector const target = Owner->GetPathfind()->CachedTargetPosition;
    bool const haveTarget = ((double)target.z * target.z + (double)target.y * target.y
                              + (double)target.x * target.x) > MIN_TARGET_LENGTH_SQUARED;

    ProbeResult const probe = ScanProbeHits(*this, frame, hits, hitCount, ownType, target, haveTarget);
    if (probe == PROBE_TARGET_FIRST)
    {
        ResetContact();
        return;
    }
    if (probe == PROBE_CLEAR)
    {
        SteerTowardTarget(*this, frame, target, haveTarget);
        return;
    }

    Active = 1;
    CastConeRays(*this, frame);

    Vector escape;
    if (!ObstacleAvoidanceAverageActiveDirection(Slots, shipXform, escape))
    {
        ResetContact();
        return;
    }

    SteerAlongEscape(*this, frame, escape, speed);
}

// The average over the slots. The direction away from a hit counts twice as much as the normal of
// its surface.
// Retail: 0x062de2a0
bool ObstacleAvoidanceAverageActiveDirection(ObstacleAvoidance::Slot const* slots,
                                              Transform const& ship,
                                              Vector& outDirection)
{
    Vector sum{ 0.0f, 0.0f, 0.0f };
    int count = 0;
    for (int index = 0; index < ObstacleAvoidance::SLOT_COUNT; ++index)
    {
        ObstacleAvoidance::Slot const& entry = slots[index];

        if (!(entry.Timer > 0.0f))
        {
            continue;
        }

        Vector away{ ship.translation.x - entry.Point.x, ship.translation.y - entry.Point.y,
                     ship.translation.z - entry.Point.z };

        double const invLength = 1.0f / std::sqrt((double)away.z * away.z
                                                  + (double)away.y * away.y
                                                  + (double)away.x * away.x);
        away.x = (float)(away.x * invLength);
        away.y = (float)(away.y * invLength);
        away.z = (float)(away.z * invLength);

        Vector const term{ (away.x + away.x) + entry.Direction.x, (away.y + away.y) + entry.Direction.y,
                           (away.z + away.z) + entry.Direction.z };
        ++count;
        sum.x = term.x + sum.x;
        sum.y = term.y + sum.y;
        sum.z = term.z + sum.z;
    }

    if (count <= 0)
    {
        return false;
    }

    double const invCount = 1.0f / (double)count;
    outDirection.x = (float)(sum.x * invCount);
    outDirection.y = (float)(sum.y * invCount);
    outDirection.z = (float)(sum.z * invCount);

    // A very short result is not made a unit vector.
    double const lengthSq = (double)outDirection.x * outDirection.x
                            + (double)outDirection.y * outDirection.y
                            + (double)outDirection.z * outDirection.z;
    if (!(lengthSq > MIN_ESCAPE_LENGTH_SQUARED))
    {
        return true;
    }

    double const invLength = 1.0f / std::sqrt(lengthSq);
    outDirection.x = (float)(invLength * outDirection.x);
    outDirection.y = (float)(invLength * outDirection.y);
    outDirection.z = (float)(invLength * outDirection.z);
    return true;
}

// Helpers local to this file.
namespace
{
    Transform const* ResolveShipTransform(IBehaviorManager* owner)
    {
        IObjRW* const providerBase = owner->OwnerObject();
        return &providerBase->GetTransform();
    }
} // namespace

// Turns from towards to by angle, in radians.
// Retail: 0x062dc440
Vector RotateTowardBySlerp(Vector const& from, Vector const& to, float angle)
{
    double const dot = ((double)from.x * to.x + (double)to.z * from.z) + (double)from.y * to.y;
    if (dot > SLERP_PARALLEL_COSINE)
        return to;

    double const axisX = (double)from.y * to.z - (double)to.y * from.z;
    double const axisY = (double)to.x * from.z - (double)to.z * from.x;
    float const axisZ = (float)((double)to.y * from.x - (double)from.y * to.x);
    double const halfAngle = (double)angle * 0.5f;
    double const axisLength = std::sqrt(((double)axisZ * axisZ + axisX * axisX) + axisY * axisY);
    float const sinOverLength = (float)(X87Sin(halfAngle) / axisLength);

    Quaternion quat;
    quat.w = X87CosF(halfAngle);
    quat.x = (float)(sinOverLength * axisX);
    quat.y = (float)(sinOverLength * axisY);
    quat.z = (float)((double)axisZ * sinOverLength);

    Matrix const rotMatrix = QuaternionToMatrix(quat);
    return RotateVector(rotMatrix, from);
}

// Helpers local to this file.
namespace
{
    // Retail: 0x062dc3e0
    double FastInvSqrtNewton(float x)
    {
        int bits = BitCast<int>(x);
        bits = FAST_INV_SQRT_SEED - (bits >> 1);
        float const y = BitCast<float>(bits);
        return (1.5f - (((double)y * y) * x) * 0.5f) * y;
    }

    double LenSqZyx(Vector const& v)
    {
        return ((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x;
    }
} // namespace

// Finds a point on the capsule around the obstacle, between the ship and point.
// Retail: 0x062dbfb0
int NudgeObstaclePathPoint(ObstacleAvoidance::Slot const& candidate, Vector const& point,
                                       Transform const& ship, Vector* outPoint, bool checkHeading)
{
    Vector const midpoint = Add(candidate.Point, Scale(candidate.Direction, 0.5f));
    Vector const& shipPosition = ship.translation;

    Vector toShip = Sub(shipPosition, midpoint);
    {
        double const inv = 1.0 / LengthX87(toShip);
        toShip.x = (float)(toShip.x * inv);
        toShip.y = (float)(toShip.y * inv);
        toShip.z = (float)(toShip.z * inv);
    }

    Vector hitPoint0;
    if (!RaySegmentCapsuleFirstHit(midpoint, toShip, candidate.Timer, candidate.Point, candidate.Direction, &hitPoint0))
        return PathfindManager::OBSTACLE_PHASE_PATH_CLEAR;

    Vector shipDirection = Sub(shipPosition, midpoint);
    double const shipDistance = std::sqrt(LenSqZyx(shipDirection));
    if (shipDistance < MIN_NUDGE_DISTANCE)
        return PathfindManager::OBSTACLE_PHASE_TOO_CLOSE;
    shipDirection /= (float)shipDistance;

    Vector pointDir = Sub(point, midpoint);
    double const distPointToMid = std::sqrt(LenSqZyx(pointDir));
    if (distPointToMid < MIN_NUDGE_DISTANCE)
        return PathfindManager::OBSTACLE_PHASE_TOO_CLOSE;
    pointDir /= (float)distPointToMid;

    Vector shipToPointDirection = Sub(point, shipPosition);
    double const distanceToPoint = std::sqrt(LenSqZyx(shipToPointDirection));
    if (distanceToPoint < MIN_NUDGE_DISTANCE)
        return PathfindManager::OBSTACLE_PHASE_TOO_CLOSE;
    {
        double const inv = 1.0 / distanceToPoint;
        shipToPointDirection.x = (float)(shipToPointDirection.x * inv);
        shipToPointDirection.y = (float)(shipToPointDirection.y * inv);
        shipToPointDirection.z = (float)(shipToPointDirection.z * inv);
    }

    double const alignDot = ((double)pointDir.z * shipDirection.z + (double)pointDir.y * shipDirection.y) +
                            (double)shipDirection.x * pointDir.x;
    if (alignDot > NUDGE_ALIGNED_COSINE)
    {
        if (!checkHeading)
            return PathfindManager::OBSTACLE_PHASE_TOO_CLOSE;
        Vector const shipForward{ -ship.rotation.e[0][2], -ship.rotation.e[1][2], -ship.rotation.e[2][2] };
        double const facingDot = ((double)shipForward.z * shipToPointDirection.z + (double)shipForward.y * shipToPointDirection.y) +
                                 (double)shipForward.x * shipToPointDirection.x;
        if (!(facingDot < NUDGE_FACING_COSINE))
            return PathfindManager::OBSTACLE_PHASE_TOO_CLOSE;
    }

    // The ship is far enough away.
    float const surfaceDistanceSq = (float)LenSqZyx(Sub(hitPoint0, midpoint));
    double const shipDistanceSq = LenSqZyx(Sub(shipPosition, midpoint));
    double const clearanceDistance = InlineFastLength((double)surfaceDistanceSq) * NUDGE_CLEARANCE_FACTOR;
    double const approxShipDistance = InlineFastLength(shipDistanceSq);
    if (clearanceDistance < approxShipDistance)
        return PathfindManager::OBSTACLE_PHASE_NO_REROUTE;

    // Near point the ship flies straight to it.
    Vector const shipToPoint = Sub(point, shipPosition);
    float const targetDistanceSq = (float)LenSqZyx(shipToPoint);
    if (!(FastInvSqrtNewton(targetDistanceSq) * targetDistanceSq > NUDGE_KEEP_DESTINATION_RANGE))
    {
        *outPoint = point;
        return PathfindManager::OBSTACLE_PHASE_COMMITTED;
    }

    Vector const rotatedDir = RotateTowardBySlerp(shipDirection, pointDir, NUDGE_SWING_ANGLE);
    if (!RaySegmentCapsuleFirstHit(midpoint, rotatedDir, candidate.Timer, candidate.Point, candidate.Direction, outPoint))
        return PathfindManager::OBSTACLE_PHASE_PATH_CLEAR;
    return PathfindManager::OBSTACLE_PHASE_COMMITTED;
}

// Makes a capsule from the shape of candidate. Timer is its radius.
// Retail: 0x062dbbe0
bool ResolveObstacleCandidateSlot(IObjRW* candidate, ObstacleAvoidance::Slot& outSlot)
{
    Transform const& candXform = candidate->GetTransform();
    Vector minimum;
    Vector maximum;
    if (candidate->GetArchetypeExtents(minimum, maximum) != 0)
    {
        // Without a box this is a sphere, at least as large as the atmosphere.
        float radius = 0.0f;
        Vector centre;
        candidate->GetPhysicalRadius(radius, centre);
        outSlot.Direction = {0.0f, 1.0f, 0.0f};
        outSlot.Point = centre;
        outSlot.Timer = radius;
        float range = 0.0f;
        candidate->GetAtmosphereRange(range);
        if (range > radius)
            outSlot.Timer = range;
        return true;
    }

    Vector sum;
    sum.x = minimum.x + maximum.x;
    sum.y = minimum.y + maximum.y;
    sum.z = minimum.z + maximum.z;
    Vector localCentre;
    localCentre.x = sum.x * 0.5f;
    localCentre.y = sum.y * 0.5f;
    localCentre.z = sum.z * 0.5f;

    double const extentX = (double)maximum.x - minimum.x;
    float const extentY = (float)((double)maximum.y - minimum.y);
    float const extentZ = (float)((double)maximum.z - minimum.z);

    // The capsule lies along the longest side.
    double across;
    if (extentX > extentY && extentX > extentZ)
    {
        outSlot.Point.x = minimum.x;
        outSlot.Point.y = localCentre.y;
        outSlot.Point.z = localCentre.z;
        outSlot.Direction.x = maximum.x - outSlot.Point.x;
        outSlot.Direction.y = localCentre.y - outSlot.Point.y;
        outSlot.Direction.z = localCentre.z - outSlot.Point.z;
        across = (extentY > extentZ) ? extentY : extentZ;
    }
    else if (extentY > extentX && extentY > extentZ)
    {
        outSlot.Point.x = localCentre.x;
        outSlot.Point.y = minimum.y;
        outSlot.Point.z = localCentre.z;
        outSlot.Direction.x = localCentre.x - outSlot.Point.x;
        outSlot.Direction.y = maximum.y - outSlot.Point.y;
        outSlot.Direction.z = localCentre.z - outSlot.Point.z;
        across = (extentX > extentZ) ? extentX : (double)extentZ;
    }
    else
    {
        outSlot.Point.x = localCentre.x;
        outSlot.Point.y = localCentre.y;
        outSlot.Point.z = minimum.z;
        outSlot.Direction.x = localCentre.x - outSlot.Point.x;
        outSlot.Direction.y = localCentre.y - outSlot.Point.y;
        outSlot.Direction.z = maximum.z - outSlot.Point.z;
        across = (extentX > extentY) ? extentX : (double)extentY;
    }

    outSlot.Timer = (float)(across * 0.5);

    outSlot.Point = TransformPoint(candXform, outSlot.Point);
    outSlot.Direction = RotateVector(candXform.rotation, outSlot.Direction);
    return true;
}

namespace
{
    // These behaviors can steer without a target position.
    bool UsesObstacleLookahead(int behavior)
    {
        switch (behavior)
        {
        case BEHAVIOR_BUZZ:
        case BEHAVIOR_TRAIL:
        case BEHAVIOR_EVADE:
        case BEHAVIOR_LARGE_SHIP:
        case BEHAVIOR_STRAFE:
        case BEHAVIOR_DRASTIC_EVADE:
            return true;
        default:
            return false;
        }
    }

    Vector CapsuleMidpoint(ObstacleAvoidance::Slot const& slot)
    {
        return Add(Scale(slot.Direction, 0.5f), slot.Point);
    }

    double DistanceToTarget(Vector const& position, Vector const& target)
    {
        double const dx = (double)position.x - target.x;
        double const dy = (double)position.y - target.y;
        double const dz = (double)position.z - target.z;
        return InlineFastLength((dx * dx + dz * dz) + dy * dy);
    }

    Vector ObstacleRayDirection(Vector const& from, Vector const& to)
    {
        double const dx = (double)to.x - from.x;
        double const dy = (double)to.y - from.y;
        double const dz = (double)to.z - from.z;
        float const z = (float)dz;
        float const inv = (float)(1.0 / std::sqrt((dz * z + dy * dy) + dx * dx));
        return Vector{ (float)(dx * inv), (float)(dy * inv), (float)((double)z * inv) };
    }

    // A planet also blocks the way through its atmosphere.
    bool ObstaclePathBlocked(IObjRW* obstacle, bool celestial, Vector const& ship, Vector const& target)
    {
        if (celestial)
        {
            float radius = 0.0f;
            Vector center;
            obstacle->GetPhysicalRadius(radius, center);
            float range = 0.0f;
            obstacle->GetAtmosphereRange(range);
            if (range > radius)
                radius = range;
            float const sphereRadius = (float)((double)radius + ATMOSPHERE_CLEARANCE);
            Vector const direction = ObstacleRayDirection(ship, target);
            return RaySphereIntersect(ship, direction, center, sphereRadius, nullptr);
        }

        CObject* const exclude = ObjectCast<CSimple>(const_cast<CObject*>(obstacle->Cobject()), CObject::CLASS_SIMPLE);
        PhySys::RayHit hit[1];
        return PhySys::FindRayIntersect(exclude, ship, target, hit, 1) != 0;
    }
} // namespace

ObstacleAvoidance::Slot& PathfindManager::DeflectionSlotFor(IObjRW* candidate)
{
    int const SLOT_COUNT = (int)(sizeof(m_DeflectionSlots) / sizeof(m_DeflectionSlots[0]));
    unsigned const id = candidate->GetID();
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        if (m_RecentObstacleIDs[index] == id)
            return m_DeflectionSlots[index];
    }

    // m_RecentObstacleIDs does not get the new id, so the slot is never found again.
    m_NextDeflectionSlot = (unsigned)(((int)m_NextDeflectionSlot + 1) % SLOT_COUNT);
    ObstacleAvoidance::Slot& slot = m_DeflectionSlots[m_NextDeflectionSlot];
    ResolveObstacleCandidateSlot(candidate, slot);
    return slot;
}

// Among the obstacles whose capsule contains the ship, the one nearest to the target.
IObjRW* PathfindManager::FindDeflectionObstacle(Vector const& ship, Vector const& target, bool lookahead,
                                                ObstacleAvoidance::Slot& bestSlot)
{
    ScanList const* solars = nullptr;
    m_Owner->GetSys()->Timers.GetOwnScanList(solars, OBSTACLE_SOLAR_TYPE_MASK);
    if (solars == nullptr)
        return nullptr;

    SpatialQueryResult nearby;
    nearby.Count = 0;
    nearby.Capacity = (unsigned)(sizeof(nearby.Items) / sizeof(nearby.Items[0]));
    ISpatialPartition* const bucket = m_Owner->GetObjectDB()->GetBucket(CELESTIAL_BODY_MASK);
    if (bucket != nullptr)
    {
        Geometry::Sphere query;
        query.center = ship;
        query.radius = CELESTIAL_QUERY_RADIUS;
        bucket->QuerySphere(&query, &nearby);
    }

    float bestDistance = FLT_MAX;
    IObjRW* bestCandidate = nullptr;
    for (int pass = 0; pass < 2; ++pass)
    {
        bool const scanSolars = pass == 0;
        unsigned const typeMask = scanSolars ? OBSTACLE_SOLAR_TYPE_MASK : CELESTIAL_BODY_MASK;
        unsigned const count = scanSolars ? (unsigned)solars->GetCount() : nearby.Count;
        for (unsigned index = 0; index < count; ++index)
        {
            IObjRW* const candidate = scanSolars ? WatchedObject(solars->GetEntries()[index])
                                                 : static_cast<IObjRW*>(nearby.Items[index]);
            unsigned type = 0;
            candidate->GetType(type);
            if ((type & typeMask) == 0)
                continue;

            ObstacleAvoidance::Slot& slot = DeflectionSlotFor(candidate);
            float& radius = slot.Timer;
            if (radius < MIN_CIRCUMVENT_RADIUS || radius > s_MaxCircumventRadius)
                continue;

            bool const celestial = (type & CELESTIAL_BODY_MASK) != 0;
            double const scaled = (double)radius * s_CircumventMarginScale;
            float const minimum = (celestial && lookahead) ? MIN_CELESTIAL_MARGIN : MIN_OBSTACLE_MARGIN;
            float const margin = (double)minimum > scaled ? minimum : (float)scaled;
            radius = (float)(((double)margin + radius) + (double)m_CoastDistanceFrom300 * 0.5);
            if (PointInCapsule(ship, radius, slot.Point, slot.Direction))
            {
                double const distance = DistanceToTarget(CapsuleMidpoint(slot), target);
                if (distance < (double)bestDistance)
                {
                    bestDistance = (float)distance;
                    bestSlot = slot;
                    bestCandidate = candidate;
                }
            }

            // bestSlot has the whole radius, the slot in the list one without the margin.
            radius = (float)((double)radius - margin);
        }
    }
    return bestCandidate;
}

// The ship flies straight to a distant target. For a near one it first turns away from the body.
bool PathfindManager::TryCelestialEscape(IObjRW* obstacle, ObstacleAvoidance::Slot const& slot,
                                         Vector const& ship, bool lookahead, Vector& destination)
{
    Vector const& position = obstacle->GetPosition();
    double const dx = (double)position.x - ship.x;
    double const dy = (double)position.y - ship.y;
    double const dz = (double)position.z - ship.z;
    float const distanceSq = (float)((dz * dz + dy * dy) + dx * dx);
    float range = 0.0f;
    obstacle->GetAtmosphereRange(range);
    if (InlineFastLength(distanceSq) <= (double)range)
        m_Reaction.CloseEncounter = true;

    if (!lookahead)
        return false;
    IObjRW* target = nullptr;
    m_Owner->OwnerObject()->GetTarget(target);
    if (target == nullptr)
        return false;

    Vector const& targetPos = target->GetPosition();
    double const tx = (double)targetPos.x - ship.x;
    double const ty = (double)targetPos.y - ship.y;
    double const tz = (double)targetPos.z - ship.z;
    if (InlineFastLength((tz * tz + ty * ty) + tx * tx) > CELESTIAL_PURSUE_DISTANCE)
    {
        destination = targetPos;
        return false;
    }

    m_Reaction.State = REACTION_ESCAPE;
    m_Reaction.InReaction = true;
    Vector const towardBody = ObstacleRayDirection(ship, CapsuleMidpoint(slot));
    m_Reaction.Heading.x = -towardBody.x;
    m_Reaction.Heading.y = -towardBody.y;
    m_Reaction.Heading.z = -towardBody.z;
    return true;
}

void PathfindManager::CommitDeflection(Transform const& ship, Vector const& point)
{
    m_Reaction.State = REACTION_DEFLECT;
    m_Reaction.InReaction = false;
    Vector& heading = m_Reaction.Heading;
    heading.x = point.x - ship.translation.x;
    heading.y = point.y - ship.translation.y;
    heading.z = point.z - ship.translation.z;
    double const inv = 1.0 / std::sqrt(((double)heading.x * heading.x +
                                        (double)heading.y * heading.y) +
                                       (double)heading.z * heading.z);
    heading.x = (float)(inv * heading.x);
    heading.y = (float)(inv * heading.y);
    heading.z = (float)(inv * heading.z);
    Matrix const& rotation = ship.rotation;
    double const facing = (-(double)(rotation.e[2][2]) * heading.z +
                           -(double)(rotation.e[1][2]) * heading.y) +
                          -(double)(rotation.e[0][2]) * heading.x;
    if (facing < DEFLECTION_CRUISE_BLOCK_COSINE)
        m_Reaction.InReaction = true;
}

// Retail: 0x062dc840
PathfindManager::ObstaclePhase PathfindManager::ClassifyObstaclePhase()
{
    m_Reaction.ResetState();
    m_CachedObstacleID = 0;
    m_HasCachedObstacle = false;

    IBehaviorManager* const owner = m_Owner;
    Vector workingTarget = owner->GetPathfind()->CachedTargetPosition;
    m_TargetPosition = workingTarget;

    int const behaviorIndex = owner->GetCurrentBehaviorIndex();
    if (behaviorIndex == BEHAVIOR_FORMATION)
        return OBSTACLE_PHASE_NO_OBSTACLE;

    bool const useLookahead = UsesObstacleLookahead(behaviorIndex);
    Transform const* const shipXform = ResolveShipTransform(owner);

    // Some behaviors use a point ahead of the ship instead of a target.
    double const targetLenSq = ((double)workingTarget.x * workingTarget.x +
                                (double)workingTarget.y * workingTarget.y) +
                               (double)workingTarget.z * workingTarget.z;
    if (targetLenSq < MIN_TARGET_LENGTH_SQUARED)
    {
        if (!useLookahead)
        {
            m_BlendEnabled = false;
            return OBSTACLE_PHASE_NO_OBSTACLE;
        }
        m_BlendEnabled = true;
        Vector const localAhead{ 0.0f, 0.0f, -LOOK_AHEAD_TARGET_DISTANCE };
        workingTarget = TransformPoint(*shipXform, localAhead);
    }
    else
    {
        m_BlendEnabled = true;
    }

    float throttle = 1.0f;
    owner->OwnerObject()->GetThrottle(throttle);
    if ((double)throttle < MIN_AVOID_THROTTLE)
        return OBSTACLE_PHASE_NO_OBSTACLE;

    ObstacleAvoidance::Slot slot;
    IObjRW* const obstacle = FindDeflectionObstacle(shipXform->translation, workingTarget, useLookahead, slot);
    if (obstacle == nullptr)
        return OBSTACLE_PHASE_NO_OBSTACLE;

    // The goto can lead to the obstacle itself.
    if (behaviorIndex == BEHAVIOR_GOTO &&
        DistanceToTarget(obstacle->GetPosition(), workingTarget) <= GOTO_ON_OBSTACLE_DISTANCE)
        return OBSTACLE_PHASE_NO_OBSTACLE;

    m_CachedObstacleID = obstacle->GetID();
    m_HasCachedObstacle = true;
    unsigned type = 0;
    obstacle->GetType(type);
    bool const celestial = (type & CELESTIAL_BODY_MASK) != 0;
    if (celestial && TryCelestialEscape(obstacle, slot, shipXform->translation, useLookahead, workingTarget))
        return OBSTACLE_PHASE_COMMITTED;

    bool const inside = PointInCapsule(workingTarget, slot.Timer, slot.Point, slot.Direction);
    if (!inside && !ObstaclePathBlocked(obstacle, celestial, shipXform->translation, workingTarget))
        return OBSTACLE_PHASE_NO_OBSTACLE;

    Vector point;
    bool const checkHeading = inside && m_Reaction.CloseEncounter;
    int const nudge = NudgeObstaclePathPoint(slot, workingTarget, *shipXform, &point, checkHeading);
    if (nudge != OBSTACLE_PHASE_COMMITTED)
        return (ObstaclePhase)nudge;

    CommitDeflection(*shipXform, point);
    return OBSTACLE_PHASE_COMMITTED;
}

// After a deflection the ship turns back to its target within HEADING_BLEND_TIME.
// Retail: 0x062dc590
void PathfindManager::UpdateHeadingBlend(float dt)
{
    ObstaclePhase const phase = ClassifyObstaclePhase();
    Transform const* const shipXform = ResolveShipTransform(m_Owner);

    Vector& heading = m_Reaction.Heading;
    float& timer = m_BlendTimer;

    if (phase == OBSTACLE_PHASE_COMMITTED)
    {
        m_BlendStart = heading;
        timer = HEADING_BLEND_TIME;
        return;
    }

    if (phase != OBSTACLE_PHASE_TOO_CLOSE)
    {
        double const newTimer = (double)timer - dt;
        float const localTimer = (float)newTimer;
        timer = localTimer;
        if (!(newTimer < 0.0) && m_BlendEnabled)
        {
            Vector const& targetPos = m_TargetPosition;
            double const DX = (double)targetPos.x - shipXform->translation.x;
            double const DY = (double)targetPos.y - shipXform->translation.y;
            double const DZ = (double)targetPos.z - shipXform->translation.z;
            float const dZf = (float)DZ;
            float const inv = (float)(1.0 / std::sqrt((DZ * dZf + DX * DX) + DY * DY));
            Vector dir;
            dir.x = (float)(DX * inv);
            dir.y = (float)(DY * inv);
            dir.z = (float)((double)dZf * inv);

            double const dot = ((double)dir.x * m_BlendStart.x + (double)dir.z * m_BlendStart.z) +
                               (double)dir.y * m_BlendStart.y;
            float const dotF = (float)dot;
            Vector newHeading;
            if (dot > BLEND_PARALLEL_COSINE)
            {
                newHeading = dir;
            }
            else
            {
                Vector axis;
                axis.x = (float)((double)dir.z * m_BlendStart.y - (double)dir.y * m_BlendStart.z);
                axis.y = (float)((double)dir.x * m_BlendStart.z - (double)dir.z * m_BlendStart.x);
                axis.z = (float)((double)dir.y * m_BlendStart.x - (double)dir.x * m_BlendStart.y);

                double const halfAngle = X87Acos((double)dotF) *
                                         (((double)HEADING_BLEND_TIME - localTimer) *
                                          (1.0f / HEADING_BLEND_TIME)) * 0.5f;
                Quaternion quat;
                quat.w = X87CosF(halfAngle);

                double const axisLength = std::sqrt(((double)axis.z * axis.z +
                                                     (double)axis.x * axis.x) +
                                                    (double)axis.y * axis.y);
                float const k = (float)(X87Sin(halfAngle) / axisLength);
                quat.x = axis.x * k;
                quat.y = axis.y * k;
                quat.z = axis.z * k;

                Matrix const rotMatrix = QuaternionToMatrix(quat);
                newHeading = RotateVector(rotMatrix, m_BlendStart);
            }

            m_Reaction.InReaction = false;
            m_Reaction.State = REACTION_BLEND;
            heading = newHeading;
            return;
        }
    }

    timer = 0.0f;
    m_Reaction.State = REACTION_IDLE;
    heading = Vector{ 0.0f, 0.0f, 0.0f };
    m_Reaction.InReaction = false;
    m_Reaction.CloseEncounter = false;
}
