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
    ~CBuzzBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Starts with flying away. Chooses the styles and the distance at random.
    void OnEngage() override;

    void OnDisengage() override;

    // Not ready without a target of the right type, or while the ship has to stay in its formation.
    BehaviorReadiness OnEvaluateReadiness() override;

    BehaviorUpdateResult OnUpdate() override;

private:
    BehaviorUpdateResult FlyFastPath(AITarget const& target);
    BehaviorUpdateResult FlyStages(AITarget* self, AITarget& target, IObjRW const* handle);
    BehaviorUpdateResult HeadAway(AITarget* self, AITarget& target);
    void RunHeadAwayStyle(AITarget* self, AITarget& target);
    void TurnAwayFromTarget(AITarget* self, AITarget& target);
    void StartHeadToward();
    BehaviorUpdateResult HeadToward(AITarget* self, AITarget& target);
    void StartPassBy();
    void RunHeadTowardStyle(AITarget* self, AITarget& target);
    bool IsTargetWithinAngle(AITarget* self, AITarget& target, float maxAngle);
    void WaggleTowardTarget(AITarget* self, AITarget& target);
    void AcquireLockAtFullThrottle();
    BehaviorUpdateResult PassBy(AITarget const& target, IObjRW const* handle);
    void RunPassByStyle(AITarget const& target, IObjRW const* handle);
    void MoveAlongHeading();
    void UpdateFaceIdea();
    void NotifyFormationLeader(bool breakApart, float breakTime, bool regroup);

    void ConfigureDodge(DodgeStyle style, float interval, float intervalVariance);

    void UpdateDodge(DodgeStyle style, float interval, float intervalVariance);

    // Turns and flies to the target.
    void AcquireLockEffects();

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
    CDodgeIdea m_Dodge;

    CBreakAwayIdea m_BreakAway;

    // In seconds.
    float m_FastPathElapsed;
    // In seconds.
    float m_AlignedElapsed;

    BuzzState m_BuzzState;
    BuzzHeadTowardStyle m_HeadTowardStyle;
    BuzzPassByStyle m_PassByStyle;
    // In metres, with a random part.
    float m_MinDistanceToHeadToward;
    float m_DistanceToPassBy;          // in metres
    float m_PassByTime;                // in seconds
    // In seconds.
    float m_PassByElapsed;
    float m_MaxTimeToHeadAway;         // in seconds
    // In seconds.
    float m_HeadAwayElapsed;
    float m_PassByRollThrottle;
    float m_HeadTowardEngineThrottle;
    float m_HeadTowardTurnThrottle;
};
