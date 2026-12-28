// A ship flies to a point, to an object or along a spline.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class GotoBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/PubAI.h"
#include "Common/AISteer.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"
#include "AI/Ideas/SplineMoveIdea.h"
#include "ProximityWatcher.h"

class CGotoBehavior : public CBehavior  // retail: GotoBehavior
{
public:
    CGotoBehavior();
    ~CGotoBehavior() override;

    void SetWaitForFace(unsigned char value) { m_WaitForFace = value; }

protected:
    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CSplineMoveIdea m_SplineMove;

    // The input of the player around the axes of the ship, x and y from -1 to 1.
    Vector m_SteerAxis;
    // From 0 to 1.
    float m_UserThrottle;
    bool m_UserCruise;
    bool m_UserEngineOn;
    // The player steers by m_SteerAxis.
    bool m_SteerAxisSet;
    // The ship of a player flies backwards.
    bool m_BrakeReverse;
    // A GotoKind.
    int m_GotoKind;
    // The zones of m_ProxWatcher are measured to this point.
    Vector m_ActiveTargetPos;
    // For GOTO_KIND_POINT.
    Vector m_Destination;
    BaseWatcher m_DestinationWatcher;      // for GOTO_KIND_OBJECT
    ICRSplineSegment m_Spline;    // for GOTO_KIND_SPLINE
    float m_ArrivalRange;             // in metres
    float m_MaxThrottle;                // from 0 to 1, for the MaxSpeed of the directive
    bool m_FarEnoughToCruise;
    // The distance is not tested yet.
    bool m_CruiseRangePending;
    bool m_FlyThrough;          // does not stop at the destination
    bool m_Cruising;
    bool m_GotoCruise;     // always with the cruise engine
    bool m_GotoNoCruise;   // never with the cruise engine
    // A player's ship must also point at the destination.
    bool m_WaitForFace;

    // The tether object. The goto does not end before it is near.
    ProximityWatcher m_ProxWatcher;
    pub::AI::CDirectiveGotoOp m_GotoOp;

public:
    BehaviorUpdateResult OnUpdate() override;
    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;
    void OnEngage() override;
    void OnDisengage() override;
    BehaviorReadiness OnEvaluateReadiness() override;
    EvaluateResult Evaluate() override;
    // Takes a CDirectiveGotoOp.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;
    // False if there is no directive.
    bool CopyGotoOp(pub::AI::CDirectiveGotoOp* out) const;
    bool AllowUserSteering() override { return true; }
    void SetDirection(Vector const& dir) override;
    void SetThrottle(float throttle) override;
    void SetCruise(bool on) override;
    void BrakeReverse(bool on) override;
    void OnObjectLeftSystem(WorldObjectID leftID) override;
    IObjRW const* GetTarget() const override;

private:
    // The parts of OnUpdate.
    float ChooseThrottle(AITarget const* self) const;
    BehaviorUpdateResult EndGoto(BehaviorUpdateResult result);
    bool SteerTowardPoint(AITarget* self, float clearance);
    BehaviorUpdateResult EndWithLostDestination(AITarget const* self);
    bool IsDestinationMoving() const;
    bool SteerTowardObject(AITarget const* self, float clearance);
    BehaviorUpdateResult FlySpline(float throttle);
    BehaviorUpdateResult FlyWithIdeas(AITarget const* self, float throttle, float clearance);
    bool ChooseCruise(AITarget const* self, float clearance);
    void ApplyFormationEnvelope(float& throttle, bool& cruise);
    bool IsTetherCruising() const;
    void SwitchCruiseMode(bool cruise);
    float CapThrottleForTether(float throttle, bool tetherCruise);
    IdeaResult RunMoveIdea(AITarget const* self, float throttle);
    bool WaitsForTether() const;
};
