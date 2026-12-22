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

#include <cstddef>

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
    ~CDockBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* systemManager);
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    void OnObjectLeftSystem(unsigned int leftID) override;
    void OnEngage() override { RecomputeApproach(); }
    void OnDisengage() override { Disengage(); }
    int OnUpdate() override { return Update(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    EvaluateResult Evaluate(unsigned int) override { return EvaluateDockTarget(); }
    bool AllowUserSteering() override;
    void SetDirection(Vector const& direction) override;
    void SetThrottle(float throttle) override;
    void SetCruise(bool on) override;
    void SetAfterburner(bool on) override;
    void SlideStrafeBurst(StrafeDir dir) override;
    void OnEvent(BehaviorManagerEvent const* event) override { HandleDockEvent(event); }

    // True keeps the callback, for a second answer when the port is busy.
    bool OnResult(RequestEventType requestType, int response, int dockPortIndex) override;

    bool CopyDockOp(pub::AI::CDirectiveDockOp* out) const;
    IObjRW* GetWatchedTarget() const;
    IObjRW const* GetTarget() override { return GetWatchedTarget(); }
    IObjRW* GetDockTarget() override { return GetWatchedTarget(); }
    int GetDockPortIndex() const { return m_DockPortIndex; }
    void SetDestPointOffset(Vector const& offset);

private:
    int SetModeFromFlags();
    EvaluateResult EvaluateDockTarget();
    int Update();
    int UpdateApproachTail();
    void RecomputeApproach();
    void Disengage();
    void HandleDockEvent(BehaviorManagerEvent const* event);
    void EnterState(DockState newState);
    void ComputeDirectionalIntercept();
    int UpdateDockPointState();
    bool IsOnEntrySide();
    bool CheckCanProceed();
    void BuildFinalApproachSpline();
    void UpdateApproachSpeedLimits();
    void CancelOwnerRequest(RequestEventType requestType);
    void RefreshApproachState();
    static double const DOCK_POINT_RADIUS_SCALE;
    static float GetTetherFarRange(ProximityWatcher const* watcher, int cruise);

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CSplineMoveIdea m_SplineMove;
    CAfterburnerIdea m_Afterburner;
    CBehavior* m_GotoPilot;  // belongs to the manager, null after DOCK_STATE_GOTO
    pub::AI::CDirectiveDockOp m_DockOp;

    DockState m_DockState;
    BaseWatcher m_TargetWatcher;  // the dock itself, even if the target is a planet
    unsigned m_TargetType;
    bool m_HasAssignedPort;  // the port is in the directive, no request is necessary
    float m_DockWaitSeconds;
    bool m_StraightApproach;  // without the middle point
    ICRSplineSegment m_Spline;

    IObjInspect const* m_LaneNextRing;
    Vector m_ApproachDirection;
    bool m_InTradeLane;
    bool m_TradeLaneExited;  // the ship has left the lane, no exit request is necessary
    bool m_RequestActive;  // until the request is cancelled or the behavior ends
    bool m_LaneDisruptedNotified;

    // The ship flies to the outer, the middle and the dock point, in this order. At a gate or ring
    // the outer point can be calculated from the way of the ship.
    Vector m_InterceptPoint;
    Matrix m_InterceptOrient;
    Vector m_DestPoint;
    Matrix m_DestOrient;
    Vector m_DockPoint;
    float m_DockPointRadius;
    Matrix m_DockOrient;
    Vector m_HPMountOffset;  // from the centre to HpMount, in the space of the ship
    int m_DockPortIndex;
    TerminalType m_TerminalType;
    Vector m_DestPointOffset;  // the place in the formation, for the last part of the way
    ProximityWatcher m_ProxWatcher;
    float m_MaxApproachSpeed;
};
