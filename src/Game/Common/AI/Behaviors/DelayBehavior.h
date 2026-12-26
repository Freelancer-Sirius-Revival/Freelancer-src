// The ship waits for some seconds, then the directive is done.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"

class CDelayBehavior : public CBehavior  // retail: DelayBehavior
{
public:
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    BehaviorReadiness OnEvaluateReadiness() override { return BEHAVIOR_READINESS_WEIGHTED; }
    // Reports the end of the delay once.
    BehaviorUpdateResult OnUpdate() override;
    // directiveOp is a CDirectiveDelayOp.
    bool OnApplyDirective(const pub::AI::CBaseOp* directiveOp) override;

private:
    CIdleIdea m_Idle;
    // In seconds.
    float m_DelayDuration = 0.0f;
    // In seconds. Far below 0 after the end of the delay.
    float m_DelayElapsed = 0.0f;
};
