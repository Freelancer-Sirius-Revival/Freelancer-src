// The Strafe behavior: attack runs at a target, flying at it and then veering off to the side to
// a strafe point, over and over.
//
// The class is declared in StrafeBehavior.h. SelectStrafePoint picks the point;
// m_StrafeMode says whether the ship is running at the target or away from it.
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
    // A target faster than this is not strafed.
    constexpr double MAX_STRAFE_TARGET_SPEED = 20.0;

    // OnEngage's turn estimate: the time step of the search, its limit, and the extra seconds
    // of travel added to the turn time.
    constexpr float TURN_ESTIMATE_STEP = 0.1f;
    constexpr double TURN_ESTIMATE_MAX_TIME = 10.0;
    constexpr double TRIGGER_EXTRA_TIME = 1.0;

    // Within this bearing of the target the attack run uses the attack throttle.
    constexpr float ATTACK_THROTTLE_BEARING = PI_FLOAT / 8.0f;

    // The break-off ray starts this many forward extents ahead of the ship and is this long.
    constexpr double RAY_START_EXTENT_SCALE = 1.2;
    constexpr float RAY_LENGTH = 10000.0f;

    // The run-away direction's random spread: inside the target's extent around the direction
    // to the target, outside it around the sideways direction.
    constexpr float RUN_AWAY_INSIDE_SPREAD = PI_FLOAT / 20.0f;
    constexpr float RUN_AWAY_SPREAD = PI_FLOAT / 9.0f;

    // The run-away point's arrival range is the own radius times this.
    constexpr double RUN_AWAY_ARRIVAL_RADIUS_SCALE = 5.0;

    // The attack run aims at the subtarget when the ship's heading is within this cosine of
    // the direction from the subtarget to the target's centre.
    constexpr double SUBTARGET_FACING_COSINE = 0.2;

    // The attack point's arrival range.
    constexpr float ATTACK_ARRIVAL_RANGE = 1.0f;
} // namespace

// Helpers local to this file.
namespace
{
    // SelectStrafePoint's inline normalize: (z*z + y*y) + x*x, the reciprocal kept unrounded,
    // each component rounded once. No zero-length guard.
    void NormalizeInlineX87(Vector& v)
    {
        double const inv = 1.0 / std::sqrt(((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x);
        v.x = (float)(v.x * inv);
        v.y = (float)(v.y * inv);
        v.z = (float)(v.z * inv);
    }

    // The other normalize shape: the vector length's unrounded sqrt((x*x + y*y) + z*z), then
    // the same per-component rounding.
    void NormalizeByVectorLengthX87(Vector& v)
    {
        double const inv = 1.0 / std::sqrt(((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z);
        v.x = (float)(v.x * inv);
        v.y = (float)(v.y * inv);
        v.z = (float)(v.z * inv);
    }

    // The system manager's self record (SelfTarget, an AITarget; see AITargetList.cpp).
    AITarget* SelfRecord(SystemManager* sys)
    {
        return &sys->SelfTarget;
    }
} // namespace

// ----------------------------------------------------------------------------
// The fields before m_Move start at zero; SetContext/OnEngage write each one before a reader
// runs.
// ----------------------------------------------------------------------------
// Retail: 0x062c9540
CStrafeBehavior::CStrafeBehavior(int typeID)
    : CBehavior(typeID)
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

// The m_Face and m_Move watcher releases are their member destructors; ~CBehavior chains
// after.
// Retail: 0x062c95e0
CStrafeBehavior::~CStrafeBehavior()
{
}

// ----------------------------------------------------------------------------
// The ideas get the raw owner/sys arguments, m_Face first.
// ----------------------------------------------------------------------------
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

// Validate the order's target here. Each tick uses the target manager's current selection.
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
                // Target speed at most MAX_STRAFE_TARGET_SPEED; unordered takes it too.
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
    if (m_Disabled != 0)
    {
        m_Readiness = BEHAVIOR_READINESS_DISABLED;
        return BEHAVIOR_READINESS_DISABLED;
    }
    m_Readiness = result;
    return result;
}

// Estimate the distance needed to turn through a right angle, with an extra second of travel.
// Retail: 0x062ca1e0
void CStrafeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    IObjInspect const* const owner = m_OwnerContext;
    SystemManager* const sys = m_SysMgr;

    // step starts at TURN_ESTIMATE_STEP and grows by it after each call; the
    // TURN_ESTIMATE_MAX_TIME bound is tested before the result against pi/2.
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

    // The engine speed, times (step + TRIGGER_EXTRA_TIME).
    float const speed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
    m_TriggerRange = (float)((double)speed * ((double)step + TRIGGER_EXTRA_TIME));

    Vector extentMin{ 0.0f, 0.0f, 0.0f };
    Vector extentMax{ 0.0f, 0.0f, 0.0f };
    (void)sys->OwnerObject()->GetArchetypeExtents(extentMin, extentMax);
    m_ForwardExtent = extentMin.z;

    Transform const& xform = sys->SelfTarget.Iface->GetTransform();
    Vector const column2 = MatrixColumn2(xform.rotation);
    m_StrafeDir = Vector{ -column2.x, -column2.y, -column2.z };

    // The personality's StrafeParams.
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

// Use the first ray hit to judge when to break off, falling back to the target distance.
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

    // Needs OBJ_FIGHTER / OBJ_FREIGHTER / OBJ_GUNBOAT clear on the target and set on the self
    // record, and target speed at most MAX_STRAFE_TARGET_SPEED (unordered continues); otherwise
    // BEHAVIOR_UPDATE_ABORTED.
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
        // m_Move's throttle by the unrounded bearing to the target, split at
        // ATTACK_THROTTLE_BEARING (>= and unordered take m_TurnThrottle).
        double const bearing = BearingAngleToIface(m_OwnerContext, target);
        if (bearing < (double)ATTACK_THROTTLE_BEARING)
            m_Move.SetThrottle(m_AttackThrottle);
        else
            m_Move.SetThrottle(m_TurnThrottle);

        // ahead = transform * (0, 0, m_ForwardExtent * RAY_START_EXTENT_SCALE).
        Vector const local{ 0.0f, 0.0f,
                            (float)((double)m_ForwardExtent * RAY_START_EXTENT_SCALE) };
        Transform const& xform = sys->SelfTarget.Iface->GetTransform();
        Vector ahead{ 0.0f, 0.0f, 0.0f };
        Acquire3DMathEngine()->TransformXform(ahead, xform, local);

        // Cast from ahead of the ship along its heading (the negated z column).
        Matrix const& orientation = sys->SelfTarget.Iface->GetOrientation();
        Vector const column2 = MatrixColumn2(orientation);
        Vector const heading{ -column2.x, -column2.y, -column2.z };
        Vector const reach{ heading.x * RAY_LENGTH, heading.y * RAY_LENGTH, heading.z * RAY_LENGTH };
        Vector const rayEnd{ ahead.x + reach.x, ahead.y + reach.y, ahead.z + reach.z };

        // The PhySys system id via the manager's object database; one hit at most.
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

        // The fast length of the unrounded squared length; >= skips.
        double const gapSq = ((double)gap.z * gap.z + (double)gap.y * gap.y)
                           + (double)gap.x * gap.x;
        double const gapLength = CmnAiSteer::InlineFastLength(gapSq);
        if (gapLength < m_TriggerRange)
            SelectStrafePoint(STRAFE_MODE_RUN_AWAY, target);
        result = BEHAVIOR_UPDATE_BUSY;
    }
    else if (m_StrafeMode == STRAFE_MODE_RUN_AWAY)
    {
        // toward = (targetPos - selfPos) / fast length; only the length is stored to float.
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

        // Only a strictly negative facing dot continues.
        Matrix const& orientation = sys->SelfTarget.Iface->GetOrientation();
        Vector const column2 = MatrixColumn2(orientation);
        Vector const heading{ -column2.x, -column2.y, -column2.z };
        double const facing = ((double)heading.z * toward.z
                               + (double)heading.y * toward.y)
                            + (double)heading.x * toward.x;
        if (facing < 0.0)
        {
            // The target's extent + m_StrafeDistance, strictly less than length.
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

// ----------------------------------------------------------------------------
// m_SysMgr, the watched object and the sub-object centre receiver must not be null.
// ----------------------------------------------------------------------------
// Retail: 0x062c9810
void CStrafeBehavior::SelectStrafePoint(StrafeMode mode, IObjInspect const* target)
{
    SystemManager* const sys = m_SysMgr;

    if (mode == STRAFE_MODE_RUN_AWAY)
    {
        // This ship (the system manager's owner object).
        Vector const selfPos = sys->OwnerObject()->GetPosition();

        Vector const targetPos = target->GetPosition();

        // max(physical radius, atmosphere range).
        float const targetExtent = Behavior_GetObjectExtent(target);

        Vector const delta{ selfPos.x - targetPos.x, selfPos.y - targetPos.y, selfPos.z - targetPos.z };

        // Summed in double and rounded once; the float copy seeds the fast inverse square root.
        float const deltaLenSq =
            (float)(((double)delta.z * delta.z + (double)delta.y * delta.y) + (double)delta.x * delta.x);

        Vector toTarget{ targetPos.x - selfPos.x, targetPos.y - selfPos.y, targetPos.z - selfPos.z };
        NormalizeInlineX87(toTarget);

        // Fast length, compared unrounded.
        double const distance = CmnAiSteer::InlineFastLength(deltaLenSq);

        // >= and unordered take the else arm.
        if (distance < targetExtent)
        {
            m_StrafeDir = RandomSphereConstrainedRange(toTarget, 0.0f, RUN_AWAY_INSIDE_SPREAD);
        }
        else
        {
            // cross(toTarget, (0,1,0)) with the multiplications by 1 left out and the ones by
            // 0.0f kept.
            m_StrafeDir = Vector{ toTarget.y * 0.0f - toTarget.z,
                                  toTarget.z * 0.0f - toTarget.x * 0.0f,
                                  toTarget.x - toTarget.y * 0.0f };
            NormalizeByVectorLengthX87(m_StrafeDir);
            m_StrafeDir = RandomSphereConstrainedRange(m_StrafeDir, 0.0f, RUN_AWAY_SPREAD);
        }

        // Flatten to the horizontal plane and renormalise.
        m_StrafeDir.y = 0.0f;
        NormalizeByVectorLengthX87(m_StrafeDir);

        m_StrafePoint = Vector{ selfPos.x + m_StrafeDir.x * m_StrafeDistance,
                                selfPos.y + m_StrafeDir.y * m_StrafeDistance,
                                selfPos.z + m_StrafeDir.z * m_StrafeDistance };

        m_Move.SetPosition(m_StrafePoint);
        m_Face.SetPosition(m_StrafePoint);

        sys->SelfTarget.RefreshPos();

        // Computed in double, rounded once.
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

        // This ship's own interface (SelfTarget.Iface).
        IObjInspect const* const selfExternal = sys->SelfTarget.Iface;
        unsigned short subtargetID = 0;
        selfExternal->GetSubtarget(subtargetID);

        if (subtargetID != SUBOBJ_ID_NONE)
        {
            // Asks a second time and uses the second answer.
            unsigned short subtargetIDAgain = 0;
            selfExternal->GetSubtarget(subtargetIDAgain);

            // Non-zero skips.
            Vector subCenter{ 0.0f, 0.0f, 0.0f };
            int const subCenterFailed =
                sys->OwnerObject()->GetSubObjCenterOfMass(subtargetIDAgain, subCenter);

            if (subCenterFailed == 0)
            {
                // From the subtarget centre to the target's centre of mass.
                Vector const targetCoM = target->GetCenterOfMass();
                Vector toward{ targetCoM.x - subCenter.x, targetCoM.y - subCenter.y, targetCoM.z - subCenter.z };
                NormalizeInlineX87(toward);

                Transform const& selfXform = selfExternal->GetTransform();
                Vector const column2 = MatrixColumn2(selfXform.rotation);
                Vector heading{ 0.0f, 0.0f, 0.0f };
                heading = -column2;

                // Summed in double against SUBTARGET_FACING_COSINE; only strictly greater aims
                // at the subtarget.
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
