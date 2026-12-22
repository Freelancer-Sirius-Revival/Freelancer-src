// The behavior of a ship that has none.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"

#include <cstddef>

class CNullBehavior : public CBehavior  // retail: NullBehavior
{
public:
    CNullBehavior();
    ~CNullBehavior() override;

    // Always true.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    int Update();

    int OnUpdate() override { return Update(); }

    // The versions of CBehavior would also reset the PathfindManager.
    void OnEngage() override {}
    void OnDisengage() override {}
    int OnEvaluateReadiness(float) override { return BEHAVIOR_READINESS_WEIGHTED; }

};
