// An NPC attacks in runs: it flies away from the target, turns towards it and passes it. The
// weights of the personality choose the style of each part.
//
// Declared in BuzzBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BuzzBehavior.

#include "BuzzBehavior.h"
#include "Common/CmnMisc.h"
#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"

#include <cstdlib>
#include "AI/AISteerInternal.h"

// Constants local to this file.
namespace
{
    constexpr double RAND_SCALE = 1.0 / 32768.0;

    // In radians, from the forward direction to the target.
    constexpr float HEAD_TOWARD_CORKSCREW_ANGLE = PI_FLOAT / 8.0f;
    constexpr float HEAD_TOWARD_SLIDE_ANGLE = PI_FLOAT / 16.0f;
    constexpr float HEAD_TOWARD_WAGGLE_ANGLE = HALF_PI_FLOAT;
} // namespace

// Helpers local to this file.
namespace
{
    unsigned int s_BuzzTargetTypes = OBJ_FIGHTER | OBJ_FREIGHTER;

    const DecompExtended::EnumName SHIP_TYPE_NAMES[] = {
        {"fighter", OBJ_FIGHTER},     {"freighter", OBJ_FREIGHTER}, {"gunboat", OBJ_GUNBOAT},
        {"cruiser", OBJ_CRUISER},     {"transport", OBJ_TRANSPORT}, {"capital", OBJ_CAPITAL},
        {"mining", OBJ_MINING},
    };

    const DecompExtended::Key BUZZ_KEYS[] = {
        DecompExtended::Flags("NPC", "buzz_target_types", &s_BuzzTargetTypes,
                            OBJ_FIGHTER | OBJ_FREIGHTER, SHIP_TYPE_NAMES,
                            DecompExtended::SIDE_SERVER,
                            "Ship types of a target NPCs make head-on and pass-by runs at (the "
                            "buzz behaviour); nothing turns the runs off."),
    };

    DecompExtended::Registration s_BuzzKeysRegistration(BUZZ_KEYS);
} // namespace

// Retail: 0x062c5af0
CBuzzBehavior::CBuzzBehavior()
    : CBehavior()
    , m_Move()
    , m_Face()
    , m_Afterburner()
    , m_Dodge()
    , m_BreakAway()
    , m_FastPathElapsed(0.0f)
    , m_FastPathMaxDuration(0.0f)
    , m_AlignedElapsed(0.0f)
    , m_AfterburnerDelay(1.5f)
    , m_BuzzState(BUZZ_STATE_HEAD_AWAY)
    , m_HeadTowardStyle(BUZZ_HEAD_STRAIGHT_TO)
    , m_PassByStyle(BUZZ_PASS_BREAK_AWAY)
    , m_MinDistanceToHeadToward(500.0f)
    , m_DistanceToPassBy(100.0f)
    , m_PassByTime(3.0f)
    , m_PassByElapsed(0.0f)
    , m_MaxTimeToHeadAway(6.0f)
    , m_HeadAwayElapsed(0.0f)
    , m_FastPathRange(0.0f)
    , m_PassByRollThrottle(0.0f)
    , m_HeadTowardEngineThrottle(1.0f)
    , m_HeadTowardTurnThrottle(1.0f)
{
}

// Retail: 0x062c5c40
CBuzzBehavior::~CBuzzBehavior()
{
    m_BreakAway.ClearWatcher();
    m_Dodge.ClearWatcher();
    m_Face.ClearWatcher();
    m_Move.ClearWatcher();
}

// Retail: 0x062c5cf0
bool CBuzzBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    if (!BindContext(owner, manager, sys))
        return false;

    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Move.SetStopStyle(MOVE_STOP_FLY_THROUGH);

    m_Move.SetMaxThrustBearing(PI_FLOAT);

    m_Move.SetMode(MOVE_MODE_ENGINE);

    m_Move.SetArrivalRange(0.0f);

    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_Dodge.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);

    return true;
}

// Retail: 0x062c5dd0
void CBuzzBehavior::RecomputeApproach()
{
    CBehavior::OnEngage();

    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);

    m_FastPathRange = 300.0f;
    m_FastPathElapsed = 0.0f;
    RandomVector(1.0f);   // keeps the sequence of random numbers

    m_FastPathMaxDuration = 5.0f;
    m_AlignedElapsed = 0.0f;
    m_BuzzState = BUZZ_STATE_HEAD_AWAY;
    m_PassByElapsed = 0.0f;
    m_HeadAwayElapsed = 0.0f;

    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    pub::AI::Personality::BuzzPassByUseStruct const& pass = m_SysMgr->PersonalityData.BuzzPassParams;

    {
        float const sum = (float)((double)head.BuzzHeadTowardStyleWeightSlide +
                                  head.BuzzHeadTowardStyleWeightWaggle +
                                  head.BuzzHeadTowardStyleWeightStraightTo);
        double const pick = (double)std::rand() * sum * RAND_SCALE;
        if (pick < head.BuzzHeadTowardStyleWeightSlide)
            m_HeadTowardStyle = BUZZ_HEAD_SLIDE;
        else if (pick < (double)head.BuzzHeadTowardStyleWeightWaggle + head.BuzzHeadTowardStyleWeightSlide)
            m_HeadTowardStyle = BUZZ_HEAD_WAGGLE;
        else
            m_HeadTowardStyle = BUZZ_HEAD_STRAIGHT_TO;
    }

    {
        float const sum = (float)((double)pass.BuzzPassByStyleWeightStraightBy +
                                  pass.BuzzPassByStyleWeightEngineKill +
                                  pass.BuzzPassByStyleWeightBreakAway);
        double const pick = (double)std::rand() * sum * RAND_SCALE;
        if (pick < pass.BuzzPassByStyleWeightStraightBy)
            m_PassByStyle = BUZZ_PASS_STRAIGHT_BY;
        else if (pick < (double)pass.BuzzPassByStyleWeightEngineKill + pass.BuzzPassByStyleWeightStraightBy)
            m_PassByStyle = BUZZ_PASS_ENGINE_KILL;
        else
            m_PassByStyle = BUZZ_PASS_BREAK_AWAY;
    }

    // Within the variance.
    m_MinDistanceToHeadToward = head.BuzzMinDistanceToHeadToward;
    {
        double const randValue = (double)std::rand() * RAND_SCALE;
        m_MinDistanceToHeadToward = (float)(((randValue + randValue - 1.0) * head.BuzzMinDistanceToHeadTowardVariancePercent + 1.0) *
                           m_MinDistanceToHeadToward);
    }

    m_MaxTimeToHeadAway = head.BuzzMaxTimeToHeadAway;
    m_DistanceToPassBy = pass.BuzzDistanceToPassBy;
    m_PassByTime = pass.BuzzPassByTime;
    m_HeadTowardEngineThrottle = head.BuzzHeadTowardEngineThrottle;
    m_HeadTowardTurnThrottle = head.BuzzHeadTowardTurnThrottle;

    m_Dodge.SetThrottle(head.BuzzHeadTowardEngineThrottle);
    m_Dodge.SetConeAngle(head.BuzzDodgeConeAngle);
    m_Dodge.SetConeAngleVariancePercent(head.BuzzDodgeConeAngleVariancePercent);
    m_Dodge.SetWaggleAxisConeAngle(head.BuzzDodgeWaggleAxisConeAngle);
    m_Dodge.SetRollAngle(head.BuzzDodgeRollAngle);
    m_Dodge.SetTurnThrottle(head.BuzzDodgeTurnThrottle);
    m_Dodge.SetPickerWeights(head.BuzzDodgeDirectionWeightLeft, head.BuzzDodgeDirectionWeightRight,
                             head.BuzzDodgeDirectionWeightUp, head.BuzzDodgeDirectionWeightDown);
    m_Dodge.SetCorkscrewRollThrottle(head.BuzzHeadTowardRollThrottle);
    m_Dodge.SetRollFlipDirection(head.BuzzHeadTowardRollFlipDirection);
    m_Dodge.SetSlideThrottle(head.BuzzSlideThrottle);
    m_BreakAway.SetPickerWeights(pass.BuzzBreakDirectionWeightLeft, pass.BuzzBreakDirectionWeightRight,
                                 pass.BuzzBreakDirectionWeightUp, pass.BuzzBreakDirectionWeightDown);

    m_PassByRollThrottle = pass.BuzzPassByRollThrottle;
}

// Retail: 0x062c60a0
void CBuzzBehavior::Disengage()
{
    m_Face.Commit();
    m_Move.Commit();
    m_Afterburner.Commit();
    m_Dodge.Commit();
    m_BreakAway.Commit();

    CBehavior::OnDisengage();
}

// After its time has run out, the behavior is not ready once.
// Retail: 0x062c60f0
int CBuzzBehavior::EvaluateReadiness()
{
    BehaviorReadiness mode = BEHAVIOR_READINESS_NOT_READY;
    if (m_HeadAwayElapsed >= m_MaxTimeToHeadAway)
    {
        m_HeadAwayElapsed = 0.0f;
    }
    else
    {
        if (!m_SysMgr->FormationLeaders.FollowerDirectiveGateA())
        {
            IObjRW* const target = m_SysMgr->Targeting.GetTarget();
            if (target != nullptr && (GetObjectTypeOrZero(target) & s_BuzzTargetTypes) != 0)
                mode = BEHAVIOR_READINESS_WEIGHTED;
        }
    }

    if (m_Disabled)
    {
        return BEHAVIOR_READINESS_DISABLED;
    }
    return mode;
}

// Retail: 0x062c6170
void CBuzzBehavior::AcquireLockEffects()
{
    SystemManager* const sys = m_SysMgr;

    IObjRW* const target = sys->Targeting.GetTarget();

    m_Face.PublishTargetID(target->GetID());
    m_Face.SetTurnThrottle(m_HeadTowardTurnThrottle);
    m_Face.SetWatchObject(target);
    UpdateFaceIdea();

    float throttle;
    if (IsAlignedAndOutsideHeadingCone(&sys->SelfTarget, target, 0.0f))
    {
        m_Afterburner.Update(m_DeltaTime);
        throttle = 1.0f;
    }
    else
    {
        m_Afterburner.Commit();
        throttle = m_HeadTowardEngineThrottle;
    }
    m_Move.SetThrottle(throttle);

    m_Move.PublishTargetID(target->GetID());

    MoveAlongHeading();
}

void CBuzzBehavior::ConfigureDodge(int style, float interval, float intervalVariance)
{
    m_Dodge.SetDodgeStyle(style);
    m_Dodge.SetIntervalTime(interval);
    m_Dodge.SetIntervalTimeVariancePercent(intervalVariance);
}

void CBuzzBehavior::UpdateDodge(int style, float interval, float intervalVariance)
{
    ConfigureDodge(style, interval, intervalVariance);
    m_Dodge.Update(m_DeltaTime);
}

void CBuzzBehavior::MoveAlongHeading()
{
    Matrix const& basis = GetOwnerBasis(m_SysMgr);
    Vector dir;
    dir.x = -basis.e[0][2];
    dir.y = -basis.e[1][2];
    dir.z = -basis.e[2][2];
    m_Move.SetDirection(dir);

    m_Move.Update(m_DeltaTime);
}

void CBuzzBehavior::UpdateFaceIdea()
{
    if (IsRollDamageTimerActive(m_SysMgr))
    {
        Vector const worldUp{ 0.0f, 0.0f, 1.0f };
        m_Face.SetUpVector(worldUp);
    }

    m_Face.Update(m_DeltaTime);
}

void CBuzzBehavior::NotifyFormationLeader(bool breakApart, float breakTime, bool regroup)
{
    FormationLeaderState& leader = m_SysMgr->FormationLeaders;
    if (breakApart)
        leader.NotifyLeaderBreakApart(breakTime);
    if (regroup)
        leader.NotifyLeaderRegroup();
}

// The evade break damage timer ends the maneuver.
// Retail: 0x062c62a0
int CBuzzBehavior::Update()
{
    IObjRW* const handle = m_SysMgr->Targeting.GetTarget();

    AITarget target;
    target.Init(m_OwnerContext, handle);

    if (m_OwnerContext == nullptr || handle == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    AITarget* const self = &m_SysMgr->SelfTarget;

    // The fast path is for a ship behind its target.
    int result;
    if (m_BuzzState != BUZZ_STATE_PASS_BY && IsTargetCoAlignedAndBehind(self, &target, 0.0f) &&
        GetInterceptClearance(self, &target) < m_FastPathRange)
        result = FlyFastPath(target);
    else
        result = FlyStages(self, target, handle);

    if (IsEvadeBreakDamageTimerActive(m_SysMgr))
        result = BEHAVIOR_UPDATE_FINISHED;

    m_UpdateResult = result;
    return result;
}

// Flies in the direction of the target, with the afterburner once the ship is aligned.
int CBuzzBehavior::FlyFastPath(AITarget& target)
{
    Matrix const& basis = FetchHandleBasis(target.Iface);
    m_Face.SetBasis(basis);

    // In radians.
    m_Face.SetFacingTolerance(PI_FLOAT / 8.0f);

    m_Face.SetTurnThrottle(1.0f);

    int const faceTick = m_Face.Update(m_DeltaTime);
    if (faceTick == IDEA_RESULT_DONE)
    {
        if (m_AlignedElapsed > m_AfterburnerDelay)
        {
            m_Afterburner.Update(m_DeltaTime);
        }
        m_AlignedElapsed += m_DeltaTime;
    }
    else
    {
        m_AlignedElapsed = 0.0f;
    }

    m_Move.SetDirectionFrom(&basis);
    m_Move.SetThrottle(1.0f);
    m_Move.Update(m_DeltaTime);

    double const elapsed = (double)m_FastPathElapsed + (double)m_DeltaTime;
    m_FastPathElapsed = (float)elapsed;
    if (elapsed > (double)m_FastPathMaxDuration)
        return BEHAVIOR_UPDATE_BUSY;

    m_FastPathElapsed = 0.0f;
    return BEHAVIOR_UPDATE_RUNNING;
}

// A stage that ends lets the next one run in the same update.
int CBuzzBehavior::FlyStages(AITarget* self, AITarget& target, IObjRW* handle)
{
    target.RefreshPos();

    int result = BEHAVIOR_UPDATE_RUNNING;
    if (m_BuzzState == BUZZ_STATE_HEAD_AWAY)
        result = HeadAway(self, target);
    if (m_BuzzState == BUZZ_STATE_HEAD_TOWARD)
        result = HeadToward(self, target);
    if (m_BuzzState == BUZZ_STATE_PASS_BY)
        result = PassBy(target, handle);
    return result;
}

// Flies away until the target is m_MinDistanceToHeadToward away. After m_MaxTimeToHeadAway the
// behavior ends.
int CBuzzBehavior::HeadAway(AITarget* self, AITarget& target)
{
    if (!IsWithinInterceptRange(self, &target, m_MinDistanceToHeadToward))
    {
        StartHeadToward();
        return BEHAVIOR_UPDATE_RUNNING;
    }

    RunHeadAwayStyle(self, target);

    double const elapsed = (double)m_DeltaTime + (double)m_HeadAwayElapsed;
    m_HeadAwayElapsed = (float)elapsed;
    if (!(elapsed < (double)m_MaxTimeToHeadAway))
        return BEHAVIOR_UPDATE_FINISHED;
    return BEHAVIOR_UPDATE_RUNNING;
}

void CBuzzBehavior::RunHeadAwayStyle(AITarget* self, AITarget& target)
{
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    switch (m_HeadTowardStyle)
    {
    case BUZZ_HEAD_STRAIGHT_TO:
        m_Afterburner.Update(m_DeltaTime);

        if (head.BuzzHeadTowardRollThrottle != 0.0f)
        {
            UpdateDodge(DODGE_STYLE_CORKSCREW, head.BuzzDodgeIntervalTime,
                              head.BuzzDodgeIntervalTimeVariancePercent);
        }
        else
        {
            TurnAwayFromTarget(self, target);
        }
        break;
    case BUZZ_HEAD_SLIDE:
        m_Afterburner.Update(m_DeltaTime);
        UpdateDodge(DODGE_STYLE_SLIDE, head.BuzzSlideIntervalTime,
                          head.BuzzSlideIntervalTimeVariancePercent);
        break;
    case BUZZ_HEAD_WAGGLE:
        m_Afterburner.Update(m_DeltaTime);
        UpdateDodge(DODGE_STYLE_WAGGLE, head.BuzzDodgeIntervalTime,
                          head.BuzzDodgeIntervalTimeVariancePercent);
        break;
    default:
        break;
    }
}

void CBuzzBehavior::TurnAwayFromTarget(AITarget* self, AITarget& target)
{
    m_Move.SetThrottle(1.0f);
    MoveAlongHeading();

    self->RefreshPos();
    Vector const away{
        self->CachedPos.x - target.CachedPos.x,
        self->CachedPos.y - target.CachedPos.y,
        self->CachedPos.z - target.CachedPos.z };
    m_Face.SetDirection(away);

    m_Face.SetTurnThrottle(1.0f);
    UpdateFaceIdea();
}

void CBuzzBehavior::StartHeadToward()
{
    m_Afterburner.Commit();
    m_Face.Commit();
    m_Move.Commit();
    m_BuzzState = BUZZ_STATE_HEAD_TOWARD;

    pub::AI::Personality::FormationUseStruct const& formation = m_SysMgr->PersonalityData.FormationParams;
    NotifyFormationLeader(formation.BreakApartFormationOnBuzzHeadToward != 0,
                          formation.BreakFormationOnBuzzHeadTowardTime,
                          formation.RegroupFormationOnBuzzHeadToward != 0);
}

// Flies to the target, and passes by within m_DistanceToPassBy.
int CBuzzBehavior::HeadToward(AITarget* self, AITarget& target)
{
    if (IsWithinInterceptRange(self, &target, m_DistanceToPassBy))
    {
        StartPassBy();
        return BEHAVIOR_UPDATE_RUNNING;
    }

    if (IsWithinInterceptRange(self, &target, m_MinDistanceToHeadToward))
        RunHeadTowardStyle(self, target);
    else
        AcquireLockAtFullThrottle();
    return BEHAVIOR_UPDATE_BUSY;
}

void CBuzzBehavior::StartPassBy()
{
    m_Face.Commit();
    m_Move.Commit();

    if (IsAfterburnerDamageTimerActive(m_SysMgr))
    {
        m_Afterburner.Update(m_DeltaTime);
    }
    else
    {
        m_Afterburner.Commit();
    }
    m_BuzzState = BUZZ_STATE_PASS_BY;

    pub::AI::Personality const& pers = m_SysMgr->PersonalityData;
    NotifyFormationLeader(pers.FormationParams.BreakApartFormationOnBuzzPassBy != 0,
                          pers.FormationParams.BreakFormationOnBuzzPassByTime,
                          pers.FormationParams.RegroupFormationOnBuzzPassBy != 0);
    if (pers.BuzzPassParams.BuzzDropBombOnPassBy != 0)
    {
        m_SysMgr->GunGroups.DropAllMines();
    }
}

// The style only counts while the ship points close enough to the target. Otherwise it turns to the
// target first.
void CBuzzBehavior::RunHeadTowardStyle(AITarget* self, AITarget& target)
{
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    switch (m_HeadTowardStyle)
    {
    case BUZZ_HEAD_STRAIGHT_TO:
        if (IsTargetWithinAngle(self, target, HEAD_TOWARD_CORKSCREW_ANGLE) &&
            head.BuzzHeadTowardRollThrottle != 0.0f)
        {
            UpdateDodge(DODGE_STYLE_CORKSCREW, head.BuzzDodgeIntervalTime,
                              head.BuzzDodgeIntervalTimeVariancePercent);
        }
        else
        {
            AcquireLockEffects();
        }
        break;
    case BUZZ_HEAD_SLIDE:
        if (IsTargetWithinAngle(self, target, HEAD_TOWARD_SLIDE_ANGLE))
        {
            UpdateDodge(DODGE_STYLE_SLIDE, head.BuzzSlideIntervalTime,
                              head.BuzzSlideIntervalTimeVariancePercent);
        }
        else
        {
            AcquireLockEffects();
        }
        break;
    case BUZZ_HEAD_WAGGLE:
        if (IsTargetWithinAngle(self, target, HEAD_TOWARD_WAGGLE_ANGLE))
        {
            WaggleTowardTarget(self, target);
        }
        else
        {
            AcquireLockEffects();
        }
        break;
    default:
        break;
    }
}

// maxAngle is in radians.
bool CBuzzBehavior::IsTargetWithinAngle(AITarget* self, AITarget& target, float maxAngle)
{
    target.RefreshPos();
    self->RefreshPos();
    return AngleToTarget(m_SysMgr, target.CachedPos) < maxAngle;
}

void CBuzzBehavior::WaggleTowardTarget(AITarget* self, AITarget& target)
{
    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    ConfigureDodge(DODGE_STYLE_WAGGLE, head.BuzzDodgeIntervalTime, head.BuzzDodgeIntervalTimeVariancePercent);

    Vector guide;
    guide.x = target.CachedPos.x - self->CachedPos.x;
    guide.y = target.CachedPos.y - self->CachedPos.y;
    guide.z = target.CachedPos.z - self->CachedPos.z;
    m_Dodge.SetPreferredForward(guide);

    m_Dodge.Update(m_DeltaTime);
}

// Far away the ship flies and turns with full throttle.
void CBuzzBehavior::AcquireLockAtFullThrottle()
{
    m_HeadTowardEngineThrottle = 1.0f;
    m_HeadTowardTurnThrottle = 1.0f;
    AcquireLockEffects();

    pub::AI::Personality::BuzzHeadTowardUseStruct const& head = m_SysMgr->PersonalityData.BuzzHeadParams;
    m_HeadTowardEngineThrottle = head.BuzzHeadTowardEngineThrottle;
    m_HeadTowardTurnThrottle = head.BuzzHeadTowardTurnThrottle;
}

// After m_PassByTime the maneuver starts again.
int CBuzzBehavior::PassBy(AITarget& target, IObjRW* handle)
{
    double const elapsed = (double)m_PassByElapsed + (double)m_DeltaTime;
    m_PassByElapsed = (float)elapsed;
    if (elapsed < (double)m_PassByTime)
    {
        RunPassByStyle(target, handle);
        return BEHAVIOR_UPDATE_BUSY;
    }

    m_PassByElapsed = 0.0f;
    m_HeadAwayElapsed = 0.0f;
    m_BuzzState = BUZZ_STATE_HEAD_AWAY;
    return BEHAVIOR_UPDATE_FINISHED;
}

void CBuzzBehavior::RunPassByStyle(AITarget& target, IObjRW* handle)
{
    switch (m_PassByStyle)
    {
    case BUZZ_PASS_BREAK_AWAY:
        m_BreakAway.SetTurnThrottle(m_SysMgr->PersonalityData.BuzzPassParams.BuzzBreakTurnThrottle);
        m_BreakAway.SetBreakStyle(BREAK_STYLE_SIDEWAYS);
        m_BreakAway.SetWatchObject(static_cast<IObjRW const*>(target.Iface));
        m_BreakAway.Update(m_DeltaTime);
        break;
    case BUZZ_PASS_STRAIGHT_BY:
    {
        m_Face.PublishTargetID(0);
        // z is the roll.
        Vector axis;
        axis.x = 0.0f;
        axis.y = 0.0f;
        axis.z = m_PassByRollThrottle;
        m_Face.SetAxis(axis);
        m_Face.Update(m_DeltaTime);

        m_Move.PublishTargetID(0);
        m_Move.SetThrottle(1.0f);
        MoveAlongHeading();
        break;
    }
    case BUZZ_PASS_ENGINE_KILL:
        m_SysMgr->Thrust.SetEngineActive(false);
        m_Face.SetWatchObject(handle);
        m_Face.SetTurnThrottle(1.0f);
        m_Face.Update(m_DeltaTime);
        break;
    default:
        break;
    }
}

Matrix const& CBuzzBehavior::FetchHandleBasis(IObjInspect const* handle)
{
    return handle->GetTransform().rotation;
}

Matrix const& CBuzzBehavior::GetOwnerBasis(SystemManager* sysMgr)
{
    return sysMgr->SelfTarget.Iface->GetTransform().rotation;
}

bool CBuzzBehavior::IsEvadeBreakDamageTimerActive(SystemManager* sysMgr)
{
    return sysMgr->Timers.IsEvadeBreakDamageTimerActive();
}

bool CBuzzBehavior::IsRollDamageTimerActive(SystemManager* sysMgr)
{
    return sysMgr->Timers.IsRollDamageTimerActive();
}

bool CBuzzBehavior::IsAfterburnerDamageTimerActive(SystemManager* sysMgr)
{
    return sysMgr->Timers.IsAfterburnerDamageTimerActive();
}

double CBuzzBehavior::AngleToTarget(SystemManager* sysMgr, Vector const& candidatePos)
{
    Matrix const* const basis = &GetOwnerBasis(sysMgr);
    return AngleToBasisZColumn3(basis, &sysMgr->SelfTarget.CachedPos, &candidatePos);
}
