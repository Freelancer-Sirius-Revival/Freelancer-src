// Where an AI ship steers to stay in its user zone and to avoid obstacles.
//
// Declared in PathfindManager.h. See also ObstacleAvoidance.cpp.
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
#include "Common/SystemManager.h"
#include "Common/Universe.h"
#include "X86Math/X86Math.h"
#include "AISteerInternal.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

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
    for (int index = 0; index < 8; ++index)
    {
        m_RecentObstacleIDs[index] = 0;
    }
    m_NextDeflectionSlot = 0;
    m_Reaction.ResetState();

    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidNudgeDirection.z = 0.0f;
    m_AvoidNudgeDirection.y = 0.0f;
    m_AvoidNudgeDirection.x = 0.0f;
    m_AvoidTargetPoint.z = 0.0f;
    m_AvoidTargetPoint.y = 0.0f;
    m_AvoidTargetPoint.x = 0.0f;
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = AVOID_SOURCE_NONE;

    m_CachedObstacleID = 0;
    m_HasCachedObstacle = false;

    m_Owner = newOwner;
    m_ObstacleAvoidanceEnabled = 1;
    m_NudgeObstacleTypeMask = ALL_OBSTACLE_TYPES;
    m_ObstacleNudgeAllowed = 1;
    m_AvoidPointAllowed = 1;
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

// Switching off one of the two also ends the current avoidance.
// Retail: 0x062dd3d0
void PathfindManager::SetAvoidanceAllowed(int value, unsigned int mask)
{
    unsigned char const allowed = (unsigned char)value;
    if ((mask & AVOIDANCE_POINT) != 0)
        m_AvoidPointAllowed = allowed;
    unsigned int const nudgeMask = mask & AVOIDANCE_OBSTACLE_NUDGE;
    if (nudgeMask != 0)
        m_ObstacleNudgeAllowed = allowed;
    if (allowed != 0)
        return;

    if (nudgeMask != 0 && (m_AvoidRecordKind & AVOID_RECORD_NUDGE) != 0)
    {
        Vector zero = {0.0f, 0.0f, 0.0f};
        m_Owner->GetSys()->Thrust.SetNudgeDirection(zero);
    }

    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidNudgeDirection = {0.0f, 0.0f, 0.0f};
    m_AvoidTargetPoint = {0.0f, 0.0f, 0.0f};
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = AVOID_SOURCE_NONE;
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

    int const previousRecord = m_AvoidRecordKind;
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
    if ((m_AvoidRecordKind & AVOID_RECORD_NUDGE) != 0)
    {
        if (m_BlendAvoidNudge)
        {
            m_Owner->GetSys()->Thrust.BlendNudgeDirection(m_AvoidNudgeDirection, dt);
        }
    }
    else if ((previousRecord & AVOID_RECORD_NUDGE) != 0)
    {
        Vector zero = {0.0f, 0.0f, 0.0f};
        m_Owner->GetSys()->Thrust.SetNudgeDirection(zero);
    }

    if (m_ObstacleAvoidanceEnabled == 0 || m_AvoidPointAllowed == 0)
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
        if (m_Avoidance.Active != 0 || m_Avoidance.HasContact != 0)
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
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidTargetPoint.z = 0.0f;
    m_AvoidTargetPoint.y = 0.0f;
    m_AvoidTargetPoint.x = 0.0f;
    m_AvoidNudgeDirection.z = 0.0f;
    m_AvoidNudgeDirection.y = 0.0f;
    m_AvoidNudgeDirection.x = 0.0f;
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = AVOID_SOURCE_NONE;
    AvoidSource kind;
    if (SelectAvoidancePoint(&m_AvoidTargetPoint, &m_AvoidPointScale, &kind) == AVOID_POINT_FOUND)
    {
        m_AvoidRecordKind = AVOID_RECORD_POINT;
        m_AvoidRecordSource = kind;
        return;
    }

    if ((m_OwnerType & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_TRANSPORT)) == 0)
    {
        return;
    }
    IObjRW* obstacle = nullptr;
    Vector direction;
    if (SelectObstacleDirection(&direction, &obstacle, (unsigned)m_AvoidExcludeID) != 0)
    {
        return;
    }

    m_AvoidObstacleWatcher.Set(obstacle != nullptr ? static_cast<CWatchable const*>(obstacle) : nullptr);
    m_AvoidRecordSource = AVOID_SOURCE_NUDGE;

    bool cruise = false;
    m_Owner->OwnerObject()->IsCruiseActive(cruise);
    unsigned obstacleType = 0;
    if (m_AvoidObstacleWatcher.Target() != nullptr
        && WatchedObject(m_AvoidObstacleWatcher) != nullptr)
    {
        WatchedObject(m_AvoidObstacleWatcher)->GetType(obstacleType);
    }

    SystemManager* const sys = m_Owner->GetSys();
    bool const blend = (!cruise || (obstacleType & OBJ_SHIP_MASK) != 0);
    m_BlendAvoidNudge = blend;
    if (!blend)
    {
        sys->Thrust.SetNudgeDirection(direction);
    }
    m_AvoidNudgeDirection = direction;
    m_AvoidRecordKind = AVOID_RECORD_NUDGE;
}

// First the way back into the user zone, then the current reaction, then the last contact.
// Retail: 0x062dda10
PathfindManager::AvoidPointResult PathfindManager::SelectAvoidancePoint(Vector* outPoint,
                                                                       float* outScale,
                                                                       AvoidSource* outKind)
{
    if (m_ObstacleAvoidanceEnabled == 0 || m_AvoidPointAllowed == 0)
    {
        return AVOID_POINT_NONE;
    }

    IObjRW* const ship = m_Owner->OwnerObject();
    Vector exitDirection;
    if (GetUserZoneApproachDirection(&exitDirection) == 0)
    {
        *outKind = AVOID_SOURCE_USER_ZONE;
        Transform const& xform = ship->GetTransform();
        Vector const reach{ exitDirection.x * AVOID_POINT_REACH, exitDirection.y * AVOID_POINT_REACH,
                            exitDirection.z * AVOID_POINT_REACH };
        *outPoint = Vector{ reach.x + xform.translation.x, reach.y + xform.translation.y,
                            reach.z + xform.translation.z };
        return AVOID_POINT_FOUND;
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
        *outKind = AVOID_SOURCE_REACTION;
        double const lengthSq = (double)outPoint->x * outPoint->x
                                + (double)outPoint->y * outPoint->y
                                + (double)outPoint->z * outPoint->z;
        if (!(lengthSq > MIN_POINT_LENGTH_SQUARED))
        {
            return AVOID_POINT_NONE;
        }
        return AVOID_POINT_FOUND;
    }

    Vector point;
    unsigned objectID;
    if (m_Avoidance.GetAvoidPoint(&point, &objectID) && objectID != (unsigned)m_AvoidExcludeID)
    {
        *outPoint = point;
        *outScale = m_Avoidance.GetContactTimeScale();
        *outKind = AVOID_SOURCE_AVOIDANCE;
        return AVOID_POINT_FOUND;
    }
    *outKind = AVOID_SOURCE_NONE;
    return AVOID_POINT_NONE;
}

// First an obstacle from the scanner, then the last hit of a ray. Returns 0 if there is one,
// otherwise 2.
// Retail: 0x062de050
int PathfindManager::SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, unsigned excludeID)
{
    if (m_ObstacleAvoidanceEnabled == 0 || m_ObstacleNudgeAllowed == 0)
    {
        return 2;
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
        return 0;
    }

    unsigned objectID = 0;
    if (!m_Avoidance.GetAvoidDirection(outDirection, &objectID))
        return 2;

    *outObstacle = m_Owner->GetObjectDB()->FindByID(&objectID);
    return 0;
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

// outDir leads into the zone, or out of an inverted sphere. Returns 2 if the ship is where it has
// to be. An inverted box never gives a direction.
// Retail: 0x062ddcd0
int PathfindManager::GetUserZoneApproachDirection(Vector* outDir)
{
    if (!m_UserZoneActive)
        return 2;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, m_Owner->OwnerObject());

    int const mode = m_Zone.Mode;

    double boundaryDistance = 0.0f;
    Vector dir = {0.0f, 0.0f, 0.0f};

    if (mode == pub::AI::CSetZoneBehaviorParams::ZONE_OBJECT)
    {
        IObjDB* const objectDB = m_Owner->GetObjectDB();
        if (objectDB == nullptr)
            return 2;

        IObjRW* const found = objectDB->FindByID(&m_Zone.TargetKey);
        if (found == nullptr)
            return 2;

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
            return 2;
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
            return 2;
        *outDir = dir;
        return 0;
    }

    if (!(boundaryDistance < 0.0f))
        return 2;
    outDir->x = -dir.x;
    outDir->y = -dir.y;
    outDir->z = -dir.z;
    return 0;
}
