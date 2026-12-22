// The dock pilot flies the approach and handles clearance replies from the host.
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

// Stations assign a port before approach. Gates and lane rings first steer
// the ship onto the entry side, then request clearance.
enum DockState
{
    DOCK_STATE_IDLE = 0,
    DOCK_STATE_GOTO = 1,          // long-range navigation under the Goto behavior
    DOCK_STATE_APPROACH = 2,
    DOCK_STATE_REQUEST = 3,
    DOCK_STATE_AWAIT_REPLY = 4,   // OnResult resumes the approach
    DOCK_STATE_OUTER_POINT = 6,
    DOCK_STATE_MIDDLE_POINT = 7,
    DOCK_STATE_SPLINE = 8,        // curved alignment for a gate or trade lane
    DOCK_STATE_DOCK_POINT = 9,
    DOCK_STATE_IN_TRADELANE = 10,
    DOCK_STATE_WAIT_FOR_DOCK = 11,  // retry if the host never confirms arrival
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

    // True keeps this callback registered for another reply when the port is busy.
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
    CBehavior* m_GotoPilot;  // borrowed from the manager until we leave DOCK_STATE_GOTO
    pub::AI::CDirectiveDockOp m_DockOp;

    DockState m_DockState;
    BaseWatcher m_TargetWatcher;  // watches the actual dock, even if a planet was selected
    unsigned m_TargetType;
    bool m_HasAssignedPort;  // directive supplied a port, bypassing the request
    float m_StandOffRadius;
    float m_BrakingDistance;
    float m_DockWaitSeconds;
    bool m_StraightApproach;  // aligned hardpoints allow skipping the middle one
    ICRSplineSegment m_Spline;

    IObjInspect const* m_LaneNextRing;
    Vector m_ApproachDirection;
    bool m_InTradeLane;
    bool m_TradeLaneExited;  // suppress an exit request after a normal departure
    bool m_RequestActive;  // stays set after clearance until cancellation or disengagement
    bool m_LaneDisruptedNotified;

    // Approach order is outer, middle, dock. A gate or lane uses the middle
    // point for alignment and can generate a separate outer intercept.
    Vector m_InterceptPoint;
    Matrix m_InterceptOrient;
    Vector m_DestPoint;
    Matrix m_DestOrient;
    Vector m_DockPoint;
    float m_DockPointRadius;
    Matrix m_DockOrient;
    Vector m_HPMountOffset;  // ship-local offset from the centre to HpMount
    int m_DockPortIndex;
    TerminalType m_TerminalType;
    Vector m_DestPointOffset;  // formation offset on the final spline
    ProximityWatcher m_ProxWatcher;
    float m_MaxApproachSpeed;
};
