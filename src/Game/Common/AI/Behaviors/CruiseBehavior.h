// The cruise engine runs while this behavior is active.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class CruiseBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"

#include <cstddef>

class CCruiseBehavior : public CBehavior  // retail: CruiseBehavior
{
public:
    CCruiseBehavior();
    ~CCruiseBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    void Engage();

    void Disengage();

    int SetModeFromFlags();

    int Update();

    int OnUpdate() override { return Update(); }

    void OnEngage() override { Engage(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    EvaluateResult Evaluate(unsigned int) override { return EVAL_AVAILABLE; }
};
