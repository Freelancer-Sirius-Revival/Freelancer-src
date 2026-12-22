// A cruiser flies to its target, or keeps near the hostile ships and away from other large ships.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LargeShipBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "Common/IObjInspectImpl.h"

#include <cstddef>
#include <vector>

struct AITarget;

class CLargeShipBehavior : public CBehavior  // retail: LargeShipBehavior
{
public:
    CLargeShipBehavior();
    ~CLargeShipBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    void OnDisengage() override;

    int OnEvaluateReadiness(float elapsedTime) override;
    int Update();
    int OnUpdate() override { return Update(); }

private:
    void SteerTo(Vector const& goal, float arrivalRange);
    void ScanForAvoidance(bool canChangeGoal);
    void ChooseAvoidanceGoal(SystemManager* sys, std::vector<AITarget>& list, Vector const& selfPos,
                             Vector const& hostileCentre);
    bool CheckAvoidancePath(SystemManager* sys, std::vector<AITarget>& list, Vector const& selfPos);

    CMoveIdea m_Move;
    CFaceIdea m_Face;

    // In seconds until the next search for a goal.
    float m_AvoidanceScanCooldown;
    // In seconds. The goal does not change before the end.
    float m_ThreatCooldown;
    Vector m_AvoidanceGoalPos;
};
