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

    bool SetContext(IObjRW* object, SystemManager* handle, IBehaviorManager* context) override;

    // IDEA_RESULT_DONE when the ship points at the target, IDEA_RESULT_FAILED when the object is
    // gone.
    int Update(float deltaTime) override;

    short GetKind() const override { return 0x10; }

    void Commit() override;

    // object can be null.
    void SetWatchObject(IObjRW const* object);

    void SetPosition(Vector const& point);

    // The length of dir does not matter.
    void SetDirection(Vector const& dir);

    void SetBasis(Matrix const& basis);

    void SetAxis(Vector const& axis);

    // value is an angular speed.
    void SetThrottleScale(float value);

    // Added once to the input around the axes of the ship. Zero takes it back.
    void SetUpVector(Vector const& up);

    void SetFacingTolerance(float value);

    void SetTurnThrottle(float value);

    float GetRemainingAngle() const { return m_RemainingAngle; }

    void AimAlongDirection(Vector const& dir)
    {
        m_Direction = dir;
        m_TargetKind = FACE_TARGET_DIRECTION;
    }
    void AimAtPoint(Vector const& point)
    {
        m_Position = point;
        m_TargetKind = FACE_TARGET_POINT;
    }

    void ClearWatcher() { m_Watcher.Set(nullptr); }

private:
    void BuildAimFrame(Matrix& outFrame, Vector const& dir, bool gate);
    void ApplyTurnThrottleLimit(Vector& steerVector, Matrix const& throttleFrame);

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
    // m_UpVector is not used yet.
    unsigned char m_UpValid;
    Vector m_UpVector;
};
