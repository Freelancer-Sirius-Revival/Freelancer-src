// Where an AI ship steers to stay in its user zone and to avoid obstacles.
//
// Declared in PathfindManager.h. ObstacleAvoidance.cpp has the search for obstacles with rays.
//
// Retail: Common.dll, class PathfindManager.

#include "Common/PathfindManager.h"
#include "Common/Geometry.h"
#include "Common/AISteer.h"
#include "Behavior.h"
#include "Common/Equip.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/SystemManager.h"
#include "Common/Universe.h"
#include "Decomp/BitCast.h"
#include "Math/X87Trig.h"
#include "X86Math/X86Math.h"
#include "AISteerInternal.h"

#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnAiSteer;

// Constants local to this file.
namespace
{
    // In seconds.
    constexpr float AVOID_RECORD_PERIOD = 0.1f;
    constexpr float AVOIDANCE_TICK_PERIOD_IDLE = 0.5f;
    constexpr float AVOIDANCE_TICK_PERIOD_ACTIVE = 0.1f;
    constexpr int ALL_OBSTACLE_TYPES = -1;
    // GetSpeed returns this for an object that is not a ship.
    constexpr float NOT_A_SHIP_SPEED = -1.0f;
    // In m/s.
    constexpr float COAST_REFERENCE_SPEED = 300.0f;
    // In metres.
    constexpr float AVOID_POINT_REACH = 100.0f;
    // Below this cosine between the heading and the forward direction the scale is 0.
    constexpr float CLOSE_ENCOUNTER_FACING_COSINE = 0.93f;
    constexpr double MIN_POINT_LENGTH_SQUARED = 1.0;
    constexpr float DEFAULT_MAX_CIRCUMVENT_RADIUS = 20000.0f;
    constexpr float DEFAULT_CIRCUMVENT_MARGIN_SCALE = 0.15f;
    constexpr double MIN_TARGET_LENGTH_SQUARED = 1.0;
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

// Retail: 0x062db7a0
void PathfindManager::ObstacleReaction::ResetState()
{
    State = REACTION_IDLE;
    Heading.z = 0.0f;
    Heading.y = 0.0f;
    Heading.x = 0.0f;
    InReaction = false;
    CloseEncounter = false;
}

// Retail: 0x062db3b0
PathfindManager::PathfindManager(IBehaviorManager* newOwner)
{
    m_UserZoneActive = false;
    m_Reaction.ResetState();

    m_CachedObstacleID = 0;
    m_HasCachedObstacle = false;

    m_Owner = newOwner;
    m_ObstacleAvoidanceEnabled = 1;
    m_NudgeObstacleTypeMask = ALL_OBSTACLE_TYPES;
    m_AvoidanceAllowed = true;
    m_AvoidExcludeID = 0;

    m_Owner->OwnerObject()->GetType(m_OwnerType);

    m_Avoidance.AttachOwner(m_Owner);

    m_Avoidance.PhysSystemID = 0;
    CachedTargetPosition.z = 0.0f;
    CachedTargetPosition.y = 0.0f;
    CachedTargetPosition.x = 0.0f;

    // Nothing uses the first number, but it changes the ones that follow. The other two spread the
    // work of the ships over time.
    std::rand();
    m_AvoidanceTickPeriod = AVOIDANCE_TICK_PERIOD_IDLE;
    m_AvoidanceTickTimer = (float)std::rand() * RAND_UNIT_SCALE * m_AvoidanceTickPeriod;
    m_AvoidRecordPeriod = AVOID_RECORD_PERIOD;
    m_AvoidRecordTimer = (float)std::rand() * RAND_UNIT_SCALE * m_AvoidRecordPeriod;

    m_BlendAvoidNudge = false;
    m_BlendTimer = 0.0f;
    m_BlendEnabled = false;

    float const speed = m_Owner->OwnerObject()->GetSpeed(1.0f, IObject::THRUST_EQUIP_ENGINE);
    if (speed == NOT_A_SHIP_SPEED)
    {
        m_CoastDistanceFrom300 = 0.0f;
    }
    else
    {
        m_CoastDistanceFrom300 = m_Owner->OwnerObject()->GetDistanceTravelled(
            0.0f, COAST_REFERENCE_SPEED, COAST_TIME, IObject::THRUST_EQUIP_ENGINE);
    }

    m_BlendStart = {0.0f, 1.0f, 0.0f};
}

// Retail: 0x062db7c0
void PathfindManager::SetObjectDB(IObjDB* objectDB)
{
    if (objectDB == nullptr)
    {
        m_Avoidance.PhysSystemID = 0;
        return;
    }

    m_Avoidance.PhysSystemID = objectDB->GetZoneDB()->GetID();
}

// Retail: 0x062db820
void PathfindManager::ClearUserZone()
{
    m_UserZoneActive = false;
}

// Retail: 0x062db800
void PathfindManager::SubmitUserZone(UserZone const& newZone)
{
    m_UserZoneActive = true;
    m_Zone = newZone;
}

// Retail: 0x062c5ac0
bool PathfindManager::GetUserZone(UserZone& outZone)
{
    if (m_UserZoneActive)
    {
        outZone = m_Zone;
        return true;
    }
    return false;
}

// Retail: 0x062dd3d0
void PathfindManager::SetAvoidanceAllowed(bool allowed)
{
    m_AvoidanceAllowed = allowed;
    if (allowed)
        return;

    if ((m_Avoid.Kind & AVOID_RECORD_NUDGE) != 0)
    {
        Vector zero = {0.0f, 0.0f, 0.0f};
        m_Owner->GetSys()->Thrust.SetNudgeDirection(zero);
    }

    m_Avoid = AvoidRecord();
}

// Retail: 0x062dd760
void PathfindManager::Update(float dt)
{
    if ((m_OwnerType & OBJ_SHIP_MASK) == 0)
    {
        return;
    }

    int const behaviorIndex = m_Owner->GetCurrentBehaviorIndex();

    if (behaviorIndex == BEHAVIOR_IDLE || behaviorIndex == BEHAVIOR_LAUNCH || behaviorIndex == BEHAVIOR_FREE_FLIGHT || behaviorIndex == BEHAVIOR_NONE)
    {
        m_Avoidance.ResetContact();
        m_Reaction.ResetState();
        return;
    }

    int const previousRecord = m_Avoid.Kind;
    double const recordClock = (double)dt + m_AvoidRecordTimer;
    float const recordClockStored = (float)recordClock;
    m_AvoidRecordTimer = recordClockStored;
    if (recordClock > m_AvoidRecordPeriod)
    {
        m_AvoidRecordTimer = (float)std::fmod((double)recordClockStored,
                                                (double)m_AvoidRecordPeriod);
        RefreshAvoidance();
    }

    // At the end of a nudge the ThrustManager gets a zero vector.
    if ((m_Avoid.Kind & AVOID_RECORD_NUDGE) != 0)
    {
        if (m_BlendAvoidNudge)
        {
            m_Owner->GetSys()->Thrust.BlendNudgeDirection(m_Avoid.NudgeDirection, dt);
        }
    }
    else if ((previousRecord & AVOID_RECORD_NUDGE) != 0)
    {
        Vector zero = {0.0f, 0.0f, 0.0f};
        m_Owner->GetSys()->Thrust.SetNudgeDirection(zero);
    }

    if (m_ObstacleAvoidanceEnabled == 0 || !m_AvoidanceAllowed)
    {
        return;
    }

    UpdateHeadingBlend(dt);

    // Runs more often while there is an obstacle.
    double const avoidClock = (double)dt + m_AvoidanceTickTimer;
    float const avoidClockStored = (float)avoidClock;
    m_AvoidanceTickTimer = avoidClockStored;
    if (avoidClock > m_AvoidanceTickPeriod)
    {
        m_AvoidanceTickTimer = (float)std::fmod((double)avoidClockStored,
                                                (double)m_AvoidanceTickPeriod);
        m_Avoidance.Update(m_AvoidanceTickPeriod);
        if (m_Avoidance.Active != 0 || m_Avoidance.ContactFound != 0)
        {
            m_AvoidanceTickPeriod = AVOIDANCE_TICK_PERIOD_ACTIVE;
        }
        else
        {
            m_AvoidanceTickPeriod = AVOIDANCE_TICK_PERIOD_IDLE;
        }
    }
}

// A point to steer for comes before a nudge to the side.
// Retail: 0x062dd580
void PathfindManager::RefreshAvoidance()
{
    m_Avoid = AvoidRecord();
    AvoidSource source;
    if (SelectAvoidancePoint(&m_Avoid.TargetPoint, &m_Avoid.PointScale, &source))
    {
        m_Avoid.Kind = AVOID_RECORD_POINT;
        m_Avoid.Source = source;
        return;
    }

    if ((m_OwnerType & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_TRANSPORT)) == 0)
    {
        return;
    }
    IObjRW* obstacle = nullptr;
    Vector direction;
    if (!SelectObstacleDirection(&direction, &obstacle, (unsigned)m_AvoidExcludeID))
    {
        return;
    }

    m_Avoid.Obstacle.Set(obstacle != nullptr ? static_cast<CWatchable const*>(obstacle) : nullptr);
    m_Avoid.Source = AVOID_SOURCE_NUDGE;

    bool cruise = false;
    m_Owner->OwnerObject()->IsCruiseActive(cruise);
    unsigned obstacleType = 0;
    if (m_Avoid.Obstacle.Target() != nullptr
        && WatchedObject(m_Avoid.Obstacle) != nullptr)
    {
        WatchedObject(m_Avoid.Obstacle)->GetType(obstacleType);
    }

    SystemManager* const sys = m_Owner->GetSys();
    bool const blend = (!cruise || (obstacleType & OBJ_SHIP_MASK) != 0);
    m_BlendAvoidNudge = blend;
    if (!blend)
    {
        sys->Thrust.SetNudgeDirection(direction);
    }
    m_Avoid.NudgeDirection = direction;
    m_Avoid.Kind = AVOID_RECORD_NUDGE;
}

// First the way back into the user zone, then the current reaction, then the last contact.
// Retail: 0x062dda10
bool PathfindManager::SelectAvoidancePoint(Vector* outPoint, float* outScale, AvoidSource* outSource)
{
    if (m_ObstacleAvoidanceEnabled == 0 || !m_AvoidanceAllowed)
    {
        return false;
    }

    IObjRW* const ship = m_Owner->OwnerObject();
    Vector exitDirection;
    if (GetUserZoneApproachDirection(&exitDirection))
    {
        *outSource = AVOID_SOURCE_USER_ZONE;
        Transform const& xform = ship->GetTransform();
        Vector const reach{ exitDirection.x * AVOID_POINT_REACH, exitDirection.y * AVOID_POINT_REACH,
                            exitDirection.z * AVOID_POINT_REACH };
        *outPoint = Vector{ reach.x + xform.translation.x, reach.y + xform.translation.y,
                            reach.z + xform.translation.z };
        return true;
    }

    if (m_Reaction.State != REACTION_IDLE)
    {
        IObjRW* const self = m_Owner->OwnerObject();
        Transform const& xform = self->GetTransform();
        double const reachX = (double)m_Reaction.Heading.x * AVOID_POINT_REACH;
        double const reachY = (double)m_Reaction.Heading.y * AVOID_POINT_REACH;
        float const reachZ = (float)((double)m_Reaction.Heading.z * AVOID_POINT_REACH);
        outPoint->x = (float)(reachX + xform.translation.x);
        outPoint->y = (float)(reachY + xform.translation.y);
        outPoint->z = reachZ + xform.translation.z;

        *outScale = (float)EstimateTurnCircleApproachCost(self, *outPoint, 0.0f, 0.0f);

        if (m_Reaction.CloseEncounter)
        {
            float const forwardX = -xform.rotation.e[0][2];
            double const dot = (static_cast<double>(-xform.rotation.e[2][2]) * m_Reaction.Heading.z
                                + static_cast<double>(-xform.rotation.e[1][2]) * m_Reaction.Heading.y)
                               + (double)forwardX * m_Reaction.Heading.x;
            if (dot < CLOSE_ENCOUNTER_FACING_COSINE)
            {
                *outScale = 0.0f;
            }
        }

        // A point near the origin of the system counts as none.
        *outSource = AVOID_SOURCE_REACTION;
        double const lengthSq = (double)outPoint->x * outPoint->x
                                + (double)outPoint->y * outPoint->y
                                + (double)outPoint->z * outPoint->z;
        if (!(lengthSq > MIN_POINT_LENGTH_SQUARED))
        {
            return false;
        }
        return true;
    }

    Vector point;
    unsigned objectID;
    if (m_Avoidance.GetAvoidPoint(&point, &objectID) && objectID != (unsigned)m_AvoidExcludeID)
    {
        *outPoint = point;
        *outScale = m_Avoidance.GetContactTimeScale();
        *outSource = AVOID_SOURCE_AVOIDANCE;
        return true;
    }
    *outSource = AVOID_SOURCE_NONE;
    return false;
}

// First an obstacle from the scanner, then the last hit of a ray.
// Retail: 0x062de050
bool PathfindManager::SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, unsigned excludeID)
{
    if (m_ObstacleAvoidanceEnabled == 0 || !m_AvoidanceAllowed)
    {
        return false;
    }

    SystemManager* const sys = m_Owner->GetSys();
    outDirection->z = 0.0f;
    outDirection->y = 0.0f;
    outDirection->x = 0.0f;
    IObjInspect* const obstacle =
        sys->Timers.FindClosestObstacleToAvoid(excludeID, (unsigned)m_NudgeObstacleTypeMask);
    if (obstacle != nullptr)
    {
        Vector direction;
        *outDirection = *ComputeShapeBiasedAvoidDirection(&direction, &sys->SelfTarget, obstacle);
        *outObstacle = static_cast<IObjRW*>(obstacle);
        return true;
    }

    unsigned objectID = 0;
    if (!m_Avoidance.GetAvoidDirection(outDirection, &objectID))
        return false;

    *outObstacle = m_Owner->GetObjectDB()->FindByID(&objectID);
    return true;
}

// Whether src is outside of the box. dst is always on the surface, for a point inside on the
// nearest side.
// Retail: 0x062dba00
bool ZoneFrame::ClampPointToBoxSurface(Vector const* src, Vector* dst) const
{
    float const* const extent = dim;
    constexpr float Vector::* COMPONENTS[] = {&Vector::x, &Vector::y, &Vector::z};

    float overshoot[3];
    bool wasOutside = false;

    for (int axis = 0; axis < 3; ++axis)
    {
        float const value = src->*COMPONENTS[axis];
        overshoot[axis] = std::fabs(value) - extent[axis];
        if (overshoot[axis] >= 0.0f)
        {
            dst->*COMPONENTS[axis] = (float)_copysign(extent[axis], value);
            wasOutside = true;
        }
        else
        {
            dst->*COMPONENTS[axis] = value;
        }
    }

    if (wasOutside)
        return wasOutside;

    int nearestAxis = 2;
    if (overshoot[0] >= overshoot[1])
    {
        if (overshoot[0] >= overshoot[2])
            nearestAxis = 0;
    }
    else if (overshoot[1] >= overshoot[2])
    {
        nearestAxis = 1;
    }
    float Vector::* const nearest = COMPONENTS[nearestAxis];
    dst->*nearest = (float)_copysign(extent[nearestAxis], src->*nearest);

    return wasOutside;
}

// A box tests probePoint, a sphere the position of the ship. Without a zone every point is inside.
// If the target object is missing, the result is false even with Invert.
// Retail: 0x062db830
bool PathfindManager::UserZoneContainsPoint(Vector const* probePoint)
{
    if (!m_UserZoneActive)
        return true;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, m_Owner->OwnerObject());

    bool inside = false;

    Vector sphereTarget;
    bool haveSphereTarget = false;

    if (m_Zone.Mode == pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE)
    {
        sphereTarget = m_Zone.TargetPoint;
        haveSphereTarget = true;
    }
    else if (m_Zone.Mode == pub::AI::CSetZoneBehaviorParams::ZONE_BOX)
    {
        ZoneFrame const* const box = &m_Zone.Box;
        Vector const* const boxCenter = &m_Zone.Box.xform.translation;

        Vector delta;
        delta.x = probePoint->x - boxCenter->x;
        delta.y = probePoint->y - boxCenter->y;
        delta.z = probePoint->z - boxCenter->z;

        Vector local = InverseRotateVector(m_Zone.Box.xform.rotation, delta);

        Vector clamped;
        bool const wasOutside = box->ClampPointToBoxSurface(&local, &clamped);

        float const dx = local.x - clamped.x;
        float const dy = local.y - clamped.y;
        float const dz = local.z - clamped.z;
        double signedSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
        if (!wasOutside)
            signedSq = -signedSq;

        inside = (signedSq < 0.0f);
    }
    else if (m_Zone.Mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        IObjDB* const objectDB = m_Owner->GetObjectDB();
        if (objectDB == nullptr)
            return false;

        IObjRW* const found = objectDB->FindByID(&m_Zone.TargetKey);
        if (found == nullptr)
            return false;

        sphereTarget = found->GetPosition();
        haveSphereTarget = true;
    }

    if (haveSphereTarget)
    {
        double const dx = (double)ownerPos.x - sphereTarget.x;
        double const dy = (double)ownerPos.y - sphereTarget.y;
        double const dz = (double)ownerPos.z - sphereTarget.z;
        double const radius = m_Zone.Radius;
        inside = (radius * radius > (dz * dz + dy * dy) + dx * dx);
    }

    if (m_Zone.Invert != 0)
        return !inside;
    return inside;
}

// outDir leads into the zone, or out of an inverted sphere. An inverted box never gives
// a direction.
// Retail: 0x062ddcd0
bool PathfindManager::GetUserZoneApproachDirection(Vector* outDir)
{
    if (!m_UserZoneActive)
        return false;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, m_Owner->OwnerObject());

    int const mode = m_Zone.Mode;

    double boundaryDistance = 0.0f;
    Vector dir = {0.0f, 0.0f, 0.0f};

    if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        IObjDB* const objectDB = m_Owner->GetObjectDB();
        if (objectDB == nullptr)
            return false;

        IObjRW* const found = objectDB->FindByID(&m_Zone.TargetKey);
        if (found == nullptr)
            return false;

        m_Zone.TargetPoint = found->GetPosition();
    }

    if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_SPHERE || mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        Vector const* const target = &m_Zone.TargetPoint;

        float const bx = ownerPos.x - target->x;
        float const by = ownerPos.y - target->y;
        float const bz = ownerPos.z - target->z;
        float const radius = m_Zone.Radius;
        boundaryDistance = std::sqrt(((double)by * by + (double)bz * bz) + (double)bx * bx) - radius;

        // There is no direction at the exact centre.
        dir.x = target->x - ownerPos.x;
        dir.y = target->y - ownerPos.y;
        dir.z = target->z - ownerPos.z;
        double const lengthSq = ((double)dir.z * dir.z + (double)dir.y * dir.y) + (double)dir.x * dir.x;
        if (lengthSq == 0.0)
            return false;
        double const invLen = 1.0 / std::sqrt(lengthSq);
        dir.x = (float)(dir.x * invLen);
        dir.y = (float)(dir.y * invLen);
        dir.z = (float)(dir.z * invLen);
    }
    else if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_BOX)
    {
        ZoneFrame const* const box = &m_Zone.Box;
        Vector const* const boxCenter = &m_Zone.Box.xform.translation;

        Vector delta;
        delta.x = ownerPos.x - boxCenter->x;
        delta.y = ownerPos.y - boxCenter->y;
        delta.z = ownerPos.z - boxCenter->z;

        Vector local = InverseRotateVector(m_Zone.Box.xform.rotation, delta);

        Vector clamped;
        bool const wasOutside = box->ClampPointToBoxSurface(&local, &clamped);

        float const dx = local.x - clamped.x;
        float const dy = local.y - clamped.y;
        float const dz = local.z - clamped.z;
        double signedSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
        if (!wasOutside)
            signedSq = -signedSq;

        boundaryDistance = (signedSq > 0.0f) ? (float)std::sqrt(signedSq) : 0.0f;

        dir.x = boxCenter->x - ownerPos.x;
        dir.y = boxCenter->y - ownerPos.y;
        dir.z = boxCenter->z - ownerPos.z;
        double const invLen = 1.0 / std::sqrt(((double)dir.x * dir.x + (double)dir.y * dir.y) + (double)dir.z * dir.z);
        dir.x = (float)(dir.x * invLen);
        dir.y = (float)(dir.y * invLen);
        dir.z = (float)(dir.z * invLen);
    }

    if (m_Zone.Invert == 0)
    {
        if (!(boundaryDistance > 0.0f))
            return false;
        *outDir = dir;
        return true;
    }

    if (!(boundaryDistance < 0.0f))
        return false;
    outDir->x = -dir.x;
    outDir->y = -dir.y;
    outDir->z = -dir.z;
    return true;
}

// Helpers local to this file.
namespace
{
    unsigned const CELESTIAL_BODY_MASK = OBJ_MOON | OBJ_PLANET | OBJ_SUN;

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

    Transform const* ResolveShipTransform(IBehaviorManager* owner)
    {
        IObjRW* const providerBase = owner->OwnerObject();
        return &providerBase->GetTransform();
    }

    // Turns from towards to by angle, in radians, even past to. Returns to if both are almost
    // parallel.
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

    // Finds a point on the capsule around the obstacle, between the ship and point.
    // Retail: 0x062dbfb0
    PathfindManager::ObstaclePhase NudgeObstaclePathPoint(Capsule const& obstacle, Vector const& point,
                                                          Transform const& ship, Vector* outPoint, bool checkHeading)
    {
        Vector const midpoint = Add(obstacle.Start, Scale(obstacle.Axis, 0.5f));
        Vector const& shipPosition = ship.translation;

        Vector toShip = Sub(shipPosition, midpoint);
        {
            double const inv = 1.0 / LengthX87(toShip);
            toShip.x = (float)(toShip.x * inv);
            toShip.y = (float)(toShip.y * inv);
            toShip.z = (float)(toShip.z * inv);
        }

        Vector hitPoint0;
        if (!RaySegmentCapsuleFirstHit(midpoint, toShip, obstacle.Radius, obstacle.Start, obstacle.Axis, &hitPoint0))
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
        if (!RaySegmentCapsuleFirstHit(midpoint, rotatedDir, obstacle.Radius, obstacle.Start, obstacle.Axis, outPoint))
            return PathfindManager::OBSTACLE_PHASE_PATH_CLEAR;
        return PathfindManager::OBSTACLE_PHASE_COMMITTED;
    }

    // A ball, or a capsule along the longest side of the box of the object.
    // Retail: 0x062dbbe0
    Capsule CapsuleAround(IObjRW* object)
    {
        Capsule capsule;
        Transform const& objectXform = object->GetTransform();
        Vector minimum;
        Vector maximum;
        if (object->GetArchetypeExtents(minimum, maximum) != 0)
        {
            // Without a box this is a sphere, at least as large as the atmosphere.
            float radius = 0.0f;
            Vector centre;
            object->GetPhysicalRadius(radius, centre);
            capsule.Axis = {0.0f, 1.0f, 0.0f};
            capsule.Start = centre;
            capsule.Radius = radius;
            float range = 0.0f;
            object->GetAtmosphereRange(range);
            if (range > radius)
                capsule.Radius = range;
            return capsule;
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
            capsule.Start.x = minimum.x;
            capsule.Start.y = localCentre.y;
            capsule.Start.z = localCentre.z;
            capsule.Axis.x = maximum.x - capsule.Start.x;
            capsule.Axis.y = localCentre.y - capsule.Start.y;
            capsule.Axis.z = localCentre.z - capsule.Start.z;
            across = (extentY > extentZ) ? extentY : extentZ;
        }
        else if (extentY > extentX && extentY > extentZ)
        {
            capsule.Start.x = localCentre.x;
            capsule.Start.y = minimum.y;
            capsule.Start.z = localCentre.z;
            capsule.Axis.x = localCentre.x - capsule.Start.x;
            capsule.Axis.y = maximum.y - capsule.Start.y;
            capsule.Axis.z = localCentre.z - capsule.Start.z;
            across = (extentX > extentZ) ? extentX : (double)extentZ;
        }
        else
        {
            capsule.Start.x = localCentre.x;
            capsule.Start.y = localCentre.y;
            capsule.Start.z = minimum.z;
            capsule.Axis.x = localCentre.x - capsule.Start.x;
            capsule.Axis.y = localCentre.y - capsule.Start.y;
            capsule.Axis.z = maximum.z - capsule.Start.z;
            across = (extentX > extentY) ? extentX : (double)extentY;
        }

        capsule.Radius = (float)(across * 0.5);

        capsule.Start = TransformPoint(objectXform, capsule.Start);
        capsule.Axis = RotateVector(objectXform.rotation, capsule.Axis);
        return capsule;
    }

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

    Vector CapsuleMidpoint(Capsule const& capsule)
    {
        return Add(Scale(capsule.Axis, 0.5f), capsule.Start);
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

// Among the obstacles whose capsule contains the ship, the one nearest to the target.
IObjRW* PathfindManager::FindDeflectionObstacle(Vector const& ship, Vector const& target, bool lookahead,
                                                Capsule& bestCapsule)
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

            Capsule capsule = CapsuleAround(candidate);
            float& radius = capsule.Radius;
            if (radius < MIN_CIRCUMVENT_RADIUS || radius > s_MaxCircumventRadius)
                continue;

            bool const celestial = (type & CELESTIAL_BODY_MASK) != 0;
            double const scaled = (double)radius * s_CircumventMarginScale;
            float const minimum = (celestial && lookahead) ? MIN_CELESTIAL_MARGIN : MIN_OBSTACLE_MARGIN;
            float const margin = (double)minimum > scaled ? minimum : (float)scaled;
            radius = (float)(((double)margin + radius) + (double)m_CoastDistanceFrom300 * 0.5);
            if (PointInCapsule(ship, radius, capsule.Start, capsule.Axis))
            {
                double const distance = DistanceToTarget(CapsuleMidpoint(capsule), target);
                if (distance < (double)bestDistance)
                {
                    bestDistance = (float)distance;
                    bestCapsule = capsule;
                    bestCandidate = candidate;
                }
            }
        }
    }
    return bestCandidate;
}

// The ship flies straight to a distant target. For a near one it first turns away from the body.
bool PathfindManager::TryCelestialEscape(IObjRW* obstacle, Capsule const& capsule,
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
    Vector const towardBody = ObstacleRayDirection(ship, CapsuleMidpoint(capsule));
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

    Capsule capsule;
    IObjRW* const obstacle = FindDeflectionObstacle(shipXform->translation, workingTarget, useLookahead, capsule);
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
    if (celestial && TryCelestialEscape(obstacle, capsule, shipXform->translation, useLookahead, workingTarget))
        return OBSTACLE_PHASE_COMMITTED;

    bool const inside = PointInCapsule(workingTarget, capsule.Radius, capsule.Start, capsule.Axis);
    if (!inside && !ObstaclePathBlocked(obstacle, celestial, shipXform->translation, workingTarget))
        return OBSTACLE_PHASE_NO_OBSTACLE;

    Vector point;
    bool const checkHeading = inside && m_Reaction.CloseEncounter;
    ObstaclePhase const nudge = NudgeObstaclePathPoint(capsule, workingTarget, *shipXform, &point, checkHeading);
    if (nudge != OBSTACLE_PHASE_COMMITTED)
        return nudge;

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
