// An NPC enters a trade lane between two rings, without docking.
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"

enum ItlState
{
    ITL_STATE_START = 0,
    ITL_STATE_ENTER = 3,
    ITL_STATE_IN_LANE = 4,
    ITL_STATE_LEFT_LANE = 5,
    ITL_STATE_FAILED = 6,
};

// retail: InstantTradeLaneBehavior
class CInstantTradeLaneBehavior : public CBehavior, public IObjAffect::CRequestCB
{
public:
    CInstantTradeLaneBehavior();

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    BehaviorUpdateResult OnUpdate() override;
    void OnEngage() override;
    void OnDisengage() override;
    BehaviorReadiness OnEvaluateReadiness() override;
    // directiveOp is a CDirectiveInstantTradelaneOp.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void OnEvent(BehaviorManagerEvent const* event) override;

    bool OnResult(RequestEventType requestType, int response, int extra) override;

private:
    ItlState m_LaneState;
    IObjInspect const* m_EntranceRing;
    IObjInspect const* m_SecondRing;  // can be null
    Vector m_LaneStart;
    Vector m_LaneDirection;
    bool m_InTradeLane;
    bool m_LaneRequestActive;
    float m_SpawnOffset;  // for the followers
};
