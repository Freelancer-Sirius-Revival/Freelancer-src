// The behavior of a ship that has none.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class NullBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"

class CNullBehavior : public CBehavior  // retail: NullBehavior
{
public:
    // Always true.
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    // The versions of CBehavior would also reset the PathfindManager.
    void OnEngage() override {}
    void OnDisengage() override {}
    BehaviorReadiness OnEvaluateReadiness() override { return BEHAVIOR_READINESS_WEIGHTED; }
    BehaviorUpdateResult OnUpdate() override { return BEHAVIOR_UPDATE_RUNNING; }
};
