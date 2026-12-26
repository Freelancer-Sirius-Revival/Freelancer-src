// A ship keeps its place in the formation of its leader.
//
// Declared in FormationBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FormationBehavior.

#include "FormationBehavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include "AI/AISteerInternal.h"
#include "Common/DecompExtended.h"

namespace
{
    float s_HostileAttitude = -0.6f;
    float s_FormationJoinRangeSq = 5000.0f * 5000.0f;
    // In metres. The second value is for the cruise engine outside of a trade lane.
    float s_FormationLookAhead = 200.0f;
    float s_FormationCruiseLookAhead = 500.0f;
    // A member of the player's group can lead even if he is hostile.
    bool s_FormationWithHostileGroupMembers = true;

    const DecompExtended::Key FORMATION_KEYS[] = {
        DecompExtended::Float("Formation", "join_range", &s_FormationJoinRangeSq, 5000.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Maximum distance at which a ship can join the formation of its "
                            "target.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Float("Formation", "look_ahead", &s_FormationLookAhead, 200.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Escorts steer towards a point this far ahead of their place in the "
                            "formation. Their own radius is added. Applies outside cruise and in "
                            "trade lanes.")
            .AtLeast(0.0),
        DecompExtended::Float("Formation", "cruise_look_ahead", &s_FormationCruiseLookAhead,
                            500.0f, DecompExtended::SIDE_BOTH, "m",
                            "Same as look_ahead, for escorts that cruise outside a trade lane.")
            .AtLeast(0.0),
        DecompExtended::Float("NPC", "hostile_attitude", &s_HostileAttitude, -0.6f,
                            DecompExtended::SIDE_BOTH, "attitude (-1 to 1)",
                            "Ships with this attitude or a lower one count as hostile when a ship "
                            "chooses a formation leader. This also applies when a capital ship "
                            "looks for hostile ships nearby. All other checks use -0.6.")
            .Range(-1.0, 1.0),
        DecompExtended::Bool("Group", "formation_with_hostile_members",
                           &s_FormationWithHostileGroupMembers, true, DecompExtended::SIDE_CLIENT,
                           "Players can join the formation of a group member even if the "
                           "reputation makes this member hostile. false: they cannot, as in the "
                           "original."),
    };

    DecompExtended::Registration s_FormationKeysRegistration(FORMATION_KEYS);
} // namespace

bool Behavior_IsHostileAttitude(float attitude)
{
    return !(attitude > s_HostileAttitude);
}

// Retail: 0x062cbfe0
CFormationBehavior::CFormationBehavior()
    : CBaseFollowerBehavior()
    , m_StandoffDistance(s_FormationLookAhead)
    , m_CruiseStandoffDistance(s_FormationCruiseLookAhead)
    , m_DirectionSet(false)
    , m_FaceAxis{ 0.0f, 0.0f, 0.0f }
{
    m_LeftTradeLane = false;
    m_InTradeLane = false;
}

// Retail: 0x062cc3b0
void CFormationBehavior::OnEngage()
{
    CBaseFollowerBehavior::OnEngage();
    (void)m_OwnerContext->GetFormationOffset(m_FollowOffset);
    if (m_SysMgr->SelfTarget.Iface->IsPlayer())
    {
        KeepThrottleAndFlyThrough();
    }
    m_DirectionSet = false;
}

// Retail: 0x062cc410
void CFormationBehavior::OnDisengage()
{
    CBaseFollowerBehavior::OnDisengage();
    if (!m_SysMgr->SelfTarget.Iface->IsPlayer())
        return;
    (void)m_SysMgr->FormationLeaders.RequestRelease();
    const WorldObjectID id = m_OwnerContext->GetID();
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// A leader from a Follow directive comes first.
// Retail: 0x062cc030
BehaviorReadiness CFormationBehavior::OnEvaluateReadiness()
{
    BehaviorReadiness result = m_LeaderLeftSystem ? BEHAVIOR_READINESS_WEIGHTED : BEHAVIOR_READINESS_NOT_READY;
    const FormationLeaderState* const rec = &m_SysMgr->FormationLeaders;
    if (rec->GetFollowLeader() != nullptr)
    {
        m_LeadWatcher.Set(nullptr);
    }
    else
    {
        const IObjRW* const formationLeader = rec->GetFormationLeader();
        m_LeadWatcher.Set(formationLeader);
    }
    if (WatchedObject(m_LeadWatcher) != nullptr)
        result = BEHAVIOR_READINESS_WEIGHTED;
    return result;
}

// Whether the target of the ship can be its leader.
// Retail: 0x062cc0d0
EvaluateResult CFormationBehavior::Evaluate()
{
    const IObjInspect* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    (void)owner->GetTarget(target);

    const CShip* const ownShip = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
    const PlayerGroupID ownGroup = (ownShip != nullptr) ? ownShip->GroupID : NO_PLAYER_GROUP_ID;

    if (target == nullptr)
        return EVAL_UNAVAILABLE;
    bool inLane = false;
    (void)owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_UNAVAILABLE;

    if (!MayLead(owner, target))
        return EVAL_UNAVAILABLE;

    const CShip* const targetShip = ObjectCast<CShip>(target->Cobject(), CObject::CLASS_SHIP);
    if (ownShip != nullptr && targetShip != nullptr && targetShip->IsPlayer())
    {
        if (ownGroup == NO_PLAYER_GROUP_ID)
            return EVAL_UNAVAILABLE;
        if (targetShip->GroupID != ownGroup)
            return EVAL_UNAVAILABLE;
    }

    SystemManager* const sys = m_SysMgr;
    const Vector& targetPos = target->GetPosition();
    const Vector& ownPos = sys->SelfTarget.Position();
    if (DistanceSquaredXzy(targetPos, ownPos) > s_FormationJoinRangeSq)
        return EVAL_UNAVAILABLE;

    float attitude = 0.0f;
    (void)target->GetAttitudeTowards(attitude, owner);
    if (!Behavior_IsHostileAttitude(attitude))
        return EVAL_AVAILABLE;
    if (s_FormationWithHostileGroupMembers && ownShip != nullptr && ownShip->IsPlayer() &&
        targetShip != nullptr && targetShip->IsPlayer())
        return EVAL_AVAILABLE;
    return EVAL_UNAVAILABLE;
}

// Retail: 0x062cd630
bool CFormationBehavior::OnApplyDirective(const pub::AI::CBaseOp* directiveOp)
{
    (void)directiveOp;
    m_DirectiveAccepted = true;
    return true;
}

// Retail: 0x062cc990
void CFormationBehavior::SetDirection(const Vector& dir)
{
    const double lenSq = LengthSquaredX87(dir);
    if (lenSq <= 0.0)
    {
        m_DirectionSet = false;
        return;
    }
    m_DirectionSet = true;
    m_FaceAxis = SteeringInputToAxes(dir);
    m_FaceAxis.z = -dir.z;
}

// The ship keeps the speed for its place, and looks at a point ahead of it.
// Retail: 0x062cc470
void CFormationBehavior::UpdateFollowerSteering()
{
    {
        const IObjRW* const directed = m_SysMgr->FormationLeaders.GetFormationLeader();
        m_LeadWatcher.Set(directed);
    }

    const IObjRW* const leader = WatchedObject(m_LeadWatcher);
    if (leader == nullptr)
        return;

    const Matrix leaderBasis = Behavior_GetTransform(leader)->rotation;

    Vector leaderPos;
    GetIfacePositionOrZero(&leaderPos, leader);

    (void)m_OwnerContext->GetFormationOffset(m_FollowOffset);

    Vector leaderFormationOffset{ 0.0f, 0.0f, 0.0f };
    (void)WatchedObject(m_LeadWatcher)->GetFormationOffset(leaderFormationOffset);

    // The place of the leader in the formation is not always its origin.
    Vector leaderOffsetWorld{ 0.0f, 0.0f, 0.0f };
    leaderOffsetWorld = RotateVector(leaderBasis, leaderFormationOffset);
    const Vector anchor = leaderPos - leaderOffsetWorld;

    Vector ownOffsetWorld{ 0.0f, 0.0f, 0.0f };
    ownOffsetWorld = RotateVector(leaderBasis, m_FollowOffset);
    const Vector slotPoint = ownOffsetWorld + anchor;

    const Vector leaderForward = ForwardDirectionOrZero(leader);

    bool cruise = false;
    bool tradeLane = false;
    (void)m_OwnerContext->IsCruiseActive(cruise, tradeLane);
    const float standoff = (cruise && !tradeLane) ? m_CruiseStandoffDistance
                                                    : m_StandoffDistance;

    // Only when both ships point in about the same direction.
    double clearance = 0.0f;
    {
        const Vector ownForward =
            ForwardDirection(m_SysMgr->SelfTarget.Iface->GetTransform().rotation);
        const double facing = DotZyx(ownForward, leaderForward);
        if (facing > 0.0)
        {
            const double reach = (double)m_SysMgr->SelfTarget.Radius() + standoff;
            if (reach >= 0.0)
                clearance = reach;
        }
    }

    // Forward is negative z.
    const Vector adjustedOffset{ m_FollowOffset.x,
                                 m_FollowOffset.y,
                                 (float)((double)m_FollowOffset.z - clearance) };
    Vector adjustedWorld{ 0.0f, 0.0f, 0.0f };
    adjustedWorld = RotateVector(leaderBasis, adjustedOffset);
    const Vector targetPoint = adjustedWorld + anchor;
    m_Face.SetPosition(targetPoint);

    if (m_SysMgr->DamageReactions.IsActive(DAMAGE_ROLL))
        m_Face.AddTurnInput(Vector{ 0.0f, 0.0f, 1.0f });

    if (m_DirectionSet)
    {
        m_Face.SetAxis(m_FaceAxis);
        m_Move.SetDirection(ForwardDirection(m_SysMgr->SelfTarget.Iface->GetTransform().rotation));
    }

    (void)m_Face.Update(m_DeltaTime);
    m_MatchThrottle.SetWatchAndPosition(leader, slotPoint);
    (void)m_MatchThrottle.Update(m_DeltaTime);
}

// Asks for the offset itself, m_FollowOffset can be old.
// Retail: 0x062cc8f0
Vector CFormationBehavior::GetRotatedOffset() const
{
    Vector formationOffsetLocal{ 0.0f, 0.0f, 0.0f };
    (void)m_OwnerContext->GetFormationOffset(formationOffsetLocal);

    const IObjRW* const leader = WatchedObject(m_LeadWatcher);

    const Matrix leaderBasis = Behavior_GetTransform(leader)->rotation;

    return RotateVector(leaderBasis, formationOffsetLocal);
}
