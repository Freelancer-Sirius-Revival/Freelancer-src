// A ship follows another one at a distance or at a fixed offset.
//
// Declared in FollowBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FollowBehavior.

#include "FollowBehavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/AISteer.h"
#include "Common/DecompExtended.h"
#include "Common/SystemManager.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // In metres. Within the length of the offset and this margin the ship looks ahead of the point.
    constexpr double OFFSET_FACE_MARGIN = 100.0;

    // In m/s. A slower leader has stopped.
    constexpr double LEADER_STOPPED_SPEED = 1.0;

    // [Fixes] follow_engage_range.
    bool s_FixFollowEngageRange = false;

    const DecompExtended::Key FOLLOW_KEYS[] = {
        DecompExtended::Bool("Fixes", "follow_engage_range", &s_FixFollowEngageRange, false,
                             DecompExtended::SIDE_SERVER,
                             "Value 5 of a Follow directive in a mission sets the distance from the "
                             "leader within which the ship can fight and evade. In mission 2 the "
                             "escorts fight up to 50 km away from the player. Off, as in the "
                             "original, the distance is 400 m."),
    };

    DecompExtended::Registration s_FollowKeysRegistration(FOLLOW_KEYS);
} // namespace

// Retail: 0x062ccaf0
CFollowBehavior::CFollowBehavior()
    : CBaseFollowerBehavior()
    , m_FollowDistance(150.0f)
    , m_LeaderInRange(true)
    , m_OffsetDistance(0.0f)
    , m_LeadClearanceScale(2.0f)
    , m_EngageRange(400.0f)
    , m_FollowRangeBias(100.0f)
{
    m_InTradeLane = false;
    m_LeftTradeLane = false;
    m_FollowOffset = {0.0f, 0.0f, 0.0f};
    m_LeaderLeftSystem = false;
}

// Retail: 0x062ccc80
void CFollowBehavior::OnEngage()
{
    CBaseFollowerBehavior::OnEngage();
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    (void)ObjAffectOf(lead)->AddFollowFollower(m_OwnerContext);
    m_SysMgr->FormationLeaders.SetFollowLeader(
        WatchedObject(m_LeadWatcher));
}

// Retail: 0x062ccce0
void CFollowBehavior::OnDisengage()
{
    CBaseFollowerBehavior::OnDisengage();
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    (void)ObjAffectOf(lead)->RemoveFollowFollower(m_OwnerContext);
    m_SysMgr->FormationLeaders.SetFollowLeader(nullptr);
}

// Far away from the leader no other behavior can take over.
// Retail: 0x062ccb70
int CFollowBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    IObjRW const* const lead = WatchedObject(m_LeadWatcher);
    if (!m_DirectiveAccepted || lead == nullptr)
    {
        return BEHAVIOR_READINESS_NOT_READY;
    }
    if (IsWithinInterceptRangeOfIface(&m_SysMgr->SelfTarget, lead, m_EngageRange))
        return BEHAVIOR_READINESS_WEIGHTED;
    return BEHAVIOR_READINESS_SELECT;
}

// Retail: 0x062ccc10
EvaluateResult CFollowBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjRW* target = nullptr;
    (void)m_OwnerContext->GetTarget(target);
    if (target == nullptr)
        return EVAL_UNAVAILABLE;
    bool inLane = false;
    (void)m_OwnerContext->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_UNAVAILABLE;
    if ((GetObjectTypeOrZero(target) & OBJ_SHIP_MASK) != 0)
        return EVAL_AVAILABLE;
    return EVAL_UNAVAILABLE;
}

// Retail: 0x062cd3d0
bool CFollowBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    if (directiveOp != nullptr)
    {
        pub::AI::CDirectiveFollowOp const* const op = static_cast<pub::AI::CDirectiveFollowOp const*>(directiveOp);

        IObjRW const* const candidate = m_SysMgr->TargetList.FindVerifiedObject(op->TargetID);
        m_LeadWatcher.Set(candidate);

        if (WatchedObject(m_LeadWatcher) != nullptr)
        {
            m_FollowOffset.x = op->FollowOffsetX;
            m_FollowOffset.y = op->FollowOffsetY;
            m_FollowOffset.z = op->FollowOffsetZ;
            m_OffsetDistance = (float)std::sqrt(
                ((double)m_FollowOffset.x * m_FollowOffset.x
                 + (double)m_FollowOffset.y * m_FollowOffset.y)
                + (double)m_FollowOffset.z * m_FollowOffset.z);
            m_FollowDistance = op->FollowDistance;
            // Freelancer 1.1 does not read the range here. [Fixes] follow_engage_range does. A
            // client gets 0 from the server.
            if (s_FixFollowEngageRange && op->EngageRange > 0.0f)
                m_EngageRange = op->EngageRange;

            (void)ObjAffectOf(m_OwnerContext)->SetFollowOffset(m_FollowOffset);

            m_SysMgr->FormationLeaders.SetFollowLeader(
                WatchedObject(m_LeadWatcher));

            m_DirectiveAccepted = true;
            return true;
        }

        // For a leader that does not exist.
        m_EngageRange = op->EngageRange;
    }

    m_DirectiveAccepted = false;
    return false;
}

// Reports when the leader comes into range or leaves it.
void CFollowBehavior::UpdateInterceptEngageState()
{
    bool const inRange = IsWithinInterceptRangeOfIface(
        &m_SysMgr->SelfTarget, WatchedObject(m_LeadWatcher),
        m_FollowRangeBias + m_FollowDistance);

    if (inRange)
    {
        if (m_LeaderInRange)
            return;
        m_LeaderInRange = true;
        IObjRW const* const leader = WatchedObject(m_LeadWatcher);
        unsigned const ownID = m_SysMgr->SelfTarget.Iface->GetID();
        float const range = m_FollowRangeBias + m_FollowDistance;
        unsigned const leaderID = leader->GetID();
        (void)m_BehaviorMgr->NotifyFollowEvent(ownID, leaderID,
                                                pub::AI::CContentCallback::FOLLOW_ENTER_RANGE, range);
        return;
    }

    if (!m_LeaderInRange)
        return;
    m_LeaderInRange = false;
    IObjRW const* const leader = WatchedObject(m_LeadWatcher);
    unsigned const ownID = m_SysMgr->SelfTarget.Iface->GetID();
    unsigned const leaderID = leader->GetID();
    (void)m_BehaviorMgr->NotifyFollowEvent(ownID, leaderID,
                                            pub::AI::CContentCallback::FOLLOW_LEAVE_RANGE,
                                            m_FollowDistance);
}

// Retail: 0x062ccd30
void CFollowBehavior::UpdateFollowerSteering()
{
    if (WatchedObject(m_LeadWatcher) == nullptr)
        return;

    Matrix leaderBasis = Behavior_GetTransform(WatchedObject(m_LeadWatcher))->rotation;
    float const followDistance = m_FollowDistance;

    Vector leaderPos;
    GetIfacePositionOrZero(&leaderPos, WatchedObject(m_LeadWatcher));

    Transform followTransform;
    TransformSetIdentity(followTransform);

    // A very small offset also counts, its square in double does not become 0.
    double const offX = m_FollowOffset.x;
    double const offY = m_FollowOffset.y;
    double const offZ = m_FollowOffset.z;
    bool const hasOffset = offX * offX > 0.0 || offY * offY > 0.0 || offZ * offZ > 0.0;

    Vector targetPoint;

    bool const generated =
        !hasOffset &&
        WatchedObject(m_LeadWatcher)->GenerateFollowOffset(m_OwnerContext, followTransform);

    if (generated)
    {
        targetPoint = followTransform.translation;
        leaderBasis = followTransform.rotation;
    }
    else
    {
        Vector const rotated = RotateVector(leaderBasis, m_FollowOffset);
        targetPoint = rotated + leaderPos;
    }

    bool updateMatchThrottle = true;

    UpdateInterceptEngageState();

    if (!generated && !hasOffset)
    {
        m_MatchThrottle.SetWatchAndDistance(WatchedObject(m_LeadWatcher), followDistance);
        m_Face.SetWatchObject(WatchedObject(m_LeadWatcher));
    }
    else
    {
        m_MatchThrottle.SetWatchAndPosition(WatchedObject(m_LeadWatcher), targetPoint);

        double const clearance = GetInterceptClearanceOfIface(
            &m_SysMgr->SelfTarget, WatchedObject(m_LeadWatcher));
        if (clearance >= (double)m_OffsetDistance + OFFSET_FACE_MARGIN)
        {
            m_Face.SetPosition(targetPoint);
        }
        else
        {
            double const leaderSpeed = GetIfaceSpeed(WatchedObject(m_LeadWatcher));
            float weight = (float)leaderSpeed;
            if (leaderSpeed < LEADER_STOPPED_SPEED)
            {
                weight = 1.0f;
                updateMatchThrottle = false;
                m_MatchThrottle.SetKeepThrottleOnCommit(0);
                m_MatchThrottle.Commit();
                m_MatchThrottle.SetKeepThrottleOnCommit(m_KeepThrottleOnCommit);
            }

            Vector const forward{ leaderBasis.e[0][2], leaderBasis.e[1][2], leaderBasis.e[2][2] };

            Vector const& ownPos = m_SysMgr->SelfTarget.Position();
            Vector const delta{ ownPos.x - targetPoint.x,
                                ownPos.y - targetPoint.y,
                                ownPos.z - targetPoint.z };
            Vector projected;
            Vector const* const projectedOut = VecCosineProject3(&projected, &delta, &forward);

            double const PX = projectedOut->x;
            double const PY = projectedOut->y;
            double const PZ = projectedOut->z;
            float projectedDistance = (float)std::sqrt((PX * PX + PY * PY) + PZ * PZ);
            if (projectedDistance < 0.0f)
                projectedDistance = 0.0f;

            // The rounding of x and y before the sum reaches the physics.
            double const lookAhead =
                ((double)weight * m_LeadClearanceScale + m_SysMgr->SelfTarget.Radius()) + projectedDistance;
            float const productX = (float)(-(double)forward.x * lookAhead);
            float const productY = (float)(-(double)forward.y * lookAhead);
            double const productZ = -(double)forward.z * lookAhead;
            Vector const aim{ productX + targetPoint.x,
                              productY + targetPoint.y,
                              (float)(productZ + targetPoint.z) };
            m_Face.SetPosition(aim);
        }
    }

    if (updateMatchThrottle)
        (void)m_MatchThrottle.Update(m_DeltaTime);

    (void)GetInterceptClearanceOfIface(&m_SysMgr->SelfTarget,
                                       WatchedObject(m_LeadWatcher));
    (void)m_Face.Update(m_DeltaTime);
}

// Retail: 0x062cd4c0
Vector CFollowBehavior::GetRotatedOffset() const
{

    Transform const* const leaderXform = Behavior_GetTransform(WatchedObject(m_LeadWatcher));

    return RotateVector(leaderXform->rotation, m_FollowOffset);
}
