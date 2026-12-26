// The camera behind the ship.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the third-person camera).

#pragma once

// The ship archetype has the offset and the turn limits. USER_TOGGLE_LEVEL_CAMERA switches the
// levelling.

#include "GameCam.h"

#include <stddef.h>

class IBehaviorManager; // Common/IBehaviorManager.h

struct CThirdPersonCamera : CHUDCamera
{
    const char* GetName() const override;
    void Attach(const IObjRW* object) override;
    bool Activate(const int* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned unused) override;
    bool OnEvent(unsigned msgID) override;

private:
    // The cockpit position in the frame of the ship. m_LookOffset is added to it.
    Vector m_HardpointPos;

    // PlayerStart::g_LevelCamera is not a member, because the camera is built before
    // decomp_extended.ini is read.

    // camera_offset of the ship archetype.
    Vector m_LookOffset;

    // At the last solve, without the look-ahead.
    Matrix m_ResetOrient;

    Vector m_LevelAxis;                 // stays level; in the frame of the ship
    float m_PrevAngularRate;              // radians per second in the last frame

    float m_AngularAcceleration;          // camera_angular_acceleration
    float m_AngularSlerpMultiplier;
    float m_HorizontalTurnAngle;          // radians
    float m_VerticalTurnUpAngle;          // radians
    float m_VerticalTurnDownAngle;        // radians
    float m_TurnLookAheadSlerpAmount;     // 0 to 1

    // The camera follows the speed of the ship with a delay.
    float m_PrevSpeed;                    // of the ship in the last frame
    float m_AccelerationLimit;            // metres per second squared, higher with a larger gap
    float m_SmoothedSpeed;                // the speed of the camera
    float m_SpeedSlack;                   // the gap to the ship in metres, never negative
    float m_TurnRateScale;

    Vector m_UpAxis;                    // the camera levels towards it

    // The next update keeps the view that Attach computed.
    bool m_JustAttached;

public:

    // False when the file is missing or the view is not 4:3.
    bool Load(const char* cockpitINIPath);

    CThirdPersonCamera();

    // False, with outView unchanged, without a ship. reset starts from the state of the ship.
    bool Solve(Transform* outView, float deltaSeconds, bool reset);

private:
    // The steps of Solve.
    void ResetTracking(float speed, IBehaviorManager* manager);
    float TrackSpeed(float speed, float deltaSeconds);
    void AutoLevel(Matrix& m, const Matrix* shipRot, IBehaviorManager* manager, float deltaSeconds);
    void LevelToResetUp(Matrix& m, IBehaviorManager* manager, float deltaSeconds);
    Vector TurnAndPlace(Matrix& m, const Matrix* shipRot, const Vector& cameraOffset,
                        float deltaSeconds);
    Matrix ThrottleTurn(const Vector& localThrottle) const;
    float LimitTurn(float angle, float deltaSeconds);
};

const char* ThirdPersonCameraGetName();
