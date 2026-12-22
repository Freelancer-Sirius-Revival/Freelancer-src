// A ship keeps its place in the formation of its leader.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FormationBehavior.

#pragma once

#include "Common/Exports.h"
#include "BaseFollowerBehavior.h"

#include <cstddef>

class CFormationBehavior : public CBaseFollowerBehavior  // retail: FormationBehavior
{
public:
    CFormationBehavior();

    void OnEngage() override;
    void OnDisengage() override;
    int OnEvaluateReadiness(float elapsedTime) override;
    // Whether the target of the ship can be its leader.
    EvaluateResult Evaluate(unsigned int context) override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void SetDirection(Vector const& dir) override;

    void UpdateFollowerSteering() override;
    // In the space of the world.
    Vector GetRotatedOffset() override;

private:
    // In metres. How far the ship looks ahead of its place, without and with the cruise engine.
    float m_StandoffDistance;
    float m_CruiseStandoffDistance;
    // Steer by m_FaceAxis.
    bool m_DirectionSet;
    // x and y are from -1 to 1.
    Vector m_FaceAxis;
};
