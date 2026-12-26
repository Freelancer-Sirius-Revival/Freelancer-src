// How a ship docks with a base, another ship, a gate or a trade lane.
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DockBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"
#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/SplineMoveIdea.h"
#include "ProximityWatcher.h"

// A base assigns a port before the approach. At a gate or ring the ship must first be on the entry
// side.
enum DockState
{
    DOCK_STATE_IDLE = 0,
    DOCK_STATE_GOTO = 1,          // the Goto behavior flies
    DOCK_STATE_APPROACH = 2,
    DOCK_STATE_REQUEST = 3,
    DOCK_STATE_AWAIT_REPLY = 4,   // OnResult gets the answer
    DOCK_STATE_OUTER_POINT = 6,
    DOCK_STATE_MIDDLE_POINT = 7,
    DOCK_STATE_SPLINE = 8,        // into a gate or a trade lane
    DOCK_STATE_DOCK_POINT = 9,
    DOCK_STATE_IN_TRADELANE = 10,
    DOCK_STATE_WAIT_FOR_DOCK = 11,  // starts again if the host does not confirm the arrival
    DOCK_STATE_DONE = 12,
    DOCK_STATE_FAILED = 13,
};

class CDockBehavior : public CBehavior, public IObjAffect::CRequestCB  // retail: DockBehavior
{
public:
    CDockBehavior();

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* systemManager) override;
    bool OnApplyDirective(const pub::AI::CBaseOp* directiveOp) override;
    void OnObjectLeftSystem(WorldObjectID leftID) override;
    void OnEngage() override;
    void OnDisengage() override;
    BehaviorUpdateResult OnUpdate() override;
    BehaviorReadiness OnEvaluateReadiness() override
    { return m_DirectiveAccepted ? BEHAVIOR_READINESS_WEIGHTED : BEHAVIOR_READINESS_NOT_READY; }
    EvaluateResult Evaluate() override;
    bool AllowUserSteering() override;
    void SetDirection(const Vector& direction) override;
    void SetThrottle(float throttle) override;
    void SetCruise(bool on) override;
    void SetAfterburner(bool on) override;
    void SlideStrafeBurst(StrafeDir dir) override;
    void OnEvent(const BehaviorManagerEvent* event) override;

    // True keeps the callback, for a second answer when the port is busy.
    bool OnResult(RequestEventType requestType, int response, int dockPortIndex) override;

    bool CopyDockOp(pub::AI::CDirectiveDockOp* out) const;
    IObjRW* GetWatchedTarget() const;
    const IObjRW* GetTarget() const override { return GetWatchedTarget(); }
    IObjRW* GetDockTarget() const override { return GetWatchedTarget(); }
    int GetDockPortIndex() const { return m_DockPortIndex; }
    void SetMiddlePointOffset(const Vector& offset);

private:
    // The part of OnUpdate for m_DockState. Returns the result of the update.
    BehaviorUpdateResult UpdateState();
    void EnterState(DockState newState);
    // The parts of EnterState for these states.
    void EnterOuterPoint();
    void EnterMiddlePoint();
    void EnterDockPoint();
    void ComputeDirectionalIntercept();
    // The parts of UpdateState for these states.
    void UpdateApproachState();
    void RequestDock();
    void UpdateOuterPointState();
    void UpdateDockPointState();
    bool IsGateOrRing() const { return (m_TargetType & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING)) != 0; }
    bool IsOnEntrySide();
    bool CheckCanProceed();
    void BuildFinalApproachSpline();
    void UpdateApproachSpeedLimits();
    void CancelOwnerRequest(RequestEventType requestType);
    void RefreshApproachState();
    // The way to the middle point of a gate or ring, or to the dock itself.
    pub::AI::CDirectiveGotoOp MakeGotoOp() const;

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CSplineMoveIdea m_SplineMove;
    CAfterburnerIdea m_Afterburner;
    CBehavior* m_GotoPilot;  // belongs to the manager, null after DOCK_STATE_GOTO
    pub::AI::CDirectiveDockOp m_DockOp;

    DockState m_DockState;
    BaseWatcher m_TargetWatcher;  // the dock itself, even if the target is a planet
    unsigned m_TargetType;
    bool m_HasAssignedPort = false;  // the port is in the directive, no request is necessary
    float m_DockWaitSeconds = 0.0f;
    bool m_StraightApproach = false;  // without the middle point
    ICRSplineSegment m_Spline;

    const IObjInspect* m_LaneNextRing = nullptr;
    Vector m_ApproachDirection{0.0f, 0.0f, 0.0f};
    bool m_InTradeLane = false;
    bool m_TradeLaneExited = false;  // the ship has left the lane, no exit request is necessary
    bool m_RequestActive = false;  // until the request is cancelled or the behavior ends
    bool m_LaneDisruptedNotified;

    // The ship flies to the outer, the middle and the dock point, in this order. At a gate or ring
    // the outer point can be calculated from the way of the ship.
    Transform m_OuterPoint{};
    Transform m_MiddlePoint{};
    Transform m_DockPoint{};
    float m_DockPointRadius = 0.0f;
    Vector m_HPMountOffset{0.0f, 0.0f, 0.0f};  // from the centre to HpMount, in the space of the ship
    int m_DockPortIndex = pub::AI::NO_DOCK_PORT;
    TerminalType m_TerminalType = TERM_NONE;
    Vector m_MiddlePointOffset{0.0f, 0.0f, 0.0f};  // the place in the formation, for the last part of the way
    ProximityWatcher m_ProxWatcher;
    float m_MaxApproachSpeed = 0.0f;
};
