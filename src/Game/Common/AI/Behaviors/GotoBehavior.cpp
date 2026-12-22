// A ship flies to a point, to an object or along a spline.
//
// Declared in GotoBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GotoBehavior.

#include "GotoBehavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Csys.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"

#include <cmath>
#include <cstdint>
#include "AI/AISteerInternal.h"
#include "Common/DecompExtended.h"

// Variables local to this file.
namespace
{
    float s_GotoCruiseMinClearance = 1750.0f;

    const DecompExtended::Key GOTO_KEYS[] = {
        DecompExtended::Float("Goto", "cruise_min_distance", &s_GotoCruiseMinClearance, 1750.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Clearance to the destination above which a goto, a dock approach "
                            "or the player's autopilot engages cruise.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_GotoKeysRegistration(GOTO_KEYS);
} // namespace

// Constants local to this file.
namespace
{
    // In metres.
    constexpr float GOTO_LOOK_AHEAD_DISTANCE = 1750.0f;

    // In m/s. A player cannot fly to an object that moves faster.
    constexpr double MOVING_DESTINATION_SPEED = 5.0;

    // In m/s.
    constexpr double NO_SPEED_LIMIT = 1.0e-5;
} // namespace

// Retail: 0x062fd620
CGotoBehavior::CGotoBehavior()
    : CBehavior()
    , m_Move()
    , m_Face()
    , m_SplineMove()
    , m_SteerAxis{0, 0, 0}
    , m_UserThrottle(0)
    , m_UserCruise(false)
    , m_UserEngineOn(true)
    , m_SteerAxisSet(false)
    , m_BrakeReverse(false)
    , m_GotoKind(GOTO_KIND_NONE)
    , m_ActiveTargetPos{}
    , m_Destination{}
    , m_DestinationWatcher()
    , m_Spline()
    , m_ArrivalRange(200.0f)
    , m_MaxThrottle(1.0f)
    , m_FarEnoughToCruise(false)
    , m_CruiseRangePending(true)
    , m_FlyThrough(false)
    , m_Cruising(false)
    , m_GotoCruise(false)
    , m_GotoNoCruise(false)
    , m_WaitForFace(true)
    , m_ProxWatcher(ProximityWatcher::AllZero())
    , m_GotoOp()
{
}

// Retail: 0x062fd7a0
CGotoBehavior::~CGotoBehavior()
{
    m_ProxWatcher.TargetWatcher.Set(nullptr);
    m_DestinationWatcher.Set(nullptr);
    m_SplineMove.ClearWatchers();
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// Retail: 0x062fd890
bool CGotoBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);
    if (!bound)
        return bound;

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_SplineMove.SetContext(m_OwnerContext, m_SysMgr, manager);
    return bound;
}

// Retail: 0x062fd920
void CGotoBehavior::OnEngage()
{
    CBehavior::OnEngage();
    int const cruiseResult = m_OwnerContext->IsCruiseActive(m_Cruising);
    m_Move.SetMode((m_Cruising && cruiseResult == 0) ? MOVE_MODE_CRUISE : MOVE_MODE_ENGINE);
    m_CruiseRangePending = true;
    m_WaitForFace = true;
    m_Move.SetMaxThrustBearing(PI_FLOAT);
    m_UserThrottle = m_MaxThrottle;
    m_SteerAxisSet = false;
    m_BrakeReverse = false;
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    SystemManager* const sys = m_SysMgr;
    if (sys->SelfTarget.Iface->IsPlayer())
        SetCruise(true);
}

// Retail: 0x062fd9c0
void CGotoBehavior::OnDisengage()
{
    m_Face.Commit();
    SystemManager* const sys = m_SysMgr;
    if (sys->SelfTarget.Iface->IsPlayer() && m_GotoKind == GOTO_KIND_OBJECT)
        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    m_Move.Commit();
    m_SysMgr->Thrust.SetStrafeDir(STRAFE_NONE);
    CBehavior::OnDisengage();
}

// Retail: 0x062fda20
int CGotoBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0)
        result = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    else if (m_Disabled)
        result = BEHAVIOR_READINESS_DISABLED;
    return result;
}

// Whether the player can fly to his target.
// Retail: 0x062fda60
EvaluateResult CGotoBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjInspect const* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    owner->GetTarget(target);
    if (target == nullptr)
        return EVAL_AVAILABLE;

    bool inLane = false;
    owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_UNAVAILABLE;
    target->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_UNAVAILABLE;

    unsigned int type = 0;
    int const typeResult = target->GetType(type);
    if (typeResult == 0 && (type & OBJ_SHIP_MASK) != 0)
    {
        int const behaviorID = target->GetBehaviorID();
        if (behaviorID == BEHAVIOR_GUIDE || behaviorID == BEHAVIOR_FOLLOW || behaviorID == BEHAVIOR_LAUNCH)
            return EVAL_UNAVAILABLE;
    }
    if ((type & OBJ_LOOT) != 0)
        return EVAL_AVAILABLE;

    Vector const velocity = target->GetVelocity();
    double const speedSq = (double)velocity.x * velocity.x
                         + (double)velocity.y * velocity.y
                         + (double)velocity.z * velocity.z;
    return (speedSq > MOVING_DESTINATION_SPEED * MOVING_DESTINATION_SPEED) ? EVAL_UNAVAILABLE
                                                                            : EVAL_AVAILABLE;
}

// Retail: 0x062c6d30
void CGotoBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const dest = WatchedObject(m_DestinationWatcher);
    if (dest != nullptr && dest->GetID() == leftID)
        m_DestinationWatcher.Set(nullptr);
    IObjRW* const prox = WatchedObject(m_ProxWatcher.TargetWatcher);
    if (prox != nullptr && prox->GetID() == leftID)
        m_ProxWatcher.TargetWatcher.Set(nullptr);
}

// Retail: 0x062c6db0
IObjRW const* CGotoBehavior::GetTarget()
{
    return WatchedObject(m_DestinationWatcher);
}

// Helpers local to this file.
namespace
{
    Vector NegatedColumn2(Matrix const& rotation)
    {
        return Vector{ -rotation.e[0][2], -rotation.e[1][2], -rotation.e[2][2] };
    }
} // namespace

// Retail: 0x062fdb80
int CGotoBehavior::Update()
{
    int const result = RunTick();
    m_UpdateResult = result;
    return result;
}

int CGotoBehavior::RunTick()
{
    if ((m_StateFlags & BEHAVIOR_FLAG_DISENGAGE_REQUESTED) != 0)
        return BEHAVIOR_UPDATE_FINISHED;

    if (m_OwnerContext == nullptr || (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0)
        return BEHAVIOR_UPDATE_ABORTED;

    AITarget* const self = &m_SysMgr->SelfTarget;

    self->RefreshPos();

    m_ActiveTargetPos = self->CachedPos;

    float const throttle = ChooseThrottle(self);
    float clearance = 0.0f;

    if (m_GotoKind == GOTO_KIND_POINT)
    {
        clearance = (float)GetSignedRadialClearanceToPoint(self, m_Destination);
        if (SteerTowardPoint(self, clearance))
            return EndGoto(BEHAVIOR_UPDATE_FINISHED);
        m_ActiveTargetPos = m_Destination;
    }
    else if (m_GotoKind == GOTO_KIND_OBJECT)
    {
        if (WatchedObject(m_DestinationWatcher) == nullptr)
            return EndWithLostDestination(self);

        if (self->Iface->IsPlayer() && IsDestinationMoving())
        {
            ObjAffectOf(m_OwnerContext)->PlayShipVoice(SHIP_VOICE_GOTO_TARGET_MOVING, 0);
            return EndGoto(BEHAVIOR_UPDATE_ABORTED);
        }

        Vector watchedPos;
        GetIfacePositionOrZero(&watchedPos, WatchedObject(m_DestinationWatcher));
        m_ActiveTargetPos = watchedPos;
        clearance = (float)GetInterceptClearanceOfIface(self, WatchedObject(m_DestinationWatcher));
        if (SteerTowardObject(self, clearance))
            return EndGoto(BEHAVIOR_UPDATE_FINISHED);
    }

    m_ProxWatcher.RecomputeZoneFlags(m_SysMgr, m_ActiveTargetPos);
    m_ProxWatcher.NotifyZoneChange(m_SysMgr, m_BehaviorMgr, m_ActiveTargetPos);

    int result = BEHAVIOR_UPDATE_ABORTED;
    if (m_GotoKind == GOTO_KIND_SPLINE)
        result = FlySpline(throttle);
    else if (m_GotoKind == GOTO_KIND_OBJECT || m_GotoKind == GOTO_KIND_POINT)
        result = FlyWithIdeas(self, throttle, clearance);

    if (result == BEHAVIOR_UPDATE_RUNNING)
        return result;
    return EndGoto(result);
}

float CGotoBehavior::ChooseThrottle(AITarget* self) const
{
    float throttle = m_MaxThrottle;
    if (self->Iface->IsPlayer())
    {
        if (m_UserCruise && !m_GotoNoCruise)
            throttle = 1.0f;
        else
            throttle = m_UserThrottle;
    }
    return throttle;
}

// Returns result.
int CGotoBehavior::EndGoto(int result)
{
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    m_Cruising = false;
    OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    if (result == BEHAVIOR_UPDATE_FINISHED)
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    else
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);
    return result;
}

// True when the ship has arrived. While the player steers, the ship flies straight ahead.
bool CGotoBehavior::SteerTowardPoint(AITarget* self, float clearance)
{
    if (!m_SteerAxisSet)
    {
        m_Face.SetPosition(m_Destination);
        m_Move.SetPosition(m_Destination);
        return false;
    }

    Vector const dir = NegatedColumn2(self->Iface->GetTransform().rotation);

    self->RefreshPos();

    // The rounding of x and y before the sum reaches the physics.
    float const scaledX = dir.x * GOTO_LOOK_AHEAD_DISTANCE;
    float const scaledY = dir.y * GOTO_LOOK_AHEAD_DISTANCE;
    Vector const ahead{
        scaledX + self->CachedPos.x,
        scaledY + self->CachedPos.y,
        (float)((double)dir.z * GOTO_LOOK_AHEAD_DISTANCE + self->CachedPos.z) };

    Vector const& steer = m_SteerAxis;
    if (LengthSquaredX87(steer) > 0.0)
        m_Face.SetAxis(steer);
    else
        m_Face.SetPosition(ahead);

    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
    m_Move.SetDirection(dir);

    m_FlyThrough = true;
    return clearance < m_ArrivalRange;
}

// Reports the end twice, and the first time leaves m_Cruising as it is.
int CGotoBehavior::EndWithLostDestination(AITarget* self)
{
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GOTO, pub::AI::DIRECTIVE_RESULT_FAILED);

    if (self->Iface->IsPlayer())
        ObjAffectOf(m_OwnerContext)->PlayShipVoice(SHIP_VOICE_GOTO_TARGET_LOST, 0);

    return EndGoto(BEHAVIOR_UPDATE_ABORTED);
}

bool CGotoBehavior::IsDestinationMoving() const
{
    Vector const velocity = WatchedObject(m_DestinationWatcher)->GetVelocity();
    return LengthSquaredX87(velocity) > MOVING_DESTINATION_SPEED * MOVING_DESTINATION_SPEED;
}

// True when the ship has arrived. While the player steers, the ship flies straight ahead.
bool CGotoBehavior::SteerTowardObject(AITarget* self, float clearance)
{
    if (!m_SteerAxisSet)
    {
        m_Move.SetWatchObject(WatchedObject(m_DestinationWatcher));
        m_Face.SetWatchObject(WatchedObject(m_DestinationWatcher));
        return false;
    }

    Vector const dir = NegatedColumn2(self->Iface->GetTransform().rotation);
    m_Face.SetAxis(m_SteerAxis);
    m_Move.SetDirection(dir);
    return clearance < m_ArrivalRange;
}

int CGotoBehavior::FlySpline(float throttle)
{
    m_ActiveTargetPos = m_Spline.P2;
    m_SplineMove.SetBankBlendCap(throttle);

    if (WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr)
    {
        float const speedCap = (float)(
            m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, THRUST_EQUIP_ENGINE, m_MaxThrottle));
        IObjInspect const* const owner = m_OwnerContext;
        if (owner->GetSpeed(throttle, THRUST_EQUIP_ENGINE) > speedCap)
            m_SplineMove.SetThrottleScale(speedCap);
    }

    int const splineResult = m_SplineMove.Update(m_DeltaTime);
    if (splineResult == IDEA_RESULT_RUNNING)
        return BEHAVIOR_UPDATE_RUNNING;
    if (splineResult != IDEA_RESULT_DONE)
        return BEHAVIOR_UPDATE_ABORTED;
    if (WaitsForTether())
        return BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_FINISHED;
}

int CGotoBehavior::FlyWithIdeas(AITarget* self, float throttle, float clearance)
{
    m_Move.SetStopStyle(m_FlyThrough ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);

    bool cruise = ChooseCruise(self, clearance);
    ApplyFormationEnvelope(throttle, cruise);

    // The cruise engine stays off while the tether object flies without it, unless it is a follower
    // of this ship.
    bool const tetherCruise = IsTetherCruising();
    if (!m_GotoCruise && WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr && !tetherCruise)
    {
        if (!m_SysMgr->FormationLeaders.IsIDAmongOwnerFormationFollowers(m_ProxWatcher.TargetWatcher.GetWatchedID()))
            cruise = false;
    }

    SwitchCruiseMode(cruise);
    throttle = CapThrottleForTether(throttle, tetherCruise);

    int const faceResult = m_Face.Update(m_DeltaTime);
    int const moveResult = RunMoveIdea(self, throttle);
    if (moveResult == IDEA_RESULT_RUNNING)
        return BEHAVIOR_UPDATE_RUNNING;
    if (moveResult != IDEA_RESULT_DONE)
        return BEHAVIOR_UPDATE_ABORTED;

    bool const faceDone = !m_WaitForFace || faceResult == IDEA_RESULT_DONE;
    IObjInspect const* const owner = m_OwnerContext;
    if (owner->IsPlayer() && !cruise && !faceDone)
        return BEHAVIOR_UPDATE_RUNNING;
    if (WaitsForTether())
        return BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_FINISHED;
}

// The distance is tested once per goto.
bool CGotoBehavior::ChooseCruise(AITarget* self, float clearance)
{
    if (m_CruiseRangePending)
    {
        m_FarEnoughToCruise = clearance > s_GotoCruiseMinClearance;
        m_CruiseRangePending = false;
    }

    bool cruise;
    if (self->Iface->IsPlayer())
    {
        cruise = m_UserCruise;
        if (m_UserCruise)
            cruise = m_FarEnoughToCruise;
    }
    else
    {
        cruise = m_FarEnoughToCruise;
    }
    if (cruise && m_BehaviorMgr->GetPathfind() != nullptr)
        cruise = m_BehaviorMgr->GetPathfind()->IsCruiseUnobstructed();
    if (m_GotoCruise)
        cruise = true;
    if (m_GotoNoCruise)
        cruise = false;
    return cruise;
}

// In a formation the followers limit the speed and the turn rate.
void CGotoBehavior::ApplyFormationEnvelope(float& throttle, bool& cruise)
{
    FormationFollowerEnvelope envelope{};
    if (!m_SysMgr->FormationLeaders.ComputeFormationFollowerEnvelope(&envelope))
    {
        m_Face.SetTurnThrottle(1.0f);
        return;
    }

    m_Move.SetMaxThrustBearing(PI_FLOAT);
    if (envelope.Throttle < throttle)
        throttle = envelope.Throttle;
    m_Move.SetThrottle(throttle);

    m_Face.SetThrottleScale(envelope.AngularSpeed);
    if (envelope.CruiseAllowed == 0)
        cruise = false;
}

bool CGotoBehavior::IsTetherCruising() const
{
    if (WatchedObject(m_ProxWatcher.TargetWatcher) == nullptr)
        return false;
    bool watchedCruise = false;
    WatchedObject(m_ProxWatcher.TargetWatcher)->IsCruiseActive(watchedCruise);
    return watchedCruise;
}

void CGotoBehavior::SwitchCruiseMode(bool cruise)
{
    if (cruise == m_Cruising)
        return;

    if (cruise)
    {
        m_Move.SetMode(MOVE_MODE_CRUISE);
        m_Cruising = true;
    }
    else
    {
        m_Move.SetArrivalRange(m_ArrivalRange);
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Cruising = false;
    }
}

float CGotoBehavior::CapThrottleForTether(float throttle, bool tetherCruise)
{
    if (WatchedObject(m_ProxWatcher.TargetWatcher) == nullptr)
        return throttle;

    float const speedCap = (float)m_ProxWatcher.ComputeSpeedCap(m_OwnerContext, m_SysMgr, m_Cruising ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE, m_MaxThrottle);
    ThrustEquipType const queryType =
        (m_Cruising && tetherCruise) ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    IObjInspect const* const owner = m_OwnerContext;
    if (owner->GetSpeed(throttle, queryType) > speedCap)
        return Behavior_GetProjectedThrottle(m_OwnerContext, speedCap, queryType);
    return throttle;
}

int CGotoBehavior::RunMoveIdea(AITarget* self, float throttle)
{
    if (self->Iface->IsPlayer())
    {
        if (m_BrakeReverse)
        {
            m_SysMgr->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
            return IDEA_RESULT_RUNNING;
        }
        if (!m_UserEngineOn)
        {
            m_SysMgr->Thrust.SetEngineActive(false);
            return IDEA_RESULT_RUNNING;
        }
    }
    m_Move.SetThrottle(throttle);
    return m_Move.Update(m_DeltaTime);
}

// The ship waits at the destination until the tether object is near.
bool CGotoBehavior::WaitsForTether() const
{
    return WatchedObject(m_ProxWatcher.TargetWatcher) != nullptr && (m_ProxWatcher.ZoneFlags & PROX_ZONE_NEAR) == 0 && !m_FlyThrough;
}

// Retail: 0x062fe670
bool CGotoBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DISENGAGE_REQUESTED);
    pub::AI::CDirectiveGotoOp const& op = *static_cast<pub::AI::CDirectiveGotoOp const*>(directiveOp);
    m_GotoOp = op;
    SystemManagerTimerTable const* const objDB = &m_SysMgr->Timers;
    m_GotoKind = op.GotoKind;

    switch (op.GotoKind)
    {
    case GOTO_KIND_OBJECT:
    {
        unsigned const targetID = (unsigned)m_GotoOp.TargetID;
        IObjRW* const dest = objDB->FindVerifiedObject(&targetID);
        m_DestinationWatcher.Set(dest);
        m_Move.SetArrivalRange(m_ArrivalRange);
        IObjRW* const watched = WatchedObject(m_DestinationWatcher);
        m_Move.SetWatchObject(watched);
        m_Face.SetWatchObject(watched);
        break;
    }
    case GOTO_KIND_POINT:
        m_Destination = op.Destination;
        m_Move.SetPosition(m_Destination);
        m_Face.SetPosition(m_Destination);
        break;
    case GOTO_KIND_SPLINE:
        m_Spline.P0 = op.SplineP0;
        m_Spline.P1 = op.SplineP1;
        m_Spline.P2 = op.SplineP2;
        m_Spline.P3 = op.SplineP3;
        m_Spline.CalculateArclength();
        m_SplineMove.SetSpline(&m_Spline);
        m_SplineMove.SetWideMode(op.GotoCruise);
        m_ActiveTargetPos = m_Spline.P2;
        break;
    default:
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }

    m_ArrivalRange = op.ArrivalRange;
    m_Move.SetArrivalRange(m_ArrivalRange);
    if (!((double)op.MaxSpeed <= NO_SPEED_LIMIT))
        m_MaxThrottle = Behavior_GetProjectedThrottle(m_OwnerContext, op.MaxSpeed,
                                                IObject::THRUST_EQUIP_ENGINE);
    else
        m_MaxThrottle = 1.0f;
    m_FlyThrough = op.FlyThrough;
    m_Move.SetStopStyle(op.FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);
    m_SplineMove.SetStopStyle(op.FlyThrough != 0 ? MOVE_STOP_FLY_THROUGH : MOVE_STOP_THROTTLE_CUT);
    SetAvoidanceAllowed(op.DisableAvoidance == 0 ? 1 : 0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_GotoCruise = op.GotoCruise;
    m_GotoNoCruise = op.GotoNoCruise;

    IObjRW* proxTarget = nullptr;
    float proxNear = 0.0f;
    float proxFar = 0.0f;
    float proxRatio = 0.0f;
    if (op.TetherObjectID != 0)
    {
        proxTarget = objDB->FindVerifiedObject(&m_GotoOp.TetherObjectID);
        proxNear = op.TetherNearRange;
        proxFar = op.TetherFarRange;
        proxRatio = op.TetherCruiseRatio;
    }
    m_ProxWatcher.Init(m_SysMgr, proxTarget,
                    proxNear, proxFar, proxRatio);

    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_SteerAxisSet = false;
    return true;
}

// Retail: 0x062fe940
bool CGotoBehavior::CopyGotoOp(pub::AI::CDirectiveGotoOp* out) const
{
    *out = m_GotoOp;
    return (m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0;
}

// Helpers local to this file.
namespace
{
    float GotoClampUnit(float value)
    {
        if (!(value > -1.0f))
            return -1.0f;
        if (!(value < 1.0f))
            return 1.0f;
        return value;
    }
} // namespace

// A zero direction ends the steering on the way to an object, but not to a point.
// Retail: 0x062fe970
void CGotoBehavior::SetDirection(Vector const& dir)
{
    bool proceed = false;
    if (m_GotoKind == GOTO_KIND_POINT)
    {
        proceed = true;
    }
    else if (m_GotoKind == GOTO_KIND_OBJECT)
    {
        double const lengthSq = (double)dir.x * dir.x
                              + (double)dir.y * dir.y
                              + (double)dir.z * dir.z;
        proceed = lengthSq > 0.0;
    }
    if (!proceed)
    {
        m_SteerAxisSet = false;
        return;
    }

    m_SteerAxisSet = true;
    m_SteerAxis.x = -dir.y;
    m_SteerAxis.z = 0.0f;
    m_SteerAxis.y = -dir.x;
    double const factor = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (factor > 0.0)
    {
        double const invFactor = 1.0 / factor;
        m_SteerAxis.x = (float)(invFactor * m_SteerAxis.x);
        m_SteerAxis.y = (float)(invFactor * m_SteerAxis.y);
    }
    m_SteerAxis.x = GotoClampUnit(m_SteerAxis.x);
    m_SteerAxis.y = GotoClampUnit(m_SteerAxis.y);
    m_SteerAxis.z = -dir.z;
}

// Retail: 0x062feae0
void CGotoBehavior::SetThrottle(float throttle)
{
    m_UserThrottle = throttle;
    m_UserEngineOn = true;
}

// Retail: 0x062feb00
void CGotoBehavior::SetCruise(bool on)
{
    if (on)
    {
        m_UserCruise = true;
        m_UserThrottle = m_MaxThrottle;
        m_UserEngineOn = true;
        return;
    }
    if (m_UserCruise)
        m_UserThrottle = m_MaxThrottle;
    m_SysMgr->Thrust.EngageCruise(false);
    m_UserCruise = false;
    m_UserEngineOn = true;
}

// Retail: 0x062feb60
void CGotoBehavior::BrakeReverse(bool on)
{
    m_BrakeReverse = on;
}
