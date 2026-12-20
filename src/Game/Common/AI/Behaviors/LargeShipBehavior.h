// CLargeShipBehavior: the AI "move" behavior for large ships.
//
// Holds a CMoveIdea and a CFaceIdea.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LargeShipBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "Common/IObjInspectImpl.h"

#include <cstddef>

struct AITargetVector;

class CLargeShipBehavior : public CBehavior  // retail: LargeShipBehavior
{
public:
    // typeID is the behavior type id (BEHAVIOR_LARGE_SHIP), forwarded to CBehavior's
    // constructor.
    explicit CLargeShipBehavior(int typeID);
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
    void ChooseAvoidanceGoal(SystemManager* sys, AITargetVector* list, Vector const& selfPos,
                             Vector const& hostileCentre);
    bool CheckAvoidancePath(SystemManager* sys, AITargetVector* list, Vector const& selfPos);

    // 1500 until OnEngage refreshes it from GunGroups.ComputeGunRangeStats's average when that
    // succeeds. Nothing reads it.
    float m_AverageGunRange;
    CMoveIdea m_Move;
    CFaceIdea m_Face;

    // Starts at zero; Update() subtracts m_DeltaTime, and once negative the avoidance scan runs
    // and resets it to 5 seconds.
    float m_AvoidanceScanCooldown;
    // Starts at zero; decremented and clamped to 0; the immediate-threat branch and a
    // successful avoidance steer set it to 30 seconds.
    float m_ThreatCooldown;
    // The avoidance steering goal the scan computes (see Update); read by no other method.
    Vector m_AvoidanceGoalPos;
};
