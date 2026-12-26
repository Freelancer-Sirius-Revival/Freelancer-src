// The base of CFormationBehavior and CFollowBehavior, which keep the ship at its place behind a
// leader.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class BaseFollowerBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/MatchThrottle2Idea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/BreakAwayIdea.h"

class CBaseFollowerBehavior : public CBehavior  // retail: BaseFollowerBehavior
{
public:
    CBaseFollowerBehavior();

    CBaseFollowerBehavior(const CBaseFollowerBehavior&) = delete;
    CBaseFollowerBehavior& operator=(const CBaseFollowerBehavior&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    void OnDisengage() override;
    int OnEvaluateReadiness(float elapsedTime) override = 0;
    EvaluateResult Evaluate(unsigned int context) override = 0;
    // No derived class overrides it.
    int OnUpdate() override;
    void PostUpdate() override;
    bool OnApplyDirective(const pub::AI::CBaseOp* directiveOp) override = 0;
    void SetAfterburner(bool on) override { (void)on; }
    void SlideStrafeBurst(StrafeDir dir) override;
    bool AllowHeadTracking() override { return false; }
    void OnObjectLeftSystem(unsigned int leftID) override;
    void OnEvent(const BehaviorManagerEvent* event) override;
    virtual void UpdateFollowerSteering() = 0;
    virtual Vector GetRotatedOffset() const = 0;

    void KeepThrottleAndFlyThrough();

protected:
    // Whether candidate can be the leader of follower: a ship below capital size that does not
    // itself follow this ship, for two players in the same group.
    static bool MayLead(const IObjInspect* follower, const IObjRW* candidate);

    // delta is in seconds.
    void UpdateFormationExit(float delta);

private:
    // True if the update ends with outResult.
    bool UpdatePlayerCatchUp(const IObjRW* watched, int& outResult);
    bool UpdateTradeLaneOrder(IObjRW* owner, const FollowerDirectiveOrder& order, int& outResult);

protected:
    // The ship to follow.
    BaseWatcher m_LeadWatcher;
    CMatchThrottle2Idea m_MatchThrottle;
    CFaceIdea m_Face;
    CMoveIdea m_Move;
    CBreakAwayIdea m_BreakAway;
    CAfterburnerIdea m_Afterburner;
    // Behaviors of the manager. This one drives them itself.
    CBehavior* m_DockDelegate;
    CBehavior* m_GotoDelegate;
    bool m_LeftTradeLane;      // the ship has left the trade lane
    bool m_InTradeLane;        // the ship is in the trade lane of the leader
    bool m_DockDelegateActive;
    // Only for a player, until the first flight to the leader is over.
    bool m_PlayerCatchUp;
    bool m_GotoDelegateActive;
    // The leader has left through a gate.
    bool m_LeaderLeftSystem;
    // m_MatchThrottle gets this value back after CFollowBehavior has changed it.
    bool m_KeepThrottleOnCommit;
    // The place relative to the leader, in the space of the leader.
    Vector m_FollowOffset;
};
