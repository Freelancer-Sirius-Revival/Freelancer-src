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
    constexpr float CRUISE_PROJECTION_DIVISOR = 1000.0f;
    constexpr float PROJECTION_DIVISOR = 300.0f;
    constexpr float FOLLOWER_EXTENT_START = -10000.0f;
    // In metres. Up to this distance the leader does not wait.
    constexpr float MIN_FOLLOWER_LAG = -20.0f;
    // In metres. Below this distance the leader waits less and can start its cruise engine.
    constexpr float TIGHT_FOLLOWER_LAG = 20.0f;
    constexpr float MIN_BLEND = 0.01f;
    // The part of the turn rate of the slowest follower.
    constexpr double WIDE_ANGLE_TURN_SCALE = 0.2;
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

// The follow leader comes before the formation leader. Null after SuppressCurrentLeader.
// Retail: 0x062ecaf0
IObjRW* FormationLeaderState::GetCurrentLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    CWatchable const* slot = m_FollowLeaderWatcher.Target();
    if (!IsLiveWatchable(slot))
        slot = m_FormationLeaderWatcher.Target();
    return ObjRwFromWatchable(slot);
}

// Retail: 0x062ec6a0
void FormationLeaderState::SuppressCurrentLeader()
{
    m_LeaderSuppressed = 1;
}

// Retail: 0x062d27d0
FormationLeaderState::~FormationLeaderState()
{
}

// Retail: 0x062ebbc0
FormationLeaderState::FormationLeaderState()
{
    m_FormationNarrowAngle = 0.1f;
    m_FormationWideAngle = 0.2f;

    m_BreakingFormation = 0;
    m_BreakFormationTimer = 0.0f;
    m_ForceAttackCycleTimer = 0.0f;
    m_OrderPending = 0;
    m_LeaderExitGateIDValid = 0;
    m_LeaderExitGateID = 0;
    m_OrderMidLane = 0;

    m_LeaderDockTargetIDValid = 0;
    m_LeaderDockTargetID = 0;
    m_OrderSpawnOffset = 0.0f;
    m_OrderEntranceRingID = 0;
    m_OrderNextRingID = 0;
    m_LeaderHasForcedOrder = 0;
    m_ForceAttackFormation = 0;
    m_LeaderSuppressed = 0;
    m_BreakApartNotified = 0;
    m_ReleaseRequested = 0;
}

// After damage or with a missile on the way the ship leaves the formation, or the whole formation
// breaks apart.
// Retail: 0x062ebcb0
void FormationLeaderState::Update(float dt)
{
    SystemManager* const sys = m_Owner;
    pub::AI::Personality::FormationUseStruct const& formation = sys->PersonalityData.FormationParams;

    // The order ends when the leader has left the trade lane.
    if (m_OrderPending != 0 && m_LeaderSuppressed == 0)
    {
        CWatchable const* watched = m_FollowLeaderWatcher.Target();
        if (watched == nullptr || ObjRwFromWatchable(watched) == nullptr)
            watched = m_FormationLeaderWatcher.Target();

        if (watched != nullptr)
        {
            IObjRW* const leader = ObjRwFromWatchable(watched);
            if (leader != nullptr)
            {
                bool usingTradeLane = false;
                (void)leader->IsUsingTradelane(&usingTradeLane);
                if (!usingTradeLane)
                    m_OrderPending = 0;
            }
        }
    }

    unsigned char const active = m_ForceAttackFormation;
    if (active != 0)
    {
        double const sum = (double)dt + (double)m_ForceAttackCycleTimer;
        m_ForceAttackCycleTimer = (float)sum;
        double const limit = (double)formation.ForceAttackFormationUnactiveTime
                           + (double)formation.ForceAttackFormationActiveTime;
        if (sum > limit)
            m_ForceAttackCycleTimer = 0.0f;

        if (sys->FormationLeaders.m_LeaderSuppressed == 0 &&
            IsWatcherLive(sys->FormationLeaders.m_FormationLeaderWatcher))
            m_BreakingFormation = 0;
    }

    if (sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_BREAK_FORMATION_DAMAGE].Active != 0 &&
        active != 0 &&
        sys->FormationLeaders.m_LeaderSuppressed == 0)
    {
        if (IsWatcherLive(sys->FormationLeaders.m_FormationLeaderWatcher))
            m_BreakingFormation = 1;
    }

    float const impactTime = sys->Timers.GetMinMissileImpactTime();
    if (impactTime > 0.0f)
    {
        float const threshold = sys->Timers.GetOwner()->PersonalityData.FormationParams.BreakFormationMissileReactionTime;
        if (impactTime <= threshold && active != 0 && sys->FormationLeaders.m_LeaderSuppressed == 0)
        {
            if (IsWatcherLive(sys->FormationLeaders.m_FormationLeaderWatcher))
                m_BreakingFormation = 1;
        }
    }

    if (sys->Timers.GetTimers()[SystemManagerTimerTable::TIMER_BREAK_APART_FORMATION_DAMAGE].Active == 0)
    {
        bool breakApart = false;
        if (impactTime > 0.0f)
        {
            float const threshold =
                sys->Timers.GetOwner()->PersonalityData.FormationParams.BreakApartFormationMissileReactionTime;
            breakApart = impactTime <= threshold;
        }

        if (!breakApart)
        {
            m_BreakApartNotified = 0;
        }
        else if (m_BreakApartNotified == 0)
        {
            m_BreakApartNotified = 1;
            float const duration = formation.BreakApartFormationMissileReactionTime;
            IObjRW* leader = nullptr;
            IObjRW* const own = sys->OwnerObject();
            (void)own->GetFormationLeader(leader);
            if (leader != nullptr)
            {
                sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
                if (duration > 0.0f)
                    sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, duration);
            }
        }
    }
    else if (m_BreakApartNotified == 0)
    {
        m_BreakApartNotified = 1;
        float const duration = formation.BreakFormationDamageTriggerTime;
        IObjRW* leader = nullptr;
        IObjRW* const own = sys->OwnerObject();
        (void)own->GetFormationLeader(leader);
        if (leader != nullptr)
        {
            sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
            if (duration > 0.0f)
                sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, duration);
        }
    }

    if (m_BreakingFormation != 0)
        m_BreakFormationTimer = (float)((double)dt + (double)m_BreakFormationTimer);
    else
        m_BreakFormationTimer = 0.0f;
}

// Without followers the result is false, and out->AngularSpeed has no value.
// Retail: 0x062ebf50
bool FormationLeaderState::ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out)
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
    out->CruiseAllowed = 1;

    CObject const* const obj = sys->OwnerObject()->Cobject();
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

    IObjRW** const followers = m_FollowerScratch;
    unsigned const count =
        ship != nullptr ? (unsigned)ship->GetFormationFollowers(followers, AI_FORMATION_FOLLOWER_CAPACITY) : 0;

    if (count == 0)
        return false;

    sys->SelfTarget.RefreshPos();

    IObjInspect const* const ext = sys->SelfTarget.Iface;
    Transform const* const ownerTransform = &ext->GetTransform();

    Vector ownerFacing = { 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&ownerFacing, sys->OwnerObject());

    float maxProjection = FOLLOWER_EXTENT_START;
    float minAlignCos = 1.0f;

    for (unsigned index = 0; index < count; ++index)
    {
        IObjRW* const follower = followers[index];
        if (follower == nullptr)
            continue;

        float const followerSpeed = follower->GetSpeed(1.0f, thrustType);
        if (followerSpeed < minFollowerSpeed)
            minFollowerSpeed = followerSpeed;

        float const followerAngularSpeed = follower->GetAngularSpeedXY(1.0f, 0.0f);
        if (followerAngularSpeed < minFollowerAngularSpeed)
            minFollowerAngularSpeed = followerAngularSpeed;

        // In the space of the leader.
        Vector formationOffset = { 0.0f, 0.0f, 0.0f };
        follower->GetFormationOffset(formationOffset);

        sys->SelfTarget.RefreshPos();

        Vector const rotatedOffset = RotateVector(ownerTransform->rotation, formationOffset);

        Vector const desiredPos = { rotatedOffset.x + sys->SelfTarget.CachedPos.x,
                                    rotatedOffset.y + sys->SelfTarget.CachedPos.y,
                                    rotatedOffset.z + sys->SelfTarget.CachedPos.z };

        Vector followerPos = { 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&followerPos, follower);
        Vector const delta = { desiredPos.x - followerPos.x,
                               desiredPos.y - followerPos.y,
                               desiredPos.z - followerPos.z };

        Matrix const& r = ext->GetTransform().rotation;
        Vector const ownerForward = { -r.e[0][2], -r.e[1][2], -r.e[2][2] };

        Vector deltaDir;
        VecNormalize3(&delta, &deltaDir);
        double const cosine = ClampedDot3(deltaDir, ownerForward);

        double const distance = std::sqrt(((double)delta.z * delta.z +
                                           (double)delta.y * delta.y) +
                                          (double)delta.x * delta.x);
        double const projection = cosine * distance;

        // Positive if the follower is behind its place.
        if (projection > (double)maxProjection)
            maxProjection = (float)projection;

        Vector followerFacing;
        GetNegatedIfaceDirection(&followerFacing, follower);
        double const alignCos = ClampedDot3(ownerFacing, followerFacing);
        if (alignCos < (double)minAlignCos)
            minAlignCos = (float)alignCos;
    }

    float const projectionDivisor = cruise ? CRUISE_PROJECTION_DIVISOR : PROJECTION_DIVISOR;

    // Otherwise all followers are ahead of their places.
    if (maxProjection > MIN_FOLLOWER_LAG)
    {
        double blend = (double)maxProjection / projectionDivisor;
        if (maxProjection < TIGHT_FOLLOWER_LAG || !s_LeaderWaitsForEscorts)
        {
            blend = blend * blend;
            if (blend < (double)MIN_BLEND)
                blend = 0.0;
        }

        float targetSpeed = (float)((double)minFollowerSpeed -
                                               blend * minFollowerSpeed);
        double const speedFloor = s_LeaderWaitsForEscorts
                                      ? (double)minFollowerSpeed * s_LeaderMinSpeedFraction
                                      : (double)minFollowerSpeed;
        if ((double)targetSpeed < speedFloor)
            targetSpeed = (float)speedFloor;
        out->Speed = targetSpeed;

        out->Throttle =
            Behavior_GetProjectedThrottle(sys->OwnerObject(), targetSpeed, thrustType);

        double const angleExact = X87Acos((double)minAlignCos);
        float const angle = (float)angleExact;

        // In radians.
        float const narrowAngle = m_FormationNarrowAngle;
        float const wideAngle = m_FormationWideAngle;

        float angularTarget;
        if (angleExact < (double)narrowAngle)
        {
            // The slowest follower limits this below.
            angularTarget = FLT_MAX;
        }
        else if (angle < wideAngle)
        {
            // With the default angles and fraction the result is always angularFloor.
            angularTarget = (float)(
                ((double)wideAngle - angle) *
                ((double)minFollowerAngularSpeed / wideAngle));
            double const angularFloor = (double)minFollowerAngularSpeed * s_LeaderMinSpeedFraction;
            if ((double)angularTarget < angularFloor)
                angularTarget = (float)angularFloor;
        }
        else
        {
            angularTarget = (float)((double)minFollowerAngularSpeed * WIDE_ANGLE_TURN_SCALE);
        }

        if (angularTarget > minFollowerAngularSpeed)
            angularTarget = minFollowerAngularSpeed;
        out->AngularSpeed = angularTarget;
    }
    else
    {
        out->Speed = Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType);
        out->Throttle = 1.0f;
        out->AngularSpeed = Behavior_GetAngularSpeedXY(sys->OwnerObject(), 1.0f, 1.0f);
    }

    if (!cruise && s_LeaderWaitsForEscorts)
        out->CruiseAllowed =
            (maxProjection < TIGHT_FOLLOWER_LAG && (double)minAlignCos > FORMATION_ALIGNED_COSINE) ? 1 : 0;

    return true;
}

void FormationLeaderState::ClearLeaderStateBytes()
{
    m_OrderPending = 0;
    m_LeaderExitGateIDValid = 0;
    m_LeaderDockTargetIDValid = 0;
    m_BreakingFormation = 0;
    m_LeaderHasForcedOrder = 0;
    m_OrderMidLane = 0;
    m_ForceAttackFormation = 0;
    m_BreakApartNotified = 0;
}

// Retail: 0x062ec870
void FormationLeaderState::SetFormationLeader(IObjRW* target)
{
    if (target != nullptr)
    {
        unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
        if (target->GetID() == selfID)
            return;

        if (IsWatcherLive(m_FormationLeaderWatcher))
        {
            unsigned int const targetID = target->GetID();
            if (WatchedObject(m_FormationLeaderWatcher)->GetID() != targetID)
                m_LeaderSuppressed = 0;
        }

        bool sameLeader = false;
        if (IsWatcherLive(m_FormationLeaderWatcher))
        {
            unsigned int const watchedID = WatchedObject(m_FormationLeaderWatcher)->GetID();
            sameLeader = target->GetID() == watchedID;
        }

        if (!sameLeader)
        {
            ClearLeaderStateBytes();
            m_LeaderSuppressed = 0;
        }
    }
    else
    {
        m_LeaderSuppressed = 0;
    }

    m_FormationLeaderWatcher.Set(target);
}

// A ship that is told to follow itself stops following.
// Retail: 0x062ec970
void FormationLeaderState::SetFollowLeader(IObjRW* target)
{
    if (target != nullptr)
    {
        unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
        if (target->GetID() == selfID)
        {
            m_FollowLeaderWatcher.Set(nullptr);
        }
        else
        {
            if (IsWatcherLive(m_FollowLeaderWatcher))
            {
                unsigned int const watchedID = WatchedObject(m_FollowLeaderWatcher)->GetID();
                if (watchedID != target->GetID())
                    m_LeaderSuppressed = 0;
            }

            bool sameLeader = false;
            if (IsWatcherLive(m_FollowLeaderWatcher))
            {
                unsigned int const watchedID = WatchedObject(m_FollowLeaderWatcher)->GetID();
                sameLeader = target->GetID() == watchedID;
            }

            if (!sameLeader)
            {
                ClearLeaderStateBytes();
                m_LeaderSuppressed = 0;
            }

            m_FollowLeaderWatcher.Set(target);
        }
    }
    else
    {
        m_LeaderSuppressed = 0;
        m_FollowLeaderWatcher.Set(nullptr);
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
        IObjRW* const ownerObj = m_Owner->OwnerObject();

        IObjRW* formationLeader = nullptr;
        ownerObj->GetFormationLeader(formationLeader);

        if (formationLeader != nullptr)
        {
            unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
            bool const leaderIsSelf = formationLeader->GetID() == selfID;

            if (!leaderIsSelf && !formationLeader->IsDying())
            {
                SetFormationLeader(formationLeader);
                m_LeaderHasForcedOrder = 0;

                CObject const* const leaderObj = formationLeader->Cobject();
                CEqObj* const leaderEq = ObjectCast<CEqObj>(const_cast<CObject*>(leaderObj), CObject::CLASS_EQ_OBJ);

                IBehaviorManager* const leaderMgr = leaderEq->GetBehaviorInterface();
                if (leaderMgr == nullptr)
                {
                    m_ReleaseRequested = 0;
                    return;
                }

                IDirectiveInfo const* const directive = leaderMgr->GetCurrentDirective();
                bool const forcedOrder = directive->Kind == DIRECTIVE_INFO_BEHAVIOR && directive->IsAlwaysExecute();
                m_ReleaseRequested = 0;
                m_LeaderHasForcedOrder = forcedOrder ? 1 : 0;
                return;
            }

            if (formationLeader->IsDying())
            {
                IObjRW* const ship = m_Owner->OwnerObject();
                static_cast<IObjAffect*>(ship)->PlayShipVoice(SHIP_VOICE_FORMATION_LOST, 0);
                SetFormationLeader(nullptr);
                m_ReleaseRequested = 0;
                return;
            }
        }
    }

    if (m_ReleaseRequested == 0 && m_LeaderSuppressed == 0 && IsWatcherLive(m_FormationLeaderWatcher) &&
        m_LeaderExitGateIDValid == 0)
    {
        IObjRW* const ship = m_Owner->OwnerObject();
        static_cast<IObjAffect*>(ship)->PlayShipVoice(SHIP_VOICE_FORMATION_LOST, 0);
    }

    SetFormationLeader(nullptr);
    m_ReleaseRequested = 0;
}

// Retail: 0x062ec590
void FormationLeaderState::SetLeaderDockTargetID(unsigned int value, unsigned char flag)
{
    m_LeaderDockTargetID = value;
    m_LeaderDockTargetIDValid = flag;
}

// Retail: 0x062ec5b0
unsigned char FormationLeaderState::TryGetLeaderDockTargetID(unsigned int* out) const
{
    unsigned char const valid = m_LeaderDockTargetIDValid;
    if (valid)
        *out = m_LeaderDockTargetID;
    return valid;
}

// Retail: 0x062ec5d0
void FormationLeaderState::SetDirectiveOrder(unsigned char orderPending, unsigned int entranceRingID,
                                              unsigned int nextRingID, unsigned char midLane, float spawnOffset)
{
    m_OrderPending = orderPending;
    m_OrderEntranceRingID = entranceRingID;
    m_OrderNextRingID = nextRingID;
    m_OrderMidLane = midLane;
    m_OrderSpawnOffset = spawnOffset;
}

// Retail: 0x062ec610
void FormationLeaderState::GetDirectiveOrder(FollowerDirectiveOrder* out) const
{
    out->EntranceRingID = m_OrderEntranceRingID;
    out->NextRingID = m_OrderNextRingID;
    out->OrderPending = m_OrderPending;
    out->MidLane = m_OrderMidLane;
    out->SpawnOffset = m_OrderSpawnOffset;
}

// Retail: 0x062ec650
void FormationLeaderState::SetLeaderExitGateID(unsigned int value)
{
    if (value == 0)
    {
        m_LeaderExitGateID = 0;
        m_LeaderExitGateIDValid = 0;
        return;
    }
    m_LeaderExitGateID = value;
    m_LeaderExitGateIDValid = 1;
}

// Retail: 0x062ec680
bool FormationLeaderState::TryGetLeaderExitGateID(unsigned int* out) const
{
    if (m_LeaderExitGateIDValid != 0)
        *out = m_LeaderExitGateID;
    return m_LeaderExitGateIDValid != 0;
}

// Retail: 0x062ecc00
bool FormationLeaderState::IsWithinFormationExitTime() const
{
    SystemManager* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (m_BreakingFormation == 0)
        return false;
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// True in the active phase of a forced attack formation, unless the leader is in the Face behavior,
// and while a ship that leaves the formation still has time for that.
// Retail: 0x062ecb20
bool FormationLeaderState::FollowerDirectiveGateA() const
{
    SystemManager* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (sys->PersonalityData.JobParams.ForceAttackFormation == 0)
        return false;
    if (m_LeaderSuppressed != 0)
        return false;
    IObjRW* const watched = WatchedObject(m_FormationLeaderWatcher);
    if (watched == nullptr)
        return false;

    if (m_BreakingFormation == 0 && m_ForceAttackFormation != 0)
    {
        IBehaviorManager* const mgr = GetBehaviorManager(watched);
        if (mgr != nullptr && mgr->GetCurrentBehaviorIndex() == BEHAVIOR_FACE)
            return false;
        return m_ForceAttackCycleTimer <= sys->PersonalityData.FormationParams.ForceAttackFormationActiveTime;
    }

    if (sys->Owner->GetCurrentBehaviorIndex() != BEHAVIOR_FORMATION)
        return false;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (m_BreakingFormation == 0)
        return false;
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// Helpers local to this file.
namespace
{
    IObjRW* FormationLeaderOfRecordOwner(SystemManager* sys)
    {
        IObjRW* const self = sys->OwnerObject();
        IObjRW* leader = nullptr;
        self->GetFormationLeader(leader);
        return leader;
    }
} // namespace

// Retail: 0x062ecc60
void FormationLeaderState::NotifyLeaderBreakApart(float delay)
{
    IObjRW* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
    if (delay > 0.0f)
        m_Owner->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, delay);
}

// Retail: 0x062ecce0
void FormationLeaderState::NotifyLeaderRegroup()
{
    IObjRW* const leader = FormationLeaderOfRecordOwner(m_Owner);
    if (leader == nullptr)
        return;
    m_Owner->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, 0.0f);
}

// Retail: 0x062ecc50
void FormationLeaderState::SetForceAttackFormation(unsigned char value)
{
    m_ForceAttackFormation = value;
}

// Retail: 0x062ecad0
IObjRW* FormationLeaderState::GetFollowLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    return WatchedObject(m_FollowLeaderWatcher);
}

// Asks for the end of the formation.
// Retail: 0x062ecd30
int FormationLeaderState::RequestRelease()
{
    SystemManager* const sys = m_Owner;
    m_ReleaseRequested = 1;
    unsigned int const id = sys->SelfTarget.Iface->GetID();
    IObjRW* const self = sys->OwnerObject();
    if (self == nullptr)
        return 0;
    return ObjAffectOf(self)->RequestCancel(REQUEST_EVENT_FORMATION, &id, -1);
}

// Retail: 0x062ecab0
IObjRW* FormationLeaderState::GetFormationLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    return WatchedObject(m_FormationLeaderWatcher);
}

// Retail: 0x062ec520
bool FormationLeaderState::IsIDAmongOwnerFormationFollowers(unsigned wantedID)
{
    IObjRW* const ownerObj = m_Owner->OwnerObject();
    if (ownerObj == nullptr)
        return false;

    unsigned const count = (unsigned)ownerObj->GetFormationFollowers(m_FollowerScratch, AI_FORMATION_FOLLOWER_CAPACITY);
    if (count == 0)
        return false;

    for (unsigned index = 0; index < count; ++index)
    {
        if (m_FollowerScratch[index] != nullptr && m_FollowerScratch[index]->GetID() == wantedID)
            return true;
    }
    return false;
}
