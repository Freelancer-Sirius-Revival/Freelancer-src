// Turns the ship to an object, a point, a direction or an orientation.
//
// Retail: Common.dll, class FaceIdea.

#pragma once

#include "Idea.h"

#include <cstddef>

enum FaceTargetKind
{
    FACE_TARGET_NONE = 0,
    FACE_TARGET_OBJECT = 1,
    FACE_TARGET_POINT = 2,
    FACE_TARGET_DIRECTION = 3,
    FACE_TARGET_BASIS = 4,
    FACE_TARGET_AXIS = 5,        // the input around the axes of the ship
};

class CFaceIdea : public CBaseIdea  // retail: FaceIdea
{
public:
    CFaceIdea();

    bool SetContext(IObjRW* object, SystemManager* sys, IBehaviorManager* manager) override;

    // IDEA_RESULT_DONE when the ship points at the target, IDEA_RESULT_FAILED when the object is
    // gone.
    IdeaResult Update(float deltaTime) override;

    void Commit() override;

    // object can be null.
    void SetWatchObject(const IObjRW* object);

    void SetPosition(const Vector& point);

    // The length of dir does not matter.
    void SetDirection(const Vector& dir);

    void SetBasis(const Matrix& basis);

    void SetAxis(const Vector& axis);

    // Sets the turn throttle that gives this angular speed.
    void SetTurnThrottleForSpeed(float angularSpeed);

    // The next Update adds this to the input around the axes of the ship. Zero takes it back.
    void AddTurnInput(const Vector& turn);

    void SetFacingTolerance(float value);

    void SetTurnThrottle(float value);

    float GetRemainingAngle() const { return m_RemainingAngle; }

    void ClearWatcher() { m_Watcher.Set(nullptr); }

private:
    void BuildAimFrame(Matrix& outFrame, const Vector& dir, bool gate);
    void ApplyTurnThrottleLimit(Vector& steerVector, const Matrix& throttleFrame);

    BaseWatcher m_Watcher;             // for FACE_TARGET_OBJECT
    Vector m_Position;                 // for FACE_TARGET_POINT
    Vector m_Direction;                // for FACE_TARGET_DIRECTION
    Matrix m_Basis;                    // for FACE_TARGET_BASIS
    Vector m_Axis;                     // for FACE_TARGET_AXIS
    // In radians.
    float m_FacingTolerance;
    // The longest input around the axes of the ship.
    float m_TurnThrottle;
    // In radians. Limits the turn when the target does not move.
    float m_AngularDistanceTravelled;
    FaceTargetKind m_TargetKind;
    // In radians.
    float m_RemainingAngle;
    bool m_HasExtraTurn;
    Vector m_ExtraTurn;                // for the next Update
};
