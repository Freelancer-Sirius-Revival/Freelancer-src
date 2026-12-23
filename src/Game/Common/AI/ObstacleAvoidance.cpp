// How AI ships fly around obstacles.
//
// See AISteer.h.
//
// Retail: Common.dll.

#include "Common/AISteer.h"
#include "Common/Geometry.h"
#include "AISteerInternal.h"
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
#include "Math/X87Trig.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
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
} // namespace

// Helpers local to this file.
namespace
{
    int const MAX_SPIRAL_HITS = 8;

    bool s_FirstTickRandomsDrawn = false;

    float s_AvoidTurnGain = 2.0f;
} // namespace

ObstacleAvoidance::ObstacleAvoidance()
{
    for (int index = 0; index < SLOT_COUNT; ++index)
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
    ContactFound = 0;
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

// The ship during one update.
struct ObstacleAvoidance::ProbeFrame
{
    Vector Forward;
    Vector Nose;            // the front end of the ship
    Matrix Rotation;
    float LookAhead;        // in metres
};

enum ObstacleAvoidance::ProbeResult : int
{
    PROBE_CLEAR,
    PROBE_BLOCKED,        // an obstacle within LookAhead
    PROBE_TARGET_FIRST,   // the target is nearer than the obstacle
};

// Helpers local to this file.
namespace
{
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
} // namespace

void ObstacleAvoidance::AgeTimers(float dt)
{
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        Slot& entry = Slots[index];
        if (!(entry.Timer > 0.0f))
            continue;

        double const left = (double)entry.Timer - dt;
        entry.Timer = (float)left;
        if (left < 0.0)
        {
            entry.Timer = 0.0f;
        }
    }

    ElapsedTime = dt + ElapsedTime;

    double const left = (double)ContactTimer - dt;
    ContactTimer = (float)left;
    if (left < 0.0)
    {
        ContactTimer = 0.0f;
    }
}

// The ray moves around the forward direction in a cone. At the distance LookAhead its radius is
// Breadth.
int ObstacleAvoidance::CastSpiralProbe(ProbeFrame const& frame, float spiralAngle,
                                       PhySys::RayHit* hits) const
{
    double const spiralRadius = SPIRAL_PROBE_LENGTH / (double)frame.LookAhead * Breadth;
    Vector const probeLocal{ (float)(X87Cos((double)spiralAngle) * spiralRadius),
                             (float)(X87Sin((double)spiralAngle) * spiralRadius),
                             -SPIRAL_PROBE_LENGTH };

    Vector const probeOffset = RotateVector(frame.Rotation, probeLocal);
    Vector const probeEnd{ frame.Nose.x + probeOffset.x, frame.Nose.y + probeOffset.y,
                           frame.Nose.z + probeOffset.z };

    return PhySys::FindRayCollisions(PhysSystemID, frame.Nose, probeEnd, hits, MAX_SPIRAL_HITS);
}

// Ignores objects of the same type as the ship.
ObstacleAvoidance::ProbeResult ObstacleAvoidance::ScanProbeHits(
    ProbeFrame const& frame, PhySys::RayHit const* hits, int hitCount, unsigned ownType,
    Vector const& target, bool haveTarget)
{
    bool blocked = false;
    ContactFound = 0;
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

        ContactFound = 1;
        ContactObjectID = hitSimple->GetID();
        if (hitDistance < frame.LookAhead)
        {
            ContactPoint = hit.Point;
            blocked = true;
        }
    }
    return blocked ? PROBE_BLOCKED : PROBE_CLEAR;
}

// Clears Active. The part that steers never runs, because ContactTimer is never below 0.
void ObstacleAvoidance::SteerTowardTarget(ProbeFrame const& frame, Vector const& target,
                                          bool haveTarget)
{
    if (!(ContactTimer < 0.0f) || !haveTarget)
    {
        Active = 0;
        return;
    }

    Vector const& nose = frame.Nose;
    PhySys::RayHit targetHit[1];
    if (PhySys::FindRayCollisions(PhysSystemID, nose, target, targetHit, 1) <= 0)
    {
        Active = 0;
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

    AvoidDirection = heading;
    Vector const reach{ heading.x * TARGET_AVOID_POINT_DISTANCE, heading.y * TARGET_AVOID_POINT_DISTANCE,
                        heading.z * TARGET_AVOID_POINT_DISTANCE };
    AvoidPoint = Vector{ reach.x + nose.x, reach.y + nose.y, reach.z + nose.z };
}

// A slot whose time is over, otherwise the one with the lowest timer. CursorIndex and
// lowestStep count from the last cursor, but are used as if they counted from slot 0.
ObstacleAvoidance::Slot* ObstacleAvoidance::ChooseSlot()
{
    float lowest = LOWEST_SLOT_TIMER_START;
    int lowestStep = NO_SLOT_STEP;
    int cursor = CursorIndex;
    for (int step = 0; step < SLOT_COUNT; ++step, ++cursor)
    {
        Slot& candidate = Slots[cursor % SLOT_COUNT];
        if (candidate.Timer <= 0.0f)
        {
            CursorIndex = step;
            return &candidate;
        }
        if (lowest > candidate.Timer)
        {
            lowest = candidate.Timer;
            lowestStep = step;
        }
    }
    return Slots + lowestStep;
}

// Casts random rays into a cone ahead of the ship. Each hit goes into a slot.
void ObstacleAvoidance::CastConeRays(ProbeFrame const& frame)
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
        if (PhySys::FindRayCollisions(PhysSystemID, nose, coneEnd, coneHit, 1) <= 0)
        {
            continue;
        }

        Slot* const chosen = ChooseSlot();
        if (chosen != nullptr)
        {
            chosen->Point = coneHit[0].Point;
            chosen->Direction = coneHit[0].Normal;
            chosen->Timer = CONE_HIT_LIFETIME;
        }
    }
}

// Turns away from the obstacle, and estimates the time until the contact.
void ObstacleAvoidance::SteerAlongEscape(ProbeFrame const& frame, Vector const& escape,
                                         float speed)
{
    Vector const& nose = frame.Nose;
    Vector const& forward = frame.Forward;

    AvoidDirection = escape;
    ContactTimer = CONTACT_HOLD_TIME;

    Vector const toContact{ ContactPoint.x - nose.x, ContactPoint.y - nose.y,
                            ContactPoint.z - nose.z };
    double const contactLengthSq = (double)toContact.z * toContact.z
                                   + (double)toContact.y * toContact.y
                                   + (double)toContact.x * toContact.x;
    if (speed > MIN_AVOID_SPEED)
    {
        ContactTimeEstimate = (float)(InlineFastLength(contactLengthSq) / speed);
    }
    else
    {
        ContactTimeEstimate = 0.0f;
    }

    Vector const& direction = AvoidDirection;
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

    AvoidDirection = heading;
    float const reachX = (float)((double)heading.x * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS);
    double const reachY = (double)heading.y * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS;
    float const reachZScaled = (float)((double)heading.z * frame.LookAhead);
    AvoidPoint = Vector{ reachX + nose.x,
                         (float)(reachY + nose.y),
                         (float)((double)reachZScaled * ESCAPE_AVOID_POINT_LOOK_AHEADS + nose.z) };
}

// One ray looks ahead. If it hits something, more rays look for a way out.
// Retail: 0x062de490
void ObstacleAvoidance::Update(float dt)
{
    IObjRW* const ship = Owner->OwnerObject();

    AgeTimers(dt);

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
    int const hitCount = CastSpiralProbe(frame, spiralAngle, hits);

    unsigned ownType = 0;
    ship->GetType(ownType);

    DrawFirstTickRandoms();

    Vector const target = Owner->GetPathfind()->CachedTargetPosition;
    bool const haveTarget = ((double)target.z * target.z + (double)target.y * target.y
                              + (double)target.x * target.x) > MIN_TARGET_LENGTH_SQUARED;

    ProbeResult const probe = ScanProbeHits(frame, hits, hitCount, ownType, target, haveTarget);
    if (probe == PROBE_TARGET_FIRST)
    {
        ResetContact();
        return;
    }
    if (probe == PROBE_CLEAR)
    {
        SteerTowardTarget(frame, target, haveTarget);
        return;
    }

    Active = 1;
    CastConeRays(frame);

    Vector escape;
    if (!AverageEscapeDirection(shipXform, escape))
    {
        ResetContact();
        return;
    }

    SteerAlongEscape(frame, escape, speed);
}

// The average over the slots. The direction away from a hit counts twice as much as the normal of
// its surface.
// Retail: 0x062de2a0
bool ObstacleAvoidance::AverageEscapeDirection(Transform const& ship, Vector& outDirection) const
{
    Vector sum{ 0.0f, 0.0f, 0.0f };
    int count = 0;
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        Slot const& entry = Slots[index];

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
