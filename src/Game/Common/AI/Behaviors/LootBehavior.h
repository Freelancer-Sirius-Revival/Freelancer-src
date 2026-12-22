// CLootBehavior: the AI behavior (BEHAVIOR_LOOT) that flies to a loot object and collects it.
//
// Holds a CMoveIdea, a CFaceIdea and the loot-target slot.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LootBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

class IBehaviorManager;
class SystemManager;
struct IObjRW;

class CLootBehavior : public CBehavior  // retail: LootBehavior
{
public:
    CLootBehavior();
    // The members' own destructors clear m_TargetWatcher's, m_Face's and m_Move's watchers;
    // ~CBehavior runs after.
    ~CLootBehavior() override;

    CLootBehavior(CLootBehavior const&) = delete;
    CLootBehavior& operator=(CLootBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    // Only runs CBehavior::OnEngage.
    void OnEngage() override;
    void OnDisengage() override;
    // The argument is unused.
    int OnEvaluateReadiness(float elapsedTime) override;
    // The result is stored in m_UpdateResult (except on the "collected" exit).
    int OnUpdate() override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // True unless the loot object is a nearly-empty container already claimed by another
    // ship's CLootBehavior.
    bool IsLootUnclaimed(IObjRW* loot);
    // Points m_TargetWatcher at the nearest collectable loot.
    bool AcquireLootTarget();

private:
    // ---- CLootBehavior's own fields ----
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    bool m_HasTractor;   // SetContext: the owner carries tractor equipment
    float m_TractorReach;          // SetContext: tractor range * TRACTOR_REACH_FRACTION
    // The original has a byte here, 1 at first, that a refused OnApplyDirective sets from the
    // op; nothing reads it.
    // The original has a float here that the constructor sets to 13; nothing reads it.
    BaseWatcher m_TargetWatcher;   // the loot being collected
};
