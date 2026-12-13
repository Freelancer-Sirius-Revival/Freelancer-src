// Declarations of the shared AI steering of Common.dll: ObstacleAvoidance and its helpers and
// TurnHelper. ICRSplineSegment has its own header (ICRSplineSegment.h); the ray / box / capsule
// tests, the intercept, clearance and heading-cone predicates on an AITarget and the
// steering-frame builders are private to Common (AI/AISteerInternal.h).
//
// The idea classes (CBaseIdea and its subclasses) are in src/Game/Common/AI/Ideas/; SystemManager,
// ThrustManager, AITarget and the timer table are in SystemManager.h. The definitions are
// spread over src/Game/Common/AI/ (the list is in the comment below the includes).
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "INIReader.h"
#include "Csys.h"
#include "IObjInspectImpl.h"
#include "Object.h"

#include <cstddef>

// ============================================================================
// Definitions (src/Game/Common/AI/): ObstacleAvoidance.cpp (ObstacleAvoidance and its free
// helpers), ICRSplineSegment.cpp (ICRSplineSegment), AIIntercept.cpp (intercept / clearance /
// heading cones / GetIfacePositionOrZero), AIFireControl.cpp (SustainedThresholdTimer, weapon
// fire control, the CM-dropper watcher), AIRaycast.cpp (ray / box / capsule tests,
// bearings), AISteer.cpp (steering frames, TurnHelper), AITargetList.cpp
// (AITarget), SystemManagerFormationLeader.cpp (FormationLeaderState), the idea
// Update bodies in FaceIdea.cpp / DodgeIdea.cpp / SplineMoveIdea.cpp,
// and Idea.cpp (GenericWeightedPick). Shared file-local helpers:
// AISteerInternal.h.
// ============================================================================

// ----------------------------------------------------------------------------
// ObstacleAvoidance -- per-ship forward-raycast obstacle steering.
//
// PathfindManager embeds it (PathfindManager.h). Its constructor runs inside
// PathfindManager's, which also calls AttachOwner with the owning IBehaviorManager.
// ----------------------------------------------------------------------------
struct ObstacleAvoidance
{
    // Zeroes each Slot's Timer, then CursorIndex = 0 and ResetContact. Nothing else is
    // written; Owner, NoseDistance, Breadth and ElapsedTime come from AttachOwner and
    // PathfindManager's constructor zeroes PhysSystemID afterwards.
    ObstacleAvoidance();

    // Owner = newOwner, ElapsedTime = 0; then the owner's
    // GetArchetypeExtents(min, max) sets NoseDistance = -min.z and
    // Breadth = max(|max.x - min.x|, |max.y - min.y|).
    void AttachOwner(IBehaviorManager* newOwner);

    // Active, HasContact, ContactObjectID, ContactTimeEstimate, ContactTimer = 0, in that
    // order.
    void ResetContact();

    // A recent probe hit. PathfindManager also uses this layout for obstacle capsules,
    // with radius, segment start and segment vector in place of timer, point and normal.
    struct Slot
    {
        float Timer;        // cooldown; > 0 while "reserved"
        Vector Point;        // candidate deflection point (world space)
        Vector Direction;     // candidate deflection direction (unit-ish)
    };

    // Update reads the owner's m_OwnerWatcher and m_Pathfind (the PathfindManager this
    // object is embedded in).
    IBehaviorManager* Owner;
    unsigned PhysSystemID;             // PhySys system id (FindRayCollisions)
    // Both written only by AttachOwner from the owner's archetype extents. Update moves the
    // ray start from the ship's position NoseDistance units along -Z (the nose), sizes the
    // look-ahead from NoseDistance * 50 and the probe spiral radius from Breadth.
    float NoseDistance;                  // -min.z
    float Breadth;                       // max(|max.x - min.x|, |max.y - min.y|)
    float ElapsedTime;                   // running dt accumulator (drives the probe spiral angle)

    static int const SLOT_COUNT = 25;
    Slot Slots[SLOT_COUNT];

    int CursorIndex;                         // round-robin slot cursor for replacement
    unsigned char Active;                     // true while actively steering around a contact

    // Point and Normal of the PhySys::RayHit that triggered avoidance (the hit's Object is
    // not kept).
    Vector ContactPoint;
    Vector ContactNormal;
    unsigned ContactObjectID;                     // id of the hit object
    Vector AvoidDirection;
    Vector AvoidPoint;
    unsigned char HasContact;
    float ContactTimer;
    float ContactTimeEstimate;  // seconds to the contact at current speed, zero at speed <= 1

    // Per-frame tick: ages the 25 slot timers; with a
    // physics system bound and the ship moving, casts a ray from the nose along a slowly
    // spiralling probe ahead of the ship. A close enough blocking hit sends three random
    // rays into a cone around -Z, every blocked one recording its hit point / normal into
    // a slot, and the active slots are averaged into the escape direction.
    void Update(float dt);

    // 1.0f unless Active with a watched owner; then by ContactTimeEstimate: > 5.0 -> 0.8f,
    // < 1.0 -> 0.4f, otherwise ((rate - 1.0) * 0.25)^2 * 0.4f + 0.4f.
    float GetContactTimeScale() const;

    // While Active: *outDirection = AvoidDirection,
    // *outObjectID = ContactObjectID, true; otherwise false with both untouched.
    bool GetAvoidDirection(Vector* outDirection, unsigned* outObjectID) const;

    // GetAvoidDirection's twin over AvoidPoint.
    bool GetAvoidPoint(Vector* outPoint, unsigned* outObjectID) const;
};

// For every active (Timer > 0) slot, accumulates
// `2 * normalize(ship.translation - slot.Point) + slot.Direction`, then averages; false when
// no slot is active. The average is normalised unless its squared length is <= 1e-5, and
// true is returned either way. ship is the owner's transform.
bool ObstacleAvoidanceAverageActiveDirection(ObstacleAvoidance::Slot const* slots,
                                              Transform const& ship,
                                              Vector& outDirection);

// Rotates `from` toward `to` by a fixed, caller-supplied angle (not the angle between them)
// around the shortest-arc axis cross(from, to). Returns `to` unchanged when the two are within
// ~2.56 degrees (dot > 0.999), avoiding a degenerate axis. The rotation goes through the math
// engine's QuaternionToMatrix and TransformMatrix. Sole caller NudgeObstaclePathPoint passes
// angle = 0.3f.
Vector RotateTowardBySlerp(Vector const& from, Vector const& to, float angle);

// The candidate describes the obstacle capsule. Cast from its midpoint towards the ship,
// then turn that ray towards the destination to find a deflection point. Return 0 when
// outPoint is usable, otherwise the corresponding PathfindManager::ObstaclePhase.
int NudgeObstaclePathPoint(ObstacleAvoidance::Slot const& candidate, Vector const& point,
                                       Transform const& ship, Vector* outPoint, bool checkHeading);

// A PathfindManager member in the original that never reads `this`; fills a deflection slot
// (Timer = capsule radius, Point = segment start, Direction = segment vector) for an obstacle
// candidate: from GetPhysicalRadius / GetAtmosphereRange when GetArchetypeExtents
// reports a sphere, otherwise a capsule along the longest extent of the archetype
// box, transformed to world space. Always returns true.
bool ResolveObstacleCandidateSlot(IObjRW* candidate, ObstacleAvoidance::Slot& outSlot);

// ----------------------------------------------------------------------------
// TurnHelper::GetAngularThrottle. TurnHelper is a namespace in the original, not a class,
// and GetAngularThrottle is the only export it has.
//
// Pipeline:
//   1. transposedA = Transpose(a)
//   2. relativeMat = MulMatrix(b, transposedA)
//   3. quat(w,x,y,z) = MatrixToQuaternion(relativeMat)
//   4. angle2 = 2*acos(clamp(w,-1,1))                    (candidate *outAngle)
//   5. axis = (asin(x),asin(y),asin(z)), normalized when |axis|^2 > 1e-5f
//   6. localAxis = TransposeTransform(a, axis)           (world->local)
//   7. dominant-plane scale: if max(|localAxis.x|,|localAxis.y|) > 0.001,
//      scale both by 1/max (double reciprocal, no square root); z snapped to
//      +1 (z > 0) or -1 when |z| > 0.1, otherwise kept
//   8. worldThrottle = TransformMatrix(a, scaled)        (local->world)
//   9. if angle2 > +pi:      worldThrottle = -worldThrottle; angle2 = 2*pi - angle2
//      else if angle2 < -pi: worldThrottle = -worldThrottle; angle2 = angle2 + 2*pi
//  10. if outAngle != null: *outAngle = angle2 (after step 9)
//  return worldThrottle
namespace TurnHelper
{
    // retail: get_angular_throttle
    COMMON_API Vector __cdecl GetAngularThrottle(Matrix const& a, Matrix const& b, float* outAngle);
}
