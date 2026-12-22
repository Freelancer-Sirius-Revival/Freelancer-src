// The evasion that a CDirectiveDrasticEvadeOp asks for.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DrasticEvadeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/INIReader.h"

#include <cstddef>

// Any other value ends the behavior at once.
enum DrasticEvadeMode
{
    DRASTIC_EVADE_NUDGE = 0,     // along m_NudgeOffset
    DRASTIC_EVADE_REVERSE = 1,   // full speed backwards
};

class CDrasticEvadeBehavior : public CBehavior  // retail: DrasticEvadeBehavior
{
public:
    CDrasticEvadeBehavior();
    ~CDrasticEvadeBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    void OnDisengage() override;

    int OnEvaluateReadiness(float elapsedTime) override;

    int OnUpdate() override;

    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

private:
    // In seconds.
    float m_Elapsed;
    float m_Duration;        // in seconds
    // Only x and y have an effect.
    Vector m_NudgeOffset;
    // A DrasticEvadeMode.
    int m_EvadeMode;
};
