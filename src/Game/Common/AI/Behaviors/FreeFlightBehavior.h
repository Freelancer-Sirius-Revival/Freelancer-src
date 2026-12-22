// The player steers the ship. This is a goto without a real destination.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FreeFlightBehavior.

#pragma once

#include "Common/Exports.h"
#include "GotoBehavior.h"

#include <cstddef>

class CFreeFlightBehavior : public CGotoBehavior  // retail: FreeFlightBehavior
{
public:
    CFreeFlightBehavior();
    ~CFreeFlightBehavior() override;

    void OnEngage() override;
    void OnDisengage() override;
    EvaluateResult Evaluate(unsigned int context) override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void EngageEngine(bool on) override;
};
