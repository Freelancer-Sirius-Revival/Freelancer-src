// The camera after the player's ship is destroyed. It shakes, then drifts away from the wreck.
//
// Retail: freelancer.exe, the death camera built by the in-flight controller.

#pragma once

#include "GameCam.h"

#include <stddef.h>

struct CDeathCamera : CGameCamera
{
    void Attach(IObjRW const* object) override;
    bool IsFinished() const override;
    void Update(float deltaSeconds) override;

    // The start of the death sequence sets ShakeOrientation, DriftPosition and ShakeTimer.
    CDeathCamera();

    // Starts the shake timer.
    void RestartShake() { ShakeTimer = ShakeDuration; }

    // The velocity of the watched object, at most MaxDriftSpeed; (-1, 0, 0) without an object.
    Vector DriftDirection = {-1.0f, 0.0f, 0.0f};

    Matrix ShakeOrientation = {};    // turned at random every update; the orientation of the camera
    Vector DriftPosition = {0.0f, 0.0f, 0.0f}; // the position of the camera
    float DriftSpeed;                // metres per second
    float ShakeTimer = 0.0f;         // seconds left; the camera is finished at 0
    float ShakeDuration;             // seconds
    float DriftDamping;              // metres per second lost per second
    float MaxDriftSpeed;             // metres per second
};

inline CSpaceCamera* SpaceCameraOf(CDeathCamera* cam) { return cam; }
