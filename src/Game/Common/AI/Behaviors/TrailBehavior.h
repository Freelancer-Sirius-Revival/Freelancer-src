// A ship stays behind its target.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class TrailBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/MatchThrottle2Idea.h"
#include "AI/Ideas/FaceIdea.h"

#include <cstddef>

class IBehaviorManager;
class SystemManager;
struct IObjRW;

class CTrailBehavior : public CBehavior  // retail: TrailBehavior
{
public:
    CTrailBehavior();
    ~CTrailBehavior() override;

    CTrailBehavior(CTrailBehavior const&) = delete;
    CTrailBehavior& operator=(CTrailBehavior const&) = delete;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    void OnDisengage() override;
    int OnEvaluateReadiness(float elapsedTime) override;
    // Also makes the target of the ship the target of the AI.
    EvaluateResult Evaluate(unsigned int context) override;
    int OnUpdate() override;
    void PostUpdate() override;
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void SetDirection(Vector const& dir) override;
    void SetCruise(bool on) override;

private:
    bool UpdateNpcLagManoeuvre(IObjRW* leader, int& outResult);

    CMatchThrottle2Idea m_MatchThrottle;
    CFaceIdea m_Face;
    CMoveIdea m_Move;
    CAfterburnerIdea m_Afterburner;
    BaseWatcher m_DirectiveTarget;
    unsigned m_LeaderID;
    bool m_HasDirectiveTarget;
    float m_TrailOffset;           // in metres, from the centre of the leader
    // In metres, from the surface of the leader.
    float m_TrailDistance;
    bool m_Lagging;      // the target is in the cone of m_FacingCos
    float m_FacingCos;             // cosine of TrailLockConeAngle
    float m_LagTimer;              // in seconds
    float m_AxisTimer;             // in seconds
    float m_LagTime;               // in seconds, TrailBreakTime
    float m_AxisPause;             // in seconds
    float m_AxisTime;              // in seconds, TrailMinNoLockTime
    float m_BreakRollThrottle;
    bool m_BreakAfterburner;
    bool m_AxisArmed;    // the target was in the cone since the last roll
    float m_SightTimer;            // in seconds
    float m_SightTime;             // in seconds, until ShipInSightsEvent
    bool m_MatchThrottleDriving;
    float m_CatchUpRange;          // in metres
};
