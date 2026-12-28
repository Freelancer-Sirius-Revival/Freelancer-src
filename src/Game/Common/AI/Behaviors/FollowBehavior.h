// A ship follows another one at a distance or at a fixed offset.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FollowBehavior.

#pragma once

#include "Common/Exports.h"
#include "BaseFollowerBehavior.h"

class CFollowBehavior : public CBaseFollowerBehavior  // retail: FollowBehavior
{
public:
    CFollowBehavior();

    void OnEngage() override;
    void OnDisengage() override;
    BehaviorReadiness OnEvaluateReadiness() override;
    EvaluateResult Evaluate() override;
    // Takes a CDirectiveFollowOp.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void UpdateFollowerSteering() override;
    // In the space of the world.
    Vector GetRotatedOffset() const override;

private:
    // Reports when the leader comes into range or leaves it.
    void UpdateInterceptEngageState();
    bool FaceAlongLeader(Matrix const& leaderBasis, Vector const& targetPoint);

private:
    float m_FollowDistance;        // in metres
    bool m_LeaderInRange;
    float m_OffsetDistance;          // the length of m_FollowOffset, in metres
    // In metres.
    float m_EngageRange;
};
