// What a ship knows about its leader, and how fast a leader can fly so that its followers keep up.
//
// Declared in SystemManager.h.
//
// Retail: Common.dll, class FormationLeaderState.

#include "Common/SystemManager.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Behavior.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/DecompExtended.h"
#include "Math/X87Trig.h"

#include <cmath>

// Constants local to this file.
namespace
{
    constexpr double DEFAULT_LEADER_MIN_SPEED_FRACTION = 0.5;
    // In metres behind the place in the formation.
    constexpr float CRUISE_LAG_DIVISOR = 1000.0f;
    constexpr float LAG_DIVISOR = 300.0f;
    constexpr float MAX_LAG_START = -10000.0f;
    // In metres. Up to this distance the leader does not wait.
    constexpr float MIN_FOLLOWER_LAG = -20.0f;
    // In metres. Below this distance the leader waits less and can start its cruise engine.
    constexpr float TIGHT_FOLLOWER_LAG = 20.0f;
    constexpr float MIN_BLEND = 0.01f;
    // The part of the turn rate of the slowest follower.
    constexpr double WIDE_ANGLE_TURN_SCALE = 0.2;
    // In radians, between the directions of the leader and of a follower.
    constexpr float NARROW_ANGLE = 0.1f;
    constexpr float WIDE_ANGLE = 0.2f;
    // The cosine between the directions of the leader and of a follower.
    constexpr double FORMATION_ALIGNED_COSINE = 0.995;
} // namespace

// Variables local to this file.
namespace
{
    bool s_LeaderWaitsForEscorts = true;
    double s_LeaderMinSpeedFraction = DEFAULT_LEADER_MIN_SPEED_FRACTION;

    const DecompExtended::Key FORMATION_LEADER_KEYS[] = {
        DecompExtended::Bool("Formation", "leader_waits_for_escorts", &s_LeaderWaitsForEscorts,
                           true, DecompExtended::SIDE_BOTH,
                           "Slow down when escorts fall behind and wait "
                           "for them before engaging cruise. Disable "
                           "to let the leader cruise at any time and "
                           "fly at the slowest escort's full speed."),
        DecompExtended::Double("Formation", "leader_min_speed_fraction", &s_LeaderMinSpeedFraction,
                             DEFAULT_LEADER_MIN_SPEED_FRACTION, DecompExtended::SIDE_BOTH, "fraction",
                             "Minimum speed and turn rate while waiting for escorts, as "
                             "a fraction of the slowest escort's speed and turn rate.")
            .Range(0.0, 1.0),
    };

    DecompExtended::Registration s_FormationLeaderKeysRegistration(FORMATION_LEADER_KEYS);
} // namespace

// Helpers local to this file.
namespace
{
    // How far the follower is behind its place in the formation, in metres along the flight
    // direction of the leader. Negative ahead of the place.
    double GetFollowerLag(SystemManager* sys, IObjRW const* follower)
    {
        // In the space of the leader.
        Vector formationOffset = { 0.0f, 0.0f, 0.0f };
        follower->GetFormationOffset(formationOffset);

        Matrix const& leaderRotation = sys->SelfTarget.Iface->GetTransform().rotation;
        Vector const rotatedOffset = RotateVector(leaderRotation, formationOffset);

        Vector const& ownPos = sys->SelfTarget.Position();
        Vector const desiredPos = rotatedOffset + ownPos;

        Vector followerPos = { 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&followerPos, follower);
        Vector const delta = desiredPos - followerPos;

        Vector const leaderForward = ForwardDirection(leaderRotation);

        Vector deltaDir;
        VecNormalize3(&delta, &deltaDir);
        double const cosine = ClampedDot3(deltaDir, leaderForward);

        double const distance = std::sqrt(LengthSquaredZyx(delta));
        return cosine * distance;
    }

    // The leader flies slower, the farther a follower is behind.
    float GetWaitingLeaderSpeed(float minFollowerSpeed, float maxLag, float lagDivisor)
    {
        double blend = (double)maxLag / lagDivisor;
        if (maxLag < TIGHT_FOLLOWER_LAG || !s_LeaderWaitsForEscorts)
        {
            blend = blend * blend;
            if (blend < (double)MIN_BLEND)
                blend = 0.0;
        }

        float const targetSpeed = (float)((double)minFollowerSpeed -
                                               blend * minFollowerSpeed);
        double const speedFloor = s_LeaderWaitsForEscorts
                                      ? (double)minFollowerSpeed * s_LeaderMinSpeedFraction
                                      : (double)minFollowerSpeed;
        if ((double)targetSpeed < speedFloor)
            return (float)speedFloor;
        return targetSpeed;
    }
} // namespace

// The follow leader comes before the formation leader. Null after SuppressCurrentLeader.
// Retail: 0x062ecaf0
IObjRW* FormationLeaderState::GetCurrentLeader() const
{
    if (m_LeaderSuppressed)
        return nullptr;
    CWatchable const* slot = m_FollowLeaderWatcher.Target();
    if (!IsLiveWatchable(slot))
        slot = m_FormationLeaderWatcher.Target();
    return ObjRwFromWatchable(slot);
}

// Retail: 0x062ec6a0
void FormationLeaderState::SuppressCurrentLeader()
{
    m_LeaderSuppressed = true;
}

// After damage or with a missile on the way the ship leaves the formation, or the whole formation
// breaks apart.
// Retail: 0x062ebcb0
void FormationLeaderState::Update(float dt)
{
    SystemManager const* const sys = m_Owner;
    pub::AI::Personality::FormationUseStruct const& formation = sys->PersonalityData.FormationParams;

    // The order ends when the leader has left the trade lane.
    IObjRW const* const leader = GetCurrentLeader();
    if (m_Order.OrderPending && leader != nullptr)
    {
        bool usingTradeLane = false;
        (void)leader->IsUsingTradelane(&usingTradeLane);
        if (!usingTradeLane)
            m_Order.OrderPending = false;
    }

    bool const attacksInFormation = m_ForceAttackFormation && GetFormationLeader() != nullptr;
    if (m_ForceAttackFormation)
    {
        double const sum = (double)dt + (double)m_ForceAttackCycleTimer;
        m_ForceAttackCycleTimer = (float)sum;
        double const limit = (double)formation.ForceAttackFormationUnactiveTime
                           + (double)formation.ForceAttackFormationActiveTime;
        if (sum > limit)
            m_ForceAttackCycleTimer = 0.0f;
    }

    float const impactTime = sys->TargetList.GetMinMissileImpactTime();
    if (attacksInFormation)
    {
        m_BreakingFormation =
            sys->DamageReactions.IsActive(DAMAGE_BREAK_FORMATION) ||
            (impactTime > 0.0f && impactTime <= formation.BreakFormationMissileReactionTime);
    }

    if (!sys->DamageReactions.IsActive(DAMAGE_BREAK_APART_FORMATION))
    {
        bool const breakApart =
            impactTime > 0.0f && impactTime <= formation.BreakApartFormationMissileReactionTime;
        if (!breakApart)
        {
            m_BreakApartNotified = false;
        }
        else if (!m_BreakApartNotified)
        {
            m_BreakApartNotified = true;
            NotifyLeaderBreakApart(formation.BreakApartFormationMissileReactionTime);
        }
    }
    else if (!m_BreakApartNotified)
    {
        m_BreakApartNotified = true;
        NotifyLeaderBreakApart(formation.BreakFormationDamageTriggerTime);
    }

    if (m_BreakingFormation)
        m_BreakFormationTimer = (float)((double)dt + (double)m_BreakFormationTimer);
    else
        m_BreakFormationTimer = 0.0f;
}

// Retail: 0x062ebf50
bool FormationLeaderState::ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out) const
{
    SystemManager* const sys = m_Owner;
    if (sys->OwnerObject() == nullptr)
        return false;

    bool cruise = false;
    sys->OwnerObject()->IsCruiseActive(cruise);

    float minFollowerAngularSpeed = FLT_MAX;

    ThrustEquipType const thrustType = cruise ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float minFollowerSpeed =
        Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType);

    out->Speed = minFollowerSpeed;
    out->Throttle = 1.0f;
    out->CruiseAllowed = true;

    CObject const* const obj = sys->OwnerObject()->Cobject();
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

    IObjRW* followers[AI_FORMATION_FOLLOWER_CAPACITY];
    unsigned const count =
        ship != nullptr ? (unsigned)ship->GetFormationFollowers(followers, AI_FORMATION_FOLLOWER_CAPACITY) : 0;

    if (count == 0)
        return false;

    Vector const ownerFacing = ForwardDirectionOrZero(sys->OwnerObject());

    float maxLag = MAX_LAG_START;
    float minAlignCos = 1.0f;

    for (unsigned index = 0; index < count; ++index)
    {
        IObjRW const* const follower = followers[index];
        if (follower == nullptr)
            continue;

        float const followerSpeed = follower->GetSpeed(1.0f, thrustType);
        if (followerSpeed < minFollowerSpeed)
            minFollowerSpeed = followerSpeed;

        float const followerAngularSpeed = follower->GetAngularSpeedXY(1.0f, 0.0f);
        if (followerAngularSpeed < minFollowerAngularSpeed)
            minFollowerAngularSpeed = followerAngularSpeed;

        double const lag = GetFollowerLag(sys, follower);
        if (lag > (double)maxLag)
            maxLag = (float)lag;

        Vector const followerFacing = ForwardDirectionOrZero(follower);
        double const alignCos = ClampedDot3(ownerFacing, followerFacing);
        if (alignCos < (double)minAlignCos)
            minAlignCos = (float)alignCos;
    }

    if (!cruise && s_LeaderWaitsForEscorts)
        out->CruiseAllowed =
            maxLag < TIGHT_FOLLOWER_LAG && (double)minAlignCos > FORMATION_ALIGNED_COSINE;

    // Otherwise all followers are ahead of their places.
    if (maxLag > MIN_FOLLOWER_LAG)
    {
        float const lagDivisor = cruise ? CRUISE_LAG_DIVISOR : LAG_DIVISOR;
        out->Speed = GetWaitingLeaderSpeed(minFollowerSpeed, maxLag, lagDivisor);
        out->Throttle =
            Behavior_GetProjectedThrottle(sys->OwnerObject(), out->Speed, thrustType);
        out->AngularSpeed = GetWaitingLeaderTurnRate(minFollowerAngularSpeed, minAlignCos);
    }
    else
    {
        out->Speed = Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType);
        out->Throttle = 1.0f;
        out->AngularSpeed = Behavior_GetAngularSpeedXY(sys->OwnerObject(), 1.0f, 1.0f);
    }

    return true;
}

// The leader turns slower while its followers do not look in its direction.
float FormationLeaderState::GetWaitingLeaderTurnRate(float minFollowerAngularSpeed, float minAlignCos) const
{
    double const angleExact = X87Acos((double)minAlignCos);
    float const angle = (float)angleExact;

    float turnRate;
    if (angleExact < (double)NARROW_ANGLE)
    {
        turnRate = minFollowerAngularSpeed;
    }
    else if (angle < WIDE_ANGLE)
    {
        // With the default angles and fraction the result is always turnRateFloor.
        turnRate = (float)(
            ((double)WIDE_ANGLE - angle) *
            ((double)minFollowerAngularSpeed / WIDE_ANGLE));
        double const turnRateFloor = (double)minFollowerAngularSpeed * s_LeaderMinSpeedFraction;
        if ((double)turnRate < turnRateFloor)
            turnRate = (float)turnRateFloor;
    }
    else
    {
        turnRate = (float)((double)minFollowerAngularSpeed * WIDE_ANGLE_TURN_SCALE);
    }

    if (turnRate > minFollowerAngularSpeed)
        turnRate = minFollowerAngularSpeed;
    return turnRate;
}

void FormationLeaderState::ForgetLeaderOrders()
{
    m_Order.OrderPending = false;
    m_Order.MidLane = false;
    m_LeaderExitGateID = NO_OBJECT_ID;
    m_LeaderDockTargetIDValid = false;
    m_BreakingFormation = false;
    m_LeaderHasForcedOrder = false;
    m_ForceAttackFormation = false;
    m_BreakApartNotified = false;
}

void FormationLeaderState::ForgetOldLeader(BaseWatcher const& leaderWatcher, IObjRW const* newLeader)
{
    if (newLeader != nullptr)
    {
        IObjRW const* const oldLeader = WatchedObject(leaderWatcher);
        if (oldLeader != nullptr && oldLeader->GetID() == newLeader->GetID())
            return;
        ForgetLeaderOrders();
    }
    m_LeaderSuppressed = false;
}

// Retail: 0x062ec870
void FormationLeaderState::SetFormationLeader(IObjRW const* target)
{
    if (target != nullptr && target->GetID() == m_Owner->SelfTarget.Iface->GetID())
        return;

    ForgetOldLeader(m_FormationLeaderWatcher, target);
    m_FormationLeaderWatcher.Set(target);
}

// A ship that is told to follow itself stops following.
// Retail: 0x062ec970
void FormationLeaderState::SetFollowLeader(IObjRW const* target)
{
    if (target != nullptr && target->GetID() == m_Owner->SelfTarget.Iface->GetID())
    {
        m_FollowLeaderWatcher.Set(nullptr);
    }
    else
    {
        ForgetOldLeader(m_FollowLeaderWatcher, target);
        m_FollowLeaderWatcher.Set(target);
    }

    IObjRW* const followLeader = WatchedObject(m_FollowLeaderWatcher);
    IObjRW* const ownerObj = m_Owner->OwnerObject();
    static_cast<IObjAffect*>(ownerObj)->SetFollowLeader(followLeader);
}

// Reports the loss of the leader, unless the ship has asked to leave or the leader has jumped.
// Retail: 0x062ec6b0
void FormationLeaderState::SyncFormationLeader()
{
    if (m_Owner != nullptr && IsWatcherLive(m_Owner->Watcher))
    {
        IObjRW const* const ownerObj = m_Owner->OwnerObject();

        IObjRW* formationLeader = nullptr;
        ownerObj->GetFormationLeader(formationLeader);

        if (formationLeader != nullptr)
        {
            WorldObjectID const selfID = m_Owner->SelfTarget.Iface->GetID();
            bool const leaderIsSelf = formationLeader->GetID() == selfID;

            if (!leaderIsSelf && !formationLeader->IsDying())
            {
                SetFormationLeader(formationLeader);
                m_LeaderHasForcedOrder = false;

                CObject const* const leaderObj = formationLeader->Cobject();
                CEqObj const* const leaderEq = ObjectCast<CEqObj>(const_cast<CObject*>(leaderObj),
                                                                  CObject::CLASS_EQ_OBJ);

                IBehaviorManager const* const leaderMgr = leaderEq->GetBehaviorInterface();
                if (leaderMgr == nullptr)
                {
                    m_ReleaseRequested = false;
                    return;
                }

                IDirectiveInfo const* const directive = leaderMgr->GetCurrentDirective();
                bool const forcedOrder = directive->Kind == DIRECTIVE_INFO_BEHAVIOR && directive->IsAlwaysExecute();
                m_ReleaseRequested = false;
                m_LeaderHasForcedOrder = forcedOrder;
                return;
            }

            if (formationLeader->IsDying())
            {
                IObjRW* const ship = m_Owner->OwnerObject();
                static_cast<IObjAffect*>(ship)->PlayShipVoice(SHIP_VOICE_FORMATION_LOST);
                SetFormationLeader(nullptr);
                m_ReleaseRequested = false;
                return;
            }
        }
    }

    if (!m_ReleaseRequested && GetFormationLeader() != nullptr && m_LeaderExitGateID == NO_OBJECT_ID)
    {
        IObjRW* const ship = m_Owner->OwnerObject();
        static_cast<IObjAffect*>(ship)->PlayShipVoice(SHIP_VOICE_FORMATION_LOST);
    }

    SetFormationLeader(nullptr);
    m_ReleaseRequested = false;
}

// Retail: 0x062ec590
void FormationLeaderState::SetLeaderDockTargetID(WorldObjectID value, bool valid)
{
    m_LeaderDockTargetID = value;
    m_LeaderDockTargetIDValid = valid;
}

// Retail: 0x062ec5b0
bool FormationLeaderState::TryGetLeaderDockTargetID(WorldObjectID* out) const
{
    if (m_LeaderDockTargetIDValid)
        *out = m_LeaderDockTargetID;
    return m_LeaderDockTargetIDValid;
}

// Retail: 0x062ec5d0
void FormationLeaderState::SetDirectiveOrder(FollowerDirectiveOrder const& order)
{
    m_Order = order;
}

// Retail: 0x062ec610
FollowerDirectiveOrder const& FormationLeaderState::GetDirectiveOrder() const
{
    return m_Order;
}

// Retail: 0x062ec650
void FormationLeaderState::SetLeaderExitGateID(WorldObjectID value)
{
    m_LeaderExitGateID = value;
}

// Retail: 0x062ec680
bool FormationLeaderState::TryGetLeaderExitGateID(WorldObjectID* out) const
{
    if (m_LeaderExitGateID == NO_OBJECT_ID)
        return false;
    *out = m_LeaderExitGateID;
    return true;
}

// Retail: 0x062ecc00
bool FormationLeaderState::IsWithinFormationExitTime() const
{
    SystemManager const* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (!m_BreakingFormation)
        return false;
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// True in the active phase of a forced attack formation, unless the leader is in the Face behavior,
// and while a ship that leaves the formation still has time for that.
// Retail: 0x062ecb20
bool FormationLeaderState::MustHoldFormation() const
{
    SystemManager const* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (sys->PersonalityData.JobParams.ForceAttackFormation == 0)
        return false;
    IObjRW* const watched = GetFormationLeader();
    if (watched == nullptr)
        return false;

    if (!m_BreakingFormation && m_ForceAttackFormation)
    {
        IBehaviorManager const* const mgr = GetBehaviorManager(watched);
        if (mgr != nullptr && mgr->GetCurrentBehaviorIndex() == BEHAVIOR_FACE)
            return false;
        return m_ForceAttackCycleTimer <= sys->PersonalityData.FormationParams.ForceAttackFormationActiveTime;
    }

    return sys->Owner->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION && IsWithinFormationExitTime();
}

// Helpers local to this file.
namespace
{
    IObjRW* FormationLeaderOfRecordOwner(SystemManager const* sys)
    {
        IObjRW const* const self = sys->OwnerObject();
        IObjRW* leader = nullptr;
        self->GetFormationLeader(leader);
        return leader;
    }
} // namespace

// Retail: 0x062ecc60
void FormationLeaderState::NotifyLeaderBreakApart(float delay)
{
    IObjRW const* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->Owner->NotifyFollowers(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
    if (delay > 0.0f)
        m_Owner->Owner->NotifyFollowers(leader, FORMATION_NOTIFY_SET_ATTACK, delay);
}

// Retail: 0x062ecce0
void FormationLeaderState::NotifyLeaderRegroup()
{
    IObjRW const* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->Owner->NotifyFollowers(leader, FORMATION_NOTIFY_SET_ATTACK, 0.0f);
}

void FormationLeaderState::NotifyLeader(bool breakApart, float breakTime, bool regroup)
{
    if (breakApart)
        NotifyLeaderBreakApart(breakTime);
    if (regroup)
        NotifyLeaderRegroup();
}

// Retail: 0x062ecc50
void FormationLeaderState::SetForceAttackFormation(bool value)
{
    m_ForceAttackFormation = value;
}

// Retail: 0x062ecad0
IObjRW* FormationLeaderState::GetFollowLeader() const
{
    if (m_LeaderSuppressed)
        return nullptr;
    return WatchedObject(m_FollowLeaderWatcher);
}

// Asks for the end of the formation.
// Retail: 0x062ecd30
int FormationLeaderState::RequestRelease()
{
    SystemManager const* const sys = m_Owner;
    m_ReleaseRequested = true;
    WorldObjectID const id = sys->SelfTarget.Iface->GetID();
    IObjRW* const self = sys->OwnerObject();
    if (self == nullptr)
        return 0;
    return ObjAffectOf(self)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// Retail: 0x062ecab0
IObjRW* FormationLeaderState::GetFormationLeader() const
{
    if (m_LeaderSuppressed)
        return nullptr;
    return WatchedObject(m_FormationLeaderWatcher);
}

// Retail: 0x062ec520
bool FormationLeaderState::IsIDAmongOwnerFormationFollowers(WorldObjectID wantedID) const
{
    IObjRW const* const ownerObj = m_Owner->OwnerObject();
    if (ownerObj == nullptr)
        return false;

    IObjRW* followers[AI_FORMATION_FOLLOWER_CAPACITY];
    unsigned const count = (unsigned)ownerObj->GetFormationFollowers(followers, AI_FORMATION_FOLLOWER_CAPACITY);
    for (unsigned index = 0; index < count; ++index)
    {
        if (followers[index] != nullptr && followers[index]->GetID() == wantedID)
            return true;
    }
    return false;
}
