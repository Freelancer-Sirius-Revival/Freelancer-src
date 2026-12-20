// CMatchThrottle2Idea: matches the throttle of a watched ship, from the distance and closing
// speed to it, and so holds station behind it.
//
// The class is declared in MatchThrottle2Idea.h. Update converts the distance and speed through
// the ship's thrust model into a throttle for the ThrustManager; CTrailBehavior embeds it.
//
// Retail: Common.dll, class MatchThrottle2Idea.

#include "MatchThrottle2Idea.h"
#include "Decomp/BitCast.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"
#include "Common/DecompExtended.h"

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"

// ----------------------------------------------------------------------------
// CMatchThrottle2Idea
// ----------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The bits of the first guess of the fast inverse square root.
    constexpr int INV_SQRT_SEED = 0x5f3759df;

    // A follower engages cruise once the watched ship is faster than this.
    constexpr float CRUISE_JOIN_SPEED = 30.0f;

    // Inside this part of the standoff distance the aim is zero.
    constexpr double STANDOFF_HOLD_FRACTION = 0.95;

    // A watched ship that cruises at a matching throttle above this lifts the follower's cruise
    // throttle to s_FollowerMinCruiseThrottle.
    constexpr float LEADER_CRUISE_THROTTLE = 0.8f;

    // A target outside the bearing cone and farther than this from the ship gets no catch-up
    // and no thrusters.
    constexpr float OFF_BEARING_CLEARANCE = 200.0f;

    // A throttle above this switches the thrusters on.
    constexpr float THRUSTERS_THROTTLE = 2.0f;

    // A watched ship's nudge vector shorter than this is not matched.
    constexpr float MIN_NUDGE_LENGTH = 0.1f;

    // The shared end of SetWatchAndPosition and SetWatchAndDistance: the watched object is
    // read back (watching null crashes) and its position copied to
    // PathfindManager::CachedTargetPosition.
    void MirrorWatchedPosition(IBehaviorManager* context, BaseWatcher const& watcher)
    {
        PathfindManager* const pathfind = context->GetPathfind();
        pathfind->CachedTargetPosition = WatchedObject(watcher)->GetPosition();
    }

    // The distance beyond which a follower catches up, and the cruise throttle it does so at.
    float s_CatchUpRange = 500.0f;
    float s_CatchUpCruiseThrottle = 1.2f;
    // The cruise throttle a follower keeps at least while its leader cruises above it.
    float s_FollowerMinCruiseThrottle = 0.8f;
    // Whether only an NPC follower switches its thrusters on to catch up.
    bool s_CatchUpThrustersNpcOnly = true;

    const DecompExtended::Key MATCH_THROTTLE_KEYS[] = {
        DecompExtended::Float("Formation", "catch_up_range", &s_CatchUpRange, 500.0f,
                            DecompExtended::SIDE_BOTH, "m",
                            "Distance from its slot beyond which a formation member or follower "
                            "catches up in cruise at catch_up_cruise_throttle instead of "
                            "matching its leader's throttle. Trail orders use 1500.")
            .AtLeast(0.0),
        DecompExtended::Float("Formation", "catch_up_cruise_throttle", &s_CatchUpCruiseThrottle,
                            1.2f, DecompExtended::SIDE_BOTH, "fraction of cruise speed",
                            "Cruise throttle of a formation member or follower that catches up; "
                            "[AI] max_cruise_throttle caps it.")
            .AtLeast(0.0),
        DecompExtended::Float("Formation", "follower_min_cruise_throttle",
                            &s_FollowerMinCruiseThrottle, 0.8f, DecompExtended::SIDE_BOTH,
                            "fraction of cruise speed",
                            "Cruise throttle a formation member or follower keeps at least while "
                            "its leader cruises at a matching throttle above 0.8.")
            .AtLeast(0.0),
        DecompExtended::Bool("Formation", "catch_up_thrusters_npc_only", &s_CatchUpThrustersNpcOnly,
                           true, DecompExtended::SIDE_CLIENT,
                           "Only NPC followers switch their thrusters on to catch up; false lets "
                           "the formation and follow autopilot of the player's ship use them "
                           "too."),
    };

    DecompExtended::Registration s_MatchThrottleKeysRegistration(MATCH_THROTTLE_KEYS);
} // namespace

// Retail: 0x062d5aa0
CMatchThrottle2Idea::CMatchThrottle2Idea()
    : CBaseIdea()
    , m_Watcher()
    , m_Position{ 0.0f, 0.0f, 0.0f }
    , m_Distance(0.0f)
    , m_ReferenceSpeed(0.0f)
    , m_ThrottleBias(0.0f)
    , m_MaxBearing(PI_FLOAT / 4.0f)
    , m_MatchCruise(1)
    , m_KeepThrottleOnCommit(0)
    , m_MatchNudge(0)
    , m_AllowAfterburner(0)
    , m_AllowCatchUp(1)
    , m_CatchingUp(0)
    , m_ClosingFloor(-200.0f)
    , m_ClosingBias(-0.5f)
    , m_CruiseSpeed(0.0f)
    , m_EngineSpeed(0.0f)
    , m_ClosingWindow(5.0f)
    , m_CatchUpRange(s_CatchUpRange)
{
}

// Derive the divisors for the throttle correction from the time to reach full speed
// under cruise and engine power.
// Retail: 0x062d5b50
bool CMatchThrottle2Idea::SetContext(IObjRW* object, SystemManager* handle,
                                     IBehaviorManager* context)
{
    if (object == nullptr || handle == nullptr)
        return false;

    m_Handle = handle;
    m_Object = object;
    m_Context = context;
    m_Attached = 1;

    IObjInspect const* const owner = m_Object;

    // The top cruise speed is passed on as the target speed of
    // Behavior_GetTimeToAccelerate; 300 is added in double.
    float const cruiseSpeed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_CRUISE);
    m_CruiseSpeed = (float)(
        (double)Behavior_GetTimeToAccelerate(owner, 0.0f, cruiseSpeed, 0.0f, THRUST_EQUIP_CRUISE) + 300.0f);

    // The same pair for the engine, plus 50.
    float const engineSpeed = Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
    m_EngineSpeed = (float)(
        (double)Behavior_GetTimeToAccelerate(owner, 0.0f, engineSpeed, 0.0f, THRUST_EQUIP_ENGINE) + 50.0f);
    return true;
}

// A follower joins cruise only after the watched ship is moving faster than CRUISE_JOIN_SPEED.
// Retail: 0x062d5bf0
void CMatchThrottle2Idea::SyncCruise(float deltaTime)
{
    (void)deltaTime;
    IObjRW* const watched = WatchedObject(m_Watcher);
    if (watched == nullptr || m_Object == nullptr)
        return;

    ThrustManager& thrust = m_Handle->Thrust;
    if (m_MatchCruise == 0)
    {
        thrust.EngageCruise(false);
        return;
    }

    bool cruise = false;
    watched->IsCruiseActive(cruise);
    Vector const velocity = watched->GetVelocity();
    unsigned char const engaged = thrust.CruiseEngaged;

    if (cruise)
    {
        // Engage once the watched ship is faster than CRUISE_JOIN_SPEED; NaN leaves.
        double const speedSq = ((double)velocity.y * velocity.y +
                                (double)velocity.z * velocity.z) +
                               (double)velocity.x * velocity.x;
        if (speedSq > CRUISE_JOIN_SPEED * CRUISE_JOIN_SPEED && engaged == 0)
            thrust.EngageCruise(true);
        return;
    }

    // Cruise is requested again even though the watched ship is out of cruise.
    if (engaged != 0 && m_CatchingUp == 0)
        thrust.EngageCruise(true);
}

// A handoff can preserve throttle and cruise. Nudge and thrusters always stop.
// Retail: 0x062d6550
void CMatchThrottle2Idea::Commit()
{
    SystemManager* const sys = m_Handle;
    Vector const zero{ 0.0f, 0.0f, 0.0f };
    sys->Thrust.SetNudgeDirection(zero);
    if (m_KeepThrottleOnCommit == 0)
    {
        sys->Thrust.SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        sys->Thrust.EngageCruise(false);
    }
    sys->Thrust.SetThrustersActive(false);
    m_Context->GetPathfind()->CachedTargetPosition = Vector{ 0.0f, 0.0f, 0.0f };
}

// Aim at the supplied point while pathfinding tracks the watched object's position.
// Retail: 0x062d65f0
void CMatchThrottle2Idea::SetWatchAndPosition(IObjRW const* object, Vector const& point)
{
    m_Watcher.Set(object);
    m_Position = point;
    m_Distance = 0.0f;
    MirrorWatchedPosition(m_Context, m_Watcher);
}

// As SetWatchAndPosition, but the point is zeroed and the distance goes to m_Distance.
// Retail: 0x062d6670
void CMatchThrottle2Idea::SetWatchAndDistance(IObjRW const* object, float distance)
{
    m_Watcher.Set(object);
    m_Position = Vector{ 0.0f, 0.0f, 0.0f };
    m_Distance = distance;
    MirrorWatchedPosition(m_Context, m_Watcher);
}

// Match the watched ship's speed, then correct for the distance to the desired position
// along its heading. A distant follower can switch to cruise to catch up.
// Retail: 0x062d5ce0
int CMatchThrottle2Idea::Update(float deltaTime)
{
    (void)deltaTime;
    m_CatchingUp = 0;
    IObjRW* const watched = WatchedObject(m_Watcher);
    if (watched == nullptr || m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    IObjRW* const owner = m_Object;
    SystemManager* const sys = m_Handle;
    AITarget* const nav = &m_Handle->SelfTarget;

    // Own cached centre minus the watched position, each component rounded.
    nav->RefreshPos();
    Vector const& watchedPos = watched->GetPosition();
    Vector delta;
    delta.z = nav->CachedPos.z - watchedPos.z;
    delta.y = nav->CachedPos.y - watchedPos.y;
    delta.x = nav->CachedPos.x - watchedPos.x;

    // The distance by the fast inverse square root (one Newton step from the INV_SQRT_SEED
    // guess): distSq stays double except for the rounded copy that supplies the bit pattern;
    // distSq * s * (1.5 - 0.5 * s * s * distSq).
    double const distSq = ((double)delta.x * delta.x + (double)delta.y * delta.y) +
                          (double)delta.z * delta.z;
    float const distSqF = (float)distSq;
    int const distSqBits = BitCast<int>(distSqF);
    int const seedBits = INV_SQRT_SEED - (distSqBits >> 1);           // arithmetic shift
    float const seed = BitCast<float>(seedBits);
    float const distance = (float)(
        ((1.5f - (((double)seed * seed) * distSq) * 0.5f) * seed) * distSq);

    // m_MatchCruise: ask whether the watched ship cruises or rides a lane.
    bool watchedCruise = false;
    bool watchedLane = false;
    if (m_MatchCruise != 0)
        watched->IsCruiseActive(watchedCruise, watchedLane);

    Vector const watchedVel = watched->GetVelocity();
    float const watchedSpeed = (float)std::sqrt(
        ((double)watchedVel.x * watchedVel.x + (double)watchedVel.y * watchedVel.y) +
        (double)watchedVel.z * watchedVel.z);
    Vector const ownVel = owner->GetVelocity();
    float const ownSpeed = (float)std::sqrt(
        ((double)ownVel.x * ownVel.x + (double)ownVel.y * ownVel.y) +
        (double)ownVel.z * ownVel.z);

    // The throttle that matches the watched speed: cruise only when cruising and not
    // in a lane, engine otherwise.
    ThrustEquipType const matchType = (watchedCruise && !watchedLane) ? THRUST_EQUIP_CRUISE : THRUST_EQUIP_ENGINE;
    float const matchThrottle = Behavior_GetProjectedThrottle(owner, watchedSpeed, matchType);

    // The aim vector, relative to the own centre.
    Vector aim;
    if (m_Distance > 0.0f)
    {
        Vector watchedCenter;
        GetIfacePositionOrZero(&watchedCenter, watched);

        // Inside STANDOFF_HOLD_FRACTION of the standoff the aim is zero.
        if ((double)m_Distance * STANDOFF_HOLD_FRACTION > distance)
        {
            aim = Vector{ 0.0f, 0.0f, 0.0f };
        }
        else
        {
            // standoff = max(radius, atmosphere) of the watched object + the own cached
            // radius + m_Distance.
            nav->RefreshPos();
            float const ownRadius = nav->CachedRadius;
            float const standoff = (float)(
                ((double)Behavior_GetObjectExtent(watched) + ownRadius) + m_Distance);
            // Unit vector from the watched centre to the own centre.
            nav->RefreshPos();
            Vector away;
            away.z = nav->CachedPos.z - watchedCenter.z;
            away.y = nav->CachedPos.y - watchedCenter.y;
            away.x = nav->CachedPos.x - watchedCenter.x;
            Vector awayDir;
            VecNormalize3(&away, &awayDir);
            // (standoff * dir) rounded, then + the watched centre.
            aim.x = standoff * awayDir.x;
            aim.y = standoff * awayDir.y;
            aim.z = standoff * awayDir.z;
            aim.x = aim.x + watchedCenter.x;
            aim.y = aim.y + watchedCenter.y;
            aim.z = aim.z + watchedCenter.z;
            nav->RefreshPos();
            aim.x = aim.x - nav->CachedPos.x;
            aim.y = aim.y - nav->CachedPos.y;
            aim.z = aim.z - nav->CachedPos.z;
        }
        m_Position = watchedCenter;
    }
    else
    {
        // The fixed point relative to the own centre.
        nav->RefreshPos();
        aim.x = m_Position.x - nav->CachedPos.x;
        aim.y = m_Position.y - nav->CachedPos.y;
        aim.z = m_Position.z - nav->CachedPos.z;
    }

    // Both forward vectors: the watched one by GetNegatedIfaceDirection, the own one as minus
    // column 2.
    Vector watchedFwd;
    GetNegatedIfaceDirection(&watchedFwd, watched);
    Transform const& ownXf = sys->SelfTarget.Iface->GetTransform();
    Vector ownFwd;
    ownFwd.x = -ownXf.rotation.e[0][2];
    ownFwd.y = -ownXf.rotation.e[1][2];
    ownFwd.z = -ownXf.rotation.e[2][2];

    float throttle;
    // Dot summed x, z, y.
    double const facing = ((double)ownFwd.x * watchedFwd.x + (double)ownFwd.z * watchedFwd.z) +
                          (double)ownFwd.y * watchedFwd.y;
    if (!(facing > 0.0) && !(m_Distance > 0.0f))
    {
        throttle = 1.0f;
    }
    else
    {
        // closing = |aim| * clamp(dot(watchedFwd, unit(aim))): how far ahead of the ship,
        // along the watched heading, the aim point lies.
        Vector aimDir;
        VecNormalize3(&aim, &aimDir);
        double const cos = ClampedDot3(watchedFwd, aimDir);
        double const aimLen = std::sqrt(((double)aim.x * aim.x + (double)aim.z * aim.z) +
                                        (double)aim.y * aim.y);
        float const closing = (float)(aimLen * cos);

        // The top speed is asked for and dropped; m_ReferenceSpeed takes the matching value
        // from SetContext.
        ThrustEquipType equipment;
        if (watchedCruise)
        {
            (void)Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_CRUISE);
            m_ReferenceSpeed = m_CruiseSpeed;
            equipment = THRUST_EQUIP_CRUISE;
        }
        else
        {
            (void)Behavior_GetSpeed(owner, 1.0f, THRUST_EQUIP_ENGINE);
            m_ReferenceSpeed = m_EngineSpeed;
            equipment = THRUST_EQUIP_ENGINE;
        }

        m_ThrottleBias = 0.0f;
        // NaN skips the bias block.
        if (m_ClosingWindow < std::fabs(closing))
        {
            m_ThrottleBias = (float)((double)closing / m_ReferenceSpeed);
            if ((double)watchedSpeed > 0.01 && ownSpeed > watchedSpeed && closing > 0.0f)
            {
                // Time to slow from the own speed to the watched one, and the
                // distance covered meanwhile (stored in m_ReferenceSpeed).
                float const slowTime = Behavior_GetTimeToAccelerate(owner, 0.0f, ownSpeed, watchedSpeed, equipment);
                float const slowDistance = Behavior_GetDistanceTravelled(owner, 0.0f, ownSpeed, slowTime, equipment);
                m_ReferenceSpeed = slowDistance;
                if (closing <= slowDistance && (double)slowDistance > 0.01)
                    m_ThrottleBias = 0.0f;
            }
            if (closing < m_ClosingFloor)
                m_ThrottleBias = m_ClosingBias;
        }

        throttle = (float)((double)matchThrottle + m_ThrottleBias);
        if (throttle < 0.0f)
            throttle = 0.0f;
    }

    ThrottleMode mode;
    if (watchedCruise)
    {
        mode = THROTTLE_MODE_CRUISE;
        if (matchThrottle > LEADER_CRUISE_THROTTLE && throttle < s_FollowerMinCruiseThrottle)
            throttle = s_FollowerMinCruiseThrottle;
    }
    else
    {
        mode = THROTTLE_MODE_ENGINE;
    }

    // Target outside the bearing cone and more than OFF_BEARING_CLEARANCE out: set the
    // throttle (cruise) or 0, skipping catch-up and the thrusters.
    if (BearingAngleToPoint(owner, m_Position) > m_MaxBearing &&
        GetSignedRadialClearanceToPoint(nav, m_Position) > OFF_BEARING_CLEARANCE)
    {
        sys->Thrust.SetThrottle((mode == THROTTLE_MODE_CRUISE) ? throttle : 0.0f, mode);
    }
    else
    {
        // Catch up when too far behind.
        if (m_AllowCatchUp != 0 && distance > m_CatchUpRange)
        {
            m_CatchingUp = 1;
            throttle = s_CatchUpCruiseThrottle;
            mode = THROTTLE_MODE_CRUISE;
        }
        if (m_AllowAfterburner != 0 || sys->Timers.IsAfterburnerDamageTimerActive())
        {
            bool const thrustersAllowed =
                !sys->SelfTarget.Iface->IsPlayer() || !s_CatchUpThrustersNpcOnly;
            if (thrustersAllowed && mode == THROTTLE_MODE_ENGINE)
                sys->Thrust.SetThrustersActive(throttle > THRUSTERS_THROTTLE);
        }
        else
        {
            sys->Thrust.SetThrustersActive(false);
        }
        sys->Thrust.SetThrottle(throttle, mode);
    }

    // No nudge matching while the avoidance record has its AVOID_RECORD_NUDGE bit or
    // m_MatchNudge is clear.
    if ((m_Context->GetPathfind()->GetAvoidRecordKind() & AVOID_RECORD_NUDGE) != 0 || m_MatchNudge == 0)
        return IDEA_RESULT_RUNNING;

    // The watched ship's nudge vector; its length is compared unrounded.
    Vector nudge{ 0.0f, 0.0f, 0.0f };
    watched->GetNudgeVec(nudge);
    double const nudgeLenD = std::sqrt(((double)nudge.z * nudge.z + (double)nudge.y * nudge.y) +
                                       (double)nudge.x * nudge.x);
    float const nudgeLen = (float)nudgeLenD;
    if (!(nudgeLenD > MIN_NUDGE_LENGTH))
    {
        Vector const zero{ 0.0f, 0.0f, 0.0f };
        sys->Thrust.SetNudgeDirection(zero);
        return IDEA_RESULT_RUNNING;
    }

    // The watched speed for that nudge, the own throttle for that speed, along the unit
    // nudge, into IObjAffect::SetNudgeVec.
    float const nudgeSpeed = watched->GetSpeed(nudgeLen, THRUST_EQUIP_TRADELANE);
    float const nudgeThrottle = owner->GetProjectedThrottle(nudgeSpeed, THRUST_EQUIP_TRADELANE);
    Vector nudgeDir;
    VecNormalize3(&nudge, &nudgeDir);
    Vector out;
    out.x = nudgeThrottle * nudgeDir.x;
    out.y = nudgeThrottle * nudgeDir.y;
    out.z = nudgeThrottle * nudgeDir.z;
    static_cast<IObjAffect*>(owner)->SetNudgeVec(out);
    return IDEA_RESULT_RUNNING;
}
