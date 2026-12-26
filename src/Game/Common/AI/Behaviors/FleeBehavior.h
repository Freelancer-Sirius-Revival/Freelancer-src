// A ship breaks off its fight and flees.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FleeBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/PubAI.h"

class CFleeBehavior : public CBehavior  // retail: FleeBehavior
{
public:
    CFleeBehavior();

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    // Gives the Goto or Dock behavior its saved directive back.
    void OnDisengage() override;

    // Flees when hull and shield are low, the hostile ships are too strong, no weapon is left, or
    // the leader flees. The personality has the limits.
    BehaviorReadiness OnEvaluateReadiness() override;

    BehaviorUpdateResult OnUpdate() override;

    void OnEvent(const BehaviorManagerEvent* event) override;

private:
    void RefreshDelegates();
    // The behavior that flies the ship. Null without a destination.
    CBehavior* ActiveDelegate() const;

    bool m_FleeActive;
    pub::AI::CContentCallback::FleeReason m_FleeReason;
    // For FLEE_DEST_DOCK the Dock behavior flies, else the Goto behavior.
    pub::AI::CContentCallback::FleeDestinationType m_FleeDestType;
    // The leader flees, and the Formation behavior flies.
    bool m_FollowFleeingTarget;
    CBehavior* m_GotoDelegate;
    CBehavior* m_DockDelegate;
    CBehavior* m_FormationDelegate;
    // m_GotoOp or m_DockOp has the directive from before the flight.
    bool m_HasSavedDirective;

    pub::AI::CDirectiveGotoOp m_GotoOp;
    pub::AI::CDirectiveDockOp m_DockOp;
};
