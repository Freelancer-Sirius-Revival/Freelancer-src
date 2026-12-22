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

float g_BehaviorHostileAttitude = -0.6f;

// Variables local to this file.
namespace
{
    float s_FormationJoinRangeSq = 5000.0f * 5000.0f;
    // In metres. The second value is for the cruise engine outside of a trade lane.
    float s_FormationLookAhead = 200.0f;
    float s_FormationCruiseLookAhead = 500.0f;
    // A member of the player's group can lead even if he is hostile.
    bool s_FormationWithHostileGroupMembers = true;

    const DecompExtended::Key FORMATION_KEYS[] = {
        DecompExtended::Float("Formation", "join_range", &s_FormationJoinRangeSq, 5000.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Distance within which a ship accepts its target as the leader of "
                            "its formation.")
            .AtLeast(0.0)
            .Squared(),
        DecompExtended::Float("Formation", "look_ahead", &s_FormationLookAhead, 200.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Distance beyond its own radius at which an escort that has passed "
                            "its formation slot aims, outside cruise and in trade lanes.")
            .AtLeast(0.0),
        DecompExtended::Float("Formation", "cruise_look_ahead", &s_FormationCruiseLookAhead,
                            500.0f, DecompExtended::SIDE_BOTH, "m",
                            "Distance beyond its own radius at which an escort that has passed "
                            "its formation slot aims while it cruises outside a trade lane.")
            .AtLeast(0.0),
        DecompExtended::Float("NPC", "hostile_attitude", &g_BehaviorHostileAttitude, -0.6f,
                            DecompExtended::SIDE_BOTH, "attitude (-1 to 1)",
                            "Attitude at or below which a ship counts as hostile when a ship "
                            "picks a formation leader and when a capital ship gathers the "
                            "positions of hostile ships. The other hostility tests keep -0.6.")
            .Range(-1.0, 1.0),
        DecompExtended::Bool("Group", "formation_with_hostile_members",
                           &s_FormationWithHostileGroupMembers, true, DecompExtended::SIDE_CLIENT,
                           "Allow players to join a group member's formation "
                           "even if faction reputation makes the leader "
                           "hostile. The original game refuses these requests."),
    };

    DecompExtended::Registration s_FormationKeysRegistration(FORMATION_KEYS);
} // namespace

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
    unsigned int const id = m_OwnerContext->GetID();
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// A leader from a Follow directive comes first.
// Retail: 0x062cc030
int CFormationBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    BehaviorReadiness result = m_LeaderLeftSystem ? BEHAVIOR_READINESS_WEIGHTED : BEHAVIOR_READINESS_NOT_READY;
    FormationLeaderState* const rec = &m_SysMgr->FormationLeaders;
    if (rec->GetFollowLeader() != nullptr)
    {
        m_LeadWatcher.Set(nullptr);
    }
    else
    {
        IObjRW* const formationLeader = rec->GetFormationLeader();
        m_LeadWatcher.Set(formationLeader);
    }
    if (WatchedObject(m_LeadWatcher) != nullptr)
        result = BEHAVIOR_READINESS_WEIGHTED;
    return m_Disabled ? BEHAVIOR_READINESS_DISABLED : result;
}

// Whether the target of the ship can be its leader.
// Retail: 0x062cc0d0
EvaluateResult CFormationBehavior::Evaluate(unsigned int context)
{
    (void)context;
    IObjInspect const* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    (void)owner->GetTarget(target);

    CShip const* const ownShip = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
    unsigned int const ownGroup = (ownShip != nullptr) ? ownShip->GroupID : 0;

    if (target == nullptr)
        return EVAL_UNAVAILABLE;
    bool inLane = false;
    (void)owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_UNAVAILABLE;

    // In multiplayer two players must be in the same group.
    if (!SinglePlayer())
    {
        CShip const* const ownerShip = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
        CShip const* const leaderShip = ObjectCast<CShip>(target->Cobject(), CObject::CLASS_SHIP);
        if (ownerShip != nullptr && leaderShip != nullptr && ownerShip->IsPlayer() && leaderShip->IsPlayer())
        {
            unsigned int const ownerGroup = ownerShip->GroupID;
            unsigned int const leaderGroup = leaderShip->GroupID;
            if (ownerGroup == 0 || leaderGroup == 0 || ownerGroup != leaderGroup)
                return EVAL_UNAVAILABLE;
        }
    }

    unsigned int typeBits = 0;
    if (target->GetType(typeBits) != 0)
        return EVAL_UNAVAILABLE;
    if ((typeBits & OBJ_SHIP_MASK) == 0 || (typeBits & OBJ_CAPITAL) != 0)
        return EVAL_UNAVAILABLE;
    int const behaviorID = target->GetBehaviorID();
    if (behaviorID == BEHAVIOR_FOLLOW || behaviorID == BEHAVIOR_LAUNCH)
        return EVAL_UNAVAILABLE;

    // The leader must not follow this ship.
    {
        IObjRW* node = target;
        IObjRW* leader = nullptr;
        for (;;)
        {
            node->GetFollowLeader(leader);
            if (leader == nullptr)
                node->GetFormationLeader(leader);
            if (leader == node)
                break;
            if (leader != nullptr)
            {
                unsigned int const ownerID = owner->GetID();
                if (leader->GetID() == ownerID)
                    return EVAL_UNAVAILABLE;
            }
            node = leader;
            if (node == nullptr)
                break;
        }
    }

    if ((GetObjectTypeOrZero(target) & OBJ_SHIP_MASK) == 0)
        return EVAL_UNAVAILABLE;

    CShip const* const targetShip = ObjectCast<CShip>(target->Cobject(), CObject::CLASS_SHIP);
    if (ownShip != nullptr && targetShip != nullptr && targetShip->IsPlayer())
    {
        if (ownGroup == 0)
            return EVAL_UNAVAILABLE;
        if (targetShip->GroupID != ownGroup)
            return EVAL_UNAVAILABLE;
    }

    SystemManager* const sys = m_SysMgr;
    sys->SelfTarget.RefreshPos();
    Vector const& targetPos = target->GetPosition();
    double const dx = (double)targetPos.x - sys->SelfTarget.CachedPos.x;
    double const dy = (double)targetPos.y - sys->SelfTarget.CachedPos.y;
    double const dz = (double)targetPos.z - sys->SelfTarget.CachedPos.z;
    double const distSq = (dx * dx + dz * dz) + dy * dy;
    if (!(distSq <= s_FormationJoinRangeSq))
        return EVAL_UNAVAILABLE;

    float attitude = 0.0f;
    (void)target->GetAttitudeTowards(attitude, owner);
    if (attitude > g_BehaviorHostileAttitude)
        return EVAL_AVAILABLE;
    if (s_FormationWithHostileGroupMembers && ownShip != nullptr && ownShip->IsPlayer() &&
        targetShip != nullptr && targetShip->IsPlayer())
        return EVAL_AVAILABLE;
    return EVAL_UNAVAILABLE;
}

// Retail: 0x062cd630
bool CFormationBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    (void)directiveOp;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Retail: 0x062cc990
void CFormationBehavior::SetDirection(Vector const& dir)
{
    double const lenSq = ((double)dir.x * dir.x + (double)dir.y * dir.y)
                         + (double)dir.z * dir.z;
    if (!(lenSq > 0.0))
    {
        m_DirectionSet = false;
        return;
    }
    m_DirectionSet = true;
    m_FaceAxis.x = -dir.y;
    m_FaceAxis.z = 0.0f;
    m_FaceAxis.y = -dir.x;
    double const factor = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (factor > 0.0)
    {
        double const inverse = 1.0 / factor;
        m_FaceAxis.x = (float)(inverse * m_FaceAxis.x);
        m_FaceAxis.y = (float)(inverse * m_FaceAxis.y);
    }
    m_FaceAxis.x = !(m_FaceAxis.x > -1.0f) ? -1.0f : (!(m_FaceAxis.x < 1.0f) ? 1.0f : m_FaceAxis.x);
    m_FaceAxis.y = !(m_FaceAxis.y > -1.0f) ? -1.0f : (!(m_FaceAxis.y < 1.0f) ? 1.0f : m_FaceAxis.y);
    m_FaceAxis.z = -dir.z;
}

// The ship keeps the speed for its place, and looks at a point ahead of it.
// Retail: 0x062cc470
void CFormationBehavior::UpdateFollowerSteering()
{
    {
        IObjRW* const directed = m_SysMgr->FormationLeaders.GetFormationLeader();
        m_LeadWatcher.Set(directed);
    }

    IObjRW* const leader = WatchedObject(m_LeadWatcher);
    if (leader == nullptr)
        return;

    Matrix const leaderBasis = Behavior_GetTransform(leader)->rotation;

    Vector leaderPos;
    GetIfacePositionOrZero(&leaderPos, leader);

    (void)m_OwnerContext->GetFormationOffset(m_FollowOffset);

    Vector leaderFormationOffset{ 0.0f, 0.0f, 0.0f };
    (void)WatchedObject(m_LeadWatcher)->GetFormationOffset(leaderFormationOffset);

    // The place of the leader in the formation is not always its origin.
    Vector leaderOffsetWorld{ 0.0f, 0.0f, 0.0f };
    leaderOffsetWorld = RotateVector(leaderBasis, leaderFormationOffset);
    Vector const anchor{ leaderPos.x - leaderOffsetWorld.x,
                         leaderPos.y - leaderOffsetWorld.y,
                         leaderPos.z - leaderOffsetWorld.z };

    Vector ownOffsetWorld{ 0.0f, 0.0f, 0.0f };
    ownOffsetWorld = RotateVector(leaderBasis, m_FollowOffset);
    Vector const slotPoint{ ownOffsetWorld.x + anchor.x,
                            ownOffsetWorld.y + anchor.y,
                            ownOffsetWorld.z + anchor.z };

    Vector leaderBackward{ 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&leaderBackward, leader);

    bool cruise = false;
    bool tradeLane = false;
    (void)m_OwnerContext->IsCruiseActive(cruise, tradeLane);
    float const standoff = (cruise && !tradeLane) ? m_CruiseStandoffDistance
                                                    : m_StandoffDistance;

    // Only when both ships point in about the same direction.
    double clearance = 0.0f;
    {
        Matrix const& ownBasis = m_SysMgr->SelfTarget.Iface->GetTransform().rotation;
        Vector const ownBackward{ -ownBasis.e[0][2], -ownBasis.e[1][2], -ownBasis.e[2][2] };
        double const facing = (double)ownBackward.z * leaderBackward.z
                            + (double)ownBackward.y * leaderBackward.y
                            + (double)ownBackward.x * leaderBackward.x;
        if (facing > 0.0)
        {
            m_SysMgr->SelfTarget.RefreshPos();

            double const reach = (double)m_SysMgr->SelfTarget.CachedRadius + standoff;
            if (!(reach < 0.0))
                clearance = reach;
        }
    }

    // Forward is negative z.
    Vector const adjustedOffset{ m_FollowOffset.x,
                                 m_FollowOffset.y,
                                 (float)((double)m_FollowOffset.z - clearance) };
    Vector adjustedWorld{ 0.0f, 0.0f, 0.0f };
    adjustedWorld = RotateVector(leaderBasis, adjustedOffset);
    Vector const targetPoint{ adjustedWorld.x + anchor.x,
                              adjustedWorld.y + anchor.y,
                              adjustedWorld.z + anchor.z };
    m_Face.SetPosition(targetPoint);

    if (m_SysMgr->Timers.IsRollDamageTimerActive())
        m_Face.SetUpVector(Vector{ 0.0f, 0.0f, 1.0f });

    if (m_DirectionSet)
    {
        Matrix const& ownBasis = m_SysMgr->SelfTarget.Iface->GetTransform().rotation;
        m_Face.SetAxis(m_FaceAxis);
        m_Move.SetDirection(Vector{ -ownBasis.e[0][2],
                                  -ownBasis.e[1][2],
                                  -ownBasis.e[2][2] });
    }

    (void)m_Face.Update(m_DeltaTime);
    m_MatchThrottle.SetWatchAndPosition(leader, slotPoint);
    (void)m_MatchThrottle.Update(m_DeltaTime);
}

// Asks for the offset itself, m_FollowOffset can be old.
// Retail: 0x062cc8f0
Vector CFormationBehavior::GetRotatedOffset()
{
    Vector formationOffsetLocal{ 0.0f, 0.0f, 0.0f };
    (void)m_OwnerContext->GetFormationOffset(formationOffsetLocal);

    IObjRW* const leader = WatchedObject(m_LeadWatcher);

    Matrix const leaderBasis = Behavior_GetTransform(leader)->rotation;

    return RotateVector(leaderBasis, formationOffsetLocal);
}
