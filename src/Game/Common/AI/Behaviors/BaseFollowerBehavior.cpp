// What the Formation and Follow behaviors have in common: the ship keeps its place relative to a
// leader.
//
// Declared in BaseFollowerBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BaseFollowerBehavior.

#include "BaseFollowerBehavior.h"
#include "GotoBehavior.h"
#include "Common/AISteer.h"
#include "Common/SystemManager.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "X86Math/X86Math.h"
#include "Common/PathfindManager.h"
#include "DockBehavior.h"

#include <cmath>
#include <cstdint>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // In metres and m/s. The ship of a player first flies to a leader that is far away and slow.
    constexpr float PLAYER_CATCH_UP_MIN_DISTANCE = 200.0f;
    constexpr double PLAYER_CATCH_UP_MAX_LEADER_SPEED = 10.0;
    constexpr float PLAYER_CATCH_UP_ARRIVAL_RANGE = 100.0f;
} // namespace

// Retail: 0x062cb2b0
CBaseFollowerBehavior::CBaseFollowerBehavior()
    : CBehavior()
    , m_LeadWatcher()
    , m_MatchThrottle()
    , m_Face()
    , m_Move()
    , m_BreakAway()
    , m_Afterburner()
    , m_DockDelegate(nullptr)
    , m_GotoDelegate(nullptr)
    , m_LeftTradeLane(false)
    , m_InTradeLane(false)
    , m_DockDelegateActive(false)
    , m_PlayerCatchUp(false)
    , m_GotoDelegateActive(false)
    , m_LeaderLeftSystem(false)
    , m_KeepThrottleOnCommit(false)
    , m_FollowOffset{ 0.0f, 0.0f, 0.0f }
{
}

// Retail: 0x062cb3b0
CBaseFollowerBehavior::~CBaseFollowerBehavior()
{
}

bool CBaseFollowerBehavior::ValidatePlayerLeader(IObjRW* owner)
{
    IObjRW* node = WatchedObject(m_LeadWatcher);
    if (node == nullptr)
        return false;

    // In multiplayer two players must be in the same group.
    if (!SinglePlayer())
    {
        CShip const* const ownerShip = ObjectCast<CShip>(owner->Cobject(), CObject::CLASS_SHIP);
        CShip const* const leaderShip = ObjectCast<CShip>(node->Cobject(), CObject::CLASS_SHIP);
        if (ownerShip != nullptr && leaderShip != nullptr &&
            ownerShip->IsPlayer() && leaderShip->IsPlayer())
        {
            unsigned int const ownerGroup = ownerShip->GroupID;
            unsigned int const leaderGroup = leaderShip->GroupID;
            if (ownerGroup == 0 || leaderGroup == 0 || ownerGroup != leaderGroup)
                return false;
        }
    }

    unsigned int typeBits = 0;
    if (node->GetType(typeBits) != 0)
        return false;
    if ((typeBits & OBJ_SHIP_MASK) == 0 || (typeBits & OBJ_CAPITAL) != 0)
        return false;

    int const behaviorID = node->GetBehaviorID();
    if (behaviorID == BEHAVIOR_FOLLOW || behaviorID == BEHAVIOR_LAUNCH)
        return false;

    // The follow leader comes before the formation leader. The chain must not lead back to this
    // ship.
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
                return false;
        }
        node = leader;
        if (node == nullptr)
            break;
    }

    return true;
}

bool CBaseFollowerBehavior::UpdatePlayerCatchUp(IObjRW* watched, int& outResult)
{
    SystemManager* const sys = m_SysMgr;

    if (!IsWithinInterceptRangeOfIface(&sys->SelfTarget, watched, PLAYER_CATCH_UP_MIN_DISTANCE))
    {
        Vector const vel = watched->GetVelocity();
        double const speedSq = ((double)vel.x * vel.x
                                + (double)vel.y * vel.y)
                               + (double)vel.z * vel.z;
        if (speedSq < PLAYER_CATCH_UP_MAX_LEADER_SPEED * PLAYER_CATCH_UP_MAX_LEADER_SPEED)
        {
            if (!m_GotoDelegateActive)
            {
                pub::AI::CDirectiveGotoOp op;
                op.GotoKind = GOTO_KIND_OBJECT;
                op.TargetID = (int32_t)watched->GetID();
                op.ArrivalRange = PLAYER_CATCH_UP_ARRIVAL_RANGE;
                m_GotoDelegate->OnApplyDirective(&op);
                m_GotoDelegate->OnEngage();
                m_GotoDelegateActive = true;
            }
            m_GotoDelegate->SetDeltaTime(m_DeltaTime);
            int const childResult = m_GotoDelegate->OnUpdate();
            if (childResult == BEHAVIOR_UPDATE_RUNNING || childResult == BEHAVIOR_UPDATE_BUSY)
            {
                m_UpdateResult = childResult;
                outResult = childResult;
                return true;
            }
        }
    }
    m_PlayerCatchUp = false;
    return false;
}

bool CBaseFollowerBehavior::UpdateTradeLaneOrder(IObjRW* owner, FollowerDirectiveOrder const& order, int& outResult)
{
    SystemManager* const sys = m_SysMgr;

    if (m_InTradeLane)
    {
        if (order.OrderPending != 0 || !m_LeftTradeLane)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            outResult = BEHAVIOR_UPDATE_BUSY;
            return true;
        }
        m_LeftTradeLane = false;
        m_InTradeLane = false;
        return false;
    }

    if (order.OrderPending == 0)
        return false;

    // The ship enters the lane at once if it is inside the ring, or if the leader joins between two
    // rings.
    IObjInspect const* const entranceRing = sys->Timers.FindVerifiedObject(&order.EntranceRingID);
    IObjRW* const nextRing = sys->Timers.FindVerifiedObject(&order.NextRingID);
    // The IDs can come from a packet. An order with an unknown ring has no effect.
    if (entranceRing == nullptr || nextRing == nullptr)
        return false;

    float ringRadius = 0.0f;
    Vector ringCenter = { 0.0f, 0.0f, 0.0f };
    entranceRing->GetPhysicalRadius(ringRadius, ringCenter);

    bool joinNow = (order.MidLane == 1);
    if (!joinNow)
    {
        sys->SelfTarget.RefreshPos();
        double const dx = (double)sys->SelfTarget.CachedPos.x - ringCenter.x;
        double const dy = (double)sys->SelfTarget.CachedPos.y - ringCenter.y;
        double const dz = (double)sys->SelfTarget.CachedPos.z - ringCenter.z;
        double const distance = std::sqrt((dz * dz + dx * dx) + dy * dy);
        joinNow = (distance < ringRadius);
    }

    if (joinNow)
    {
        IObjAffect* const affect = owner;
        int const committed = affect->GoTradelane(entranceRing, nextRing, order.MidLane != 0, order.SpawnOffset);
        if (committed != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            outResult = BEHAVIOR_UPDATE_RUNNING;
            return true;
        }
        m_InTradeLane = true;
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        outResult = BEHAVIOR_UPDATE_BUSY;
        return true;
    }

    {
        pub::AI::CDirectiveDockOp op;
        op.DockObjectID = order.EntranceRingID;
        op.NextRingID = order.NextRingID;
        m_DockDelegate->OnApplyDirective(&op);
        Vector const offset = GetRotatedOffset();
        static_cast<CDockBehavior*>(m_DockDelegate)->SetDestPointOffset(offset);
        m_DockDelegate->OnEngage();
    }
    m_DockDelegateActive = true;
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    outResult = BEHAVIOR_UPDATE_RUNNING;
    return true;
}

// A player's ship aborts if it cannot follow its leader. The orders of the leader come first:
// docking, trade lane and jump gate. Then the ship keeps its place.
//
// Retail: 0x062cb700
int CBaseFollowerBehavior::OnUpdate()
{
    IObjRW* const owner = m_OwnerContext;
    if (owner == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    if (m_LeaderLeftSystem)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }

    SystemManager* const sys = m_SysMgr;
    FormationLeaderState* const rec = &sys->FormationLeaders;

    m_LeadWatcher.Set(rec->GetCurrentLeader());

    if (sys->SelfTarget.Iface->IsPlayer() && !ValidatePlayerLeader(owner))
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    {
        unsigned int pendingDockTargetID = 0;
        if (rec->TryGetLeaderDockTargetID(&pendingDockTargetID) != 0)
        {
            m_MatchThrottle.Commit();
            m_Face.Commit();
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
    }

    IObjRW* const watched = WatchedObject(m_LeadWatcher);
    if (watched == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    int delegateResult = BEHAVIOR_UPDATE_RUNNING;
    if (m_PlayerCatchUp)
    {
        if (UpdatePlayerCatchUp(watched, delegateResult))
            return delegateResult;
    }
    else if (m_GotoDelegateActive)
    {
        m_GotoDelegateActive = false;
        m_GotoDelegate->OnDisengage();
    }

    if (m_DockDelegateActive && m_DockDelegate != nullptr)
    {
        m_DockDelegate->SetDeltaTime(m_DeltaTime);
        int const childResult = m_DockDelegate->OnUpdate();
        if (childResult == BEHAVIOR_UPDATE_RUNNING || childResult == BEHAVIOR_UPDATE_BUSY)
        {
            m_UpdateResult = childResult;
            return childResult;
        }
        m_DockDelegateActive = false;
        m_DockDelegate->OnDisengage();
    }

    FollowerDirectiveOrder order;
    rec->GetDirectiveOrder(&order);
    if (UpdateTradeLaneOrder(owner, order, delegateResult))
        return delegateResult;

    {
        unsigned int pendingExitGateID = 0;
        if (rec->TryGetLeaderExitGateID(&pendingExitGateID))
        {
            rec->SetLeaderExitGateID(0);
            m_LeaderLeftSystem = true;
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }
    }

    if ((!rec->FollowerDirectiveGateA() || rec->IsWithinFormationExitTime()) &&
        rec->IsWithinFormationExitTime() &&
        sys->PersonalityData.JobParams.ForceAttackFormation != 0)
    {
        UpdateFormationExit(m_DeltaTime);
    }
    else
    {
        UpdateFollowerSteering();
    }
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// Retail: 0x062cbcf0
void CBaseFollowerBehavior::UpdateFormationExit(float delta)
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality::FormationUseStruct const& params = sys->PersonalityData.FormationParams;
    switch ((unsigned int)params.FormationExitMode)
    {
    case FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER:
        (void)m_Afterburner.Update(delta);
        // falls through into FORMATION_EXIT_BREAK_AWAY_FROM_CENTER
    case FORMATION_EXIT_BREAK_AWAY_FROM_CENTER:
    {
        IObjRW* const leader = WatchedObject(m_LeadWatcher);
        sys->SelfTarget.RefreshPos();
        Vector leaderPos{ 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&leaderPos, leader);
        Vector const away{ sys->SelfTarget.CachedPos.x - leaderPos.x,
                           sys->SelfTarget.CachedPos.y - leaderPos.y,
                           sys->SelfTarget.CachedPos.z - leaderPos.z };
        m_Face.SetDirection(away);
        m_Face.SetTurnThrottle(params.FormationExitTopTurnBreakAwayThrottle);
        (void)m_Face.Update(delta);
        Matrix const& ownBasis = sys->SelfTarget.Iface->GetTransform().rotation;
        m_Move.SetDirection(Vector{ -ownBasis.e[0][2], -ownBasis.e[1][2], -ownBasis.e[2][2] });
        (void)m_Move.Update(delta);
        return;
    }
    case FORMATION_EXIT_BRAKE_REVERSE:
    {
        Vector zero{ 0.0f, 0.0f, 0.0f };
        sys->Thrust.SetAxisThrottle(zero);
        (void)sys->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
        return;
    }
    case FORMATION_EXIT_OUTRUN:
        m_BreakAway.SetRollThrottle(params.FormationExitRollOutrunThrottle);
        m_BreakAway.SetBreakStyle(BREAK_STYLE_OUTRUN);
        (void)m_BreakAway.Update(delta);
        return;
    default:
        return;
    }
}

// Retail: 0x062cb470
bool CBaseFollowerBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const bound = BindContext(owner, manager, sys);
    if (!bound)
        return bound;

    m_LeadWatcher.Set(nullptr);
    (void)m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_MatchThrottle.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetMatchNudge(true);
    m_MatchThrottle.SetAllowAfterburner(true);
    (void)m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);
    (void)m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);
    return bound;
}

// Retail: 0x062cb540
void CBaseFollowerBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_LeaderLeftSystem = false;
    m_InTradeLane = false;
    m_LeftTradeLane = false;
    m_SysMgr->Thrust.SetStrafeDir(STRAFE_NONE);
    m_SysMgr->Thrust.SetThrustersActive(false);
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_DockDelegateActive = false;
    m_DockDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_DOCK];
    m_GotoDelegateActive = false;
    if (m_SysMgr->SelfTarget.Iface->IsPlayer())
        m_PlayerCatchUp = true;
    m_GotoDelegate = m_BehaviorMgr->GetBehaviorDispatchTable()[BEHAVIOR_GOTO];
}

// Retail: 0x062cb5e0
void CBaseFollowerBehavior::OnDisengage()
{
    if (m_InTradeLane)
    {
        IObjInspect const* const owner = m_OwnerContext;
        if (owner->IsPlayer())
        {
            CObject const* const object = owner->Cobject();
            if (object != nullptr &&
                IsObjectClass(object, CObject::CLASS_SHIP))
                static_cast<CShip*>(const_cast<CObject*>(object))->RequestExitTradelane();
        }
    }
    m_InTradeLane = false;
    m_Face.Commit();
    m_MatchThrottle.Commit();
    m_Move.Commit();
    m_BreakAway.Commit();
    m_Afterburner.Commit();
    if (m_DockDelegateActive && m_DockDelegate != nullptr)
        m_DockDelegate->OnDisengage();
    if (m_GotoDelegateActive && m_GotoDelegate != nullptr)
        m_GotoDelegate->OnDisengage();
    m_DockDelegateActive = false;
    m_GotoDelegateActive = false;
    m_GotoDelegate = nullptr;
    m_DockDelegate = nullptr;
    CBehavior::OnDisengage();
}

// Retail: 0x062cb6d0
void CBaseFollowerBehavior::PostUpdate()
{
    if (m_DockDelegateActive || m_InTradeLane)
        return;
    m_MatchThrottle.SyncCruise(m_DeltaTime);
}

// Retail: 0x062cbfc0
void CBaseFollowerBehavior::SlideStrafeBurst(StrafeDir dir)
{
    (void)dir;
    m_SysMgr->Thrust.SetStrafeDir(STRAFE_NONE);
}

// Retail: 0x062cf300
void CBaseFollowerBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    IObjRW* const lead = WatchedObject(m_LeadWatcher);
    if (lead == nullptr)
        return;
    if (lead->GetID() == leftID)
        m_LeadWatcher.Set(nullptr);
}

// The ship leaves the lane together with its leader.
// Retail: 0x062cbea0
void CBaseFollowerBehavior::OnEvent(BehaviorManagerEvent const* event)
{
    if (m_DockDelegateActive && m_DockDelegate != nullptr)
        m_DockDelegate->OnEvent(event);
    if (event->EventType != BehaviorManagerEvent::EVENT_TRADELANE)
        return;
    BehaviorTradelaneEvent const* const lane =
        static_cast<BehaviorTradelaneEvent const*>(event->Data);
    IObjRW* const watched = m_SysMgr->FormationLeaders.GetCurrentLeader();
    unsigned int watchedID = 0;
    if (watched != nullptr)
        watchedID = watched->GetID();
    if (lane->EnteringLane == 0 && watchedID == lane->ShipID && lane->ExitRequested != 0)
    {
        bool inLane = false;
        (void)m_OwnerContext->IsUsingTradelane(&inLane);
        if (inLane)
        {
            CObject const* const object = m_OwnerContext->Cobject();
            CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(object), CObject::CLASS_SHIP);
            if (ship != nullptr)
                ship->RequestExitTradelane();
        }
        else if (m_DockDelegateActive && m_DockDelegate != nullptr)
        {
            m_DockDelegateActive = false;
            m_DockDelegate->OnDisengage();
        }
    }

    if (m_SysMgr->SelfTarget.Iface->GetID() != lane->ShipID)
        return;
    if (lane->EnteringLane != 0)
        return;
    m_LeftTradeLane = true;
    if (m_DockDelegateActive)
        return;
    unsigned int zero = 0;
    (void)ObjAffectOf(m_OwnerContext)->RequestCancel(REQUEST_EVENT_TRADELANE, &zero, 0);
}

void CBaseFollowerBehavior::KeepThrottleAndFlyThrough()
{
    m_KeepThrottleOnCommit = true;
    m_MatchThrottle.SetKeepThrottleOnCommit(true);
    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);
}
