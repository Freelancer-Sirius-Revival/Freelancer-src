// A ship stays behind its target.
//
// Declared in TrailBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class TrailBehavior.

#include "TrailBehavior.h"

#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/PubAI.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>

#include "Math/X87Trig.h"
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // In radians.
    constexpr float DEFAULT_LOCK_CONE_ANGLE = PI_FLOAT / 6.0f;

    // In m/s. An NPC does not trail a slower target.
    constexpr float MIN_TRAIL_TARGET_SPEED = 20.0f;
} // namespace

// Helpers local to this file.
namespace
{
    AITarget* NavOf(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }

    pub::AI::Personality::TrailUseStruct const& TrailParamsOf(SystemManager* sys)
    {
        return sys->PersonalityData.TrailParams;
    }

    bool OwnShipIsPlayer(SystemManager* sys)
    {
        return sys->SelfTarget.Iface->IsPlayer();
    }
} // namespace

// Retail: 0x062ca350
CTrailBehavior::CTrailBehavior()
    : CBehavior()
    , m_MatchThrottle()
    , m_Face()
    , m_Move()
    , m_Afterburner()
    , m_DirectiveTarget()
    , m_LeaderID(0)
    , m_HasDirectiveTarget(false)
    , m_TrailOffset(0.0f)
    , m_TrailDistance(50.0f)
    , m_TargetInCone(false)
    , m_FacingCos(X87CosF(DEFAULT_LOCK_CONE_ANGLE))
    , m_LagTimer(0.0f)
    , m_AxisTimer(0.0f)
    , m_LagTime(2.5f)
    , m_AxisPause(5.0f)
    , m_AxisTime(3.0f)
    , m_BreakRollThrottle(0.0f)
    , m_BreakAfterburner(false)
    , m_AxisArmed(false)
    , m_SightTimer(0.0f)
    , m_SightTime(4.0f)
    , m_MatchThrottleDriving(false)
    , m_CatchUpRange(1500.0f)
{
}

// Retail: 0x062ca4c0
CTrailBehavior::~CTrailBehavior()
{
}

// Retail: 0x062ca570
bool CTrailBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (!ok)
        return ok;

    m_HasDirectiveTarget = false;
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetMaxBearing(PI_FLOAT);
    m_MatchThrottle.SetCatchUpRange(m_CatchUpRange);
    if (!m_OwnerContext->IsPlayer())
        m_MatchThrottle.SetAllowAfterburner(true);
    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Move.SetMode(MOVE_MODE_TRADELANE);
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);
    return ok;
}

// The current target comes first, in OnUpdate the target of the directive.
// Retail: 0x062ca640
void CTrailBehavior::OnEngage()
{
    CBehavior::OnEngage();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    IObjRW* leader = m_SysMgr->Targeting.GetTarget();
    if (leader == nullptr)
        leader = WatchedObject(m_DirectiveTarget);

    m_TargetInCone = false;
    m_LagTimer = 0.0f;
    m_AxisTimer = 0.0f;

    if (OwnShipIsPlayer(m_SysMgr))
    {
        bool cruise = false;
        m_OwnerContext->IsCruiseActive(cruise);
        m_MatchThrottle.SetMatchCruise(cruise);
    }

    m_SightTimer = 0.0f;

    if (leader != nullptr)
    {
        m_Move.PublishTargetID(leader->GetID());
        m_Face.PublishTargetID(leader->GetID());
        m_LeaderID = leader->GetID();
    }
    else
    {
        m_Move.PublishTargetID(0);
        m_LeaderID = 0;
    }

    pub::AI::Personality::TrailUseStruct const& p = TrailParamsOf(m_SysMgr);
    m_FacingCos = X87CosF((double)p.TrailLockConeAngle);
    m_LagTime = p.TrailBreakTime;
    m_AxisTime = p.TrailMinNoLockTime;
    m_BreakRollThrottle = p.TrailBreakRollThrottle;
    m_BreakAfterburner = p.TrailBreakAfterburner;
    m_Face.SetTurnThrottle(p.TrailMaxTurnThrottle);
    m_AxisArmed = false;
    m_MatchThrottleDriving = false;
}

// Retail: 0x062ca7b0
void CTrailBehavior::OnDisengage()
{
    m_HasDirectiveTarget = false;
    m_DirectiveTarget.Set(nullptr);
    m_Face.Commit();
    m_MatchThrottle.SetKeepThrottleOnCommit(true);
    m_MatchThrottle.Commit();
    m_Move.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();
}

// Retail: 0x062ca820
int CTrailBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    SystemManager* const sys = m_SysMgr;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;

    if (!sys->FormationLeaders.FollowerDirectiveGateA())
    {
        IObjRW* const leader = sys->Targeting.GetTarget();
        if (leader != nullptr)
        {
            if (GetIfaceSpeed(sys->Targeting.GetTarget()) >= MIN_TRAIL_TARGET_SPEED)
            {
                unsigned leaderType = 0;
                leader->GetType(leaderType);
                if ((leaderType & (OBJ_CRUISER | OBJ_TRANSPORT | OBJ_CAPITAL)) != 0)
                {
                    return m_Disabled ? BEHAVIOR_READINESS_DISABLED : result;
                }
                if ((NavOf(sys)->GetFlags() & OBJ_SHIP_MASK) != 0)
                    result = BEHAVIOR_READINESS_WEIGHTED;
                // Not while the target points at this ship.
                if (BearingAngleToIface(leader, m_OwnerContext) < HALF_PI_FLOAT)
                {
                    return m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_NOT_READY;
                }
            }
        }
        if (m_HasDirectiveTarget)
            result = BEHAVIOR_READINESS_WEIGHTED;
    }

    return m_Disabled ? BEHAVIOR_READINESS_DISABLED : result;
}

// Retail: 0x062ca940
EvaluateResult CTrailBehavior::Evaluate(unsigned int context)
{
    (void)context;
    if (!g_PlayerTrailAvailable)
        return EVAL_UNAVAILABLE;

    IObjRW* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    owner->GetTarget(target);
    if (target == nullptr)
        return EVAL_UNAVAILABLE;

    bool inLane = false;
    owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_UNAVAILABLE;

    unsigned targetType = 0;
    if (target->GetType(targetType) != 0)
        return EVAL_UNAVAILABLE;
    if ((targetType & OBJ_SHIP_MASK) == 0 || (targetType & OBJ_CAPITAL) != 0)
        return EVAL_UNAVAILABLE;

    int const targetBehavior = target->GetBehaviorID();
    if (targetBehavior == BEHAVIOR_GUIDE || targetBehavior == BEHAVIOR_FOLLOW || targetBehavior == BEHAVIOR_LAUNCH)
        return EVAL_UNAVAILABLE;

    unsigned const typeAgain = GetObjectTypeOrZero(target);
    if ((typeAgain & OBJ_SHIP_MASK) == 0 || (typeAgain & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
        return EVAL_UNAVAILABLE;

    m_SysMgr->Targeting.RetargetOwner(target, SUBOBJ_ID_NONE);
    return EVAL_AVAILABLE;
}

// Retail: 0x062caa40
void CTrailBehavior::PostUpdate()
{
    if (m_MatchThrottleDriving)
        m_MatchThrottle.SyncCruise(m_DeltaTime);
}

bool CTrailBehavior::UpdateNpcLagManoeuvre(IObjRW* leader, int& outResult)
{
    SystemManager* const sys = m_SysMgr;
    AITarget* const nav = NavOf(sys);
    nav->RefreshPos();

    Vector leaderCenter;
    GetIfacePositionOrZero(&leaderCenter, leader);
    Vector toLeader;
    toLeader.x = leaderCenter.x - nav->CachedPos.x;
    toLeader.y = leaderCenter.y - nav->CachedPos.y;
    toLeader.z = leaderCenter.z - nav->CachedPos.z;
    Vector toLeaderDir;
    VecNormalize3(&toLeader, &toLeaderDir);

    Transform const& ownXf = sys->SelfTarget.Iface->GetTransform();
    Vector ownFwd;
    ownFwd.x = -ownXf.rotation.e[0][2];
    ownFwd.y = -ownXf.rotation.e[1][2];
    ownFwd.z = -ownXf.rotation.e[2][2];
    float const facingCos = (float)ClampedDot3(toLeaderDir, ownFwd);

    // Without the target in its cone the ship rolls after m_AxisTime seconds.
    if (m_AxisArmed && !m_TargetInCone && (double)m_AxisPause + m_AxisTime > m_AxisTimer)
    {
        if (m_AxisTimer > m_AxisTime)
        {
            m_AxisTimer = static_cast<float>((double)m_AxisTimer + m_DeltaTime);
            m_AxisArmed = false;
            Vector axis;
            axis.x = 0.0f;
            axis.y = 0.0f;
            axis.z = m_BreakRollThrottle;
            m_Face.SetAxis(axis);
            m_Face.Update(m_DeltaTime);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            outResult = BEHAVIOR_UPDATE_RUNNING;
            return true;
        }
        m_AxisTimer = static_cast<float>((double)m_DeltaTime + m_AxisTimer);
    }
    else
    {
        m_AxisTimer = 0.0f;
    }

    // The target has left the cone. The ship rolls and flies on for up to m_LagTime seconds.
    if (m_TargetInCone && facingCos < m_FacingCos && m_LagTimer < m_LagTime)
    {
        m_LagTimer = static_cast<float>((double)m_DeltaTime + m_LagTimer);
        Vector axis;
        axis.x = 0.0f;
        axis.y = 0.0f;
        axis.z = m_BreakRollThrottle;
        m_Face.SetAxis(axis);
        if (m_BreakAfterburner)
            m_Afterburner.Update(m_DeltaTime);
        m_Face.Update(m_DeltaTime);
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetThrottle(1.0f);
        m_Move.SetDirectionFrom(&sys->SelfTarget.Iface->GetTransform().rotation);
        m_Move.SetMaxThrustBearing(PI_FLOAT);
        m_Move.Update(m_DeltaTime);
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        outResult = BEHAVIOR_UPDATE_BUSY;
        return true;
    }

    m_Afterburner.Commit();
    m_LagTimer = 0.0f;
    if (facingCos > m_FacingCos)
    {
        m_TargetInCone = true;
        m_AxisArmed = true;
    }
    else
    {
        m_TargetInCone = false;
    }

    if (m_TargetInCone)
    {
        bool const wasBelow = m_SightTimer < m_SightTime;
        m_SightTimer = static_cast<float>((double)m_DeltaTime + m_SightTimer);
        if (m_SightTimer > m_SightTime && wasBelow)
        {
            pub::AI::CContentCallback* const callback = sys->Owner->GetContentCbPtr();
            if (callback != nullptr)
                callback->ShipInSightsEvent(leader->GetID());
        }
    }
    else
    {
        m_SightTimer = 0.0f;
    }
    return false;
}

// An NPC without a directive also rolls when it loses its target.
// Retail: 0x062caa60
int CTrailBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    SystemManager* const sys = m_SysMgr;
    if (sys->Timers.IsEvadeBreakDamageTimerActive())
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    bool trailTarget = false;
    IObjRW* leader = nullptr;
    if (m_HasDirectiveTarget && WatchedObject(m_DirectiveTarget) != nullptr)
    {
        leader = WatchedObject(m_DirectiveTarget);
    }
    else
    {
        if (sys->Targeting.GetTarget() == nullptr)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        leader = sys->Targeting.GetTarget();
        if (!OwnShipIsPlayer(sys) && leader != nullptr &&
            GetIfaceSpeed(sys->Targeting.GetTarget()) < MIN_TRAIL_TARGET_SPEED)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
        trailTarget = true;
    }
    if (leader == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    m_MatchThrottle.PublishTargetID(leader->GetID());
    m_Face.PublishTargetID(leader->GetID());
    m_Move.PublishTargetID(leader->GetID());
    if (leader->GetID() != m_LeaderID)
        OnEngage();
    m_LeaderID = leader->GetID();

    if (trailTarget && !OwnShipIsPlayer(sys))
    {
        int lagResult = BEHAVIOR_UPDATE_RUNNING;
        if (UpdateNpcLagManoeuvre(leader, lagResult))
            return lagResult;
    }

    // The point is behind the leader. Forward is negative z.
    if (!OwnShipIsPlayer(sys))
        m_TrailDistance = TrailParamsOf(sys).TrailDistance;
    m_TrailOffset = static_cast<float>(
        (double)Behavior_GetObjectExtent(leader) + m_TrailDistance);

    Matrix const leaderRotation = leader->GetTransform().rotation;
    Vector leaderCenter;
    GetIfacePositionOrZero(&leaderCenter, leader);

    Vector local;
    local.x = 0.0f;
    local.y = 0.0f;
    local.z = m_TrailOffset;
    Vector const offset = RotateVector(leaderRotation, local);
    Vector trailPoint;
    trailPoint.x = offset.x + leaderCenter.x;
    trailPoint.y = offset.y + leaderCenter.y;
    trailPoint.z = offset.z + leaderCenter.z;

    m_MatchThrottleDriving = IsAlignedAndOutsideHeadingCone(NavOf(sys), leader, 0.0f);
    CBaseIdea* driver;
    if (m_MatchThrottleDriving)
    {
        m_MatchThrottle.SetWatchAndPosition(leader, trailPoint);
        driver = &m_MatchThrottle;
    }
    else
    {
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetThrottle(1.0f);
        m_Move.SetWatchObject(leader);
        m_Move.SetMaxThrustBearing(PI_FLOAT);
        m_Move.SetArrivalRange(m_TrailDistance);
        driver = &m_Move;
    }
    driver->Update(m_DeltaTime);

    if (!OwnShipIsPlayer(sys) || m_BehaviorMgr->GetCameraLevelStatus())
        (void)GetInterceptClearanceOfIface(NavOf(sys), leader);

    // After damage the ship stays upright.
    m_Face.SetWatchObject(leader);
    if (sys->Timers.IsRollDamageTimerActive())
    {
        Vector up = {0.0f, 0.0f, 1.0f};
        m_Face.SetUpVector(up);
    }
    m_Face.Update(m_DeltaTime);
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// Retail: 0x062cb110
bool CTrailBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    if (directiveOp != nullptr)
    {
        pub::AI::CDirectiveTrailOp const* const op = static_cast<pub::AI::CDirectiveTrailOp const*>(directiveOp);
        m_TrailDistance = op->TrailDistance;
        IObjRW* const target = m_SysMgr->Timers.FindVerifiedObject(&op->TargetID);
        if (target != nullptr)
        {
            m_DirectiveTarget.Set(target);
            m_HasDirectiveTarget = true;
            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return true;
        }
    }
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// Only z counts, it is the distance in metres.
// Retail: 0x062cb170
void CTrailBehavior::SetDirection(Vector const& dir)
{
    if (dir.z > 0.0f)
        m_TrailDistance = dir.z;
}

// Retail: 0x062cb2a0
void CTrailBehavior::SetCruise(bool on)
{
    m_MatchThrottle.SetMatchCruise(on);
}
