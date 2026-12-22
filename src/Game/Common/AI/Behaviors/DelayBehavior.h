// The ship waits for some seconds, then the directive is done.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"

#include <cstddef>

class CDelayBehavior : public CBehavior  // retail: DelayBehavior
{
public:
    CDelayBehavior();
    ~CDelayBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    void ResetTickState();

    void Disengage();

    int SetModeFromFlags();

    // Reports the end of the delay once.
    int Update();

    int OnUpdate() override { return Update(); }

    bool ApplyDirective(pub::AI::CDirectiveDelayOp const* op);

    void OnEngage() override { ResetTickState(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override
    { return ApplyDirective(static_cast<pub::AI::CDirectiveDelayOp const*>(directiveOp)); }

public:

private:
    CIdleIdea m_Idle;
    // In seconds.
    float m_DelayDuration;
    // In seconds. Far below 0 after the end of the delay.
    float m_DelayElapsed;
};
