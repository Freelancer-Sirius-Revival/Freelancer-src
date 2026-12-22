// A ship attacks a large and slow target in runs, and flies away to the side after each one.
//
// Declared in StrafeBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class StrafeBehavior.

#include "StrafeBehavior.h"

#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "AI/Behavior.h"
#include "Common/AISteer.h"
#include "Common/IObjDB.h"
#include "Common/Universe.h"
#include "Common/PhySys.h"
#include "X86Math/X86Math.h"
#include "AI/AISteerInternal.h"

#include <cmath>

// Constants local to this file.
namespace
{
    // In m/s.
    constexpr double MAX_STRAFE_TARGET_SPEED = 20.0;

    // In seconds.
    constexpr float TURN_ESTIMATE_STEP = 0.1f;
    constexpr double TURN_ESTIMATE_MAX_TIME = 10.0;
    constexpr double TRIGGER_EXTRA_TIME = 1.0;

    // In radians.
    constexpr float ATTACK_THROTTLE_BEARING = PI_FLOAT / 8.0f;

    // RAY_LENGTH is in metres.
    constexpr double RAY_START_EXTENT_SCALE = 1.2;
    constexpr float RAY_LENGTH = 10000.0f;

    // In radians.
    constexpr float RUN_AWAY_INSIDE_SPREAD = PI_FLOAT / 20.0f;
    constexpr float RUN_AWAY_SPREAD = PI_FLOAT / 9.0f;

    constexpr double RUN_AWAY_ARRIVAL_RADIUS_SCALE = 5.0;

    // The subtarget is the aim only if it is on the near side of the target.
    constexpr double SUBTARGET_FACING_COSINE = 0.2;

    // In metres.
    constexpr float ATTACK_ARRIVAL_RANGE = 1.0f;
} // namespace

// Helpers local to this file.
namespace
{
    void NormalizeInlineX87(Vector& v)
    {
        double const inv = 1.0 / std::sqrt(((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x);
        v.x = (float)(v.x * inv);
        v.y = (float)(v.y * inv);
        v.z = (float)(v.z * inv);
    }

    void NormalizeByVectorLengthX87(Vector& v)
    {
        double const inv = 1.0 / std::sqrt(((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z);
        v.x = (float)(v.x * inv);
        v.y = (float)(v.y * inv);
        v.z = (float)(v.z * inv);
    }

    AITarget* SelfRecord(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }
} // namespace

// Retail: 0x062c9540
CStrafeBehavior::CStrafeBehavior()
    : CBehavior()
    , m_TriggerRange(0.0f)
    , m_StrafeDistance(0.0f)
    , m_StrafeDir{}
    , m_ForwardExtent(0.0f)
    , m_StrafeMode(STRAFE_MODE_START)
    , m_StrafePoint{}
    , m_AttackThrottle(0.0f)
    , m_TurnThrottle(0.0f)
    , m_Move()
    , m_Face()
    , m_Afterburner()
{
}

// Retail: 0x062c95e0
CStrafeBehavior::~CStrafeBehavior()
{
}

// Retail: 0x062c9660
bool CStrafeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (!ok)
        return false;
    m_Face.SetContext(owner, sys, manager);
    m_Move.SetContext(owner, sys, manager);
    m_Afterburner.SetContext(owner, sys, manager);
    m_StrafeMode = STRAFE_MODE_START;
    return ok;
}

// The target of the directive is only tested, each update takes the one of the TargetManager.
// Retail: 0x062c96e0
bool CStrafeBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    if (directiveOp != nullptr)
    {
        unsigned const* const opTarget = &static_cast<pub::AI::CDirectiveStrafeOp const*>(directiveOp)->TargetID;
        if (m_SysMgr->Timers.FindVerifiedObject(opTarget) != nullptr)
        {
            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return true;
        }
    }
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// Retail: 0x062c9720
int CStrafeBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    SystemManager* const sys = m_SysMgr;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;
    if (!sys->FormationLeaders.FollowerDirectiveGateA())
    {
        IObjRW* const target = sys->Targeting.GetTarget();
        if (target != nullptr &&
            (GetObjectTypeOrZero(target) & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) == 0)
        {
            if ((SelfRecord(sys)->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) != 0)
            {
                Vector const velocity = target->GetVelocity();
                double const speedSq =
                    ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
                    (double)velocity.z * velocity.z;
                if (!(speedSq > MAX_STRAFE_TARGET_SPEED * MAX_STRAFE_TARGET_SPEED))
                {
                    result = BEHAVIOR_READINESS_WEIGHTED;
                }
            }
        }
    }
    if (m_Disabled)
    {
        return BEHAVIOR_READINESS_DISABLED;
    }
    return result;
}

// Retail: 0x062ca1e0
void CStrafeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    IObjInspect const* const owner = m_OwnerContext;
    SystemManager* const sys = m_SysMgr;

    // The time to turn by 90 degrees.
    float step = TURN_ESTIMATE_STEP;
    float angular = 0.0f;
    for (;;)
    {
        angular = Behavior_GetAngularDistanceTravelled(owner, 1.0f, 0.0f, 0.0f, step);
        double const next = (double)step + (double)TURN_ESTIMATE_STEP;
        step = (float)next;
        if (next > TURN_ESTIMATE_MAX_TIME)
            break;
        if (!((double)angular < (double)HALF_PI_FLOAT || (double)angular == (double)HALF_PI_FLOAT))
            break;
    }

    // The way of the ship in that time and one more second.
    float const speed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
    m_TriggerRange = (float)((double)speed * ((double)step + TRIGGER_EXTRA_TIME));

    Vector extentMin{ 0.0f, 0.0f, 0.0f };
    Vector extentMax{ 0.0f, 0.0f, 0.0f };
    (void)sys->OwnerObject()->GetArchetypeExtents(extentMin, extentMax);
    m_ForwardExtent = extentMin.z;

    Transform const& xform = sys->SelfTarget.Iface->GetTransform();
    Vector const column2 = MatrixColumn2(xform.rotation);
    m_StrafeDir = Vector{ -column2.x, -column2.y, -column2.z };

    pub::AI::Personality::StrafeUseStruct const& params = sys->PersonalityData.StrafeParams;
    m_StrafeDistance = params.StrafeRunAwayDistance;
    m_AttackThrottle = params.StrafeAttackThrottle;
    m_TurnThrottle = params.StrafeTurnThrottle;
    m_StrafeMode = STRAFE_MODE_START;
}

// Retail: 0x062ca310
void CStrafeBehavior::OnDisengage()
{
    m_Move.PublishTargetID(0);
    m_Move.Commit();
    m_Face.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();
}

// Retail: 0x062c9d20
int CStrafeBehavior::OnUpdate()
{
    SystemManager* const sys = m_SysMgr;

    IObjRW* const target = sys->Targeting.GetTarget();
    if (target == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    m_Move.PublishTargetID(target->GetID());

    if ((GetObjectTypeOrZero(target) & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) != 0 ||
        (SelfRecord(sys)->GetFlags() & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT)) == 0)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    {
        Vector const velocity = target->GetVelocity();
        double const speedSq =
            ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
            (double)velocity.z * velocity.z;
        if (speedSq > MAX_STRAFE_TARGET_SPEED * MAX_STRAFE_TARGET_SPEED)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
    }

    AITarget* const self = SelfRecord(sys);
    int result = BEHAVIOR_UPDATE_RUNNING;
    self->RefreshPos();
    Vector const& selfPos = self->CachedPos;

    if (m_StrafeMode == STRAFE_MODE_ATTACK)
    {
        double const bearing = BearingAngleToIface(m_OwnerContext, target);
        if (bearing < (double)ATTACK_THROTTLE_BEARING)
            m_Move.SetThrottle(m_AttackThrottle);
        else
            m_Move.SetThrottle(m_TurnThrottle);

        Vector const local{ 0.0f, 0.0f,
                            (float)((double)m_ForwardExtent * RAY_START_EXTENT_SCALE) };
        Transform const& xform = sys->SelfTarget.Iface->GetTransform();
        Vector ahead{ 0.0f, 0.0f, 0.0f };
        ahead = TransformPoint(xform, local);

        Matrix const& orientation = sys->SelfTarget.Iface->GetOrientation();
        Vector const column2 = MatrixColumn2(orientation);
        Vector const heading{ -column2.x, -column2.y, -column2.z };
        Vector const reach{ heading.x * RAY_LENGTH, heading.y * RAY_LENGTH, heading.z * RAY_LENGTH };
        Vector const rayEnd{ ahead.x + reach.x, ahead.y + reach.y, ahead.z + reach.z };

        IBehaviorManager* const manager = sys->Owner;
        Universe::ISystem const* const system = manager->GetObjectDB()->GetZoneDB();
        PhySys::RayHit hit;
        int const hitCount = PhySys::FindRayCollisions(system->GetID(), ahead, rayEnd, &hit, 1);

        Vector gap{ 0.0f, 0.0f, 0.0f };
        if (hitCount > 0)
        {
            gap = Vector{ ahead.x - hit.Point.x, ahead.y - hit.Point.y, ahead.z - hit.Point.z };
        }
        else
        {
            Vector const& targetPos = target->GetPosition();
            gap = Vector{ selfPos.x - targetPos.x, selfPos.y - targetPos.y, selfPos.z - targetPos.z };
        }

        double const gapSq = ((double)gap.z * gap.z + (double)gap.y * gap.y)
                           + (double)gap.x * gap.x;
        double const gapLength = CmnAiSteer::InlineFastLength(gapSq);
        if (gapLength < m_TriggerRange)
            SelectStrafePoint(STRAFE_MODE_RUN_AWAY, target);
        result = BEHAVIOR_UPDATE_BUSY;
    }
    else if (m_StrafeMode == STRAFE_MODE_RUN_AWAY)
    {
        Vector const& targetPos = target->GetPosition();
        Vector toward{ targetPos.x - selfPos.x, targetPos.y - selfPos.y, targetPos.z - selfPos.z };
        double const towardSq = ((double)toward.z * toward.z
                                 + (double)toward.y * toward.y)
                              + (double)toward.x * toward.x;
        float const length = (float)CmnAiSteer::InlineFastLength(towardSq);
        double const inv = 1.0 / (double)length;
        toward.x = (float)(toward.x * inv);
        toward.y = (float)(toward.y * inv);
        toward.z = (float)(toward.z * inv);

        // The target is behind the ship.
        Matrix const& orientation = sys->SelfTarget.Iface->GetOrientation();
        Vector const column2 = MatrixColumn2(orientation);
        Vector const heading{ -column2.x, -column2.y, -column2.z };
        double const facing = ((double)heading.z * toward.z
                               + (double)heading.y * toward.y)
                            + (double)heading.x * toward.x;
        if (facing < 0.0)
        {
            double const reach = (double)Behavior_GetObjectExtent(target) +
                                 (double)m_StrafeDistance;
            if (reach < (double)length)
                SelectStrafePoint(STRAFE_MODE_ATTACK, target);
        }
    }
    else if (m_StrafeMode == STRAFE_MODE_START)
    {
        SelectStrafePoint(STRAFE_MODE_ATTACK, target);
    }

    (void)m_Move.Update(m_DeltaTime);
    (void)m_Face.Update(m_DeltaTime);
    m_UpdateResult = result;
    return result;
}

// Retail: 0x062c9810
void CStrafeBehavior::SelectStrafePoint(StrafeMode mode, IObjInspect const* target)
{
    SystemManager* const sys = m_SysMgr;

    if (mode == STRAFE_MODE_RUN_AWAY)
    {
        Vector const selfPos = sys->OwnerObject()->GetPosition();

        Vector const targetPos = target->GetPosition();

        float const targetExtent = Behavior_GetObjectExtent(target);

        Vector const delta{ selfPos.x - targetPos.x, selfPos.y - targetPos.y, selfPos.z - targetPos.z };

        float const deltaLenSq =
            (float)(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);

        Vector toTarget{ targetPos.x - selfPos.x, targetPos.y - selfPos.y, targetPos.z - selfPos.z };
        NormalizeInlineX87(toTarget);

        double const distance = CmnAiSteer::InlineFastLength(deltaLenSq);

        // Within the extent of the target the ship flies on past it.
        if (distance < targetExtent)
        {
            m_StrafeDir = RandomSphereConstrainedRange(toTarget, 0.0f, RUN_AWAY_INSIDE_SPREAD);
        }
        else
        {
            // The direction to the side.
            m_StrafeDir = Vector{ toTarget.y * 0.0f - toTarget.z,
                                  toTarget.z * 0.0f - toTarget.x * 0.0f,
                                  toTarget.x - toTarget.y * 0.0f };
            NormalizeByVectorLengthX87(m_StrafeDir);
            m_StrafeDir = RandomSphereConstrainedRange(m_StrafeDir, 0.0f, RUN_AWAY_SPREAD);
        }

        // Stays at the same height.
        m_StrafeDir.y = 0.0f;
        NormalizeByVectorLengthX87(m_StrafeDir);

        m_StrafePoint = Vector{ selfPos.x + m_StrafeDir.x * m_StrafeDistance,
                                selfPos.y + m_StrafeDir.y * m_StrafeDistance,
                                selfPos.z + m_StrafeDir.z * m_StrafeDistance };

        m_Move.SetPosition(m_StrafePoint);
        m_Face.SetPosition(m_StrafePoint);

        sys->SelfTarget.RefreshPos();

        m_Move.SetArrivalRange(
            (float)((double)sys->SelfTarget.CachedRadius * RUN_AWAY_ARRIVAL_RADIUS_SCALE));

        m_StrafeMode = mode;
        return;
    }

    if (mode == STRAFE_MODE_ATTACK)
    {
        Vector targetPos{ 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&targetPos, const_cast<IObjInspect*>(target));
        m_StrafePoint = targetPos;

        IObjInspect const* const selfExternal = sys->SelfTarget.Iface;
        unsigned short subtargetID = 0;
        selfExternal->GetSubtarget(subtargetID);

        if (subtargetID != SUBOBJ_ID_NONE)
        {
            Vector subCenter{ 0.0f, 0.0f, 0.0f };
            int const subCenterFailed =
                target->GetSubObjCenterOfMass(subtargetID, subCenter);

            if (subCenterFailed == 0)
            {
                // From the subtarget to the centre: along the heading for a part on the near side.
                Vector const targetCoM = target->GetCenterOfMass();
                Vector toward{ targetCoM.x - subCenter.x, targetCoM.y - subCenter.y, targetCoM.z - subCenter.z };
                NormalizeInlineX87(toward);

                Transform const& selfXform = selfExternal->GetTransform();
                Vector const column2 = MatrixColumn2(selfXform.rotation);
                Vector heading{ 0.0f, 0.0f, 0.0f };
                heading = -column2;

                double const facing =
                    ((double)heading.z * toward.z + (double)heading.y * toward.y) + (double)heading.x * toward.x;
                if (facing > SUBTARGET_FACING_COSINE)
                    m_StrafePoint = subCenter;
            }
        }

        m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
        m_Move.SetArrivalRange(ATTACK_ARRIVAL_RANGE);
        m_Move.SetPosition(m_StrafePoint);
        m_Face.SetPosition(m_StrafePoint);
    }

    m_StrafeMode = mode;
}
