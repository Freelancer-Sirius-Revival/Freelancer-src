// InstantTradeLane puts an NPC on a lane segment without a docking approach.
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class InstantTradeLaneBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"

#include <cstddef>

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
    explicit CInstantTradeLaneBehavior(int inTypeID);

    ~CInstantTradeLaneBehavior() override;
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    int OnUpdate() override { return Update(); }
    void OnEngage() override { PrepareEntry(); }
    void OnDisengage() override { RequestExitTradeLane(); }
    int OnEvaluateReadiness(float) override { return UpdateMode(); }
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override
    { return AttachDirective(static_cast<pub::AI::CDirectiveInstantTradelaneOp const*>(directiveOp)); }
    void OnEvent(BehaviorManagerEvent const* event) override { HandleTargetEvent(event); }

    bool OnResult(int requestType, int response, int extra) override;

private:
    void PrepareEntry();
    void RequestExitTradeLane();
    int UpdateMode();
    int Update();
    bool AttachDirective(pub::AI::CDirectiveInstantTradelaneOp const* op);
    void HandleTargetEvent(BehaviorManagerEvent const* event);

    int m_LaneState;
    IObjInspect const* m_EntranceRing;
    IObjInspect const* m_SecondRing;  // inferred from the ship's approach when omitted
    Vector m_LaneStart;
    Vector m_LaneDirection;
    unsigned char m_InTradeLane;
    unsigned char m_LaneRequestActive;  // a refusal must cancel an outstanding request
    float m_SpawnOffset;  // directive value forwarded to formation followers
};
