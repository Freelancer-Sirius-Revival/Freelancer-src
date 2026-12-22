// How a ship docks with a base, another ship, a gate or a trade lane.
//
// Declared in DockBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DockBehavior.

#include "DockBehavior.h"
#include "Common/CmnMisc.h"
#include "Common/SystemManager.h"
#include "GotoBehavior.h"
#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "Common/Object.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include "AI/AISteerInternal.h"

namespace
{
    // In (m/s) squared. A ship does not dock with a target that moves faster.
    constexpr float DOCK_TARGET_SPEED_SQ_LIMIT = 0.3f;
    constexpr double DOCK_APPROACH_RANGE_MARGIN = 1.05;
    constexpr float DOCK_WAIT_SECONDS = 3.0f;
    constexpr float DOCK_MP_PLAYER_WAIT_SECONDS = 10.0f;
    constexpr float DOCK_LANE_ARRIVAL_RADIUS = 16.0f;
    constexpr double DOCK_LANE_ENTRY_OFFSET = 25.0;
    constexpr float DOCK_INTERCEPT_RADIUS = 64.0f;
    constexpr double DOCK_INTERCEPT_DISTANCE = 200.0;
    constexpr float DOCK_INTERCEPT_SPREAD = 128.0f;

    // Not known yet.
    constexpr float NO_DOCK_POINT_RADIUS = -1.0f;

    // High enough to be no limit.
    constexpr float UNCAPPED_APPROACH_SPEED = 1000.0f;
    constexpr float UNCAPPED_TURN_SPEED = 1000.0f;

    // In metres and m/s.
    constexpr float LANE_ENTRY_ARRIVAL_RANGE = 10.0f;
    constexpr float LANE_ENTRY_APPROACH_SPEED = 10.0f;
    constexpr float OUTER_POINT_ARRIVAL_RANGE = 10.0f;
    constexpr float STRAIGHT_DOCK_ARRIVAL_RANGE = 25.0f;
    constexpr float MIDDLE_POINT_ARRIVAL_RANGE = 15.0f;

    // 20 degrees.
    constexpr float JUMP_HOLE_MAX_THRUST_BEARING = PI_FLOAT / 9.0f;

    // The middle point is left out if the way is almost straight. The angle is in radians.
    constexpr float STRAIGHT_APPROACH_MAX_BEND = PI_FLOAT / 32.0f;
    constexpr float STRAIGHT_APPROACH_MIN_COSINE = 0.9999f;

    // In radians. The way into a gate or ring is planned again while the ship points further away
    // from it.
    constexpr float SPLINE_REBUILD_FACE_ANGLE = PI_FLOAT / 16.0f;

    // Parts of the distance between the ship and the ring.
    constexpr double SPLINE_LEAD_IN_SCALE = 0.5;
    constexpr double SPLINE_LEAD_OUT_SCALE = 2.5;

    // In square metres. 0 for no limit.
    float s_DockRequestRangeSq = 0.0f;
    // In metres.
    float s_DockApproachRange = 1000.0f;
    // In m/s.
    float s_DockBayApproachSpeed = 18.0f;
    bool s_DockIgnoresFreighters = true;
    bool s_DockIgnoresCapitalShips = true;

    const DecompExtended::Key DOCK_KEYS[] = {
        DecompExtended::Float("Docking", "max_request_distance", &s_DockRequestRangeSq, 0.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Distance to the dock object beyond which a player's dock request "
                            "fails at once with the 'dock too far' voice. 0 sets no limit. The "
                            "original's limit is 10000.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Float("Docking", "approach_range", &s_DockApproachRange, 1000.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Distance from the docking target where the "
                            "final approach starts. The ship stays on "
                            "approach while within 1.05 times this distance.")
            .AtLeast(1.0),
        DecompExtended::Float("Docking", "bay_approach_speed", &s_DockBayApproachSpeed, 18.0f,
                            DecompExtended::SIDE_BOTH, "m/s",
                            "Speed limit of a docking ship on the last legs into the bay of a "
                            "station, base or ship.")
            .AtLeast(1.0),
        DecompExtended::Bool("Docking", "ignore_freighters", &s_DockIgnoresFreighters, true,
                           DecompExtended::SIDE_CLIENT,
                           "The Dock maneuver is not offered with a freighter targeted; false "
                           "offers it for a freighter that has dock hardpoints."),
        DecompExtended::Bool("Docking", "ignore_capital_ships", &s_DockIgnoresCapitalShips, true,
                           DecompExtended::SIDE_CLIENT,
                           "The Dock maneuver is not offered with a capital ship targeted; "
                           "false offers it for a capital ship that has dock hardpoints."),
    };

    DecompExtended::Registration s_DockKeysRegistration(DOCK_KEYS);
} // namespace

// Retail: 0x062c2e60
CDockBehavior::CDockBehavior()
    : CBehavior()
    , m_Move()
    , m_Face()
    , m_SplineMove()
    , m_GotoPilot(nullptr)
    , m_DockOp()
    , m_DockState(DOCK_STATE_IDLE)
    , m_TargetWatcher()
    , m_TargetType(0)
    , m_Spline()
    , m_LaneDisruptedNotified(false)
{
    m_ProxWatcher.FarDistance = 0.0f;
    m_ProxWatcher.NearDistance = 0.0f;
}

// Retail: 0x062c30d0
CDockBehavior::~CDockBehavior()
{
}

// Retail: 0x062c35c0
int CDockBehavior::SetModeFromFlags()
{
    BehaviorReadiness mode = (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) ? BEHAVIOR_READINESS_WEIGHTED : BEHAVIOR_READINESS_NOT_READY;
    if (m_Disabled)
        mode = BEHAVIOR_READINESS_DISABLED;
    return mode;
}

// Retail: 0x062c5650
void CDockBehavior::SetThrottle(float throttle)
{
    CBehavior* const pilot = m_GotoPilot;
    if (pilot != nullptr)
        pilot->SetThrottle(throttle);
}

// Retail: 0x062c5670
void CDockBehavior::SetCruise(bool on)
{
    CBehavior* const pilot = m_GotoPilot;
    if (pilot != nullptr)
        pilot->SetCruise(on);
}

// Retail: 0x062c5690
void CDockBehavior::SetAfterburner(bool on)
{
    if (m_GotoPilot != nullptr)
        CBehavior::SetAfterburner(on);
}

// Retail: 0x062c56b0
void CDockBehavior::SlideStrafeBurst(StrafeDir dir)
{
    if (m_GotoPilot != nullptr)
        CBehavior::SlideStrafeBurst(dir);
}

// Retail: 0x062c3000
bool CDockBehavior::AllowUserSteering()
{
    int mode = m_DockState;
    return mode != DOCK_STATE_OUTER_POINT && mode != DOCK_STATE_MIDDLE_POINT && mode != DOCK_STATE_SPLINE &&
           mode != DOCK_STATE_IN_TRADELANE;
}

// Retail: 0x062c2fe0
IObjRW* CDockBehavior::GetWatchedTarget() const
{
    return WatchedObject(m_TargetWatcher);
}

// Waits while the target moves.
// Retail: 0x062c3b70
int CDockBehavior::Update()
{
    if (m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    if (m_OwnerContext == nullptr || m_TargetWatcher.Target() == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    IObjRW* const owner = m_OwnerContext;

    // Warns the player once per disruption.
    if (owner->IsPlayer() && (m_TargetType & OBJ_TRADELANE_RING) != 0)
    {
        IObjRW* const target = WatchedObject(m_TargetWatcher);
        float health = 1.0f;
        target->GetStatus(health);
        if (health > 0.0f)
        {
            m_LaneDisruptedNotified = false;
        }
        else if (!m_LaneDisruptedNotified)
        {
            m_LaneDisruptedNotified = true;
            static_cast<IObjAffect*>(owner)->PlayShipVoice(SHIP_VOICE_TRADE_LANE_DISRUPTED, 0);
        }
    }

    {
        IObjRW* const target = WatchedObject(m_TargetWatcher);
        Vector const velocity = target->GetVelocity();
        double const speedSq = ((double)velocity.x * velocity.x +
                                (double)velocity.y * velocity.y) +
                               (double)velocity.z * velocity.z;
        if (speedSq > (double)DOCK_TARGET_SPEED_SQ_LIMIT)
        {
            m_Face.Commit();
            m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
            m_Move.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }

    ProximityWatcher* const proxWatcher = &m_ProxWatcher;
    proxWatcher->RecomputeZoneFlags(m_SysMgr,
        WatchedObject(m_TargetWatcher)->GetPosition());
    proxWatcher->NotifyZoneChange(m_SysMgr, m_BehaviorMgr,
        WatchedObject(m_TargetWatcher)->GetPosition());

    return UpdateApproachTail();
}

// False without a directive.
// Retail: 0x062c3590
bool CDockBehavior::CopyDockOp(pub::AI::CDirectiveDockOp* out) const
{
    *out = m_DockOp;
    return (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0;
}

// The answer to the request. True keeps the callback.
// Retail: 0x062c53f0
bool CDockBehavior::OnResult(RequestEventType requestType, int response, int dockPortIndex)
{
    if (requestType == REQUEST_EVENT_DOCK)
    {
        // The answer with the port comes later.
        if (response == DOCK_HOST_RESPONSE_BUSY)
            return true;

        m_DockPortIndex = dockPortIndex;

        if (m_TargetWatcher.Target() == nullptr || dockPortIndex == pub::AI::NO_DOCK_PORT)
        {
            EnterState(DOCK_STATE_FAILED);
            m_RequestActive = false;
            return false;
        }

        RefreshApproachState();

        if (m_TargetType & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE))
            EnterState(DOCK_STATE_OUTER_POINT);
        else
            EnterState(DOCK_STATE_APPROACH);
        return false;
    }

    if (requestType != REQUEST_EVENT_TRADELANE)
        return false;

    if (response == DOCK_HOST_RESPONSE_PROCEED)
    {
        if (dockPortIndex == pub::AI::NO_DOCK_PORT)
        {
            EnterState(DOCK_STATE_FAILED);
            m_RequestActive = false;
            return false;
        }
        m_DockPointRadius = DOCK_LANE_ARRIVAL_RADIUS;
        EnterState(DOCK_STATE_OUTER_POINT);
        return false;
    }
    if (response == DOCK_HOST_RESPONSE_ACCESS_DENIED)
    {
        EnterState(DOCK_STATE_FAILED);
        m_RequestActive = false;
        return false;
    }
    return false;

}

// The ship docks with its hardpoint hpmount.
// Retail: 0x062c31c0
bool CDockBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* systemManager)
{
    bool const ok = BindContext(owner, manager, systemManager);
    if (!ok)
        return false;

    m_InTradeLane = false;
    m_LaneDisruptedNotified = false;

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Move.SetMode(MOVE_MODE_ENGINE);
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_SplineMove.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_DestPointOffset = {0.0f, 0.0f, 0.0f};
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);

    Vector hpPos;
    if (m_OwnerContext->GetHardpoint("hpmount", &hpPos, nullptr) != 0)
    {
        m_HPMountOffset = {0.0f, 0.0f, 0.0f};
        return ok;
    }

    SystemManager* const sys = m_SysMgr;
    sys->SelfTarget.RefreshPos();

    // In the space of the ship.
    Vector source;
    source.x = hpPos.x - sys->SelfTarget.CachedPos.x;
    source.y = hpPos.y - sys->SelfTarget.CachedPos.y;
    source.z = hpPos.z - sys->SelfTarget.CachedPos.z;

    Transform const& ownerXform = sys->SelfTarget.Iface->GetTransform();
    m_HPMountOffset = InverseRotateVector(ownerXform.rotation, source);
    return ok;
}

// Retail: 0x062c3720
void CDockBehavior::RecomputeApproach()
{
    m_TradeLaneExited = false;
    m_RequestActive = false;
    m_LaneDisruptedNotified = false;
    m_GotoPilot = nullptr;

    CBehavior::OnEngage();

    CWatchable const* watched = m_TargetWatcher.Target();
    if (watched == nullptr)
    {
        EnterState(DOCK_STATE_FAILED);
        return;
    }

    m_DockPortIndex = pub::AI::NO_DOCK_PORT;
    m_StraightApproach = false;

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    if ((m_TargetType & OBJ_TRADELANE_RING) != 0)
    {
        IObjInspect const* const watchedObj = ObjRwFromWatchable(watched);
        int const laneResult = m_OwnerContext->GetLaneStart(
            watchedObj, m_LaneNextRing,
            m_DestPoint, m_ApproachDirection);
        // The ring has no neighbour or no lane hardpoint.
        if (laneResult != 0)
        {
            EnterState(DOCK_STATE_FAILED);
            return;
        }
        m_DestOrient = LookMatrixYup(m_ApproachDirection);
        m_Move.PublishTargetID(WatchedObject(m_TargetWatcher)->GetID());
    }
    else if ((m_TargetType & OBJ_JUMP_GATE) != 0)
    {
        m_DockPortIndex = 0;

        RefreshApproachState();
    }

    // [Docking] max_request_distance is only for players.
    DockState nextState = DOCK_STATE_GOTO;
    IObjInspect const* const owner = m_OwnerContext;
    if (owner->IsPlayer())
    {
        IObjRW const* const dockTarget = WatchedObject(m_TargetWatcher);
        Vector const& ownerPos = owner->GetPosition();
        Vector const& dockPos = dockTarget->GetPosition();

        double const dx = (double)dockPos.x - ownerPos.x;
        double const dy = (double)dockPos.y - ownerPos.y;
        double const dz = (double)dockPos.z - ownerPos.z;
        double const distSq = dx * dx + dy * dy + dz * dz;
        if (s_DockRequestRangeSq > 0.0f && !(distSq < s_DockRequestRangeSq))
        {
            ObjAffectOf(m_OwnerContext)->PlayShipVoice(SHIP_VOICE_DOCK_TOO_FAR, 0);
            nextState = DOCK_STATE_FAILED;
        }
    }
    EnterState(nextState);

    Vector zero = {0.0f, 0.0f, 0.0f};
    m_Move.SetOffset(zero);
    m_Move.SetMaxThrustBearing(PI_FLOAT);
    m_MaxApproachSpeed = UNCAPPED_APPROACH_SPEED;
}

// Retail: 0x062c3910
void CDockBehavior::Disengage()
{
    if (m_DockState == DOCK_STATE_IDLE)
    {
        if (!m_HasAssignedPort)
            return;

        m_TerminalType = TERM_NONE;
        m_HasAssignedPort = false;
        CancelOwnerRequest(REQUEST_EVENT_DOCK);
        return;
    }

    m_BehaviorMgr->LockManeuvers(false);

    if (m_GotoPilot != nullptr)
    {
        m_GotoPilot->OnDisengage();
        m_GotoPilot->ReleaseDirectiveTarget();
        m_GotoPilot = nullptr;
    }

    if ((m_TargetType & OBJ_TRADELANE_RING) != 0)
    {
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);

        if (m_InTradeLane && !m_TradeLaneExited)
        {
            CObject const* const obj = m_OwnerContext->Cobject();
            CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);
            if (ship != nullptr)
                ship->RequestExitTradelane();
        }

        if (m_RequestActive)
            CancelOwnerRequest(REQUEST_EVENT_TRADELANE);
    }
    else
    {
        SystemManager* const sys = m_SysMgr;
        int const stopStyle = (sys->SelfTarget.Iface->IsPlayer() && m_DockState == DOCK_STATE_GOTO)
            ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT;
        m_Move.SetStopStyle(stopStyle);

        if ((m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED) == 0)
        {
            m_TerminalType = TERM_NONE;
            m_HasAssignedPort = false;
            CancelOwnerRequest(REQUEST_EVENT_DOCK);
        }
    }

    m_RequestActive = false;
    m_InTradeLane = false;
    m_Afterburner.Commit();
    m_Face.Commit();
    m_Move.Commit();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_SysMgr->GunGroups.SetShieldActive(1);
    CBehavior::OnDisengage();
    m_DockState = DOCK_STATE_IDLE;
}

// The id is 0 if the target is gone.
void CDockBehavior::CancelOwnerRequest(RequestEventType requestType)
{
    unsigned int id = 0;
    CWatchable const* const watched = m_TargetWatcher.Target();
    if (watched != nullptr)
    {
        IObjRW const* const obj = WatchedObject(m_TargetWatcher);
        id = obj->GetID();
    }
    ObjAffectOf(m_OwnerContext)->RequestCancel(requestType, &id, 0);
}

// The HUD asks this before the player docks.
// Retail: 0x062c35f0
EvaluateResult CDockBehavior::EvaluateDockTarget()
{
    if (m_InTradeLane)
        return EVAL_AVAILABLE;

    IObjRW* candidate = nullptr;
    m_OwnerContext->GetTarget(candidate);
    if (candidate == nullptr)
        return EVAL_UNAVAILABLE;

    unsigned int type = 0;
    candidate->GetType(type);

    // The types that a ship can dock with, and those of them that need dock hardpoints.
    unsigned int dockTypes = OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING;
    unsigned int hardpointTypes = OBJ_DOCKING_RING | OBJ_STATION;
    if (!s_DockIgnoresFreighters)
    {
        dockTypes |= OBJ_FREIGHTER;
        hardpointTypes |= OBJ_FREIGHTER;
    }
    if (!s_DockIgnoresCapitalShips)
    {
        hardpointTypes |= OBJ_CAPITAL;
    }

    if ((type & dockTypes) != 0)
    {
        if ((type & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) == 0)
        {
            if ((type & hardpointTypes) == 0)
                return EVAL_UNAVAILABLE;
            if (!candidate->HasDockHardpoints())
                return EVAL_UNAVAILABLE;
        }
    }
    else
    {
        if ((type & (OBJ_MOON | OBJ_PLANET)) == 0)
            return EVAL_UNAVAILABLE;
        unsigned int base = 0;
        candidate->GetBase(base);
        if (base == 0)
            return EVAL_UNAVAILABLE;
        if (m_SysMgr->Timers.FindObjectDockingAtBase(candidate) == nullptr)
            return EVAL_UNAVAILABLE;
    }

    float health = 1.0f;
    candidate->GetStatus(health);
    if (!(health > 0.0f))
        return EVAL_UNAVAILABLE;

    Vector const velocity = candidate->GetVelocity();
    double const speedSq = (double)velocity.x * velocity.x +
                           (double)velocity.y * velocity.y +
                           (double)velocity.z * velocity.z;
    return (speedSq < DOCK_TARGET_SPEED_SQ_LIMIT) ? EVAL_AVAILABLE : EVAL_UNAVAILABLE;
}

// While the player steers, the goto follows him. Afterwards it flies to the dock again.
// Retail: 0x062c5540
void CDockBehavior::SetDirection(Vector const& direction)
{
    CBehavior* const pilot = m_GotoPilot;
    if (pilot == nullptr)
        return;

    double const magSq = (double)direction.x * direction.x +
                         (double)direction.y * direction.y +
                         (double)direction.z * direction.z;
    if (!(magSq == 0.0))
    {
        pilot->SetDirection(direction);
        return;
    }

    pub::AI::CDirectiveGotoOp op;
    op.ArrivalRange = s_DockApproachRange;
    op.FlyThrough = 1;
    IObjRW const* const proxObj = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (proxObj != nullptr)
        op.TetherObjectID = proxObj->GetID();
    else
        op.TetherObjectID = 0;
    op.TetherNearRange = m_ProxWatcher.NearDistance;
    op.TetherFarRange = m_ProxWatcher.FarDistance;

    if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
    {
        op.GotoKind = GOTO_KIND_POINT;
        op.Destination = m_DestPoint;
    }
    else
    {
        op.GotoKind = GOTO_KIND_OBJECT;
        IObjRW const* const obj = WatchedObject(m_TargetWatcher);
        op.TargetID = (int32_t)obj->GetID();
    }

    pilot->OnApplyDirective(&op);
}

// The docking is done when the ship has left the lane or the system.
// Retail: 0x062c54b0
void CDockBehavior::HandleDockEvent(BehaviorManagerEvent const* event)
{
    int const typeCode = event->EventType;
    void const* const payload = event->Data;

    if (typeCode == BehaviorManagerEvent::EVENT_TRADELANE)
    {
        BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(payload);
        if (lane->EnteringLane != 0)
            return;
        if (m_OwnerContext->GetID() != lane->ShipID)
            return;
        IObjRW const* const obj = WatchedObject(m_TargetWatcher);
        if (obj->GetID() != lane->EntranceID)
            return;
        m_TradeLaneExited = true;
        EnterState(DOCK_STATE_DONE);
        return;
    }

    if (typeCode != BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM)
        return;

    if (payload == nullptr)
        return;
    BehaviorLeftSystemEvent const* const left = static_cast<BehaviorLeftSystemEvent const*>(payload);
    SystemManager* const sys = m_SysMgr;
    if (left->ShipID != sys->SelfTarget.Iface->GetID())
        return;
    EnterState(DOCK_STATE_DONE);
}

void CDockBehavior::ComputeDirectionalIntercept()
{
    SystemManager* const sys = m_SysMgr;
    sys->SelfTarget.RefreshPos();

    Vector delta;
    delta.x = (float)((double)sys->SelfTarget.CachedPos.x - m_DestPoint.x);
    delta.y = (float)((double)sys->SelfTarget.CachedPos.y - m_DestPoint.y);
    delta.z = (float)((double)sys->SelfTarget.CachedPos.z - m_DestPoint.z);

    // Aims beside the ring, on the side that is nearer to the ship.
    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    Matrix const& rot0 = watched->GetTransform().rotation;
    float const col0X = rot0.e[0][0];
    float const col0Y = rot0.e[1][0];
    float const col0Z = rot0.e[2][0];
    double const size = Behavior_GetObjectExtent(watched);

    double const oneThird = 1.0f / 3.0f;
    Vector offset;
    offset.x = (float)(((double)col0X * size * 2.0) * oneThird);
    float const scaledY = (float)((double)col0Y * size);
    offset.y = (float)(((double)scaledY * 2.0) * oneThird);
    float const scaledZ = (float)((double)col0Z * size);
    float const doubledZ = (float)((double)scaledZ * 2.0);
    offset.z = (float)((double)doubledZ * oneThird);

    double const facing = (double)offset.y * delta.y
                        + (double)offset.x * delta.x
                        + (double)offset.z * delta.z;
    if (facing <= 0.0)
    {
        offset.x = -offset.x;
        offset.y = -offset.y;
        offset.z = -offset.z;
    }

    // Spreads the ships along the y axis of the ring.
    float const spreadHalf = DOCK_INTERCEPT_SPREAD;
    float const spreadLow = -spreadHalf;
    double const randUnit = (double)rand() / (RAND_MAX + 1.0);
    float const spread = (float)(
        ((double)spreadHalf - spreadLow) * randUnit + spreadLow);

    Matrix const& rot1 = watched->GetTransform().rotation;
    float const col1X = rot1.e[0][1];
    float const col1Y = rot1.e[1][1];
    float const col1Z = rot1.e[2][1];
    float const spreadX = (float)((double)col1X * spread);
    float const jitterX = (float)((double)spreadX + offset.x);
    float const jitterY = (float)((double)col1Y * spread + offset.y);
    double const jitterZ = (double)col1Z * spread + offset.z;

    double const back = DOCK_INTERCEPT_RADIUS - DOCK_INTERCEPT_DISTANCE;
    double const backX = back * m_ApproachDirection.x;
    float const backY = (float)(back * m_ApproachDirection.y);
    float const backZ = (float)(back * m_ApproachDirection.z);
    double const baseX = backX + m_DestPoint.x;
    double const baseY = (double)backY + m_DestPoint.y;
    float const baseZ = (float)((double)backZ + m_DestPoint.z);
    m_InterceptPoint.x = (float)(baseX + jitterX);
    m_InterceptPoint.y = (float)(baseY + jitterY);
    m_InterceptPoint.z = (float)((double)baseZ + jitterZ);
}

// Retail: 0x062c3d10
void CDockBehavior::EnterState(DockState newState)
{
    if (newState != DOCK_STATE_GOTO && m_DockState == DOCK_STATE_GOTO)
    {
        m_GotoPilot->OnDisengage();
        m_GotoPilot->ReleaseDirectiveTarget();
        m_GotoPilot = nullptr;
        m_SysMgr->Thrust.EngageCruise(false);
        m_Afterburner.Commit();
    }

    m_MaxApproachSpeed = UNCAPPED_APPROACH_SPEED;
    m_DockState = newState;

    switch (newState)
    {
    case DOCK_STATE_GOTO:
    {
        m_GotoPilot = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_GOTO];

        pub::AI::CDirectiveGotoOp op;
        op.ArrivalRange = s_DockApproachRange;
        op.FlyThrough = 1;

        IObjRW* proxObj = WatchedObject(m_ProxWatcher.TargetWatcher);
        if (proxObj != nullptr)
        {
            op.TetherObjectID = proxObj->GetID();
        }
        else
        {
            op.TetherObjectID = 0;
        }

        op.TetherNearRange = m_ProxWatcher.NearDistance;
        op.TetherFarRange = GetTetherFarRange(&m_ProxWatcher, 0);

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            op.GotoKind = GOTO_KIND_POINT;
            op.Destination = m_DestPoint;
        }
        else
        {
            op.GotoKind = GOTO_KIND_OBJECT;
            op.TargetID = (int32_t)(
                WatchedObject(m_TargetWatcher)->GetID());
        }

        CGotoBehavior* const pilot = static_cast<CGotoBehavior*>(
            m_GotoPilot);
        pilot->OnApplyDirective(&op);
        pilot->OnEngage();
        pilot->SetWaitForFace(0);
        return;
    }
    case DOCK_STATE_APPROACH:
    {
        SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
            ComputeDirectionalIntercept();

        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetArrivalRange(DOCK_INTERCEPT_RADIUS);
        m_Move.SetPosition(m_InterceptPoint);
        m_Face.SetPosition(m_InterceptPoint);
        m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
        return;
    }
    case DOCK_STATE_AWAIT_REPLY:
        m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
        m_Move.Commit();
        m_Face.Commit();
        return;
    case DOCK_STATE_OUTER_POINT:
        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            m_Face.SetFacingTolerance(PI_FLOAT / 8.0f);
            m_Face.SetPosition(m_DestPoint);
            m_Move.SetPosition(m_DestPoint);
            m_Move.SetArrivalRange(LANE_ENTRY_ARRIVAL_RANGE);
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            m_MaxApproachSpeed = LANE_ENTRY_APPROACH_SPEED;
            return;
        }
        if ((m_TargetType & OBJ_JUMP_HOLE) != 0)
            break;

        m_Face.SetBasis(m_InterceptOrient);
        m_Move.SetPosition(m_InterceptPoint);
        m_Move.SetArrivalRange(OUTER_POINT_ARRIVAL_RANGE);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_MaxApproachSpeed = s_DockBayApproachSpeed;
        m_Move.SetOffset(m_HPMountOffset);
        return;
    case DOCK_STATE_MIDDLE_POINT:
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        m_Move.SetOffset(m_HPMountOffset);
        if (m_StraightApproach)
        {
            m_Face.SetPosition(m_DockPoint);
            m_Move.SetMode(MOVE_MODE_ENGINE);
            m_Move.SetPosition(m_DockPoint);
            m_Move.SetArrivalRange(STRAIGHT_DOCK_ARRIVAL_RANGE);
            return;
        }
        m_Face.SetBasis(m_DestOrient);
        m_Move.SetPosition(m_DestPoint);
        m_Move.SetArrivalRange(MIDDLE_POINT_ARRIVAL_RANGE);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_MaxApproachSpeed = s_DockBayApproachSpeed;
        return;
    case DOCK_STATE_SPLINE:
        BuildFinalApproachSpline();
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_SplineMove.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        return;
    case DOCK_STATE_DOCK_POINT:
    {
        SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
        m_Move.SetPosition(m_DockPoint);
        m_Move.SetOffset(m_HPMountOffset);
        m_Move.SetArrivalRange((float)(
            (double)m_DockPointRadius * DOCK_POINT_RADIUS_SCALE));

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            m_Face.SetDirection(m_ApproachDirection);
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            return;
        }
        if ((m_TargetType & OBJ_JUMP_HOLE) != 0)
        {
            m_Move.SetMode(MOVE_MODE_ENGINE);
            m_Move.SetKillEngineOffBearing(0);
            m_Move.SetMaxThrustBearing(JUMP_HOLE_MAX_THRUST_BEARING);
            m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
            m_Face.SetPosition(m_DockPoint);
            return;
        }
        m_BehaviorMgr->LockManeuvers(true);
        m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
        if (m_StraightApproach)
        {
            m_Face.SetPosition(m_DockPoint);
            m_Move.SetMode(MOVE_MODE_ENGINE);
            return;
        }
        m_Face.SetBasis(m_DockOrient);
        m_Move.SetMode(MOVE_MODE_TRADELANE);
        m_MaxApproachSpeed = s_DockBayApproachSpeed;
        if ((m_TargetType & OBJ_DOCKING_RING) != 0)
            break;
        m_SysMgr->GunGroups.SetShieldActive(0);
        return;
    }
    case DOCK_STATE_WAIT_FOR_DOCK:
        m_DockWaitSeconds = 0.0f;
        return;
    case DOCK_STATE_DONE:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        Disengage();
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DOCK, pub::AI::DIRECTIVE_RESULT_COMPLETED);
        return;
    case DOCK_STATE_FAILED:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        Disengage();
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DOCK, pub::AI::DIRECTIVE_RESULT_FAILED);
        return;
    default:
        break;
    }
}

// Also tests whether the middle point can be left out.
// Retail: 0x062c50e0
void CDockBehavior::RefreshApproachState()
{
    if (m_DockPortIndex < pub::AI::NO_DOCK_PORT)
        return;
    CWatchable const* const watched = m_TargetWatcher.Target();
    if (watched == nullptr)
        return;

    IObjInspect const* const obj = ObjRwFromWatchable(watched);
    Transform dock;
    Transform middle;
    Transform outer;
    obj->GetDockHardpoints(m_DockPortIndex, &m_TerminalType,
                             &dock, &middle, &outer, &m_DockPointRadius);
    m_DockPoint = dock.translation;
    m_DockOrient = dock.rotation;
    m_DestPoint = middle.translation;
    m_DestOrient = middle.rotation;
    m_InterceptPoint = outer.translation;
    m_InterceptOrient = outer.rotation;

    m_StraightApproach = false;
    if ((m_TargetType & (OBJ_STATION | OBJ_CAPITAL)) == 0)
    {
        Vector d1;
        d1.x = m_DestPoint.x - m_InterceptPoint.x;
        d1.y = m_DestPoint.y - m_InterceptPoint.y;
        d1.z = m_DestPoint.z - m_InterceptPoint.z;
        Vector d2;
        d2.x = m_DockPoint.x - m_DestPoint.x;
        d2.y = m_DockPoint.y - m_DestPoint.y;
        d2.z = m_DockPoint.z - m_DestPoint.z;

        Vector n2;
        VecNormalize3(&d2, &n2);
        Vector n1;
        VecNormalize3(&d1, &n1);
        double const angle = X87Acos(ClampedDot3(n1, n2));
        if (angle < STRAIGHT_APPROACH_MAX_BEND)
        {
            Vector sum1;
            sum1.x = m_DockOrient.e[0][2] + m_DestOrient.e[0][2];
            sum1.y = m_DockOrient.e[1][2] + m_DestOrient.e[1][2];
            sum1.z = m_DockOrient.e[2][2] + m_DestOrient.e[2][2];
            Vector sum2;
            sum2.x = sum1.x + m_InterceptOrient.e[0][2];
            sum2.y = sum1.y + m_InterceptOrient.e[1][2];
            sum2.z = sum1.z + m_InterceptOrient.e[2][2];
            Vector negSum;
            negSum.x = -sum2.x;
            negSum.y = -sum2.y;
            negSum.z = -sum2.z;
            if (ClampedDot3(d2, negSum) > STRAIGHT_APPROACH_MIN_COSINE)
                m_StraightApproach = true;
        }
    }

    if ((m_TargetType & OBJ_JUMP_GATE) == 0)
        return;

    Vector d3;
    d3.x = m_DockPoint.x - m_DestPoint.x;
    d3.y = m_DockPoint.y - m_DestPoint.y;
    d3.z = m_DockPoint.z - m_DestPoint.z;
    Vector n3;
    VecNormalize3(&d3, &n3);
    m_ApproachDirection = n3;
}

// A base assigns a port first. At a gate or ring the ship must first be on the entry side.
// Retail: 0x062c4900
int CDockBehavior::UpdateApproachTail()
{
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    UpdateApproachSpeedLimits();

    if (m_DockState == DOCK_STATE_GOTO)
    {
        CBehavior* const pilot = m_GotoPilot;
        pilot->SetDeltaTime(m_DeltaTime);
        if (pilot->OnUpdate() != BEHAVIOR_UPDATE_FINISHED)
            return m_UpdateResult;

        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0)
        {
            EnterState(DOCK_STATE_APPROACH);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        EnterState(DOCK_STATE_REQUEST);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }

    bool aborted = false;
    if (m_DockState != DOCK_STATE_DONE)
    {
        float health = 1.0f;
        WatchedObject(m_TargetWatcher)->GetStatus(health);
        if (!(health > 0.0f))
            aborted = true;
    }

    {
        CWatchable const* proxWatched = m_ProxWatcher.TargetWatcher.Target();
        if (aborted ||
            (IsLiveWatchable(proxWatched) &&
             ((m_ProxWatcher.ZoneFlags & PROX_ZONE_NEAR) == 0)))
        {
            m_Move.SetStopStyle(MOVE_STOP_THROTTLE_CUT);
            m_Move.Commit();
            m_Face.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
    }

    if (!CheckCanProceed())
    {
        Disengage();
        RecomputeApproach();
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }

    switch (m_DockState)
    {
    case DOCK_STATE_APPROACH:
    {
        if ((m_LaneNextRing == nullptr) &&
            !m_OwnerContext->IsPlayer() &&
            ((m_TargetType & OBJ_TRADELANE_RING) != 0))
        {
            EnterState(DOCK_STATE_DONE);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }

        bool const directional = (m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0;
        if (!directional || !IsOnEntrySide())
        {
            (void)m_Face.Update(m_DeltaTime);
            if (m_Move.Update(m_DeltaTime) != IDEA_RESULT_DONE)
                break;
        }

        EnterState(((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) == 0) ? DOCK_STATE_OUTER_POINT : DOCK_STATE_REQUEST);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_REQUEST:
    {
        RequestEventType requestType = REQUEST_EVENT_DOCK;
        unsigned int nextRingID = 0;
        if ((m_TargetType & OBJ_TRADELANE_RING) != 0)
        {
            m_DockPoint = m_DestPoint;
            nextRingID = m_LaneNextRing->GetID();
            requestType = REQUEST_EVENT_TRADELANE;
        }
        if (m_HasAssignedPort)
        {
            EnterState(DOCK_STATE_OUTER_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }

        // The answer can come during RequestEvent.
        EnterState(DOCK_STATE_AWAIT_REPLY);
        m_RequestActive = true;

        unsigned int const dockObjectID = WatchedObject(m_TargetWatcher)->GetID();

        (void)ObjAffectOf(m_OwnerContext)->RequestEvent(
            requestType, &dockObjectID, &nextRingID, false, this);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_OUTER_POINT:
        if ((m_TargetType & OBJ_JUMP_HOLE) != 0)
        {
            EnterState(DOCK_STATE_DOCK_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        {
            int moveResult = m_Move.Update(m_DeltaTime);
            int faceResult = m_Face.Update(m_DeltaTime);
            if (((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0) && (faceResult == IDEA_RESULT_DONE))
            {
                EnterState(DOCK_STATE_SPLINE);
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return m_UpdateResult;
            }
            if (moveResult != IDEA_RESULT_DONE)
                break;
            EnterState(m_StraightApproach ? DOCK_STATE_DOCK_POINT : DOCK_STATE_MIDDLE_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
    case DOCK_STATE_MIDDLE_POINT:
        (void)m_Face.Update(m_DeltaTime);
        if (m_Move.Update(m_DeltaTime) == IDEA_RESULT_DONE)
            EnterState(DOCK_STATE_DOCK_POINT);
        [[fallthrough]];
    case DOCK_STATE_IN_TRADELANE:
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return m_UpdateResult;
    case DOCK_STATE_SPLINE:
    {
        if (m_SplineMove.Update(m_DeltaTime) == IDEA_RESULT_DONE)
        {
            m_SplineMove.Commit();
            EnterState(DOCK_STATE_DOCK_POINT);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        if (!(m_SplineMove.GetFaceAngle() < SPLINE_REBUILD_FACE_ANGLE))
        {
            BuildFinalApproachSpline();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return m_UpdateResult;
        }
        break;
    }
    case DOCK_STATE_DOCK_POINT:
        return UpdateDockPointState();
    case DOCK_STATE_WAIT_FOR_DOCK:
    {
        m_DockWaitSeconds += m_DeltaTime;
        // In multiplayer the answer of the server can take longer.
        float const threshold = (!SinglePlayer() && m_OwnerContext->IsPlayer())
            ? DOCK_MP_PLAYER_WAIT_SECONDS : DOCK_WAIT_SECONDS;
        if (!(threshold < m_DockWaitSeconds))
            break;

        Disengage();
        RecomputeApproach();
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return m_UpdateResult;
    }
    case DOCK_STATE_DONE:
    case DOCK_STATE_FAILED:
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        break;
    default:
        break;
    }

    return m_UpdateResult;
}

int CDockBehavior::UpdateDockPointState()
{
    m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
    (void)m_Face.Update(m_DeltaTime);
    int const moveResult = m_Move.Update(m_DeltaTime);

    if ((m_TargetType & OBJ_TRADELANE_RING) != 0)
    {
        if (moveResult != IDEA_RESULT_DONE)
        {
            Vector entryThreshold;
            entryThreshold.x = (float)((double)m_ApproachDirection.x * -DOCK_LANE_ENTRY_OFFSET + m_DockPoint.x);
            entryThreshold.y = (float)((double)m_ApproachDirection.y * -DOCK_LANE_ENTRY_OFFSET + m_DockPoint.y);
            float const backZ = (float)((double)m_ApproachDirection.z * -DOCK_LANE_ENTRY_OFFSET);
            entryThreshold.z = (float)((double)backZ + m_DockPoint.z);
            if (!IsPointOutsideHeadingCone(entryThreshold, m_OwnerContext, 0.0f))
                return m_UpdateResult;
        }

        m_Move.Commit();
        m_Face.Commit();
        (void)ObjAffectOf(m_OwnerContext)->SetTarget(nullptr, SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);

        IObjRW* entranceRing = WatchedObject(m_TargetWatcher);
        if (ObjAffectOf(m_OwnerContext)->GoTradelane(entranceRing, m_LaneNextRing, false, 0.0f) != 0)
        {
            EnterState(DOCK_STATE_FAILED);
            return m_UpdateResult;
        }
        m_BehaviorMgr->QueueNotification(
            m_OwnerContext, FORMATION_NOTIFY_UPDATE_FORMATION, 0.0f);
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        EnterState(DOCK_STATE_IN_TRADELANE);
        m_InTradeLane = true;
        m_RequestActive = true;
        return m_UpdateResult;
    }

    if (moveResult != IDEA_RESULT_DONE)
        return m_UpdateResult;
    if (m_TerminalType != TERM_MOOR_SMALL && m_TerminalType != TERM_MOOR_MEDIUM && m_TerminalType != TERM_MOOR_LARGE)
    {
        EnterState(DOCK_STATE_WAIT_FOR_DOCK);
        return m_UpdateResult;
    }
    m_Move.Commit();
    m_Face.Commit();
    (void)ObjAffectOf(m_OwnerContext)->SetTarget(nullptr, SUBOBJ_ID_NONE, NO_SOURCE_CLIENT);
    EnterState(DOCK_STATE_DONE);
    return m_UpdateResult;
}

// m_ApproachDirection points through the gate or ring.
bool CDockBehavior::IsOnEntrySide()
{
    SystemManager* const sys = m_SysMgr;
    sys->SelfTarget.RefreshPos();
    Vector delta;
    delta.x = sys->SelfTarget.CachedPos.x - m_DestPoint.x;
    delta.y = sys->SelfTarget.CachedPos.y - m_DestPoint.y;
    delta.z = sys->SelfTarget.CachedPos.z - m_DestPoint.z;
    double const along = (double)delta.z * m_ApproachDirection.z
                       + (double)delta.y * m_ApproachDirection.y
                       + (double)delta.x * m_ApproachDirection.x;
    return along < 0.0;
}

// The margin keeps the ship from starting again at the edge of the range.
// Retail: 0x062c4530
bool CDockBehavior::CheckCanProceed()
{
    SystemManager* const sys = m_SysMgr;
    switch (m_DockState)
    {
    case DOCK_STATE_REQUEST:
    case DOCK_STATE_OUTER_POINT:
        if ((m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0 && !IsOnEntrySide())
            return false;
        break;
    case DOCK_STATE_SPLINE:
        if (!m_RequestActive && !m_HasAssignedPort)
            return false;
        break;
    case DOCK_STATE_APPROACH:
        break;
    default:
        return true;
    }

    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    float const range = (float)((double)s_DockApproachRange * DOCK_APPROACH_RANGE_MARGIN);
    return IsWithinInterceptRangeOfIface(&sys->SelfTarget, watched, range);
}

// The formation and a tether can limit the speed.
// Retail: 0x062c47f0
void CDockBehavior::UpdateApproachSpeedLimits()
{
    float linearCap = m_MaxApproachSpeed;
    float angularCap = UNCAPPED_TURN_SPEED;

    FormationFollowerEnvelope envelope;
    envelope.Speed = 0.0f;
    envelope.Throttle = 0.0f;
    envelope.AngularSpeed = 0.0f;

    if (m_SysMgr->FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
    {
        if (!(linearCap < envelope.Speed))
            linearCap = envelope.Speed;
        if (!(angularCap < envelope.AngularSpeed))
            angularCap = envelope.AngularSpeed;
    }

    if (WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr)
    {
        if (!(m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, 1.0f) >
              (double)linearCap))
        {
            linearCap = (float)m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, 1.0f);
        }
    }

    m_Move.SetThrottleScale(linearCap);
    m_Face.SetThrottleScale(angularCap);
    m_SplineMove.SetThrottleScale(linearCap);
}

// Retail: 0x062c56d0
void CDockBehavior::BuildFinalApproachSpline()
{
    SystemManager* const sys = m_SysMgr;

    // Only without a leader.
    Vector formationOffset = {0.0f, 0.0f, 0.0f};
    bool const hasLeader = sys->FormationLeaders.GetFormationLeader() != nullptr;
    if (!hasLeader)
    {
        m_OwnerContext->GetFormationOffset(formationOffset);
        Transform const& shipXform = sys->SelfTarget.Iface->GetTransform();
        formationOffset = RotateVector(shipXform.rotation, formationOffset);
    }

    sys->SelfTarget.RefreshPos();
    m_Spline.P1.x = sys->SelfTarget.CachedPos.x + formationOffset.x;
    m_Spline.P1.y = sys->SelfTarget.CachedPos.y + formationOffset.y;
    m_Spline.P1.z = sys->SelfTarget.CachedPos.z + formationOffset.z;

    Vector dockPoint;
    dockPoint.x = m_DestPoint.x + m_DestPointOffset.x;
    dockPoint.y = m_DestPoint.y + m_DestPointOffset.y;
    dockPoint.z = m_DestPoint.z + m_DestPointOffset.z;
    m_Spline.P2.x = dockPoint.x + formationOffset.x;
    m_Spline.P2.y = dockPoint.y + formationOffset.y;
    m_Spline.P2.z = dockPoint.z + formationOffset.z;

    Vector span;
    span.x = m_Spline.P2.x - m_Spline.P1.x;
    span.y = m_Spline.P2.y - m_Spline.P1.y;
    span.z = m_Spline.P2.z - m_Spline.P1.z;
    double const spanLength = std::sqrt((double)span.z * span.z
                                        + (double)span.y * span.y
                                        + (double)span.x * span.x);
    float const leadIn = (float)(spanLength * SPLINE_LEAD_IN_SCALE);
    float const leadOut = (float)(spanLength * SPLINE_LEAD_OUT_SCALE);

    Transform const& xform = sys->SelfTarget.Iface->GetTransform();
    Vector forward;
    forward.x = xform.rotation.e[0][2];
    forward.y = xform.rotation.e[1][2];
    forward.z = xform.rotation.e[2][2];

    Vector ahead;
    ahead.x = forward.x * leadIn;
    ahead.y = forward.y * leadIn;
    ahead.z = forward.z * leadIn;
    Vector start;
    start.x = ahead.x + m_Spline.P1.x;
    start.y = ahead.y + m_Spline.P1.y;
    start.z = ahead.z + m_Spline.P1.z;
    m_Spline.P0.x = start.x + formationOffset.x;
    m_Spline.P0.y = start.y + formationOffset.y;
    m_Spline.P0.z = start.z + formationOffset.z;

    Vector behind;
    behind.x = leadOut * m_ApproachDirection.x;
    behind.y = leadOut * m_ApproachDirection.y;
    behind.z = leadOut * m_ApproachDirection.z;
    Vector end;
    end.x = behind.x + m_Spline.P2.x;
    end.y = behind.y + m_Spline.P2.y;
    end.z = behind.z + m_Spline.P2.z;
    m_Spline.P3.x = end.x + formationOffset.x;
    m_Spline.P3.y = end.y + formationOffset.y;
    m_Spline.P3.z = end.z + formationOffset.z;

    m_Spline.CalculateArclength();
    m_SplineMove.SetSpline(&m_Spline);
}

double const CDockBehavior::DOCK_POINT_RADIUS_SCALE = 0.6;
// Retail: 0x062c2ad0
float CDockBehavior::GetTetherFarRange(ProximityWatcher const* watcher, int cruise)
{
    if ((unsigned char)cruise != 0)
        return (float)((double)watcher->FarDistance * watcher->CruiseSpeedRatio);
    return watcher->FarDistance;
}

// Retail: 0x062c3370
bool CDockBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    SystemManagerTimerTable* const objDB = &m_SysMgr->Timers;
    m_DockOp = *static_cast<pub::AI::CDirectiveDockOp const*>(directiveOp);
    m_DockState = DOCK_STATE_IDLE;
    m_TargetType = 0;
    IObjRW* const dock = objDB->FindVerifiedObject(&m_DockOp.DockObjectID);
    m_TargetWatcher.Set(dock);
    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    if (watched == nullptr)
    {
        m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
        return true;
    }

    // The object that ships dock with at this base replaces it.
    IObjRW* const docking = objDB->FindObjectDockingAtBase(watched);
    if (docking != nullptr)
        m_TargetWatcher.Set(docking);

    m_TargetType = GetObjectTypeOrZero(
        WatchedObject(m_TargetWatcher));
    m_LaneNextRing = objDB->FindVerifiedObject(&m_DockOp.NextRingID);
    m_HasAssignedPort = m_DockOp.HasDockPortIndex;
    m_DockPointRadius = NO_DOCK_POINT_RADIUS;
    if (m_DockOp.HasDockPortIndex != 0)
    {
        m_DockPortIndex = m_DockOp.DockPortIndex;
        RefreshApproachState();
    }
    else
    {
        m_TerminalType = TERM_NONE;
    }

    unsigned const tetherID = (unsigned)m_DockOp.TetherObjectID;
    IObjRW* const prox = objDB->FindVerifiedObject(&tetherID);
    m_ProxWatcher.NearDistance = m_DockOp.TetherNearRange;
    m_ProxWatcher.FarDistance = m_DockOp.TetherFarRange;
    m_ProxWatcher.TargetWatcher.Set(prox);
    m_ProxWatcher.ZoneFlags = 0;
    m_ProxWatcher.PrevZoneFlags = 0;
    IObjRW* const proxObj = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (proxObj != nullptr)
    {
        float const ratio = m_DockOp.TetherCruiseRatio;
        if (ratio > 0.0)
        {
            m_ProxWatcher.CruiseSpeedRatio = ratio;
        }
        else
        {
            SystemManager* const sys = m_SysMgr;
            IObjRW* const self = sys->OwnerObject();
            float const ownSpeed = Behavior_GetSpeed(
                self, 1.0f, IObject::THRUST_EQUIP_CRUISE);
            double const proxSpeed = Behavior_GetSpeed(
                proxObj, 1.0f, IObject::THRUST_EQUIP_ENGINE);
            m_ProxWatcher.CruiseSpeedRatio = (float)(ownSpeed / proxSpeed);
        }
        if (m_ProxWatcher.CruiseSpeedRatio < 1.0f)
            m_ProxWatcher.CruiseSpeedRatio = 1.0f;
    }
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED) | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Retail: 0x062c2f60
void CDockBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const watched = WatchedObject(m_TargetWatcher);
    if (watched != nullptr && watched->GetID() == leftID)
        m_TargetWatcher.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (prox != nullptr && prox->GetID() == leftID)
        m_ProxWatcher.TargetWatcher.Set(nullptr);
}

// Retail: 0x062c50c0
void CDockBehavior::SetDestPointOffset(Vector const& offset)
{
    m_DestPointOffset = offset;
}
