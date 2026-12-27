// The steering of AI ships: ObstacleAvoidance with its helpers, and TurnHelper.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "INIReader.h"
#include "Csys.h"
#include "IObjInspectImpl.h"
#include "Object.h"

#include <cstddef>

namespace PhySys
{
    struct RayHit;
}

// Finds obstacles ahead of a ship with rays. Part of PathfindManager.
struct ObstacleAvoidance
{
    // Owner, NoseDistance, Breadth and ElapsedTime have no value before AttachOwner.
    ObstacleAvoidance();

    // Reads the size of the owner.
    void AttachOwner(IBehaviorManager* newOwner);

    void ResetContact();

    // A hit of a ray.
    struct Slot
    {
        float Timer;        // in seconds, above 0 while the slot is in use
        Vector Point;
        Vector Direction;   // the normal of the surface
    };

    IBehaviorManager* Owner;
    StarSystemID PhysSystemID;
    // The distance from the centre to the nose, and the larger of width and height.
    float NoseDistance;
    float Breadth;
    float ElapsedTime;                   // turns the spiral of the rays

    static int const SLOT_COUNT = 25;
    Slot Slots[SLOT_COUNT];

    int CursorIndex;                         // the next slot to replace
    unsigned char Active;                     // while the ship avoids a contact

    Vector ContactPoint;
    WorldObjectID ContactObjectID;
    Vector AvoidDirection;
    Vector AvoidPoint;
    unsigned char ContactFound;
    float ContactTimer;
    float ContactTimeEstimate;  // seconds until the contact, 0 at a speed of up to 1

    // Casts a ray ahead of the ship. After a hit that is close enough, three random rays look for
    // more obstacles, and the escape direction leads away from all of them.
    void Update(float dt);

    // A factor for the turning: 1 without a contact, 0.4 if it is close, up to 0.8 if it is more
    // than 5 seconds away.
    float GetContactTimeScale() const;

    // False without a contact. The results then stay as they are.
    bool GetAvoidDirection(Vector* outDirection, WorldObjectID* outObjectID) const;

    bool GetAvoidPoint(Vector* outPoint, WorldObjectID* outObjectID) const;

private:
    struct ProbeFrame;
    enum ProbeResult : int;

    void AgeTimers(float dt);
    // hits needs room for 8. Returns the number of hits.
    int CastSpiralProbe(ProbeFrame const& frame, float spiralAngle, PhySys::RayHit* hits) const;
    ProbeResult ScanProbeHits(ProbeFrame const& frame, PhySys::RayHit const* hits, int hitCount,
                              unsigned ownType, Vector const& target, bool haveTarget);
    void SteerTowardTarget(ProbeFrame const& frame, Vector const& target, bool haveTarget);
    Slot* ChooseSlot();
    void CastConeRays(ProbeFrame const& frame);
    // The mean direction away from all slots in use. False if there are none.
    bool AverageEscapeDirection(Transform const& ship, Vector& outDirection) const;
    void SteerAlongEscape(ProbeFrame const& frame, Vector const& escape, float speed);
};

// The throttle per axis that turns a ship from a to b, in world space. The largest of x and y is 1.
// outAngle gets the angle between a and b in radians and can be null.
namespace TurnHelper
{
    // retail: get_angular_throttle
    COMMON_API Vector __cdecl GetAngularThrottle(Matrix const& a, Matrix const& b, float* outAngle);
}
