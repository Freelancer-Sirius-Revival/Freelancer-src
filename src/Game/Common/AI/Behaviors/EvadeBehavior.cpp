// The Evade behavior: each tick picks a dodge, a break-away or a missile dodge from the
// personality's evade settings and runs it with the matching idea.
//
// The class is declared in EvadeBehavior.h. It owns m_Dodge, m_BreakAway, m_DodgeMissile,
// m_Face and m_Afterburner; m_EvadeMode records which maneuver is active.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class EvadeBehavior.

#include "EvadeBehavior.h"

#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "AI/AITargetList.h"
#include "Common/SystemManager.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "Math/X87Trig.h"
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    // The rand() scale every pick below uses: rand() times this is a draw in [0, 1).
    constexpr float RAND_SCALE = 1.0f / 32768.0f;

    // The cone angle whose negated cosine is m_DodgeConeCos for DODGE_STYLE_SLIDE.
    constexpr float SLIDE_DODGE_CONE_ANGLE = PI_FLOAT / 3.0f;

    // A threat slower than this is not evaded.
    constexpr float EVADE_MIN_THREAT_SPEED = 1.0f;

    // m_DodgeMore: the cone angles are multiplied by this, and an interval longer than the
    // limit below is halved, a shorter one doubled.
    constexpr float DODGE_MORE_CONE_SCALE = 3.0f;
    constexpr double DODGE_MORE_INTERVAL_LIMIT = 1.0;

    // The afterburner runs while the threat is within this range during the dodge.
    constexpr float DODGE_AFTERBURNER_RANGE = 50.0f;

    // EVADE_MODE_BREAK_REVERSE ends once the threat is within this cosine of the ship's nose.
    constexpr float BREAK_REVERSE_THREAT_COSINE = 0.7f;
} // namespace

// Helpers local to this file.
namespace
{
    // Whether the watcher holds a live object.
    bool IsWatching(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher) != nullptr;
    }

    // Whether the watched object's position lies outside the owner's heading cone.
    bool WatchedOutsideCone(BaseWatcher const& watcher, IObjRW* owner, float cos)
    {
        IObjRW* const watched = WatchedObject(watcher);
        return IsPointOutsideHeadingCone(watched->GetPosition(),
                                         owner,
                                         cos);
    }
} // namespace

// Retail: 0x062c7790
CEvadeBehavior::CEvadeBehavior(int typeID)
    : CBehavior(typeID)
    , m_EvadeMode(EVADE_MODE_NONE)
    , m_Dodge()
    , m_BreakAway()
    , m_DodgeMissile()
    , m_Face()
    , m_Afterburner()
    , m_EvadedWatcher()
    , m_DodgeTime(0.0f)         // SetContext sets it
    , m_BreakTime(3.0f)
    , m_Elapsed(0.0f)           // SetContext sets it
    , m_BreakDamageTriggered(0)
    , m_DodgeMore(0)
    , m_DodgeConeCos(0.0f)
    , m_EvadeConeCos(0.707f)         // exactly 0.707f, slightly below cos 45 degrees
{
}

// The members' own watcher destructors run in reverse member order, then ~CBehavior.
// Retail: 0x062c7900
CEvadeBehavior::~CEvadeBehavior()
{
}

// Retail: 0x062c79d0
bool CEvadeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (!ok)
        return ok;

    // Every idea gets (owner, m_SysMgr, manager); the results are unread.
    m_Dodge.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Dodge.SetConeAngle(HALF_PI_FLOAT);
    m_Dodge.SetDodgeDistance(50.0f);
    m_Dodge.SetIntervalTime(6.0f);
    m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_DodgeMissile.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_DodgeTime = 10.0f;
    m_Elapsed = 0.0f;
    return ok;
}

// ----------------------------------------------------------------------------
// The weight sum is rounded to a float local; r = rand() * sum / 32768 stays
// on the x87 stack. Each test is strict less-than (unordered falls through to
// DODGE_STYLE_CORKSCREW).
// ----------------------------------------------------------------------------
// Retail: 0x062c8690
int CEvadeBehavior::PickDodgeStyle()
{
    pub::AI::Personality::EvadeDodgeUseStruct const& p = m_SysMgr->PersonalityData.EvadeDodgeParams;
    float const sum = (float)((((double)p.EvadeDodgeStyleWeightWaggle +
                                            p.EvadeDodgeStyleWeightWaggleRandom) +
                                           p.EvadeDodgeStyleWeightSlide) +
                                          p.EvadeDodgeStyleWeightCorkscrew);
    double const r = (double)std::rand() * sum * RAND_SCALE;

    double bound = p.EvadeDodgeStyleWeightWaggle;
    if (r < bound)
        return DODGE_STYLE_WAGGLE;
    bound = bound + p.EvadeDodgeStyleWeightWaggleRandom;
    if (r < bound)
        return DODGE_STYLE_WAGGLE_RANDOM;
    bound = bound + p.EvadeDodgeStyleWeightSlide;
    if (r < bound)
        return DODGE_STYLE_SLIDE;
    return DODGE_STYLE_CORKSCREW;
}

// Draw both manoeuvre styles on engagement, before deciding which one to fly.
// Retail: 0x062c8260
void CEvadeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_EvadeMode = EVADE_MODE_NONE;
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_Elapsed = 0.0f;

    m_Dodge.SetPickerWatchObject(WatchedObject(m_EvadedWatcher));
    m_BreakAway.SetPickerWatchObject(WatchedObject(m_EvadedWatcher));

    if (m_SysMgr->SelfTarget.Iface->IsPlayer())
    {
        // The owner's GetThrottle result is unread; its out-param (preset 1.0f) is used.
        float throttle = 1.0f;
        m_OwnerContext->GetThrottle(throttle);
        m_Dodge.SetThrottle(throttle);
        m_BreakAway.SetThrottle(throttle);
    }

    pub::AI::Personality const& pers = m_SysMgr->PersonalityData;
    pub::AI::Personality::EvadeDodgeUseStruct const& d = pers.EvadeDodgeParams;
    pub::AI::Personality::EvadeBreakUseStruct const& b = pers.EvadeBreakParams;

    // The dodge idea's settings, copied from the personality's EvadeDodge block.
    m_Dodge.SetConeAngle(d.EvadeDodgeConeAngle);
    m_Dodge.SetConeAngleVariancePercent(d.EvadeDodgeConeAngleVariancePercent);
    m_Dodge.SetWaggleAxisConeAngle(d.EvadeDodgeWaggleAxisConeAngle);
    m_Dodge.SetRollAngle(d.EvadeDodgeRollAngle);
    m_Dodge.SetIntervalTime(d.EvadeDodgeIntervalTime);
    m_Dodge.SetIntervalTimeVariancePercent(d.EvadeDodgeIntervalTimeVariancePercent);
    m_Dodge.SetDodgeDistance(d.EvadeDodgeDistance);

    m_DodgeTime = d.EvadeDodgeTime;
    m_BreakTime = b.EvadeBreakTime;

    m_Dodge.SetTurnThrottle(d.EvadeDodgeTurnThrottle);
    m_Dodge.SetSlideThrottle(d.EvadeDodgeSlideThrottle);
    m_Dodge.SetCorkscrewTurnThrottle(d.EvadeDodgeCorkscrewTurnThrottle);
    m_Dodge.SetCorkscrewRollThrottle(d.EvadeDodgeCorkscrewRollThrottle);
    m_Dodge.SetRollFlipDirection(d.EvadeDodgeCorkscrewRollFlipDirection);
    m_Dodge.SetPickerWeights(d.EvadeDodgeDirectionWeightLeft, d.EvadeDodgeDirectionWeightRight,
                            d.EvadeDodgeDirectionWeightUp, d.EvadeDodgeDirectionWeightDown);

    int const style = PickDodgeStyle();
    m_Dodge.SetDodgeStyle(style);
    if (style == DODGE_STYLE_SLIDE)
    {
        // The cosine in double, negated, rounded to float.
        m_DodgeConeCos = -X87CosF(SLIDE_DODGE_CONE_ANGLE);
    }

    // The break-away style: same weighted pick, strict less-than: r < Reverse gives
    // BREAK_STYLE_REVERSE, r < Outrun + Reverse BREAK_STYLE_OUTRUN, otherwise
    // BREAK_STYLE_SIDEWAYS.
    int breakStyle;
    {
        float const sum = (float)(((double)b.EvadeBreakStyleWeightOutrun +
                                              b.EvadeBreakStyleWeightSideways) +
                                             b.EvadeBreakStyleWeightReverse);
        double const r = (double)std::rand() * sum * RAND_SCALE;
        if (r < b.EvadeBreakStyleWeightReverse)
            breakStyle = BREAK_STYLE_REVERSE;
        else if (r < (double)b.EvadeBreakStyleWeightOutrun + b.EvadeBreakStyleWeightReverse)
            breakStyle = BREAK_STYLE_OUTRUN;
        else
            breakStyle = BREAK_STYLE_SIDEWAYS;
    }
    m_BreakAway.SetBreakStyle(breakStyle);
    m_BreakAway.SetAttemptReverseTime(b.EvadeBreakAttemptReverseTime);
    m_BreakAway.SetReverseDistance(b.EvadeBreakReverseDistance);
    m_BreakAway.SetTurnThrottle(b.EvadeBreakTurnThrottle);
    m_BreakAway.SetRollThrottle(b.EvadeBreakRollThrottle);
    m_BreakAway.SetIntervalTime(b.EvadeBreakIntervalTime);
    m_BreakAway.SetPickerWeights(b.EvadeBreakDirectionWeightLeft, b.EvadeBreakDirectionWeightRight,
                                b.EvadeBreakDirectionWeightUp, b.EvadeBreakDirectionWeightDown);

    // Delay * variance rounded to a float local; the afterburner delay is
    // Delay - rand() * local / 32768.
    {
        float const spread = (float)((double)b.EvadeBreakAfterburnerDelay *
                                                b.EvadeBreakAfterburnerDelayVariancePercent);
        double const r = (double)std::rand() * spread * RAND_SCALE;
        m_BreakAway.SetAfterburnerDelay((float)((double)b.EvadeBreakAfterburnerDelay - r));
    }

    if (!m_SysMgr->SelfTarget.Iface->IsPlayer())
        return;

    // The negated third rotation column is the dodge's preferred forward direction.
    Transform const& xf = m_SysMgr->SelfTarget.Iface->GetTransform();
    Vector forward;
    forward.x = -xf.rotation.e[0][2];
    forward.y = -xf.rotation.e[1][2];
    forward.z = -xf.rotation.e[2][2];
    m_Dodge.SetPreferredForward(forward);
}

// Retail: 0x062c85e0
void CEvadeBehavior::OnDisengage()
{
    m_DodgeMore = 0;
    m_Dodge.Commit();
    m_BreakAway.Commit();
    m_DodgeMissile.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();
}

// An incoming missile takes priority over formation restrictions and the hostile scan.
// Retail: 0x062c7ab0
int CEvadeBehavior::OnEvaluateReadiness(float elapsedTime)
{
    (void)elapsedTime;
    SystemManager* const sys = m_SysMgr;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;

    if (sys->PersonalityData.JobParams.ForceAttackFormation != 0 && m_SysMgr->Timers.IsEvadeBreakDamageTimerActive())
    {
        m_BreakDamageTriggered = 1;
        m_Elapsed = m_DodgeTime;
        result = BEHAVIOR_READINESS_SELECT;
    }

    if (sys->Timers.HasMissileReactionTarget())
    {
        m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_SELECT;
        return m_Readiness;
    }
    if (sys->FormationLeaders.FollowerDirectiveGateA())
    {
        m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_NOT_READY;
        return m_Readiness;
    }

    IObjInspect* const closest = sys->Timers.FindClosestHostileTarget(sys->PersonalityData.EvadeDodgeParams.EvadeActivateRange);
    m_EvadedWatcher.Set(static_cast<IObjRW*>(closest));

    if (IsWatching(m_EvadedWatcher))
    {
        IObjRW* victim = nullptr;
        WatchedObject(m_EvadedWatcher)->GetTarget(victim);
        if (victim != nullptr)
        {
            // Strictly greater.
            if (GetIfaceSpeed(WatchedObject(m_EvadedWatcher)) > EVADE_MIN_THREAT_SPEED &&
                WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_EvadeConeCos))
            {
                // Is the watched object's target this very ship?
                unsigned int const selfID = sys->SelfTarget.Iface->GetID();
                if (victim->GetID() == selfID)
                {
                    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
                    return m_Readiness;
                }
            }

            // ... or one of this ship's formation followers.
            int const FOLLOWER_CAPACITY = 16;
            IObjRW* followers[FOLLOWER_CAPACITY];
            int const count = m_OwnerContext->GetFormationFollowers(followers, FOLLOWER_CAPACITY);
            for (int index = 0; index < count; ++index)
            {
                IObjRW* const follower = followers[index];
                if (follower == nullptr)
                    continue;
                // The cone test is against the follower's heading.
                if (!IsPointOutsideHeadingCone(WatchedObject(m_EvadedWatcher)->GetPosition(), follower, m_EvadeConeCos))
                    continue;
                if (victim->GetID() == follower->GetID())
                {
                    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
                    return m_Readiness;
                }
            }
        }
    }

    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : result;
    return m_Readiness;
}

// Break damage can skip the dodge phase. The extra dodge flag stays set until disengagement.
// Retail: 0x062c7d00
void CEvadeBehavior::PostUpdate()
{
    SystemManager* const sys = m_SysMgr;
    m_BreakDamageTriggered = 0;
    if (sys->PersonalityData.JobParams.ForceAttackFormation != 0)
        m_BreakDamageTriggered = m_SysMgr->Timers.IsEvadeBreakDamageTimerActive() ? 1 : 0;
    if (m_BreakDamageTriggered != 0)
        m_Elapsed = m_DodgeTime;
    if (m_DodgeMore == 0)
        m_DodgeMore = m_SysMgr->Timers.IsEvadeDodgeMoreDamageTimerActive() ? 1 : 0;
}

// ----------------------------------------------------------------------------
// m_EvadeMode picks the maneuver; any other value returns BEHAVIOR_UPDATE_FINISHED.
// ----------------------------------------------------------------------------
// Retail: 0x062c7d60
int CEvadeBehavior::OnUpdate()
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality const& pers = sys->PersonalityData;

    // A non-player ship evades only something it is watching, and only while that object
    // lies outside its own heading cone.
    if (!m_SysMgr->SelfTarget.Iface->IsPlayer())
    {
        if (!IsWatching(m_EvadedWatcher) || !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_EvadeConeCos))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
    }

    int const oldMode = m_EvadeMode;
    if (sys->Timers.HasMissileReactionTarget())
    {
        m_EvadeMode = EVADE_MODE_MISSILE;
    }
    else if (m_SysMgr->Timers.IsBrakeReverseDamageTimerActive())
    {
        m_EvadeMode = EVADE_MODE_BREAK_REVERSE;
    }
    // Strictly less (unordered fails).
    else if (m_Elapsed < m_DodgeTime)
    {
        m_EvadeMode = EVADE_MODE_DODGE;
    }
    else
    {
        // Strictly greater, the sum unrounded.
        if (!((double)m_BreakTime + m_DodgeTime > m_Elapsed))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_EvadeMode = EVADE_MODE_BREAK;
    }

    if (oldMode != m_EvadeMode)
    {
        if (m_EvadeMode == EVADE_MODE_DODGE)
        {
            if (pers.FormationParams.BreakApartFormationOnEvadeDodge != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderBreakApart(pers.FormationParams.BreakFormationOnEvadeDodgeTime);
            if (pers.FormationParams.RegroupFormationOnEvadeDodge != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderRegroup();
        }
        if (m_EvadeMode == EVADE_MODE_BREAK)
        {
            if (pers.FormationParams.BreakApartFormationOnEvadeBreak != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderBreakApart(pers.FormationParams.BreakFormationOnEvadeBreakTime);
            if (pers.FormationParams.RegroupFormationOnEvadeBreak != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderRegroup();
        }
        OnDisengage();
    }

    m_Elapsed = m_Elapsed + m_DeltaTime;

    switch (m_EvadeMode)
    {
    case EVADE_MODE_DODGE:
    {
        if (IsWatching(m_EvadedWatcher) && !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_DodgeConeCos))
        {
            // The threat is back inside the narrower cone: stop steering.
            Vector zero1 = {0.0f, 0.0f, 0.0f};
            sys->Thrust.SetAxisThrottle(zero1);
            Vector zero2 = {0.0f, 0.0f, 0.0f};
            sys->Thrust.SetNudgeDirection(zero2);
            sys->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        if (m_DodgeMore != 0)
        {
            pub::AI::Personality::EvadeDodgeUseStruct const& d = pers.EvadeDodgeParams;
            // Angle * DODGE_MORE_CONE_SCALE clamped to pi/2; the compare uses the unrounded
            // product.
            double const angle = (double)d.EvadeDodgeConeAngle * DODGE_MORE_CONE_SCALE;
            m_Dodge.SetConeAngle((angle > HALF_PI_FLOAT) ? HALF_PI_FLOAT : (float)angle);
            // Same clamp for the waggle axis cone angle.
            double const turn = (double)d.EvadeDodgeWaggleAxisConeAngle * DODGE_MORE_CONE_SCALE;
            m_Dodge.SetWaggleAxisConeAngle((turn > HALF_PI_FLOAT) ? HALF_PI_FLOAT : (float)turn);
            // Greater than the limit halves it, otherwise (unordered included) doubles it.
            double interval = d.EvadeDodgeIntervalTime;
            if (interval > DODGE_MORE_INTERVAL_LIMIT)
                interval = interval * 0.5f;
            else
                interval = interval + interval;
            m_Dodge.SetIntervalTime((float)interval);
            m_Dodge.SetTurnThrottle(1.0f);
            m_Dodge.SetSlideThrottle(1.0f);
        }

        m_Dodge.Update(m_DeltaTime);

        if (IsWithinInterceptRangeOfIface(&sys->SelfTarget, WatchedObject(m_EvadedWatcher),
                                          DODGE_AFTERBURNER_RANGE))
            m_Afterburner.Update(m_DeltaTime);
        else
            m_Afterburner.Commit();
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }

    case EVADE_MODE_BREAK:
    {
        int const r = m_BreakAway.Update(m_DeltaTime);
        if (r != IDEA_RESULT_RUNNING)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_UpdateResult = r;
        return r;
    }

    case EVADE_MODE_BREAK_REVERSE:
    {
        if (IsWatching(m_EvadedWatcher) &&
            !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, BREAK_REVERSE_THREAT_COSINE))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_BreakAway.SetBreakStyle(BREAK_STYLE_REVERSE);
        int const r = m_BreakAway.Update(m_DeltaTime);
        if (r != IDEA_RESULT_RUNNING)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_UpdateResult = r;
        return r;
    }

    case EVADE_MODE_MISSILE:
    {
        // The missile the timer table tracks; the dodge mode comes from
        // the Personality::MissileReaction range it falls inside.
        IObjRW* const missile = sys->Timers.GetBestCandidate();
        DodgeMissileMode mode;
        if (sys->Timers.IsMissileWithinEvadeBreakTime())
            mode = DODGE_MISSILE_BREAK;
        else if (sys->Timers.IsMissileWithinEvadeSlideTime())
            mode = DODGE_MISSILE_SLIDE;
        else if (sys->Timers.IsMissileWithinEvadeAfterburnTime())
            mode = DODGE_MISSILE_AFTERBURN;
        else
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
        m_DodgeMissile.SetWatchObject(missile);
        m_DodgeMissile.SetMode(mode);
        m_DodgeMissile.Update(m_DeltaTime);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    default:
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
}

// Without a directive, evade the closest hostile in the pilot's activation range.
// Retail: 0x062c8630
bool CEvadeBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    SystemManager* const sys = m_SysMgr;
    IObjRW* target;
    if (directiveOp != nullptr)
    {
        target = sys->Timers.FindVerifiedObject(
            &static_cast<pub::AI::CDirectiveEvadeOp const*>(directiveOp)->ThreatID);
    }
    else
    {
        target = static_cast<IObjRW*>(
            sys->Timers.FindClosestHostileTarget(sys->PersonalityData.EvadeDodgeParams.EvadeActivateRange));
    }
    m_EvadedWatcher.Set(target);
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// Retail: 0x062c7870
void CEvadeBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    if (!IsWatching(m_EvadedWatcher))
        return;
    if (WatchedObject(m_EvadedWatcher)->GetID() != leftID)
        return;
    m_EvadedWatcher.Set(nullptr);
}

// ----------------------------------------------------------------------------
// The watched object, or null.
// ----------------------------------------------------------------------------
// Retail: 0x062c78c0
IObjRW const* CEvadeBehavior::GetTarget()
{
    return WatchedObject(m_EvadedWatcher);
}
