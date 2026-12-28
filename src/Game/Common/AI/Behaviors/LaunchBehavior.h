// An NPC launches from a base or a ship.
//
// No directive name asks for this behavior.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class LaunchBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

enum LaunchState
{
    LAUNCH_STATE_NONE = 0,           // before OnEngage
    LAUNCH_STATE_DWELL = 1,          // waits in the bay for m_LaunchDwellDuration
    LAUNCH_STATE_PLAN_APPROACH = 2,   // gets the dock hardpoints
    LAUNCH_STATE_AWAIT_PORT = 3,      // waits for m_DockPortIndex
    LAUNCH_STATE_EXIT_BAY = 4,        // flies to m_MiddlePoint
    LAUNCH_STATE_FLY_OUT = 5,         // flies to m_OuterPoint
    LAUNCH_STATE_TURN_AROUND = 6,     // turns to m_OuterPoint
};

class CLaunchBehavior : public CBehavior  // retail: LaunchBehavior
{
public:
    CLaunchBehavior();
    ~CLaunchBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    // Switches the shield off.
    void OnEngage() override;

    // Switches the shield on and reports the directive as completed.
    void OnDisengage() override;

    // Not ready after the end of a launch, until the next OnEngage.
    int OnEvaluateReadiness(float elapsedTime) override;

    // directiveOp is a CDirectiveLaunchOp. False if the base or ship does not exist.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    int OnUpdate() override;

private:
    // The part of OnUpdate for LAUNCH_STATE_FLY_OUT.
    int UpdateFlyOut();

    StarSystemID FetchSystemID() const;
    static IObjRW* FindLaunchObject(SystemManager const* sysMgr, pub::AI::CDirectiveLaunchOp const* op);

    bool IsSelfPlayer() const;

    // Gets the dock hardpoints and the offset of hpmount.
    void ComputeLaunchApproachTransform();
    // False if the base or ship is gone.
    bool StartLaunchSequence();

    CMoveIdea m_Move;
    CFaceIdea m_Face;

    LaunchState m_LaunchState;
    // The base or ship to launch from.
    BaseWatcher m_TargetWatcher;
    // The system where the launch began.
    StarSystemID m_SystemID;
    // -1 while no port is assigned, -2 after a refusal.
    int m_DockPortIndex;
    bool m_StraightLaunch;      // without a stop at m_MiddlePoint
    // In seconds.
    float m_LaunchDwellDuration;
    // In seconds.
    float m_LaunchDwellElapsed;
    // In seconds.
    float m_TotalLaunchElapsed;
    // In seconds.
    float m_LaunchTimeout;
    Vector m_LaunchOffset;             // from the centre to hpmount, in the space of the ship
    Transform m_OuterPoint;
    Transform m_MiddlePoint;
    Transform m_DockPoint;
    // On the way to m_MiddlePoint.
    float m_LaunchThrottleScale;
    bool m_HalfThrottleOnExit;
    bool m_FlipHeadingOnExit;
};
