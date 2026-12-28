// The ship does nothing.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class IdleBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"

class CIdleBehavior : public CBehavior  // retail: IdleBehavior
{
public:
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    BehaviorReadiness OnEvaluateReadiness() override { return BEHAVIOR_READINESS_WEIGHTED; }
    BehaviorUpdateResult OnUpdate() override;

private:
    CIdleIdea m_Idle;
};
