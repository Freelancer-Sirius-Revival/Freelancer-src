// FormationLeaderState: the owning ship's formation and follow-leader state, kept in
// SystemManager::FormationLeaders.
//
// It tracks the current leader, the leader's dock target and exit gate, and the gates on
// follower directives, and folds the followers into the speed envelope the Goto behavior and
// SplineMoveIdea hold to. Every function here is called with the record as its receiver. The
// record is declared in SystemManager.h.
//
// Retail: Common.dll, class FormationLeaderState.

#include "Common/SystemManager.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Behavior.h"
#include "AISteerInternal.h"
#include "X86Math/X86Math.h"
#include "Common/DecompExtended.h"

#include <cmath>

// Constants local to this file.
namespace
{
    // The default of the [Formation] key leader_min_speed_fraction.
    constexpr double DEFAULT_LEADER_MIN_SPEED_FRACTION = 0.5;
    // ComputeFormationFollowerEnvelope: a follower's lag behind its station (the projection) is
    // divided by these for the blend, in cruise and out of it.
    constexpr float CRUISE_PROJECTION_DIVISOR = 1000.0f;
    constexpr float PROJECTION_DIVISOR = 300.0f;
    // The start of the running maxima of projection and distance.
    constexpr float FOLLOWER_EXTENT_START = -10000.0f;
    // With the largest lag at or below this, every follower is well ahead of its station.
    constexpr float MIN_FOLLOWER_LAG = -20.0f;
    // Below this lag the blend is squared, and the formation is tight enough for cruise.
    constexpr float TIGHT_FOLLOWER_LAG = 20.0f;
    // A squared blend below this is zero.
    constexpr float MIN_BLEND = 0.01f;
    // Beyond the wide angle the turn rate is this part of the slowest follower's.
    constexpr double WIDE_ANGLE_TURN_SCALE = 0.2;
    // Above this cosine between the leader's and every follower's heading the formation is
    // aligned.
    constexpr double FORMATION_ALIGNED_COSINE = 0.995;
} // namespace

// Variables local to this file.
namespace
{
    // Whether a formation leader slows down and holds cruise for its escorts
    // (ComputeFormationFollowerEnvelope).
    bool s_LeaderWaitsForEscorts = true;
    // The part of the slowest escort's speed and turn rate a waiting leader keeps at least.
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

// Null while m_LeaderSuppressed is set. Otherwise the follow leader, or the formation leader
// when m_FollowLeaderWatcher watches nothing live (an empty slot stays null).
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

// The member destructors of m_FollowLeaderWatcher, then m_FormationLeaderWatcher.
// Retail: 0x062d27d0
FormationLeaderState::~FormationLeaderState()
{
}

// The two BaseWatcher members start empty through their constructors. m_Owner and
// m_FollowerScratch are not written.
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

// Damage and missile threats can release this follower or tell the whole formation to break apart.
// Retail: 0x062ebcb0
void FormationLeaderState::Update(float dt)
{
    // sys->FormationLeaders below is this same record, reached through the owner.
    SystemManager* const sys = m_Owner;
    pub::AI::Personality::FormationUseStruct const& formation = sys->PersonalityData.FormationParams;

    // While an order is pending, a leader that is no longer using a trade lane clears it. An
    // empty watcher skips the call.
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

    // Read once for the next three blocks.
    unsigned char const active = m_ForceAttackFormation;
    if (active != 0)
    {
        // The unrounded sum is compared with the unrounded limit; only strictly greater
        // zeroes it.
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
        // Missile reaction, against the personality of the timer table's owner; unordered
        // fails. A failed test clears m_BreakApartNotified.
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
            // The duration comes from sys's own personality, not through the timer table's
            // owner as above. GetFormationLeader on sys's owner object.
            m_BreakApartNotified = 1;
            float const duration = formation.BreakApartFormationMissileReactionTime;
            IObjRW* leader = nullptr;
            IObjRW* const own = sys->OwnerObject();
            (void)own->GetFormationLeader(leader);
            if (leader != nullptr)
            {
                // Receiver is Sys->Owner, the IBehaviorManager.
                sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
                // Only strictly greater makes the second call.
                if (duration > 0.0f)
                    sys->Owner->QueueNotification(leader, FORMATION_NOTIFY_SET_ATTACK, duration);
            }
        }
    }
    else if (m_BreakApartNotified == 0)
    {
        // The duration is BreakFormationDamageTriggerTime; same leader query and the same gate
        // on the second call.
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

// ============================================================================
// ComputeFormationFollowerEnvelope. See Common/SystemManager.h for the call shape and the
// out-struct fields.
//
// x87 compares are written as plain `<` / `>`: false on NaN.
//
// WIDE_ANGLE_TURN_SCALE and FORMATION_ALIGNED_COSINE are doubles: the float operand is widened
// and compared or multiplied in double, and 0.2 and 0.995 are not representable in float.
// ============================================================================

// Limit the formation leader's speed and turn rate so escorts can keep up.
// With no followers, return false without setting out->AngularSpeed.
// Retail: 0x062ebf50
bool FormationLeaderState::ComputeFormationFollowerEnvelope(FormationFollowerEnvelope* out)
{
    SystemManager* const sys = m_Owner;
    if (sys->OwnerObject() == nullptr)
        return false;

    // The one-argument IsCruiseActive overload, not the (bool&, bool&) one.
    bool cruise = false;
    sys->OwnerObject()->IsCruiseActive(cruise);

    // FLT_MAX sentinel for the per-follower minimum.
    float minFollowerAngularSpeed = FLT_MAX;

    ThrustEquipType const thrustType = cruise ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float minFollowerSpeed =
        Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType);

    // Four of the five out fields are written before the follower-count early-out, so a
    // `false` return still leaves this partial result for the caller.
    out->Speed = minFollowerSpeed;
    out->Throttle = 1.0f;
    out->AngularThrottle = 1.0f;
    out->CruiseAllowed = 1;

    // The original calls CShip::GetFormationFollowers even when the owner is not a CShip and
    // faults on the null ship; here a non-ship owner has no followers.
    CObject const* const obj = sys->OwnerObject()->Cobject();
    CShip* const ship = ObjectCast<CShip>(const_cast<CObject*>(obj), CObject::CLASS_SHIP);

    // The record's own scratch array of AI_FORMATION_FOLLOWER_CAPACITY entries.
    IObjRW** const followers = m_FollowerScratch;
    unsigned const count =
        ship != nullptr ? (unsigned)ship->GetFormationFollowers(followers, AI_FORMATION_FOLLOWER_CAPACITY) : 0;

    // Only an exactly-zero count is rejected, hence unsigned.
    if (count == 0)
        return false;

    sys->SelfTarget.RefreshPos();

    // GetTransform is called once and read through the pointer for the whole loop.
    IObjInspect const* const ext = sys->SelfTarget.Iface;
    Transform const* const ownerTransform = &ext->GetTransform();

    Vector ownerFacing = { 0.0f, 0.0f, 0.0f };
    GetNegatedIfaceDirection(&ownerFacing, sys->OwnerObject());

    float maxProjection = FOLLOWER_EXTENT_START;
    float maxDistance = FOLLOWER_EXTENT_START;
    float minAlignCos = 1.0f;

    for (unsigned index = 0; index < count; ++index)
    {
        IObjRW* const follower = followers[index];
        if (follower == nullptr)
            continue;

        // Running minimum seeded from the owner's own speed.
        float const followerSpeed = follower->GetSpeed(1.0f, thrustType);
        if (followerSpeed < minFollowerSpeed)
            minFollowerSpeed = followerSpeed;

        // Called directly rather than through Behavior_GetAngularSpeedXY (no null case in the
        // loop).
        float const followerAngularSpeed = follower->GetAngularSpeedXY(1.0f, 0.0f);
        if (followerAngularSpeed < minFollowerAngularSpeed)
            minFollowerAngularSpeed = followerAngularSpeed;

        // The follower's own station, in the leader's local frame.
        Vector formationOffset = { 0.0f, 0.0f, 0.0f };
        follower->GetFormationOffset(formationOffset);

        sys->SelfTarget.RefreshPos();

        // Only the rotation is applied to the offset.
        Vector rotatedOffset;
        Acquire3DMathEngine()->TransformMatrix(rotatedOffset, ownerTransform->rotation, formationOffset);

        Vector const desiredPos = { rotatedOffset.x + sys->SelfTarget.CachedPos.x,
                                    rotatedOffset.y + sys->SelfTarget.CachedPos.y,
                                    rotatedOffset.z + sys->SelfTarget.CachedPos.z };

        Vector followerPos = { 0.0f, 0.0f, 0.0f };
        GetIfacePositionOrZero(&followerPos, follower);
        Vector const delta = { desiredPos.x - followerPos.x,
                               desiredPos.y - followerPos.y,
                               desiredPos.z - followerPos.z };

        // A second, fresh GetTransform() call (the hoisted pointer is not reused here);
        // the owner's forward axis.
        Matrix const& r = ext->GetTransform().rotation;
        Vector const ownerForward = { -r.e[0][2], -r.e[1][2], -r.e[2][2] };

        Vector deltaDir;
        VecNormalize3(&delta, &deltaDir);
        double const cosine = ClampedDot3(deltaDir, ownerForward);

        // The distance is stored rounded; the projection uses the unrounded one.
        double const distance = std::sqrt(((double)delta.z * delta.z +
                                           (double)delta.y * delta.y) +
                                          (double)delta.x * delta.x);
        float const distanceRounded = (float)distance;
        double const projection = cosine * distance;

        // Running maximum of the signed longitudinal offset (positive == the follower is
        // behind its station).
        if (projection > (double)maxProjection)
            maxProjection = (float)projection;

        if (distanceRounded > maxDistance)
            maxDistance = distanceRounded;

        // Running minimum of how well the formation is aligned (compared unrounded).
        Vector followerFacing;
        GetNegatedIfaceDirection(&followerFacing, follower);
        double const alignCos = ClampedDot3(ownerFacing, followerFacing);
        if (alignCos < (double)minAlignCos)
            minAlignCos = (float)alignCos;
    }

    // The widest follower distance is computed and never read.
    (void)maxDistance;

    // Uses the cruise flag sampled at the top, not re-queried.
    float const projectionDivisor = cruise ? CRUISE_PROJECTION_DIVISOR : PROJECTION_DIVISOR;

    // <= MIN_FOLLOWER_LAG (or unordered): every follower is already well ahead of its station
    // and there is nothing for the leader to wait for.
    if (maxProjection > MIN_FOLLOWER_LAG)
    {
        // The blend stays on the x87 stack throughout.
        double blend = (double)maxProjection / projectionDivisor;
        // Squared only below TIGHT_FOLLOWER_LAG; at or above it the linear ratio is used as-is.
        // A leader that does not wait squares it always.
        if (maxProjection < TIGHT_FOLLOWER_LAG || !s_LeaderWaitsForEscorts)
        {
            blend = blend * blend;
            if (blend < (double)MIN_BLEND)
                blend = 0.0;
        }

        // Speed - Blend*Speed, rounded, then floored at s_LeaderMinSpeedFraction of the speed,
        // or the full speed for a leader that does not wait (rounded target against the
        // unrounded floor).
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

        // The first compare uses the unrounded angle, the second the rounded copy.
        double const angleExact = std::acos((double)minAlignCos);
        float const angle = (float)angleExact;

        // The constructor seeds them with 0.1f and 0.2f radians.
        float const narrowAngle = m_FormationNarrowAngle;
        float const wideAngle = m_FormationWideAngle;

        float angularTarget;
        if (angleExact < (double)narrowAngle)
        {
            // The FLT_MAX sentinel: the clamp below turns it into "no angular limit".
            angularTarget = FLT_MAX;
        }
        else if (angle < wideAngle)
        {
            // Floored at s_LeaderMinSpeedFraction (half) of the minimum angular speed. With
            // the constructor's 0.1/0.2 seeds the ramp peaks at exactly that half, so the whole
            // band collapses to the floor; other seeds or fractions make the ramp live.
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

        // Clamp down to the slowest follower's turn rate.
        if (angularTarget > minFollowerAngularSpeed)
            angularTarget = minFollowerAngularSpeed;
        out->AngularSpeed = angularTarget;

        out->AngularThrottle = Behavior_GetProjectedAxisThrottleXY(sys->OwnerObject(), angularTarget);
    }
    else
    {
        // Nothing to hold back for: the owner's own full speed and turn rate.
        out->Speed = Behavior_GetSpeed(sys->OwnerObject(), 1.0f, thrustType);
        out->Throttle = 1.0f;
        // Both arguments 1.0f, unlike the in-loop (1.0f, 0.0f).
        out->AngularSpeed = Behavior_GetAngularSpeedXY(sys->OwnerObject(), 1.0f, 1.0f);
        out->AngularThrottle = 1.0f;
    }

    // While cruising, or for a leader that does not wait, the flag keeps the 1 stored above.
    // Otherwise it means "the formation is tight"; NaN in either test writes 0.
    if (!cruise && s_LeaderWaitsForEscorts)
        out->CruiseAllowed =
            (maxProjection < TIGHT_FOLLOWER_LAG && (double)minAlignCos > FORMATION_ALIGNED_COSINE) ? 1 : 0;

    return true;
}

// ----------------------------------------------------------------------------
// The two leader watchers. m_FormationLeaderWatcher watches the formation leader,
// m_FollowLeaderWatcher the follow leader; the per-leader state bytes are dropped whenever
// the watched leader changes identity.
// ----------------------------------------------------------------------------

// Clears the per-leader state bytes.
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
        // Our own ship's id first, then target's.
        unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
        if (target->GetID() == selfID)
            return;

        // target's id first, then the watched leader's.
        if (IsWatcherLive(m_FormationLeaderWatcher))
        {
            unsigned int const targetID = target->GetID();
            if (WatchedObject(m_FormationLeaderWatcher)->GetID() != targetID)
                m_LeaderSuppressed = 0;
        }

        // The watched leader's id first, then target's.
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

// Following oneself clears the follow target. Forward the resulting target to the ship.
// Retail: 0x062ec970
void FormationLeaderState::SetFollowLeader(IObjRW* target)
{
    if (target != nullptr)
    {
        // target is our own ship: stop following.
        unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
        if (target->GetID() == selfID)
        {
            m_FollowLeaderWatcher.Set(nullptr);
        }
        else
        {
            // The watched leader's id first, then target's (both tests).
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

    // Hands the follow leader on to the owning ship's IObjAffect::SetFollowLeader.
    IObjRW* const followLeader = WatchedObject(m_FollowLeaderWatcher);
    IObjRW* const ownerObj = m_Owner->OwnerObject();
    static_cast<IObjAffect*>(ownerObj)->SetFollowLeader(followLeader);
}

// Refresh the formation leader and announce an unexpected loss unless a release or jump explains it.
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
            // Our own ship's id first, then the leader's.
            unsigned int const selfID = m_Owner->SelfTarget.Iface->GetID();
            bool const leaderIsSelf = formationLeader->GetID() == selfID;

            if (!leaderIsSelf && !formationLeader->IsDying())
            {
                SetFormationLeader(formationLeader);
                m_LeaderHasForcedOrder = 0;

                // The CEqObj cast is null when the class mask misses; GetBehaviorInterface is
                // called on it regardless.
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

            // IsDying is asked again (a second call on the dying path).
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

// ----------------------------------------------------------------------------
// FormationLeaderState accessors.
// ----------------------------------------------------------------------------

// The flag is stored as given, not derived from the value.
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

// The getter half of SetLeaderExitGateID.
// Retail: 0x062ec680
bool FormationLeaderState::TryGetLeaderExitGateID(unsigned int* out) const
{
    if (m_LeaderExitGateIDValid != 0)
        *out = m_LeaderExitGateID;
    return m_LeaderExitGateIDValid != 0;
}

// Only NPCs get a timed exit maneuver while breaking formation.
// Retail: 0x062ecc00
bool FormationLeaderState::IsWithinFormationExitTime() const
{
    SystemManager* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (m_BreakingFormation == 0)
        return false;
    // Strictly less (unordered is false).
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// Forced attack formation takes precedence during its active phase, except when the leader
// is in the Face behavior. A ship already breaking formation gets time to finish its exit.
// Retail: 0x062ecb20
bool FormationLeaderState::FollowerDirectiveGateA() const
{
    SystemManager* const sys = m_Owner;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (sys->PersonalityData.JobParams.ForceAttackFormation == 0)
        return false;
    // The same gate byte GetCurrentLeader reads.
    if (m_LeaderSuppressed != 0)
        return false;
    // The formation leader watcher's object.
    IObjRW* const watched = WatchedObject(m_FormationLeaderWatcher);
    if (watched == nullptr)
        return false;

    if (m_BreakingFormation == 0 && m_ForceAttackFormation != 0)
    {
        IBehaviorManager* const mgr = GetBehaviorManager(watched);
        // The leader's current behavior.
        if (mgr != nullptr && mgr->GetCurrentBehaviorIndex() == BEHAVIOR_FACE)
            return false;
        // Strictly greater or unordered is false.
        return m_ForceAttackCycleTimer <= sys->PersonalityData.FormationParams.ForceAttackFormationActiveTime;
    }

    // Sys->Owner (the IBehaviorManager).
    if (sys->Owner->GetCurrentBehaviorIndex() != BEHAVIOR_FORMATION)
        return false;
    if (sys->SelfTarget.Iface->IsPlayer())
        return false;
    if (m_BreakingFormation == 0)
        return false;
    // Same test as IsWithinFormationExitTime.
    return m_BreakFormationTimer < sys->PersonalityData.FormationParams.FormationExitMaxTime;
}

// Helpers local to this file.
namespace
{
    // The formation leader of the ship the record belongs to: GetFormationLeader on
    // SystemManager::Watcher's object into a zeroed local.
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
    // The second notification needs delay > 0 (unordered skips).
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

// The follow leader as an IObjRW, or null while m_LeaderSuppressed is set.
// Retail: 0x062ecad0
IObjRW* FormationLeaderState::GetFollowLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    return WatchedObject(m_FollowLeaderWatcher);
}

// Asks the record owner's ship to cancel its formation request (REQUEST_EVENT_FORMATION,
// own id, -1). With no watched ship nothing is asked and the result is 0.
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

// The formation leader, or null while m_LeaderSuppressed is set.
// Retail: 0x062ecab0
IObjRW* FormationLeaderState::GetFormationLeader() const
{
    if (m_LeaderSuppressed != 0)
        return nullptr;
    return WatchedObject(m_FormationLeaderWatcher);
}

// GetFormationFollowers fills m_FollowerScratch (at most AI_FORMATION_FOLLOWER_CAPACITY
// entries).
//
// The count guard rejects only an exactly-zero count and the loop compares unsigned, so the
// count is unsigned.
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
