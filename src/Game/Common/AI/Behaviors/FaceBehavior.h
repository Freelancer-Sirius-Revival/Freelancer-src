// Turns the ship to an object, a point or an orientation, also with the engine off.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class FaceBehavior.

#pragma once

#include "Common/Exports.h"
#include "AI/Behavior.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "AI/Ideas/Idea.h"
#include "AI/Ideas/MoveIdea.h"
#include "AI/Ideas/FaceIdea.h"

#include "Common/DirectiveOps.h"

class SystemManager;

class CFaceBehavior : public CBehavior  // retail: FaceBehavior
{
public:
    CFaceBehavior();

    ~CFaceBehavior() override;

    bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) override;

    void OnEngage() override;

    void OnDisengage() override;

    // Without a directive an NPC turns to the nearest hostile ship.
    int OnEvaluateReadiness(float elapsedTime) override;

    // Also makes the target of the ship the target of the AI.
    EvaluateResult Evaluate(unsigned int context) override;

    int OnUpdate() override;

    // Takes a CDirectiveFaceOp. False if the target is gone.
    bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) override;

    // Steers around the axes of the ship instead of facing the target. The values are divided by
    // the turn sensitivity and limited to -1 to 1.
    void SetDirection(Vector const& offset) override;

    // Any throttle ends the maneuver.
    void SetThrottle(float throttle) override;

    void SetAfterburner(bool on) override { (void)on; }

    void OnObjectLeftSystem(WorldObjectID leftID) override;

    IObjRW const* GetTarget() const override;

    IObjRW* GetWatchedTarget() const;

private:
    BehaviorReadiness EvaluateAutonomousReadiness();
    // outResult is the result of the update. True if the update ends at once.
    bool UpdateNpcEngineKillState(int& outResult);
    bool ConfigureFaceTarget();

    FaceKind m_TargetKind;
    BaseWatcher m_TargetWatcher;
    Matrix m_Orientation;        // for FACE_KIND_ORIENTATION
    Vector m_TargetPosition;      // for FACE_KIND_POINT

    CMoveIdea m_Move;
    CFaceIdea m_Face;
    CAfterburnerIdea m_Afterburner;
    // Steer by m_FaceAxisX, m_FaceAxisY and m_FaceAxisZ.
    bool m_FaceAxisSet;
    float m_FaceAxisX;
    float m_FaceAxisY;
    float m_FaceAxisZ;
    // Fly on without the engine.
    bool m_KillEngine;
    // The ship points at its target.
    bool m_LockedOn;
    // In seconds, for the search and then for the time that the ship faces the target.
    float m_EngineKillStateElapsed;
    bool m_ThrottleRequested;
    // In seconds with the afterburner.
    float m_AfterburnerElapsed;
};
