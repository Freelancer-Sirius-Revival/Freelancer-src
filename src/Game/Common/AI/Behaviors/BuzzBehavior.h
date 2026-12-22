// A ship flies at its target, passes by and flies away again.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BuzzBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/DodgeIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"
#include "Common/IObjInspectImpl.h"
#include "Common/AISteer.h"

#include <cstddef>

enum BuzzState
{
    BUZZ_STATE_HEAD_AWAY = 0,
    BUZZ_STATE_HEAD_TOWARD = 1,
    BUZZ_STATE_PASS_BY = 2,
};

// Chosen at random by the weights of the personality.
enum BuzzHeadTowardStyle
{
    BUZZ_HEAD_STRAIGHT_TO = 0,
    BUZZ_HEAD_SLIDE = 1,
    BUZZ_HEAD_WAGGLE = 2,
};

// Chosen at random by the weights of the personality.
enum BuzzPassByStyle
{
    BUZZ_PASS_BREAK_AWAY = 0,
    BUZZ_PASS_STRAIGHT_BY = 1,
    BUZZ_PASS_ENGINE_KILL = 2,  // without the engine
};

class CBuzzBehavior : public CBehavior  // retail: BuzzBehavior
{
public:
    CBuzzBehavior();
    ~CBuzzBehavior();

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Starts with flying away. Chooses the styles and the distance at random.
    void RecomputeApproach();

    void Disengage();

    // Not ready without a target of the right type, or while the ship has to stay in its formation.
    int EvaluateReadiness();

    int Update();

    int OnUpdate() override { return Update(); }

    void OnEngage() override { RecomputeApproach(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return EvaluateReadiness(); }

private:
    int FlyFastPath(AITarget& target);
    int FlyStages(AITarget* self, AITarget& target, IObjRW* handle);
    int HeadAway(AITarget* self, AITarget& target);
    void RunHeadAwayStyle(AITarget* self, AITarget& target);
    void TurnAwayFromTarget(AITarget* self, AITarget& target);
    void StartHeadToward();
    int HeadToward(AITarget* self, AITarget& target);
    void StartPassBy();
    void RunHeadTowardStyle(AITarget* self, AITarget& target);
    bool IsTargetWithinAngle(AITarget* self, AITarget& target, float maxAngle);
    void WaggleTowardTarget(AITarget* self, AITarget& target);
    void AcquireLockAtFullThrottle();
    int PassBy(AITarget& target, IObjRW* handle);
    void RunPassByStyle(AITarget& target, IObjRW* handle);
    void MoveAlongHeading();
    void UpdateFaceIdea();
    void NotifyFormationLeader(bool breakApart, float breakTime, bool regroup);

    void ConfigureDodge(int style, float interval, float intervalVariance);

    void UpdateDodge(int style, float interval, float intervalVariance);

    // Turns and flies to the target.
    void AcquireLockEffects();

    static bool IsEvadeBreakDamageTimerActive(SystemManager* sysMgr);
    static bool IsRollDamageTimerActive(SystemManager* sysMgr);
    static bool IsAfterburnerDamageTimerActive(SystemManager* sysMgr);

    static Matrix const& FetchHandleBasis(IObjInspect const* handle);
    static Matrix const& GetOwnerBasis(SystemManager* sysMgr);

    // In radians.
    static double AngleToTarget(SystemManager* sysMgr, Vector const& candidatePos);

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
    CDodgeIdea m_Dodge;

    CBreakAwayIdea m_BreakAway;

    // In seconds.
    float m_FastPathElapsed;
    float m_FastPathMaxDuration;  // in seconds
    // In seconds.
    float m_AlignedElapsed;

    float m_AfterburnerDelay;     // in seconds

    // A BuzzState.
    int m_BuzzState;
    // A BuzzHeadTowardStyle.
    int m_HeadTowardStyle;
    // A BuzzPassByStyle.
    int m_PassByStyle;
    // In metres, with a random part.
    float m_MinDistanceToHeadToward;
    float m_DistanceToPassBy;          // in metres
    float m_PassByTime;                // in seconds
    // In seconds.
    float m_PassByElapsed;
    float m_MaxTimeToHeadAway;         // in seconds
    // In seconds.
    float m_HeadAwayElapsed;
    // In metres.
    float m_FastPathRange;
    float m_PassByRollThrottle;
    float m_HeadTowardEngineThrottle;
    float m_HeadTowardTurnThrottle;
};
