// The ship does nothing.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class IdleBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"

#include <cstddef>

class CIdleBehavior : public CBehavior  // retail: IdleBehavior
{
public:
    CIdleBehavior();
    ~CIdleBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    void ResetTickState();

    void Disengage();

    int SetModeFromFlags();

    int Update();

    int OnUpdate() override { return Update(); }

    bool RequestFlag();

    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    bool OnApplyDirective(pub::AI::CBaseOp const*) override { return RequestFlag(); }

public:
private:
    CIdleIdea m_Idle;
};
