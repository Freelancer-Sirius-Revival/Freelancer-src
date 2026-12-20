// PathfindManager, the per-ship AI path and obstacle state that IBehaviorManager owns, with the
// user-zone submit and query calls.
//
// Also the user-zone probe pair and the two oriented-box helpers that the probe and the zone
// shapes (Zone.cpp) share. The class is declared in PathfindManager.h and the
// obstacle half is in ObstacleAvoidance.cpp.
//
// Retail: Common.dll, class PathfindManager.

#include "Common/PathfindManager.h"
#include "Common/Geometry.h"
#include "Core/GeometryInternal.h"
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
    // rand() times this is a fraction in [0, 1) (1/32768).
    constexpr float RAND_UNIT_SCALE = 1.0f / 32768.0f;
    // The periods of Update's three clocks: the zone probe, the record rebuild and the
    // ObstacleAvoidance tick (fast while it is active or has a contact).
    constexpr float ZONE_PROBE_PERIOD = 1.0f;
    constexpr float AVOID_RECORD_PERIOD = 0.1f;
    constexpr float AVOIDANCE_TICK_PERIOD_IDLE = 0.5f;
    constexpr float AVOIDANCE_TICK_PERIOD_ACTIVE = 0.1f;
    // m_NudgeObstacleTypeMask's default: every object type.
    constexpr int ALL_OBSTACLE_TYPES = -1;
    // IObjInspect::GetSpeed's answer for an object that is not a ship.
    constexpr float NOT_A_SHIP_SPEED = -1.0f;
    // GetDistanceTravelled coasts for this long (its upper limit), from the engine speed and
    // from the reference speed.
    constexpr float COAST_TIME = 1000.0f;
    constexpr float COAST_REFERENCE_SPEED = 300.0f;
    // The radius of Update's zone-property probe around the owner.
    constexpr float ZONE_PROBE_RADIUS = 20.0f;
    // SelectAvoidancePoint's points lie this far along the exit direction or reaction heading.
    constexpr float AVOID_POINT_REACH = 100.0f;
    // In a close encounter, a reaction heading below this cosine with the owner's forward axis
    // zeroes the scale.
    constexpr float CLOSE_ENCOUNTER_FACING_COSINE = 0.93f;
    // A reaction point whose squared distance from the world origin is at most this is no point.
    constexpr double MIN_POINT_LENGTH_SQUARED = 1.0;
} // namespace


// ============================================================================
// PathfindManager (PathfindManager.h)
// ============================================================================

// Retail: 0x062db7a0
void PathfindManager::ObstacleReaction::ResetState()
{
    State = REACTION_IDLE;
    LastObstacleTag = 0;
    Heading.z = 0.0f;
    Heading.y = 0.0f;
    Heading.x = 0.0f;
    InReaction = false;
    CloseEncounter = false;
}

// Retail: 0x062db3b0
PathfindManager::PathfindManager(IBehaviorManager* newOwner)
    // Members are built in declaration order: m_Zone, m_DeflectionSlots, m_Watcher1C8,
    // m_AvoidObstacleWatcher (with a null object), m_Avoidance.
{
    m_UserZoneActive = false;
    for (int index = 0; index < 8; ++index)
    {
        m_RecentObstacleIDs[index] = 0;
    }
    m_NextDeflectionSlot = 0;
    m_Reaction.ResetState();

    m_Watcher1C8.Set(nullptr);
    m_ZoneProbeTimer = 0.0f;
    m_ZoneProbePeriod = ZONE_PROBE_PERIOD;
    m_AvoidanceTickTimer = 0.0f;
    m_AvoidanceTickPeriod = 1.0f;
    m_AvoidRecordTimer = 0.0f;
    m_AvoidRecordPeriod = 1.0f;

    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidNudgeDirection.z = 0.0f;
    m_AvoidNudgeDirection.y = 0.0f;
    m_AvoidNudgeDirection.x = 0.0f;
    m_AvoidTargetPoint.z = 0.0f;
    m_AvoidTargetPoint.y = 0.0f;
    m_AvoidTargetPoint.x = 0.0f;
    m_AvoidPointContact = false;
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
    m_Watcher1C8.Set(nullptr);
    m_ZoneStatusFlags = 0;
    m_MaxEngineSpeed = 80.0f;
    m_MaxSpeedCoastDistance = 0.0f;
    m_CoastDistanceFrom300 = 0.0f;

    m_Owner->OwnerObject()->GetType(m_OwnerType);

    m_Avoidance.AttachOwner(m_Owner);

    m_Avoidance.PhysSystemID = 0;
    CachedTargetPosition.z = 0.0f;
    CachedTargetPosition.y = 0.0f;
    CachedTargetPosition.x = 0.0f;
    m_ZoneProbePeriod = ZONE_PROBE_PERIOD;

    // Three phase offsets, rand() * (1/32768) * period, rand() called in this order.
    m_ZoneProbeTimer = (float)std::rand() * RAND_UNIT_SCALE * m_ZoneProbePeriod;
    m_AvoidanceTickPeriod = AVOIDANCE_TICK_PERIOD_IDLE;
    m_AvoidanceTickTimer = (float)std::rand() * RAND_UNIT_SCALE * m_AvoidanceTickPeriod;
    m_AvoidRecordPeriod = AVOID_RECORD_PERIOD;
    m_AvoidRecordTimer = (float)std::rand() * RAND_UNIT_SCALE * m_AvoidRecordPeriod;

    m_BlendAvoidNudge = false;
    m_ZoneProperties = 0;
    m_NudgeObstacleFound = false;
    m_NudgeObstacleID = 0;
    m_LastAvoidPointKind = AVOID_SOURCE_NONE;
    m_BlendTimer = 0.0f;
    m_BlendEnabled = false;

    // Only an exact NOT_A_SHIP_SPEED zeroes both distances; unordered goes on.
    float const speed = m_Owner->OwnerObject()->GetSpeed(1.0f, IObject::THRUST_EQUIP_ENGINE);
    m_MaxEngineSpeed = speed;
    if (speed == NOT_A_SHIP_SPEED)
    {
        m_MaxSpeedCoastDistance = 0.0f;
        m_CoastDistanceFrom300 = 0.0f;
    }
    else
    {
        m_MaxSpeedCoastDistance = m_Owner->OwnerObject()->GetDistanceTravelled(
            0.0f, speed, COAST_TIME, IObject::THRUST_EQUIP_ENGINE);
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

    // The GetZoneDB()->GetID() pair runs twice; only the second result is stored.
    // The zone database is the system's Universe::ISystem (the same chain
    // SystemManagerGunGroupManager::IsLineOfFireBlocked walks).
    Universe::ISystem const* zoneDB = objectDB->GetZoneDB();
    (void)zoneDB->GetID();
    zoneDB = objectDB->GetZoneDB();
    m_Avoidance.PhysSystemID = zoneDB->GetID();
}

// Retail: 0x062db820
void PathfindManager::ClearUserZone()
{
    m_UserZoneActive = false;
}

// Retail: 0x062db800
void PathfindManager::SubmitUserZone(UserZone const& newZone)
{
    // The zone is copied whole.
    m_UserZoneActive = true;
    m_Zone = newZone;
}

// Retail: 0x062c5ac0
bool PathfindManager::GetUserZone(UserZone& outZone)
{
    // outZone is untouched when no zone is set.
    if (m_UserZoneActive)
    {
        outZone = m_Zone;
        return true;
    }
    return false;
}

// Disabling either form of avoidance clears the current record, even when only one bit is set.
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

    // The avoidance record is reset field by field.
    m_AvoidRecordKind = AVOID_RECORD_NONE;
    m_AvoidObstacleWatcher.Set(nullptr);
    m_AvoidNudgeDirection = {0.0f, 0.0f, 0.0f};
    m_AvoidTargetPoint = {0.0f, 0.0f, 0.0f};
    m_AvoidPointContact = false;
    m_AvoidPointScale = 1.0f;
    m_AvoidRecordSource = AVOID_SOURCE_NONE;
}

// The zone probe, steering record and contact scan each run on a separate timer.
// Retail: 0x062dd760
void PathfindManager::Update(float dt)
{
    // Clock sums stay in double for the compare; the stored timers are floats.
    if ((m_OwnerType & OBJ_SHIP_MASK) == 0)
    {
        return;
    }

    // The behaviour index is read before the probe.
    int const behaviorIndex = m_Owner->GetCurrentBehaviorIndex();
    double const zoneClock = (double)dt + m_ZoneProbeTimer;
    float const zoneClockStored = (float)zoneClock;
    m_ZoneProbeTimer = zoneClockStored;
    if (zoneClock > m_ZoneProbePeriod)
    {
        // fmod of the stored (rounded) clock.
        m_ZoneProbeTimer = (float)std::fmod((double)zoneClockStored,
                                                (double)m_ZoneProbePeriod);

        // Zone properties of a ZONE_PROBE_RADIUS sphere around the owner.
        Vector const& position = m_Owner->OwnerObject()->GetPosition();
        Universe::ISystem const* const system = m_Owner->GetObjectDB()->GetZoneDB();
        Geometry::Sphere probe;
        probe.center = position;
        probe.radius = ZONE_PROBE_RADIUS;
        unsigned const zoneProps = system->GetSphereProperties(&probe);

        m_ZoneProperties = (int)zoneProps;
        m_ZoneStatusFlags = 0;
        if ((zoneProps & 0x7000) != 0)
        {
            m_ZoneStatusFlags = 1;
        }
        if (m_Avoidance.HasContact == 1)
        {
            m_ZoneStatusFlags |= 8;
        }
    }

    // Idle, Launch, FreeFlight and no behavior drop the obstacle state.
    if (behaviorIndex == BEHAVIOR_IDLE || behaviorIndex == BEHAVIOR_LAUNCH || behaviorIndex == BEHAVIOR_FREE_FLIGHT || behaviorIndex == BEHAVIOR_NONE)
    {
        m_Avoidance.ResetContact();
        m_Reaction.ResetState();
        return;
    }

    // m_AvoidRecordKind as it was before the refresh.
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

    // A live nudge record is blended into the ThrustManager when m_BlendAvoidNudge allows; one
    // that has just ended hands it a zero vector.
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

    // The avoidance runs on its own clock and is handed its period as its Dt; the period
    // becomes AVOIDANCE_TICK_PERIOD_ACTIVE while it is active or has a contact,
    // AVOIDANCE_TICK_PERIOD_IDLE otherwise.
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

    // IsPlayer is called and its result dropped.
    (void)m_Owner->OwnerObject()->IsPlayer();
}

// A point to steer towards takes priority over a lateral nudge.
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
        // A point record.
        m_AvoidPointContact = m_Avoidance.HasContact;
        m_AvoidObstacleWatcher.Set(nullptr);
        m_AvoidRecordKind = AVOID_RECORD_POINT;
        m_AvoidRecordSource = kind;
        // GetCenterOfMass is read and discarded.
        (void)m_Owner->OwnerObject()->GetCenterOfMass();
        return;
    }

    // Only fighters, freighters and transports look for an obstacle to nudge around.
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

    // Watch the obstacle.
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

    // Without blending the direction goes straight to the ThrustManager.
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

// Try the user zone, the current reaction heading and finally the last contact, in that order.
// Retail: 0x062dda10
PathfindManager::AvoidPointResult PathfindManager::SelectAvoidancePoint(Vector* outPoint,
                                                                       float* outScale,
                                                                       AvoidSource* outKind)
{
    if (m_ObstacleAvoidanceEnabled == 0 || m_AvoidPointAllowed == 0)
    {
        return AVOID_POINT_NONE;
    }

    // The user-zone exit direction first.
    IObjRW* const ship = m_Owner->OwnerObject();
    Vector exitDirection;
    if (GetUserZoneApproachDirection(&exitDirection) == 0)
    {
        // *outScale is untouched.
        *outKind = AVOID_SOURCE_USER_ZONE;
        m_LastAvoidPointKind = AVOID_SOURCE_USER_ZONE;
        Transform const& xform = ship->GetTransform();
        Vector const reach{ exitDirection.x * AVOID_POINT_REACH, exitDirection.y * AVOID_POINT_REACH,
                            exitDirection.z * AVOID_POINT_REACH };
        *outPoint = Vector{ reach.x + xform.translation.x, reach.y + xform.translation.y,
                            reach.z + xform.translation.z };
        return AVOID_POINT_FOUND;
    }

    if (m_Reaction.State != REACTION_IDLE)
    {
        // x and y are summed unrounded, z is rounded first.
        IObjRW* const self = m_Owner->OwnerObject();
        Transform const& xform = self->GetTransform();
        double const reachX = (double)m_Reaction.Heading.x * AVOID_POINT_REACH;
        double const reachY = (double)m_Reaction.Heading.y * AVOID_POINT_REACH;
        float const reachZ = (float)((double)m_Reaction.Heading.z * AVOID_POINT_REACH);
        outPoint->x = (float)(reachX + xform.translation.x);
        outPoint->y = (float)(reachY + xform.translation.y);
        outPoint->z = reachZ + xform.translation.z;

        *outScale = (float)EstimateTurnCircleApproachCost(self, *outPoint, 0.0f, 0.0f);

        // In a close encounter, a heading off the owner's forward by more than
        // CLOSE_ENCOUNTER_FACING_COSINE zeroes the scale.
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

        // A point within 1 of the world origin answers AVOID_POINT_NONE (unordered too).
        *outKind = AVOID_SOURCE_REACTION;
        m_LastAvoidPointKind = AVOID_SOURCE_REACTION;
        double const lengthSq = (double)outPoint->x * outPoint->x
                                + (double)outPoint->y * outPoint->y
                                + (double)outPoint->z * outPoint->z;
        if (!(lengthSq > MIN_POINT_LENGTH_SQUARED))
        {
            return AVOID_POINT_NONE;
        }
        return AVOID_POINT_FOUND;
    }

    // The avoidance point, unless its contact is the excluded m_AvoidExcludeID.
    Vector point;
    unsigned objectID;
    if (m_Avoidance.GetAvoidPoint(&point, &objectID) && objectID != (unsigned)m_AvoidExcludeID)
    {
        *outPoint = point;
        *outScale = m_Avoidance.GetContactTimeScale();
        *outKind = AVOID_SOURCE_AVOIDANCE;
        m_LastAvoidPointKind = AVOID_SOURCE_AVOIDANCE;
        return AVOID_POINT_FOUND;
    }
    *outKind = AVOID_SOURCE_NONE;
    m_LastAvoidPointKind = AVOID_SOURCE_NONE;
    return AVOID_POINT_NONE;
}

// Prefer a predicted collision from the scanner. Fall back to the last raycast contact.
// Retail: 0x062de050
int PathfindManager::SelectObstacleDirection(Vector* outDirection, IObjRW** outObstacle, unsigned excludeID)
{
    if (m_ObstacleAvoidanceEnabled == 0 || m_ObstacleNudgeAllowed == 0)
    {
        return 2;
    }

    // The closest obstacle first (type mask m_NudgeObstacleTypeMask).
    SystemManager* const sys = m_Owner->GetSys();
    outDirection->z = 0.0f;
    outDirection->y = 0.0f;
    outDirection->x = 0.0f;
    m_NudgeObstacleFound = false;
    IObjInspect* const obstacle =
        sys->Timers.FindClosestObstacleToAvoid(excludeID, (unsigned)m_NudgeObstacleTypeMask);
    if (obstacle != nullptr)
    {
        // The shape-biased direction around it.
        Vector direction;
        *outDirection = *ComputeShapeBiasedAvoidDirection(&direction, &sys->SelfTarget, obstacle);
        *outObstacle = static_cast<IObjRW*>(obstacle);
        m_NudgeObstacleFound = true;
        m_NudgeObstacleID = (int)obstacle->GetID();
        return 0;
    }

    // Otherwise the avoidance direction and its contact, looked up by id.
    unsigned objectID = 0;
    if (!m_Avoidance.GetAvoidDirection(outDirection, &objectID))
        return 2;

    *outObstacle = m_Owner->GetObjectDB()->FindByID(&objectID);
    m_NudgeObstacleFound = true;
    m_NudgeObstacleID = (int)objectID;
    return 0;
}

// ============================================================================
// The user-zone probes and the oriented-box helpers they share with the zone shapes in
// Zone.cpp. The box is m_Zone.Box, a ZoneFrame in matrix-first order (rotation, centre, half
// extents), not VectorOps.h's OrientedBox, which puts the centre first. Vector subtraction and
// assignment are written out inline.
// ============================================================================

// Rotates a world-space delta into the box's local frame through the math engine's
// TransposeTransform. The result goes through a scratch vector, so out and src may alias.
// Retail: 0x062dbb90
void MathTransposeTransformVia3DMathEngine(Vector* out, Matrix const* m, Vector const* src)
{
    CI3DMathEngine* const engine = Acquire3DMathEngine();

    Vector scratch;
    engine->TransposeTransform(scratch, *m, *src);
    *out = scratch;
}

// Each axis with |src| - half extent >= 0 (equality included) is clamped to the face and
// latches "outside". A point strictly inside still has its nearest face axis (largest
// overshoot; ties resolve as in the chain below) snapped onto the surface, but returns false.
// So the result means "the input was outside", while dst always lies on the surface.
// Retail: 0x062dba00
bool ZoneFrame::ClampPointToBoxSurface(Vector const* src, Vector* dst) const
{
    float const* const extent = dim;
    float const* const in = reinterpret_cast<float const*>(src);
    float* const outAxis = reinterpret_cast<float*>(dst);

    float overshoot[3];
    bool wasOutside = false;

    for (int axis = 0; axis < 3; ++axis)
    {
        overshoot[axis] = std::fabs(in[axis]) - extent[axis];
        if (overshoot[axis] >= 0.0f)
        {
            outAxis[axis] = (float)_copysign(extent[axis], in[axis]);
            wasOutside = true;
        }
        else
        {
            outAxis[axis] = in[axis];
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
    outAxis[nearestAxis] = (float)_copysign(extent[nearestAxis], in[nearestAxis]);

    return wasOutside;
}

// Box zones test probePoint. Both sphere modes test the owner's position instead.
// A missing target fails before inversion. A disabled zone admits every point.
// Retail: 0x062db830
bool PathfindManager::UserZoneContainsPoint(Vector const* probePoint)
{
    if (!m_UserZoneActive)
        return true;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, m_Owner->OwnerObject());

    bool inside = false;

    // Set by mode 0 and mode 2; consumed by the shared sphere test.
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

        Vector local;
        MathTransposeTransformVia3DMathEngine(&local, &m_Zone.Box.xform.rotation, &delta);

        Vector clamped;
        bool const wasOutside = box->ClampPointToBoxSurface(&local, &clamped);

        // The differences are rounded to float; the sum of squares stays unrounded.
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
        // Strict R^2 > DistSq, both unrounded; equality and unordered count as outside.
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

// Return 0 and a direction towards the zone, or away from an inverted sphere.
// Box distances clamp to zero inside, so an inverted box never supplies a direction.
// Return 2 without writing outDir when no correction applies.
// Retail: 0x062ddcd0
int PathfindManager::GetUserZoneApproachDirection(Vector* outDir)
{
    if (!m_UserZoneActive)
        return 2;

    Vector ownerPos;
    GetIfacePositionOrZero(&ownerPos, m_Owner->OwnerObject());

    int const mode = m_Zone.Mode;

    // The gate value stays in double until the final compare.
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

        // The gate is left unrounded.
        float const bx = ownerPos.x - target->x;
        float const by = ownerPos.y - target->y;
        float const bz = ownerPos.z - target->z;
        float const radius = m_Zone.Radius;
        boundaryDistance = std::sqrt(((double)by * by + (double)bz * bz) + (double)bx * bx) - radius;

        // An owner exactly at the centre has no direction: no correction.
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

        Vector local;
        MathTransposeTransformVia3DMathEngine(&local, &m_Zone.Box.xform.rotation, &delta);

        Vector clamped;
        bool const wasOutside = box->ClampPointToBoxSurface(&local, &clamped);

        // Negated when the point was inside.
        float const dx = local.x - clamped.x;
        float const dy = local.y - clamped.y;
        float const dz = local.z - clamped.z;
        double signedSq = ((double)dy * dy + (double)dz * dz) + (double)dx * dx;
        if (!wasOutside)
            signedSq = -signedSq;

        // A NaN gate is rejected below either way. The sqrt is rounded to float.
        boundaryDistance = (signedSq > 0.0f) ? (float)std::sqrt(signedSq) : 0.0f;

        // No zero-length guard.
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

