// Turns the ship to an object, a point or an orientation. An NPC also uses it to turn to a hostile
// ship with the engine off.
//
// Declared in FaceBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FaceBehavior.

#include "FaceBehavior.h"
#include "Common/PathfindManager.h"

#include "Common/SystemManager.h"
#include "Common/AISteer.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"
#include "AI/AITargetList.h"

#include <cstdint>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // In m/s. A slower NPC does not turn with the engine off.
    constexpr double ENGINE_KILL_MIN_SPEED = 50.0;

    // The cosine of 2.56 degrees. Nearer to the up axis of the world the point has no usable up
    // vector.
    constexpr float PERPENDICULAR_FRAME_DOT_LIMIT = 0.999f;
} // namespace

// Retail: 0x062c88e0
CFaceBehavior::CFaceBehavior()
    : CBehavior()
    , m_TargetKind(FACE_KIND_NONE)
    , m_TargetWatcher()
    , m_Orientation()
    , m_TargetPosition{}
    , m_Move()
    , m_Face()
    , m_Afterburner()
    , m_FaceAxisSet(false)
    , m_FaceAxisX(0.0f)
    , m_FaceAxisY(0.0f)
    , m_FaceAxisZ(0.0f)
    , m_KillEngine(true)
    , m_LockedOn(false)
    , m_EngineKillStateElapsed(0.0f)
    , m_ThrottleRequested(false)
    , m_AfterburnerElapsed(0.0f)
{
}

// Retail: 0x062c8a30
CFaceBehavior::~CFaceBehavior()
{
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
    m_TargetWatcher.Set(nullptr);
}

// Retail: 0x062c8ac0
bool CFaceBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (!BindContext(owner, manager, sys))
        return false;

    m_Face.SetContext(owner, sys, manager);

    m_Afterburner.SetContext(owner, sys, manager);
    return true;
}

// Retail: 0x062c9320
void CFaceBehavior::OnEngage()
{
    CBehavior::OnEngage();

    m_LockedOn = false;
    m_EngineKillStateElapsed = 0.0f;

    SetAvoidanceAllowed(0, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    m_SysMgr->Thrust.SetEngineActive(!m_KillEngine);

    m_FaceAxisSet = false;
    m_FaceAxisX = 0.0f;
    m_FaceAxisY = 0.0f;
    m_FaceAxisZ = 0.0f;
    m_AfterburnerElapsed = 0.0f;
}

// Retail: 0x062c9380
void CFaceBehavior::OnDisengage()
{
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) == 0 && m_TargetWatcher.Target() != nullptr)
    {
        m_TargetWatcher.Set(nullptr);
    }

    m_Face.Commit();

    m_Afterburner.Commit();

    CBehavior::OnDisengage();
}

BehaviorReadiness CFaceBehavior::EvaluateAutonomousReadiness()
{
    SystemManager* const sys = m_SysMgr;
    if (sys->FormationLeaders.FollowerDirectiveGateA())
        return BEHAVIOR_READINESS_NOT_READY;

    PathfindManager* const pathfind = m_BehaviorMgr->GetPathfind();
    if (pathfind->GetCachedObstacleID() != 0 && pathfind->HasCachedObstacle())
        return BEHAVIOR_READINESS_NOT_READY;

    IObjInspect* const closest = sys->Timers.FindClosestHostileTarget(sys->PersonalityData.EngineKillParams.EngineKillMaxTargetDistance);
    m_TargetWatcher.Set(static_cast<IObjRW*>(closest));

    IObjRW* const watched = GetWatchedTarget();
    if (watched == nullptr)
        return BEHAVIOR_READINESS_NOT_READY;

    Uint type;
    watched->GetType(type);
    if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER)) == 0)
        return BEHAVIOR_READINESS_NOT_READY;

    Vector const v = sys->SelfTarget.Iface->GetVelocity();
    double const speedSq = ((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x;
    if (!(speedSq > ENGINE_KILL_MIN_SPEED * ENGINE_KILL_MIN_SPEED))
        return BEHAVIOR_READINESS_NOT_READY;

    return sys->Timers.IsEngineKillFaceDamageTimerActive()
        ? BEHAVIOR_READINESS_SELECT : BEHAVIOR_READINESS_WEIGHTED;
}

// Retail: 0x062c8c10
int CFaceBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0 && m_TargetKind == FACE_KIND_OBJECT && GetWatchedTarget() != nullptr)
    {
        BehaviorReadiness const mode = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
        return mode;
    }

    BehaviorReadiness result = EvaluateAutonomousReadiness();
    if (m_Disabled)
        result = BEHAVIOR_READINESS_DISABLED;
    return result;
}

// The Face and Trail maneuvers of the player are switched together.
// Retail: 0x062c8d80
EvaluateResult CFaceBehavior::Evaluate(unsigned int context)
{
    (void)context;
    if (!g_PlayerTrailAvailable)
        return EVAL_UNAVAILABLE;

    // The target of the player becomes the target of the AI.
    IObjRW* target = nullptr;
    m_OwnerContext->GetTarget(target);
    m_SysMgr->Targeting.RetargetOwner(target, SUBOBJ_ID_NONE);
    return EVAL_AVAILABLE;
}

bool CFaceBehavior::UpdateNpcEngineKillState(int& outResult)
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::EngineKillUseStruct const& engineKill =
        sys->PersonalityData.EngineKillParams;

    double const WIDE_BEARING_GATE = HALF_PI_FLOAT;
    double const FACE_LOCK_GATE    = PI_FLOAT / 16.0f;

    IObjRW* const watchedTarget = GetWatchedTarget();

    bool stillTurning = false;
    if (m_TargetWatcher.Target() != nullptr && watchedTarget != nullptr)
    {
        if (engineKill.EngineKillUseAfterburner != 0.0f)
        {
            if (m_AfterburnerElapsed < engineKill.EngineKillAfterburnerTime)
            {
                double const bearing = BearingAngleToIface(m_OwnerContext, watchedTarget);

                // While the target is behind it, the ship first flies on with the afterburner.
                stillTurning = (bearing > WIDE_BEARING_GATE);
            }
        }
    }

    if (stillTurning)
    {
        m_AfterburnerElapsed += m_DeltaTime;
        m_Afterburner.Update(m_DeltaTime);

        Vector zeroAxis;
        Vec3Assign(&zeroAxis, 0.0f, 0.0f, 0.0f);
        m_Face.SetAxis(zeroAxis);
        m_Face.Update(m_DeltaTime);

        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        outResult = BEHAVIOR_UPDATE_BUSY;
        return true;
    }

    m_Afterburner.Commit();

    if (m_LockedOn)
    {
        if (m_EngineKillStateElapsed < engineKill.EngineKillFaceTime)
        {
            outResult = BEHAVIOR_UPDATE_BUSY;
            m_EngineKillStateElapsed += m_DeltaTime;
        }
        else
        {
            m_EngineKillStateElapsed = 0.0f;
            if (m_TargetWatcher.Target() != nullptr)
                m_TargetWatcher.Set(nullptr);
            outResult = BEHAVIOR_UPDATE_FINISHED;
        }
        return false;
    }

    if (m_TargetWatcher.Target() == nullptr || GetWatchedTarget() == nullptr)
        return false;

    IObjRW* const currentTarget = GetWatchedTarget();
    m_TargetKind = FACE_KIND_OBJECT;

    double const angle = BearingAngleToIface(currentTarget, m_OwnerContext);

    if (angle > FACE_LOCK_GATE)
    {
        if (!(m_EngineKillStateElapsed < engineKill.EngineKillSearchTime))
        {
            outResult = BEHAVIOR_UPDATE_ABORTED;
        }
        else
        {
            outResult = BEHAVIOR_UPDATE_BUSY;
            m_EngineKillStateElapsed += m_DeltaTime;
        }
        return false;
    }

    m_LockedOn = true;
    m_EngineKillStateElapsed = 0.0f;
    outResult = BEHAVIOR_UPDATE_RUNNING;

    double const clearance = GetInterceptClearanceOfIface(&sys->SelfTarget, GetWatchedTarget());

    if (clearance > engineKill.EngineKillMaxTargetDistance)
        outResult = BEHAVIOR_UPDATE_FINISHED;
    return false;
}

bool CFaceBehavior::ConfigureFaceTarget()
{
    SystemManager* const sys = m_SysMgr;

    switch (m_TargetKind)
    {
    case FACE_KIND_OBJECT:
    {
        if (m_FaceAxisSet)
        {
            Vector axis;
            Vec3Assign(&axis, m_FaceAxisX, m_FaceAxisY, m_FaceAxisZ);
            m_Face.SetAxis(axis);
        }
        else
        {
            m_Face.SetWatchObject(GetWatchedTarget());

            if (GetWatchedTarget() == nullptr)
                return false;
        }
        break;
    }
    case FACE_KIND_POINT:
    {
        if (m_FaceAxisSet)
        {
            Vector const col2 = MatrixColumn2(sys->SelfTarget.Iface->GetTransform().rotation);
            Vector negCol2 = -col2;

            Vector axis;
            Vec3Assign(&axis, m_FaceAxisX, m_FaceAxisY, m_FaceAxisZ);
            double const magnitudeSquared = ((double)axis.x * axis.x
                                             + (double)axis.y * axis.y)
                                          + (double)axis.z * axis.z;

            if (magnitudeSquared > 0.0)
                m_Face.SetAxis(axis);
            else
                m_Face.SetDirection(negCol2);
        }
        else
        {
            bool frameBuilt = false;
            if (!sys->Thrust.CheckSteeringGate())
            {
                sys->SelfTarget.RefreshPos();

                Vector diff;
                Vec3Assign(&diff,
                           m_TargetPosition.x - sys->SelfTarget.CachedPos.x,
                           m_TargetPosition.y - sys->SelfTarget.CachedPos.y,
                           m_TargetPosition.z - sys->SelfTarget.CachedPos.z);

                frameBuilt = BuildPerpendicularFrame(diff, &m_Orientation,
                                                     PERPENDICULAR_FRAME_DOT_LIMIT, nullptr);
            }

            if (!frameBuilt)
            {
                sys->SelfTarget.RefreshPos();

                Vector diff;
                Vec3Assign(&diff,
                           m_TargetPosition.x - sys->SelfTarget.CachedPos.x,
                           m_TargetPosition.y - sys->SelfTarget.CachedPos.y,
                           m_TargetPosition.z - sys->SelfTarget.CachedPos.z);

                Matrix frame;
                BuildOrientationBasis(frame,
                                      sys->SelfTarget.Iface->GetTransform().rotation,
                                      diff, nullptr);
                m_Orientation = frame;
            }

            m_Face.SetBasis(m_Orientation);
        }
        break;
    }
    case FACE_KIND_ORIENTATION:
        m_Face.SetBasis(m_Orientation);
        break;
    case FACE_KIND_AHEAD:
    {
        Vector const col2 = MatrixColumn2(sys->SelfTarget.Iface->GetTransform().rotation);
        Vector negCol2 = -col2;
        m_Face.SetDirection(negCol2);
        break;
    }
    default:
        break;
    }

    return true;
}

// An NPC turns to its target with the engine off. The EngineKillUseStruct of the personality limits
// each part in time.
// Retail: 0x062c8de0
int CFaceBehavior::Update()
{
    if (m_ThrottleRequested)
    {
        m_ThrottleRequested = false;
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return m_UpdateResult;
    }

    SystemManager* const sys = m_SysMgr;

    int result = BEHAVIOR_UPDATE_ABORTED;

    if (!sys->SelfTarget.Iface->IsPlayer())
    {
        if (UpdateNpcEngineKillState(result))
            return result;
    }

    if (!ConfigureFaceTarget())
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    sys->Thrust.SetEngineActive(!m_KillEngine);

    m_Face.Update(m_DeltaTime);

    if (sys->SelfTarget.Iface->IsPlayer())
        result = BEHAVIOR_UPDATE_RUNNING;

    m_UpdateResult = result;
    return result;
}

// Retail: 0x062c8b30
bool CFaceBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    if (directiveOp == nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }

    pub::AI::CDirectiveFaceOp const* const op = static_cast<pub::AI::CDirectiveFaceOp const*>(directiveOp);
    m_KillEngine = op->KillEngine;
    int const kind = op->Mode;
    m_TargetKind = (FaceKind)kind;

    switch (kind)
    {
    case FACE_KIND_OBJECT:
    {
        IObjRW* const target = m_SysMgr->Timers.FindVerifiedObject(&op->TargetID);
        m_TargetWatcher.Set(target);
        if (GetWatchedTarget() == nullptr)
        {
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return false;
        }
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_POINT:
    {
        m_TargetPosition = op->FacePoint;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_ORIENTATION:
    {
        m_Orientation = op->Orientation;
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return true;
    }
    case FACE_KIND_AHEAD:
        m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_TargetKind = FACE_KIND_AHEAD;
        return true;
    default:
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        return false;
    }
}

// Retail: 0x062c93c0
void CFaceBehavior::SetDirection(Vector const& offset)
{
    // A point accepts a zero offset, an object does not.
    if (m_TargetKind != FACE_KIND_POINT)
    {
        float const magnitudeSquared = offset.x * offset.x + offset.y * offset.y + offset.z * offset.z;
        if (m_TargetKind != FACE_KIND_OBJECT || !(magnitudeSquared > 0.0f))
        {
            m_FaceAxisSet = false;
            return;
        }
    }

    m_FaceAxisSet = true;
    m_FaceAxisX = -offset.y;
    m_FaceAxisY = -offset.x;
    m_FaceAxisZ = offset.z;

    float const turnSensitivity = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (turnSensitivity > 0.0f)
    {
        double const rescale = 1.0 / (double)turnSensitivity;
        m_FaceAxisX = (float)(rescale * m_FaceAxisX);
        m_FaceAxisY = (float)(rescale * m_FaceAxisY);
    }

    if (!(m_FaceAxisX > -1.0f))
        m_FaceAxisX = -1.0f;
    else if (!(m_FaceAxisX < 1.0f))
        m_FaceAxisX = 1.0f;

    if (!(m_FaceAxisY > -1.0f))
        m_FaceAxisY = -1.0f;
    else if (!(m_FaceAxisY < 1.0f))
        m_FaceAxisY = 1.0f;
}

// Any throttle ends the maneuver.
// Retail: 0x062c9530
void CFaceBehavior::SetThrottle(float throttle)
{
    (void)throttle;
    m_ThrottleRequested = true;
}

// Retail: 0x062c89c0
void CFaceBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const watched = GetWatchedTarget();
    if (watched == nullptr)
        return;
    if (watched->GetID() != leftID)
        return;
    m_TargetWatcher.Set(nullptr);
}

// Retail: 0x062c8a00
IObjRW const* CFaceBehavior::GetTarget()
{
    return GetWatchedTarget();
}

IObjRW* CFaceBehavior::GetWatchedTarget() const
{
    return WatchedObject(m_TargetWatcher);
}
