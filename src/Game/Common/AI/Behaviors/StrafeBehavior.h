// A ship attacks a large and slow target in runs, and flies away to the side after each one.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class StrafeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

struct IObjInspect;

enum StrafeMode
{
    STRAFE_MODE_ATTACK = 0,    // flies to the target
    STRAFE_MODE_RUN_AWAY = 1,   // flies to a point m_StrafeDistance away
    STRAFE_MODE_START = 2,     // before the first point
};

class CStrafeBehavior : public CBehavior  // retail: StrafeBehavior
{
public:
    CStrafeBehavior();

    CStrafeBehavior(CStrafeBehavior const&) = delete;
    CStrafeBehavior& operator=(CStrafeBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    void OnDisengage() override;

    // Only fighters, freighters and gunboats attack this way, and not each other.
    int OnEvaluateReadiness(float elapsedTime) override;

    int OnUpdate() override;

    // False if the target does not exist.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

private:
    void UpdateAttack(IObjRW const* target);
    void UpdateRunAway(IObjRW const* target);
    // Choose the next point to fly to.
    void StartRunAway(IObjInspect const* target);
    void StartAttack(IObjInspect const* target);

    // In metres. At this distance the ship flies away.
    float m_TriggerRange;
    float m_StrafeDistance;      // in metres
    Vector m_StrafeDir;
    float m_ForwardExtent;       // the front end of the ship, in metres
    StrafeMode m_StrafeMode;
    Vector m_StrafePoint;
    // While the ship points at the target.
    float m_AttackThrottle;
    float m_TurnThrottle;            // until the ship points at the target
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
};
