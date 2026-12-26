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
    constexpr float LOWEST_SLOT_TIMER_START = 100000000.0f;
    constexpr int NO_SLOT_STEP = -1;
    // The lifetime is in seconds.
    constexpr int CONE_RAY_COUNT = 3;
    constexpr float CONE_HIT_LIFETIME = 1.0f;
    // For SteerAlongEscape.
    constexpr double ESCAPE_PARALLEL_COSINE = 0.999;
    constexpr float ESCAPE_TURN_GAIN = 0.2f;
    constexpr float ESCAPE_AVOID_POINT_LOOK_AHEADS = 10.0f;
    constexpr double MIN_ESCAPE_LENGTH_SQUARED = 1e-05;
} // namespace

namespace
{
    const int MAX_SPIRAL_HITS = 8;

    bool s_FirstTickRandomsDrawn = false;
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
    Active = false;
    ContactFound = false;
    ContactObjectID = NO_OBJECT_ID;
    ContactTimeEstimate = 0.0f;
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

    const float spanX = std::fabs(maximum.x - minimum.x);
    const float spanY = std::fabs(maximum.y - minimum.y);
    Breadth = (spanX > spanY) ? spanX : spanY;
}

// From CONTACT_SCALE_NEAR to CONTACT_SCALE_FAR, by the time until the contact. 1 without an
// obstacle.
// Retail: 0x062df2d0
float ObstacleAvoidance::GetContactTimeScale() const
{
    if (!Active)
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
    const double excess = ((double)ContactTimeEstimate - CONTACT_TIME_NEAR) *
                          (1.0 / (CONTACT_TIME_FAR - CONTACT_TIME_NEAR));
    return (float)(std::pow(excess, 2.0) * (CONTACT_SCALE_FAR - CONTACT_SCALE_NEAR) +
                   CONTACT_SCALE_NEAR);
}

// Retail: 0x062df360
bool ObstacleAvoidance::GetAvoidDirection(Vector* outDirection, WorldObjectID* outObjectID) const
{
    if (!Active)
    {
        return false;
    }
    *outDirection = AvoidDirection;
    *outObjectID = ContactObjectID;
    return true;
}

// Retail: 0x062df3a0
bool ObstacleAvoidance::GetAvoidPoint(Vector* outPoint, WorldObjectID* outObjectID) const
{
    if (!Active)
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
    Vector TurnAboutAxis(const Vector& axis, double halfAngle, const Vector& forward)
    {
        Quaternion turn;
        turn.w = X87CosF(halfAngle);
        const float axisScale = (float)(X87Sin(halfAngle) / std::sqrt(LengthSquaredZyx(axis)));
        turn.x = axis.x * axisScale;
        turn.y = axis.y * axisScale;
        turn.z = axis.z * axisScale;
        const Matrix turnMatrix = QuaternionToMatrix(turn);
        return RotateVector(turnMatrix, forward);
    }
} // namespace

void ObstacleAvoidance::AgeTimers(float dt)
{
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        Slot& entry = Slots[index];
        if (entry.Timer <= 0.0f)
            continue;

        const double left = (double)entry.Timer - dt;
        entry.Timer = (float)left;
        if (left < 0.0)
        {
            entry.Timer = 0.0f;
        }
    }

    ElapsedTime = dt + ElapsedTime;
}

// The ray moves around the forward direction in a cone. At the distance LookAhead its radius is
// Breadth.
int ObstacleAvoidance::CastSpiralProbe(const ProbeFrame& frame, float spiralAngle,
                                       PhySys::RayHit* hits) const
{
    const double spiralRadius = SPIRAL_PROBE_LENGTH / (double)frame.LookAhead * Breadth;
    const Vector probeLocal{ (float)(X87Cos((double)spiralAngle) * spiralRadius),
                             (float)(X87Sin((double)spiralAngle) * spiralRadius),
                             -SPIRAL_PROBE_LENGTH };

    const Vector probeOffset = RotateVector(frame.Rotation, probeLocal);
    const Vector probeEnd = frame.Nose + probeOffset;

    return PhySys::FindRayCollisions(PhysSystemID, frame.Nose, probeEnd, hits, MAX_SPIRAL_HITS);
}

// Ignores objects of the same type as the ship.
ObstacleAvoidance::ProbeResult ObstacleAvoidance::ScanProbeHits(
    const ProbeFrame& frame, const PhySys::RayHit* hits, int hitCount, unsigned ownType,
    const Vector& target, bool haveTarget)
{
    bool blocked = false;
    ContactFound = false;
    for (int hitIndex = 0; hitIndex < hitCount; ++hitIndex)
    {
        const PhySys::RayHit& hit = hits[hitIndex];
        const CObject* const hitObject = hit.Object;
        if (hitObject == nullptr)
        {
            continue;
        }
        if (!IsObjectClass(hitObject, CObject::CLASS_SIMPLE))
        {
            continue;
        }
        const CSimple* const hitSimple = static_cast<const CSimple*>(hitObject);
        const unsigned hitType = hitSimple->GetType();
        if ((hitType & (OBJ_SATELLITE | OBJ_JUMP_GATE | OBJ_STATION | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE | OBJ_CAPITAL)) == 0 || hitType == ownType)
        {
            continue;
        }

        const Vector& nose = frame.Nose;
        const Vector toHit = hit.Point - nose;
        const float hitDistance = (float)FastLength(LengthSquaredZyx(toHit));

        if (haveTarget)
        {
            const Vector toTarget = target - nose;
            const double targetDistance = FastLength(LengthSquaredZyx(toTarget));
            if (targetDistance < hitDistance)
                return PROBE_TARGET_FIRST;
        }

        ContactFound = true;
        ContactObjectID = hitSimple->GetID();
        if (hitDistance < frame.LookAhead)
        {
            ContactPoint = hit.Point;
            blocked = true;
        }
    }
    return blocked ? PROBE_BLOCKED : PROBE_CLEAR;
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
void ObstacleAvoidance::CastConeRays(const ProbeFrame& frame)
{
    const Vector& nose = frame.Nose;
    const float coneRadius = (float)(frame.LookAhead * 0.5);
    const float coneDepth = -frame.LookAhead;
    for (int attempt = CONE_RAY_COUNT; attempt != 0; --attempt)
    {
        const float radius = (float)(RandomUnit() * coneRadius);
        const double angle = RandomUnit() * TWO_PI_FLOAT;
        const Vector coneLocal{ (float)(X87Cos(angle) * radius),
                                (float)(X87Sin(angle) * radius), coneDepth };

        const Vector coneOffset = RotateVector(frame.Rotation, coneLocal);
        const Vector coneEnd = coneOffset + nose;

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
void ObstacleAvoidance::SteerAlongEscape(const ProbeFrame& frame, const Vector& escape,
                                         float speed)
{
    const Vector& nose = frame.Nose;
    const Vector& forward = frame.Forward;

    const Vector toContact = ContactPoint - nose;
    if (speed > MIN_AVOID_SPEED)
    {
        ContactTimeEstimate = (float)(FastLength(LengthSquaredZyx(toContact)) / speed);
    }
    else
    {
        ContactTimeEstimate = 0.0f;
    }

    const double escapeDotExt = DotZyx(forward, escape);
    const float escapeDot = (float)escapeDotExt;
    Vector heading;
    if (std::fabs(escapeDotExt) <= ESCAPE_PARALLEL_COSINE)
    {
        Vector axis;
        VecCross3(&axis, &forward, &escape);

        double turnAngle = (1.0 - escapeDot) * ESCAPE_TURN_GAIN;
        if (escapeDot > 0.0)
        {
            turnAngle = 0.0f;
        }
        const double halfAngle = turnAngle * 0.5f;
        heading = TurnAboutAxis(axis, halfAngle, forward);
    }
    else
    {
        heading = forward;
    }

    AvoidDirection = heading;
    const float reachX = (float)((double)heading.x * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS);
    const double reachY = (double)heading.y * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS;
    const float reachZScaled = (float)((double)heading.z * frame.LookAhead);
    AvoidPoint = Vector{ reachX + nose.x,
                         (float)(reachY + nose.y),
                         (float)((double)reachZScaled * ESCAPE_AVOID_POINT_LOOK_AHEADS + nose.z) };
}

// One ray looks ahead. If it hits something, more rays look for a way out.
// Retail: 0x062de490
void ObstacleAvoidance::Update(float dt)
{
    const IObjRW* const ship = Owner->OwnerObject();

    AgeTimers(dt);

    if (PhysSystemID == NO_SYSTEM_ID)
    {
        ResetContact();
        return;
    }

    const Vector velocity = ship->GetVelocity();
    const double speedExt = FastLength(LengthSquaredX87(velocity));
    const float speed = (float)speedExt;
    if (speedExt < MIN_AVOID_SPEED)
    {
        ResetContact();
        return;
    }

    const float spiralAngle = (float)(
        std::fmod((double)SPIRAL_ANGULAR_SPEED * ElapsedTime, (double)TWO_PI_FLOAT));

    const Transform& shipXform = ship->GetTransform();

    ProbeFrame frame;
    frame.Forward = ForwardDirection(shipXform.rotation);

    const Vector noseOffset = frame.Forward * NoseDistance;
    frame.Nose = shipXform.translation + noseOffset;

    frame.Rotation = shipXform.rotation;

    const double lookAheadExt = LOOK_AHEAD_NOSE_DISTANCES * (double)NoseDistance;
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
    const int hitCount = CastSpiralProbe(frame, spiralAngle, hits);

    unsigned ownType = 0;
    ship->GetType(ownType);

    DrawFirstTickRandoms();

    const Vector target = Owner->GetPathfind()->CachedTargetPosition;
    const bool haveTarget = LengthSquaredZyx(target) > MIN_TARGET_LENGTH_SQUARED;

    const ProbeResult probe = ScanProbeHits(frame, hits, hitCount, ownType, target, haveTarget);
    if (probe == PROBE_TARGET_FIRST)
    {
        ResetContact();
        return;
    }
    if (probe == PROBE_CLEAR)
    {
        Active = false;
        return;
    }

    Active = true;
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
bool ObstacleAvoidance::AverageEscapeDirection(const Transform& ship, Vector& outDirection) const
{
    Vector sum{ 0.0f, 0.0f, 0.0f };
    int count = 0;
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        const Slot& entry = Slots[index];

        if (entry.Timer <= 0.0f)
        {
            continue;
        }

        Vector away = ship.translation - entry.Point;

        NormalizeZyx(away);

        const Vector term{ (away.x + away.x) + entry.Direction.x, (away.y + away.y) + entry.Direction.y,
                           (away.z + away.z) + entry.Direction.z };
        ++count;
        sum += term;
    }

    if (count <= 0)
    {
        return false;
    }

    const double invCount = 1.0f / (double)count;
    outDirection.x = (float)(sum.x * invCount);
    outDirection.y = (float)(sum.y * invCount);
    outDirection.z = (float)(sum.z * invCount);

    // A very short result is not made a unit vector.
    if (LengthSquaredX87(outDirection) <= MIN_ESCAPE_LENGTH_SQUARED)
    {
        return true;
    }

    NormalizeX87(outDirection);
    return true;
}
