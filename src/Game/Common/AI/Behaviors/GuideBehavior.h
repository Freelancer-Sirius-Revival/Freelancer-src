// An NPC guides another ship, usually the player, to a destination.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GuideBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/PubAI.h"

class CGuideBehavior : public CBehavior  // retail: GuideBehavior
{
public:
    CGuideBehavior();
    ~CGuideBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    void OnDisengage() override;

    BehaviorReadiness OnEvaluateReadiness() override;

    // Takes a CDirectiveGuideOp.
    bool OnApplyDirective(const pub::AI::CBaseOp* directiveOp) override;

    // The guide flies ahead to the destination with the Goto behavior, or follows the other ship
    // with the Follow behavior. Every m_SampleInterval seconds it tests whether the other ship has
    // come closer to the destination, changes between the two and reports a LeadProgressType. The
    // directive is done when the guide is at the destination and the other ship is near.
    BehaviorUpdateResult OnUpdate() override;

    void OnObjectLeftSystem(WorldObjectID leftID) override;

    const IObjRW* GetTarget() const override;

private:
    void FireGuideEvent(const IObjRW* watched, const AITarget* self,
                        pub::AI::CContentCallback::LeadProgressType progress, float clearance);
    // False if the destination is gone. Then the directive has ended.
    bool RefreshGuideDestination();
    bool SampleEscortProgress(const IObjRW* escort, const Vector& escortPos, float dist);
    void EvaluateFollowEvents(const IObjRW* escort, const AITarget* self, float clearance, bool escortIsAhead);
    void EvaluateGotoEvents(const IObjRW* escort, const AITarget* self, float clearance, bool escortIsAhead,
                            bool leaderIsSelf);

    BaseWatcher m_EscortWatcher;       // the ship to guide
    // In metres. Further away no other behavior can take over.
    float m_GuideRange;
    // The guide first follows the other ship.
    bool m_StartFollowing;
    // In metres. The guide stops flying ahead when the other ship is further away.
    float m_EscortMaxClearance;
    // In metres. The guide stops following when the other ship is nearer.
    float m_EscortMinClearance;
    Vector m_GuideDestination;
    // In metres.
    float m_ArrivalRadius;
    // How many metres the other ship came closer to the destination in the last interval.
    float m_ProgressDelta;
    // In radians, between the forward direction of the other ship and the direction to the
    // destination.
    float m_ApproachAngleRad;
    // Behaviors of the manager. This one drives them itself.
    CBehavior* m_GotoDelegate;
    CBehavior* m_FollowDelegate;

    pub::AI::CDirectiveGotoOp m_GotoOp;
    pub::AI::CDirectiveFollowOp m_FollowOp;

    BaseWatcher m_DestinationWatcher;        // for GOTO_KIND_OBJECT
    // In seconds.
    float m_SampleInterval;
    // In seconds.
    float m_SampleElapsed;
    // In metres.
    float m_LastSampleDistance;
    // In metres. Less progress is a step back.
    float m_ProgressLowThreshold;
    // In metres. More is progress.
    float m_ProgressHighThreshold;
    // In radians.
    float m_CourseAngleThreshold;
    // The guide follows the other ship, otherwise it flies ahead.
    bool m_EscortFollowing;
};
