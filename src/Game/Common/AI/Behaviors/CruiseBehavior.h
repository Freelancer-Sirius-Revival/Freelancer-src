// The cruise engine runs while this behavior is active.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class CruiseBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"

class CCruiseBehavior : public CBehavior  // retail: CruiseBehavior
{
public:
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    void OnDisengage() override;
    BehaviorReadiness OnEvaluateReadiness() override { return BEHAVIOR_READINESS_WEIGHTED; }
    EvaluateResult Evaluate() override { return EVAL_AVAILABLE; }
    BehaviorUpdateResult OnUpdate() override;
};
