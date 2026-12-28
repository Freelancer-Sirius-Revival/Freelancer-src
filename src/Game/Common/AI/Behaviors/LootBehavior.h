// An NPC collects the nearest loot with its tractor beam.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LootBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

class IBehaviorManager;
class SystemManager;
struct IObjRW;

class CLootBehavior : public CBehavior  // retail: LootBehavior
{
public:
    CLootBehavior();

    CLootBehavior(CLootBehavior const&) = delete;
    CLootBehavior& operator=(CLootBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnDisengage() override;
    BehaviorReadiness OnEvaluateReadiness() override;
    BehaviorUpdateResult OnUpdate() override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // False if another NPC already flies to this loot.
    bool IsLootUnclaimed(IObjRW const* loot) const;
    // False if there is no loot that the pilot wants.
    bool AcquireLootTarget();

private:
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    bool m_HasTractor;
    float m_TractorReach;          // in metres
    BaseWatcher m_TargetWatcher;   // the loot
};
