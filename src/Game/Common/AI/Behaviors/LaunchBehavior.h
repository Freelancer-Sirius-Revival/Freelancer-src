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

#include <cstddef>

enum LaunchState
{
    LAUNCH_STATE_NONE = 0,           // before Engage
    LAUNCH_STATE_DWELL = 1,          // waits in the bay for m_LaunchDwellDuration
    LAUNCH_STATE_PLAN_APPROACH = 2,   // gets the dock hardpoints
    LAUNCH_STATE_AWAIT_PORT = 3,      // waits for m_DockPortIndex
    LAUNCH_STATE_EXIT_BAY = 4,        // flies to m_DockPoint1
    LAUNCH_STATE_FLY_OUT = 5,         // flies to m_DockPoint2
    LAUNCH_STATE_TURN_AROUND = 6,     // turns to m_LaunchBasis
};

class CLaunchBehavior : public CBehavior  // retail: LaunchBehavior
{
public:
    CLaunchBehavior();
    ~CLaunchBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Switches the shield off.
    void Engage();

    // Switches the shield on and reports the directive as completed.
    void Disengage();

    int SetModeFromFlags();

    // False if the base or ship does not exist.
    bool ApplyDirective(pub::AI::CDirectiveLaunchOp const* op);

    int Update();

    int OnUpdate() override { return Update(); }

    void OnEngage() override { Engage(); }
    void OnDisengage() override { Disengage(); }
    int OnEvaluateReadiness(float) override { return SetModeFromFlags(); }
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override
    { return ApplyDirective(static_cast<pub::AI::CDirectiveLaunchOp const*>(directiveOp)); }

private:
    unsigned FetchSystemID() const;
    static IObjRW* FindLaunchObject(SystemManager* sysMgr, pub::AI::CDirectiveLaunchOp const* op);

    bool IsSelfPlayer();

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
    unsigned m_SystemID;
    // -1 while no port is assigned, -2 after a refusal.
    int m_DockPortIndex;
    bool m_StraightLaunch;      // without a stop at m_DockPoint1
    // In seconds.
    float m_LaunchDwellDuration;
    // In seconds.
    float m_LaunchDwellElapsed;
    // In seconds.
    float m_TotalLaunchElapsed;
    // In seconds.
    float m_LaunchTimeout;
    Vector m_LaunchOffset;             // from the centre to hpmount, in the space of the ship
    Vector m_DockPoint2;             // the outer hardpoint
    Matrix m_LaunchBasis;
    Vector m_DockPoint1;             // the middle hardpoint
    Matrix m_DockPoint1Basis;
    Vector m_DockMount;             // the dock hardpoint
    Matrix m_DockMountBasis;
    // On the way to m_DockPoint1.
    float m_LaunchThrottleScale;
    bool m_HalfThrottleOnExit;
    bool m_FlipHeadingOnExit;
};
