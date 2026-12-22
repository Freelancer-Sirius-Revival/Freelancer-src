// An NPC guides another ship, usually the player, to a destination.
//
// Declared in GuideBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GuideBehavior.

#include "GuideBehavior.h"
#include "GotoBehavior.h"
#include "BaseFollowerBehavior.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"

#include "Common/AISteer.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstdint>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // In metres, added to the length of a follow offset.
    constexpr double ESCORT_OFFSET_MARGIN = 100.0;
} // namespace

// Retail: 0x062cf230
CGuideBehavior::CGuideBehavior()
    : CBehavior()
    , m_EscortWatcher()
    , m_GuideRange(0.0f)
    , m_StartFollowing(true)
    , m_EscortMaxClearance(0.0f)
    , m_EscortMinClearance(0.0f)
    , m_GuideDestination{}
    , m_ArrivalRadius(0.0f)
    , m_ProgressDelta(0.0f)
    , m_ApproachAngleRad(0.0f)
    , m_GotoDelegate(nullptr)
    , m_FollowDelegate(nullptr)
    , m_GotoOp()
    , m_FollowOp()
    , m_DestinationWatcher()
    , m_SampleInterval(10.0f)
    , m_SampleElapsed(0.0f)
    , m_LastSampleDistance(0.0f)
    , m_ProgressLowThreshold(-10.0f)
    , m_ProgressHighThreshold(10.0f)
    , m_CourseAngleThreshold(PI_FLOAT / 8.0f)
    , m_EscortFollowing(false)
{
}

// Retail: 0x062cf360
CGuideBehavior::~CGuideBehavior()
{
    m_DestinationWatcher.Set(nullptr);
    m_EscortWatcher.Set(nullptr);
}

// Retail: 0x062cf3e0
bool CGuideBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// Retail: 0x062cf3f0
void CGuideBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_GotoDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_GOTO];
    m_FollowDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_FOLLOW];
    (void)m_GotoDelegate->OnApplyDirective(&m_GotoOp);
    m_GotoDelegate->OnEngage();
    (void)m_FollowDelegate->OnApplyDirective(&m_FollowOp);
    CBaseFollowerBehavior* const follow = static_cast<CBaseFollowerBehavior*>(m_FollowDelegate);
    follow->KeepThrottleAndFlyThrough();
    m_FollowDelegate->OnEngage();
    m_GuideDestination = m_GotoOp.Destination;
    m_ArrivalRadius = m_GotoOp.ArrivalRange;
    m_SampleElapsed = 0.0f;
    Vector pos{ 0.0f, 0.0f, 0.0f };
    GetIfacePositionOrZero(&pos, WatchedObject(m_EscortWatcher));
    double const dx = (double)pos.x - m_GuideDestination.x;
    double const dy = (double)pos.y - m_GuideDestination.y;
    double const dz = (double)pos.z - m_GuideDestination.z;
    m_EscortFollowing = m_StartFollowing;
    m_ProgressDelta = 0.0f;
    m_ApproachAngleRad = 0.0f;
    m_LastSampleDistance = (float)std::sqrt((dx * dx + dz * dz) + dy * dy);
}

// Retail: 0x062cf4f0
void CGuideBehavior::OnDisengage()
{
    if (m_GotoDelegate != nullptr)
    {
        m_GotoDelegate->OnDisengage();
        m_GotoDelegate->ReleaseDirectiveTarget();
    }
    if (m_FollowDelegate != nullptr)
    {
        m_FollowDelegate->OnDisengage();
        m_FollowDelegate->ReleaseDirectiveTarget();
    }
    CBehavior::OnDisengage();
}

// Retail: 0x062cf530
int CGuideBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0)
    {
        IObjRW* const lead = WatchedObject(m_EscortWatcher);
        if (lead != nullptr)
        {
            if (IsWithinInterceptRangeOfIface(&m_SysMgr->SelfTarget, lead, m_GuideRange))
                return m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
            return m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_SELECT;
        }
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, pub::AI::DIRECTIVE_RESULT_TARGET_LOST);
    }
    return m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_NOT_READY;
}

// The other ship is the tether object of the goto.
// Retail: 0x062cfc70
bool CGuideBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    pub::AI::CDirectiveGuideOp const* const op = static_cast<pub::AI::CDirectiveGuideOp const*>(directiveOp);
    m_GotoDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_GOTO];
    m_FollowDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_FOLLOW];
    m_GotoOp = op->GotoParams;
    m_FollowOp = op->FollowParams;
    bool result = true;
    unsigned const targetID = (unsigned)m_GotoOp.TargetID;
    IObjRW* const gotoTarget = m_SysMgr->Timers.FindVerifiedObject(&targetID);
    m_DestinationWatcher.Set(gotoTarget);
    m_SampleInterval = op->SampleInterval;
    m_CourseAngleThreshold = op->CourseAngleThreshold;
    m_ProgressHighThreshold = op->ProgressHighThreshold;
    m_ProgressLowThreshold = op->ProgressLowThreshold;
    if (op->GotoParams.TetherObjectID != 0)
    {
        IObjRW* const escort = m_SysMgr->Timers.FindVerifiedObject(&op->GotoParams.TetherObjectID);
        m_EscortWatcher.Set(escort);
        if (WatchedObject(m_EscortWatcher) != nullptr)
        {
            m_EscortMaxClearance = op->GotoParams.TetherNearRange;
            pub::AI::CDirectiveFollowOp const& follow = op->FollowParams;
            double const len = std::sqrt(((double)follow.FollowOffsetX * follow.FollowOffsetX
                                          + (double)follow.FollowOffsetY * follow.FollowOffsetY)
                                         + (double)follow.FollowOffsetZ * follow.FollowOffsetZ);
            if (len > 0.0)
                m_EscortMinClearance = (float)(len + ESCORT_OFFSET_MARGIN);
            else
                m_EscortMinClearance = follow.FollowDistance;
            if (!m_GotoDelegate->OnApplyDirective(&m_GotoOp))
                result = false;
            if (!m_FollowDelegate->OnApplyDirective(&m_FollowOp))
                result = false;
        }
        else
        {
            result = false;
        }
    }
    m_GuideRange = op->GuideRange;
    m_StartFollowing = op->StartFollowing;
    m_StateFlags = (unsigned char)((m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) | (result ? (unsigned)BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED : 0));
    return result;
}

// Retail: 0x062cf300
void CGuideBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const lead = WatchedObject(m_EscortWatcher);
    if (lead == nullptr)
        return;
    if (lead->GetID() == leftID)
        m_EscortWatcher.Set(nullptr);
}

// Retail: 0x062cf2f0
IObjRW const* CGuideBehavior::GetTarget()
{
    return WatchedObject(m_EscortWatcher);
}

void CGuideBehavior::FireGuideEvent(IObjRW* watched, AITarget* self, int eventCode,
                                   float clearance)
{
    unsigned const selfID = self->Iface->GetID();
    unsigned const watchedID = watched->GetID();
    m_BehaviorMgr->NotifyGuideEvent(selfID, watchedID, eventCode, clearance, &m_GuideDestination);
}

bool CGuideBehavior::RefreshGuideDestination()
{
    int const gotoMode = m_GotoOp.GotoKind;
    if (gotoMode == GOTO_KIND_OBJECT)
    {
        IObjRW* const destinationObject = WatchedObject(m_DestinationWatcher);
        if (destinationObject == nullptr)
        {
            m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, pub::AI::DIRECTIVE_RESULT_TARGET_LOST);
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return false;
        }
        Vector destinationPos;
        GetIfacePositionOrZero(&destinationPos, destinationObject);
        m_GuideDestination = destinationPos;
    }
    else if (gotoMode == GOTO_KIND_POINT)
    {
        m_GuideDestination = m_GotoOp.Destination;
    }
    return true;
}

bool CGuideBehavior::SampleEscortProgress(IObjRW* escort, Vector const& escortPos, float dist)
{
    if (!(m_SampleElapsed > m_SampleInterval))
    {
        m_SampleElapsed = m_SampleElapsed + m_DeltaTime;
        return false;
    }

    m_ProgressDelta = m_LastSampleDistance - dist;
    m_SampleElapsed = 0.0f;

    Vector delta;
    delta.x = m_GuideDestination.x - escortPos.x;
    delta.y = m_GuideDestination.y - escortPos.y;
    delta.z = m_GuideDestination.z - escortPos.z;

    Matrix const& rotation = escort->GetTransform().rotation;
    Vector negForward;
    negForward.x = -rotation.e[0][2];
    negForward.y = -rotation.e[1][2];
    negForward.z = -rotation.e[2][2];

    Vector normDelta;
    VecNormalize3(&delta, &normDelta);
    m_ApproachAngleRad = X87AcosF(ClampedDot3(negForward, normDelta));

    m_LastSampleDistance = dist;
    return true;
}

void CGuideBehavior::EvaluateFollowEvents(IObjRW* escort, AITarget* self, float clearance, bool insideRadial)
{
    if (m_ProgressDelta < m_ProgressLowThreshold)
    {
        if (!insideRadial)
            FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_FOLLOW_NEG, clearance);
        m_EscortFollowing = false;
    }
    else if (m_ProgressDelta > m_ProgressHighThreshold)
    {
        if (m_ApproachAngleRad > m_CourseAngleThreshold)
        {
            if (!insideRadial)
                FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_FOLLOW_POS_APP_OFF, clearance);
            m_EscortFollowing = false;
        }
        else
        {
            FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_FOLLOW_POS, clearance);
        }
    }
    else if (clearance < m_EscortMinClearance)
    {
        if (!insideRadial)
            FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_FOLLOW_FLAT, clearance);
        m_EscortFollowing = false;
    }
}

void CGuideBehavior::EvaluateGotoEvents(IObjRW* escort, AITarget* self, float clearance, bool insideRadial, bool leaderIsSelf)
{
    if (leaderIsSelf)
    {
        FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_SELF, clearance);
        return;
    }

    if (m_ProgressDelta < m_ProgressLowThreshold && !insideRadial)
    {
        FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_GOTO_NEG, clearance);
        return;
    }

    bool const madeProgress = (m_ProgressDelta > m_ProgressHighThreshold);
    bool const withinEscortRange = (clearance < m_EscortMaxClearance);
    bool const withinRangeOrUnordered = !(clearance >= m_EscortMaxClearance);

    if (madeProgress)
    {
        if (withinEscortRange)
        {
            if (m_ApproachAngleRad <= m_CourseAngleThreshold)
            {
                FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_GOTO_POS, clearance);
                m_EscortFollowing = true;
            }
        }
        else if (insideRadial)
        {
            FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_SELF, clearance);
        }
    }
    else if (!withinRangeOrUnordered && !insideRadial)
    {
        FireGuideEvent(escort, self, pub::AI::CContentCallback::LEAD_GOTO_FLAT, clearance);
        m_EscortFollowing = true;
    }
}

// Retail: 0x062cf5f0
int CGuideBehavior::Update()
{
    IObjRW* const escort = WatchedObject(m_EscortWatcher);
    if (escort == nullptr)
    {
        m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    AITarget* const self = &m_SysMgr->SelfTarget;

    if (!RefreshGuideDestination())
        return BEHAVIOR_UPDATE_FINISHED;

    m_ArrivalRadius = m_GotoOp.ArrivalRange;

    Vector escortPos;
    GetIfacePositionOrZero(&escortPos, escort);
    float const clearance = (float)GetInterceptClearanceOfIface(self, escort);
    float const radialClearance = (float)GetSignedRadialClearanceToPoint(self, m_GuideDestination);
    float const dist = (float)Distance3(&escortPos, &m_GuideDestination);

    bool const insideRadial = (dist < radialClearance);
    bool leaderIsSelf = false;

    // A ship in the formation of the guide needs no guide.
    if (escort->GetBehaviorID() == BEHAVIOR_FORMATION)
    {
        IObjRW* leader = nullptr;
        escort->GetFormationLeader(leader);
        if (leader != nullptr)
        {
            unsigned const selfID = self->Iface->GetID();
            if (leader->GetID() == selfID)
            {
                m_EscortFollowing = false;
                leaderIsSelf = true;
            }
        }
    }

    if (m_SysMgr->FormationLeaders.IsIDAmongOwnerFormationFollowers(escort->GetID()))
        m_EscortFollowing = false;

    bool const sampled = SampleEscortProgress(escort, escortPos, dist);
    bool skipRadialTermination = false;

    if (m_EscortFollowing)
    {
        if (sampled)
            EvaluateFollowEvents(escort, self, clearance, insideRadial);

        if (m_EscortFollowing)
        {
            m_FollowDelegate->SetDeltaTime(m_DeltaTime);
            m_FollowDelegate->OnUpdate();
        }
        else
        {
            m_FollowDelegate->OnDisengage();
            m_GotoDelegate->OnApplyDirective(&m_GotoOp);
            m_GotoDelegate->OnEngage();
        }
    }
    else
    {
        if (sampled)
            EvaluateGotoEvents(escort, self, clearance, insideRadial, leaderIsSelf);

        if (m_EscortFollowing)
        {
            m_GotoDelegate->OnDisengage();
            m_FollowDelegate->OnApplyDirective(&m_FollowOp);
            m_FollowDelegate->OnEngage();
        }
        else
        {
            m_GotoDelegate->SetDeltaTime(m_DeltaTime);
            if (m_GotoDelegate->OnUpdate() == BEHAVIOR_UPDATE_FINISHED)
                skipRadialTermination = true;
        }
    }

    if (!skipRadialTermination)
    {
        if (!(GetSignedRadialClearanceToPoint(self, m_GuideDestination) <= m_ArrivalRadius))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }
    if (!(GetInterceptClearanceOfIface(self, escort) <= m_GotoOp.TetherNearRange))
    {
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_GUIDE, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
    return BEHAVIOR_UPDATE_FINISHED;
}
