// AI obstacle avoidance: ObstacleAvoidance, the forward-raycast steering that PathfindManager
// embeds, and the obstacle-candidate and heading-blend helpers.
//
// See AISteer.h for the subsystem write-up.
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
#include "Math/X87Trig.h"             // x87 FSIN / FCOS
#include "Common/DecompExtended.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    // The defaults of the [AI] keys below.
    constexpr float DEFAULT_MAX_CIRCUMVENT_RADIUS = 20000.0f;
    constexpr float DEFAULT_CIRCUMVENT_MARGIN_SCALE = 0.15f;
    // rand() times this is a fraction in [0, 1) (1/32768).
    constexpr float RAND_UNIT_SCALE = 3.0517578125e-05f;
    // The first guess of the fast inverse square root, from the float's bits.
    constexpr int FAST_INV_SQRT_MAGIC = 0x5f3759df;
    // GetContactTimeScale: the scale rises from CONTACT_SCALE_NEAR at a contact time of
    // CONTACT_TIME_NEAR seconds or less to CONTACT_SCALE_FAR above CONTACT_TIME_FAR seconds.
    constexpr double CONTACT_TIME_NEAR = 1.0;
    constexpr double CONTACT_TIME_FAR = 5.0;
    constexpr float CONTACT_SCALE_NEAR = 0.4f;
    constexpr float CONTACT_SCALE_FAR = 0.8f;
    // The spiral probe's ray reaches this far ahead of the nose, and circles it at this rate
    // (radians per second).
    constexpr float SPIRAL_PROBE_LENGTH = 900.0f;
    constexpr float SPIRAL_ANGULAR_SPEED = 6.89f;
    // The look-ahead is this many nose distances, at most MAX_LOOK_AHEAD.
    constexpr float LOOK_AHEAD_NOSE_DISTANCES = 50.0f;
    constexpr float MAX_LOOK_AHEAD = 750.0f;
    // A ship at or below this speed does not avoid.
    constexpr float MIN_AVOID_SPEED = 1.0f;
    // A steering target whose squared length is at most this is not set.
    constexpr double MIN_TARGET_LENGTH_SQUARED = 1.0;
    // SteerTowardTarget: above this cosine the target direction is taken as is; the avoid point
    // lies this far along the heading.
    constexpr double TARGET_PARALLEL_COSINE = 0.98;
    constexpr float TARGET_AVOID_POINT_DISTANCE = 1000.0f;
    // ChooseSlot's start value for the lowest timer.
    constexpr float LOWEST_SLOT_TIMER_START = 100000000.0f;
    // CastConeRays casts this many rays per tick; a slot it fills holds for this long.
    constexpr int CONE_RAY_COUNT = 3;
    constexpr float CONE_HIT_LIFETIME = 1.0f;
    // SteerAlongEscape: ContactTimer's value after a contact; above the cosine the heading
    // stays forward; the turn is (1 - dot) times the gain; the avoid point lies this many
    // look-aheads along the heading.
    constexpr float CONTACT_HOLD_TIME = 1.0f;
    constexpr double ESCAPE_PARALLEL_COSINE = 0.999;
    constexpr float ESCAPE_TURN_GAIN = 0.2f;
    constexpr float ESCAPE_AVOID_POINT_LOOK_AHEADS = 10.0f;
    // ObstacleAvoidanceAverageActiveDirection normalises the escape only above this squared
    // length.
    constexpr double MIN_ESCAPE_LENGTH_SQUARED = 1e-05;
    // RotateTowardBySlerp answers the target direction above this cosine.
    constexpr double SLERP_PARALLEL_COSINE = 0.999;
    // NudgeObstaclePathPoint: distances below the minimum are too close; above the aligned
    // cosine the ship must face away from the point by the facing cosine; the reroute is
    // skipped beyond this factor of the capsule surface distance; within the keep range the
    // destination stays; otherwise the ray swings by the angle (radians).
    constexpr double MIN_NUDGE_DISTANCE = 1.0;
    constexpr float NUDGE_ALIGNED_COSINE = 0.9f;
    constexpr float NUDGE_FACING_COSINE = 0.85f;
    constexpr float NUDGE_CLEARANCE_FACTOR = 1.2f;
    constexpr float NUDGE_KEEP_DESTINATION_RANGE = 100.0f;
    constexpr float NUDGE_SWING_ANGLE = 0.3f;
    // The clearance added to a celestial body's radius or atmosphere range for the path test.
    constexpr float ATMOSPHERE_CLEARANCE = 200.0f;
    // FindDeflectionObstacle: moons, planets and suns are searched within this radius; an
    // obstacle below the minimum radius is not avoided; the margin is at least the celestial
    // minimum (with look-ahead) or the obstacle minimum.
    constexpr float CELESTIAL_QUERY_RADIUS = 20000.0f;
    constexpr float MIN_CIRCUMVENT_RADIUS = 100.0f;
    constexpr float MIN_CELESTIAL_MARGIN = 750.0f;
    constexpr float MIN_OBSTACLE_MARGIN = 250.0f;
    // TryCelestialEscape: a target farther than this is pursued directly.
    constexpr double CELESTIAL_PURSUE_DISTANCE = 500.0;
    // CommitDeflection: a heading below this cosine with the ship's forward axis (a turn over
    // 60 degrees) blocks cruise while the reaction runs.
    constexpr double DEFLECTION_CRUISE_BLOCK_COSINE = 0.5;
    // ClassifyObstaclePhase: without a target the look-ahead behaviors steer for a point this
    // far ahead; below the throttle nothing reacts; a goto target this close to the obstacle
    // is the obstacle.
    constexpr float LOOK_AHEAD_TARGET_DISTANCE = 2000.0f;
    constexpr double MIN_AVOID_THROTTLE = 0.1;
    constexpr double GOTO_ON_OBSTACLE_DISTANCE = 1.0;
    // UpdateHeadingBlend: the turn back towards the target takes this long; above the cosine
    // the target direction is taken as is.
    constexpr float HEADING_BLEND_TIME = 4.0f;
    constexpr double BLEND_PARALLEL_COSINE = 0.999;
} // namespace

// Helpers local to this file.
namespace
{
    int const MAX_SPIRAL_HITS = 8;
    unsigned const CELESTIAL_BODY_MASK = OBJ_MOON | OBJ_PLANET | OBJ_SUN;

    // A 25-entry all-zero table that ObstacleAvoidance::Update shuffles once and nothing ever
    // reads; the only observable effect is the 50 rand() calls of the first tick.
    unsigned s_AvoidIndexTable[ObstacleAvoidance::SLOT_COUNT] = {};
    unsigned s_AvoidIndexTableShuffled = 0;

    // The largest avoidance radius of an obstacle that is still flown around, and the part of
    // the radius added as margin.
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

    // The ship scans these solars separately from nearby moons, planets and suns.
    unsigned const OBSTACLE_SOLAR_TYPE_MASK = OBJ_BLACKHOLE | OBJ_SATELLITE | OBJ_JUMP_GATE | OBJ_STATION |
                                            OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_WEAPONS_PLATFORM |
                                            OBJ_DESTROYABLE_DEPOT | OBJ_NON_TARGETABLE | OBJ_MISSION_SATELLITE;

    // A writable global (2.0f) that SteerTowardTarget reads.
    float s_AvoidTurnGain = 2.0f;
} // namespace

// ============================================================================
// ObstacleAvoidance -- construction and owner bind
// ============================================================================

ObstacleAvoidance::ObstacleAvoidance()
{
    // Built inside PathfindManager's constructor; the slot constructor only zeroes Timer.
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
    // Breadth takes spanY on equal or unordered spans.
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

// Scale the avoidance response by estimated time to contact, with a quadratic ramp from 1 to 5 seconds.
// Retail: 0x062df2d0
float ObstacleAvoidance::GetContactTimeScale() const
{
    if (Active == 0)
    {
        return 1.0f;
    }
    // Both the watched pointer and the owner object are tested.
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
    // pow with the double 2.0.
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
    // The ship's frame for one tick of ObstacleAvoidance::Update.
    struct ProbeFrame
    {
        Vector Forward;         // the negated z column of the ship's rotation
        Vector Nose;            // NoseDistance along Forward from the ship's position
        Matrix Rotation;        // a copy of the ship's rotation
        float LookAhead;        // LOOK_AHEAD_NOSE_DISTANCES * NoseDistance, at most MAX_LOOK_AHEAD
        CI3DMathEngine* Math;   // set by CastSpiralProbe
    };

    // What the forward probe found.
    enum ProbeResult
    {
        PROBE_CLEAR,          // no obstacle hit within the look-ahead
        PROBE_BLOCKED,        // an obstacle hit within the look-ahead
        PROBE_TARGET_FIRST,   // the steering target lies nearer than an obstacle hit
    };

    // Ages the slot timers and ContactTimer by dt and adds dt to ElapsedTime. The unrounded
    // difference is compared with 0 for each clamp.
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

    // Casts the forward probe: a ray from the nose to a point SPIRAL_PROBE_LENGTH ahead in ship
    // space that circles the nose axis at spiralAngle, with a radius of
    // SPIRAL_PROBE_LENGTH / LookAhead * Breadth. Fetches the math engine into the frame. Returns
    // the number of hits (at most MAX_SPIRAL_HITS).
    int CastSpiralProbe(ObstacleAvoidance const& avoidance, ProbeFrame& frame, float spiralAngle,
                        PhySys::RayHit* hits)
    {
        // The radius stays unrounded.
        double const spiralRadius = SPIRAL_PROBE_LENGTH / (double)frame.LookAhead * avoidance.Breadth;
        Vector const probeLocal{ (float)(X87Cos((double)spiralAngle) * spiralRadius),
                                 (float)(X87Sin((double)spiralAngle) * spiralRadius),
                                 -SPIRAL_PROBE_LENGTH };

        frame.Math = Acquire3DMathEngine();
        Vector probeOffset;
        frame.Math->TransformMatrix(probeOffset, frame.Rotation, probeLocal);
        Vector const probeEnd{ frame.Nose.x + probeOffset.x, frame.Nose.y + probeOffset.y,
                               frame.Nose.z + probeOffset.z };

        return PhySys::FindRayCollisions(avoidance.PhysSystemID, frame.Nose, probeEnd, hits, MAX_SPIRAL_HITS);
    }

    // One-time XOR shuffle of the all-zero, never-read table: 50 rand() calls on the first tick.
    void ShuffleIndexTableOnce()
    {
        if (s_AvoidIndexTableShuffled != 0)
            return;

        for (int round = 0; round < ObstacleAvoidance::SLOT_COUNT; ++round)
        {
            int const a = (std::rand() * ObstacleAvoidance::SLOT_COUNT) >> 15;
            int const b = (std::rand() * ObstacleAvoidance::SLOT_COUNT) >> 15;
            s_AvoidIndexTable[a] ^= s_AvoidIndexTable[b];
            s_AvoidIndexTable[b] ^= s_AvoidIndexTable[a];
            s_AvoidIndexTable[a] ^= s_AvoidIndexTable[b];
        }
        s_AvoidIndexTableShuffled = 1;
    }

    // Walks the probe hits. A hit counts when it is a satellite, gate, station, non-targetable,
    // mission satellite or capital, and not of the ship's own type. Every counted hit marks the
    // contact; one nearer than the look-ahead also records its point and normal. A steering
    // target nearer than a counted hit ends the walk with PROBE_TARGET_FIRST.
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
                avoidance.ContactNormal = hit.Normal;
                blocked = true;
            }
        }
        return blocked ? PROBE_BLOCKED : PROBE_CLEAR;
    }

    // Turns forward by twice halfAngle about axis: a quaternion of halfAngle about the axis
    // scaled to unit length, applied through the math engine.
    Vector TurnAboutAxis(CI3DMathEngine* math, Vector const& axis, double halfAngle, Vector const& forward)
    {
        Quaternion turn;
        turn.w = X87CosF(halfAngle);
        float const axisScale = (float)(X87Sin(halfAngle) / std::sqrt(
            (double)axis.z * axis.z + (double)axis.y * axis.y
            + (double)axis.x * axis.x));
        turn.x = axis.x * axisScale;
        turn.y = axis.y * axisScale;
        turn.z = axis.z * axisScale;
        Matrix turnMatrix;
        math->QuaternionToMatrix(turnMatrix, turn);
        Vector heading;
        math->TransformMatrix(heading, turnMatrix, forward);
        return heading;
    }

    // No obstacle within the look-ahead. Only with ContactTimer below 0, which AgeTimers never
    // leaves, and a steering target that a ray from the nose hits on the way, Forward is turned
    // toward the target by (1 - dot) * s_AvoidTurnGain, or the target direction is taken when
    // the two are nearly parallel; AvoidDirection and an AvoidPoint TARGET_AVOID_POINT_DISTANCE
    // along it are set and
    // Active is left as it is. Otherwise Active is cleared. The branch is kept although it is
    // never taken.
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

        // axis = forward x toTarget; dot stays unrounded.
        Vector const& forward = frame.Forward;
        Vector const axis{
            (float)((double)toTarget.z * forward.y - (double)forward.z * toTarget.y),
            (float)((double)forward.z * toTarget.x - (double)toTarget.z * forward.x),
            (float)((double)toTarget.y * forward.x - (double)forward.y * toTarget.x) };
        double const dot = (double)toTarget.z * forward.z + (double)forward.y * toTarget.y
                           + (double)forward.x * toTarget.x;

        // Otherwise (unordered too) Forward is turned about Axis.
        Vector heading;
        if (std::fabs(dot) > TARGET_PARALLEL_COSINE)
        {
            heading = toTarget;
        }
        else
        {
            double const halfAngle = (1.0 - dot) * s_AvoidTurnGain * 0.5f;
            heading = TurnAboutAxis(frame.Math, axis, halfAngle, forward);
        }

        avoidance.AvoidDirection = heading;
        Vector const reach{ heading.x * TARGET_AVOID_POINT_DISTANCE, heading.y * TARGET_AVOID_POINT_DISTANCE,
                            heading.z * TARGET_AVOID_POINT_DISTANCE };
        avoidance.AvoidPoint = Vector{ reach.x + nose.x, reach.y + nose.y, reach.z + nose.z };
    }

    // Picks the slot for a cone hit, walking (CursorIndex + K) % 25 for K = 0..24. An expired
    // slot is taken at once and CursorIndex becomes K, the step count, not the slot index.
    // Otherwise the lowest timer below LOWEST_SLOT_TIMER_START is tracked by K, and Slots[K] is
    // taken, not the slot it compared; with no timer below it the index is -1 (unreachable with
    // the timers of CONE_HIT_LIFETIME written by CastConeRays).
    ObstacleAvoidance::Slot* ChooseSlot(ObstacleAvoidance& avoidance)
    {
        float lowest = LOWEST_SLOT_TIMER_START;
        int lowestStep = -1;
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

    // Casts CONE_RAY_COUNT random rays from the nose into a cone of radius LookAhead * 0.5 at
    // depth LookAhead ahead. Every ray that hits stores the hit point and normal in the slot
    // ChooseSlot picks, with a timer of CONE_HIT_LIFETIME.
    void CastConeRays(ObstacleAvoidance& avoidance, ProbeFrame const& frame)
    {
        Vector const& nose = frame.Nose;
        float const coneRadius = (float)(frame.LookAhead * 0.5);
        float const coneDepth = -frame.LookAhead;
        for (int attempt = CONE_RAY_COUNT; attempt != 0; --attempt)
        {
            // The radius is rounded to float, the angle stays on the x87 stack.
            float const radius = (float)((double)(std::rand()) * RAND_UNIT_SCALE * coneRadius);
            double const angle = (double)(std::rand()) * RAND_UNIT_SCALE * (double)TWO_PI_FLOAT;
            Vector const coneLocal{ (float)(X87Cos(angle) * radius),
                                    (float)(X87Sin(angle) * radius), coneDepth };

            Vector coneOffset;
            frame.Math->TransformMatrix(coneOffset, frame.Rotation, coneLocal);
            Vector const coneEnd{ coneOffset.x + nose.x, coneOffset.y + nose.y, coneOffset.z + nose.z };
            Vector coneDirection{ coneEnd.x - nose.x, coneEnd.y - nose.y, coneEnd.z - nose.z };

            // Normalised and never read again.
            double const invConeLength = 1.0f / std::sqrt((double)coneDirection.y * coneDirection.y
                                                          + (double)coneDirection.z * coneDirection.z
                                                          + (double)coneDirection.x * coneDirection.x);
            coneDirection.x = (float)(coneDirection.x * invConeLength);
            coneDirection.y = (float)(coneDirection.y * invConeLength);
            coneDirection.z = (float)(coneDirection.z * invConeLength);

            PhySys::RayHit coneHit[1];
            if (PhySys::FindRayCollisions(avoidance.PhysSystemID, nose, coneEnd, coneHit, 1) <= 0)
            {
                continue;
            }

            // Never null here; the test is kept.
            ObstacleAvoidance::Slot* const chosen = ChooseSlot(avoidance);
            if (chosen != nullptr)
            {
                chosen->Point = coneHit[0].Point;
                chosen->Direction = coneHit[0].Normal;
                chosen->Timer = CONE_HIT_LIFETIME;
            }
        }
    }

    // Steers along the escape direction of the active slots: sets AvoidDirection, ContactTimer
    // to CONTACT_HOLD_TIME and the close rate (contact distance over the float speed, 0 at
    // speeds up to MIN_AVOID_SPEED). Then Forward is turned toward the escape by
    // (1 - dot) * ESCAPE_TURN_GAIN, by 0 while the escape lies ahead, unless the two are nearly
    // parallel; AvoidDirection and an AvoidPoint ESCAPE_AVOID_POINT_LOOK_AHEADS * LookAhead
    // along it are set.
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

        // The unrounded |Dot| is tested against ESCAPE_PARALLEL_COSINE; the float image feeds
        // the turn angle.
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
            heading = TurnAboutAxis(frame.Math, axis, halfAngle, forward);
        }
        else
        {
            heading = forward;
        }

        // x * LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS is rounded once, z * LookAhead before
        // the second factor, and y stays unrounded until the sum.
        avoidance.AvoidDirection = heading;
        float const reachX = (float)((double)heading.x * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS);
        double const reachY = (double)heading.y * frame.LookAhead * ESCAPE_AVOID_POINT_LOOK_AHEADS;
        float const reachZScaled = (float)((double)heading.z * frame.LookAhead);
        avoidance.AvoidPoint = Vector{ reachX + nose.x,
                                       (float)(reachY + nose.y),
                                       (float)((double)reachZScaled * ESCAPE_AVOID_POINT_LOOK_AHEADS + nose.z) };
    }
} // namespace

// A blocked spiral probe triggers three cone rays. Recent hits contribute to the escape heading.
// Retail: 0x062de490
void ObstacleAvoidance::Update(float dt)
{
    // Intermediate values are held in double; a float local is a float store. The helpers
    // above are its steps.

    // The watched object (0 when nothing is watched); it is dereferenced without a test.
    IObjRW* const ship = Owner->OwnerObject();

    AgeTimers(*this, dt);

    if (PhysSystemID == 0)
    {
        ResetContact();
        return;
    }

    // The fast speed is kept as a float for SteerAlongEscape; the unrounded length is compared
    // with MIN_AVOID_SPEED (unordered continues).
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

    // Each component a float.
    Vector const noseOffset{ frame.Forward.x * NoseDistance, frame.Forward.y * NoseDistance,
                             frame.Forward.z * NoseDistance };
    frame.Nose = Vector{ shipXform.translation.x + noseOffset.x, shipXform.translation.y + noseOffset.y,
                         shipXform.translation.z + noseOffset.z };

    frame.Rotation = shipXform.rotation;

    // The unrounded product is compared with 0; only "equal" bails.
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

    // Hits of the ship's own type are ignored. GetType stores 0 into ownType first on every
    // path, so the zero here changes nothing.
    unsigned ownType = 0;
    ship->GetType(ownType);

    ShuffleIndexTableOnce();

    // The steering target cached in the PathfindManager.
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

// Give the direction away from each hit twice the weight of its surface normal.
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

    // No active slot: false, outDirection untouched.
    if (count <= 0)
    {
        return false;
    }

    double const invCount = 1.0f / (double)count;
    outDirection.x = (float)(sum.x * invCount);
    outDirection.y = (float)(sum.y * invCount);
    outDirection.z = (float)(sum.z * invCount);

    // A short or unordered result is returned un-normalised.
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

// ----------------------------------------------------------------------------
// Ship heading-blend classifier pair; see AISteer.h.
// ----------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The ship's current Transform via m_OwnerWatcher's object, shared by ClassifyObstaclePhase
    // and UpdateHeadingBlend.
    Transform const* ResolveShipTransform(IBehaviorManager* owner)
    {
        IObjRW* const providerBase = owner->OwnerObject();
        return &providerBase->GetTransform();
    }
} // namespace

// See AISteer.h for the algorithm. Axis x and y stay unrounded, z is rounded to float.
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

    Matrix rotMatrix;
    Acquire3DMathEngine()->QuaternionToMatrix(rotMatrix, quat);
    Vector result;
    Acquire3DMathEngine()->TransformMatrix(result,
                                           rotMatrix,
                                           from);
    return result;
}

// Helpers local to this file.
namespace
{
    // The bit-trick inverse square root with one Newton step; the result is left unrounded.
    // Retail: 0x062dc3e0
    double FastInvSqrtNewton(float x)
    {
        int bits = BitCast<int>(x);
        bits = FAST_INV_SQRT_MAGIC - (bits >> 1);
        float const y = BitCast<float>(bits);
        return (1.5f - (((double)y * y) * x) * 0.5f) * y;
    }

    // The |V|^2 = (z*z + y*y) + x*x order NudgeObstaclePathPoint uses for every vector
    // it measures inline, left unrounded.
    double LenSqZyx(Vector const& v)
    {
        return ((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x;
    }
} // namespace

// Turn the ray from the obstacle midpoint towards the destination to find a point on the capsule.
// Retail: 0x062dbfb0
int NudgeObstaclePathPoint(ObstacleAvoidance::Slot const& candidate, Vector const& point,
                                       Transform const& ship, Vector* outPoint, bool checkHeading)
{
    Vector const midpoint = Add(candidate.Point, Scale(candidate.Direction, 0.5f));
    Vector const& shipPosition = ship.translation;

    // Scaled by the unrounded reciprocal of the LengthX87 length.
    Vector toShip = Sub(shipPosition, midpoint);
    {
        double const inv = 1.0 / LengthX87(toShip);
        toShip.x = (float)(toShip.x * inv);
        toShip.y = (float)(toShip.y * inv);
        toShip.z = (float)(toShip.z * inv);
    }

    // Against the candidate's capsule.
    Vector hitPoint0;
    if (!RaySegmentCapsuleFirstHit(midpoint, toShip, candidate.Timer, candidate.Point, candidate.Direction, &hitPoint0))
        return PathfindManager::OBSTACLE_PHASE_PATH_CLEAR;

    // The unrounded length is compared with 1.0f; the division normalises by the float image.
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

    // This length is never rounded to float.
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
        // -column 2 of the ship's rotation; NaN returns 1.
        Vector const shipForward{ -ship.rotation.e[0][2], -ship.rotation.e[1][2], -ship.rotation.e[2][2] };
        double const facingDot = ((double)shipForward.z * shipToPointDirection.z + (double)shipForward.y * shipToPointDirection.y) +
                                 (double)shipForward.x * shipToPointDirection.x;
        if (!(facingDot < NUDGE_FACING_COSINE))
            return PathfindManager::OBSTACLE_PHASE_TOO_CLOSE;
    }

    // Skip the reroute when the ship is beyond NUDGE_CLEARANCE_FACTOR times the capsule
    // surface distance.
    float const surfaceDistanceSq = (float)LenSqZyx(Sub(hitPoint0, midpoint));
    double const shipDistanceSq = LenSqZyx(Sub(shipPosition, midpoint));
    double const clearanceDistance = InlineFastLength((double)surfaceDistanceSq) * NUDGE_CLEARANCE_FACTOR;
    double const approxShipDistance = InlineFastLength(shipDistanceSq);
    if (clearanceDistance < approxShipDistance)
        return PathfindManager::OBSTACLE_PHASE_NO_REROUTE;

    // Within NUDGE_KEEP_DESTINATION_RANGE keep the destination instead of swinging the ray
    // around the obstacle.
    Vector const shipToPoint = Sub(point, shipPosition);
    float const targetDistanceSq = (float)LenSqZyx(shipToPoint);
    if (!(FastInvSqrtNewton(targetDistanceSq) * targetDistanceSq > NUDGE_KEEP_DESTINATION_RANGE))
    {
        *outPoint = point;
        return PathfindManager::OBSTACLE_PHASE_COMMITTED;
    }

    // Swing shipDirection by NUDGE_SWING_ANGLE toward pointDir and cast again, straight into
    // *outPoint.
    Vector const rotatedDir = RotateTowardBySlerp(shipDirection, pointDir, NUDGE_SWING_ANGLE);
    if (!RaySegmentCapsuleFirstHit(midpoint, rotatedDir, candidate.Timer, candidate.Point, candidate.Direction, outPoint))
        return PathfindManager::OBSTACLE_PHASE_PATH_CLEAR;
    return PathfindManager::OBSTACLE_PHASE_COMMITTED;
}

// Reuse a deflection slot for a world-space capsule, storing its radius in Timer.
// Retail: 0x062dbbe0
bool ResolveObstacleCandidateSlot(IObjRW* candidate, ObstacleAvoidance::Slot& outSlot)
{
    Transform const& candXform = candidate->GetTransform();
    Vector minimum;
    Vector maximum;
    if (candidate->GetArchetypeExtents(minimum, maximum) != 0)
    {
        // Sphere: Slot = {radius, centre, (0, 1, 0)}; a greater atmosphere range replaces
        // the radius.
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

    // The result is never read again.
    Vector worldCentre;
    Acquire3DMathEngine()->TransformXform(worldCentre, candXform, localCentre);

    // Ey and Ez are rounded to float, Ex stays unrounded.
    double const extentX = (double)maximum.x - minimum.x;
    float const extentY = (float)((double)maximum.y - minimum.y);
    float const extentZ = (float)((double)maximum.z - minimum.z);

    // The capsule runs along the strictly longest extent (X, then Y, else Z), starting at
    // Min on that axis and the centre on the other two; its radius is half the larger of
    // the other two extents (a tie takes the later-tested one).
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

    Vector worldPoint;
    Acquire3DMathEngine()->TransformXform(worldPoint, candXform, outSlot.Point);
    outSlot.Point = worldPoint;
    Vector worldDir;
    Acquire3DMathEngine()->Rotate(worldDir, candXform, outSlot.Direction);
    outSlot.Direction = worldDir;
    return true;
}

namespace
{
    // These maneuvers can steer ahead without a fixed destination.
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

    // Both the escape heading and the atmosphere ray round only the Z offset before scaling.
    Vector ObstacleRayDirection(Vector const& from, Vector const& to)
    {
        double const dx = (double)to.x - from.x;
        double const dy = (double)to.y - from.y;
        double const dz = (double)to.z - from.z;
        float const z = (float)dz;
        float const inv = (float)(1.0 / std::sqrt((dz * z + dy * dy) + dx * dx));
        return Vector{ (float)(dx * inv), (float)(dy * inv), (float)((double)z * inv) };
    }

    // Test a planet's atmosphere with ATMOSPHERE_CLEARANCE. Other objects use the physics ray.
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

    // The slot cursor advances without recording the new ID.
    m_NextDeflectionSlot = (unsigned)(((int)m_NextDeflectionSlot + 1) % SLOT_COUNT);
    ObstacleAvoidance::Slot& slot = m_DeflectionSlots[m_NextDeflectionSlot];
    ResolveObstacleCandidateSlot(candidate, slot);
    return slot;
}

// Only consider capsules containing the ship. Pick the midpoint nearest the destination.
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

    // Visit scan-list objects first, then the moons, planets and suns in the sphere.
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

            // Keep the full clearance in bestSlot. The stored radius retains only the coasting allowance.
            radius = (float)((double)radius - margin);
        }
    }
    return bestCandidate;
}

// Near a celestial body, pursue a distant target directly. For a close target, turn away
// from the body first. An escape bypasses the usual path and deflection tests.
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

    m_Reaction.ActiveSlot = slot;
    m_Reaction.State = REACTION_ESCAPE;
    m_Reaction.LastObstacleTag = obstacle->GetID();
    m_Reaction.InReaction = true;
    Vector const towardBody = ObstacleRayDirection(ship, CapsuleMidpoint(slot));
    m_Reaction.Heading.x = -towardBody.x;
    m_Reaction.Heading.y = -towardBody.y;
    m_Reaction.Heading.z = -towardBody.z;
    return true;
}

// A turn over 60 degrees (DEFLECTION_CRUISE_BLOCK_COSINE) blocks cruise engagement while the
// reaction runs.
void PathfindManager::CommitDeflection(IObjRW* obstacle, ObstacleAvoidance::Slot const& slot,
                                        Transform const& ship, Vector const& point)
{
    m_Reaction.ActiveSlot = slot;
    m_Reaction.State = REACTION_DEFLECT;
    m_Reaction.LastObstacleTag = obstacle->GetID();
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

// Choose an escape or a deflection. UpdateHeadingBlend handles the return to the original target.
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

    // With no target, only the lookahead behaviors can substitute a point
    // LOOK_AHEAD_TARGET_DISTANCE ahead.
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
        Vector ahead;
        Acquire3DMathEngine()->TransformXform(ahead, *shipXform, localAhead);
        workingTarget = ahead;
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

    // Goto may intentionally end on the obstacle itself.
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

    // A destination inside the padded capsule always needs the nudge test.
    bool const inside = PointInCapsule(workingTarget, slot.Timer, slot.Point, slot.Direction);
    if (!inside && !ObstaclePathBlocked(obstacle, celestial, shipXform->translation, workingTarget))
        return OBSTACLE_PHASE_NO_OBSTACLE;

    Vector point;
    bool const checkHeading = inside && m_Reaction.CloseEncounter;
    int const nudge = NudgeObstaclePathPoint(slot, workingTarget, *shipXform, &point, checkHeading);
    if (nudge != OBSTACLE_PHASE_COMMITTED)
        return (ObstaclePhase)nudge;

    CommitDeflection(obstacle, slot, *shipXform, point);
    return OBSTACLE_PHASE_COMMITTED;
}

// Hold a new deflection as the starting direction for a HEADING_BLEND_TIME turn back towards
// the target.
// Retail: 0x062dc590
void PathfindManager::UpdateHeadingBlend(float dt)
{
    // The ship transform is fetched before any branch.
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
        // The unrounded difference is compared; NaN continues.
        double const newTimer = (double)timer - dt;
        float const localTimer = (float)newTimer;
        timer = localTimer;
        if (!(newTimer < 0.0) && m_BlendEnabled)
        {
            // x / y stay unrounded, z is rounded and squared as z * float(z).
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

            // The unrounded Dot is compared; the float image feeds acos.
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

                double const halfAngle = std::acos((double)dotF) *
                                         (((double)HEADING_BLEND_TIME - localTimer) *
                                          (1.0f / HEADING_BLEND_TIME)) * 0.5f;
                Quaternion quat;
                quat.w = X87CosF(halfAngle);

                // axis is scaled by k (one float product per component).
                double const axisLength = std::sqrt(((double)axis.z * axis.z +
                                                     (double)axis.x * axis.x) +
                                                    (double)axis.y * axis.y);
                float const k = (float)(X87Sin(halfAngle) / axisLength);
                quat.x = axis.x * k;
                quat.y = axis.y * k;
                quat.z = axis.z * k;

                // The engine is created lazily.
                Matrix rotMatrix;
                Acquire3DMathEngine()->QuaternionToMatrix(rotMatrix, quat);
                Acquire3DMathEngine()->TransformMatrix(newHeading, rotMatrix, m_BlendStart);
            }

            m_Reaction.LastObstacleTag = 0;
            m_Reaction.InReaction = false;
            m_Reaction.State = REACTION_BLEND;
            heading = newHeading;
            return;
        }
    }

    // Full reset: OBSTACLE_PHASE_TOO_CLOSE, timer expired, or blending disabled.
    timer = 0.0f;
    m_Reaction.LastObstacleTag = 0;
    m_Reaction.State = REACTION_IDLE;
    heading = Vector{ 0.0f, 0.0f, 0.0f };
    m_Reaction.InReaction = false;
    m_Reaction.CloseEncounter = false;
}
