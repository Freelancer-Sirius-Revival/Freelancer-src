// The camera that turns around the ship.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the turret camera).

#pragma once

#include "GameCam.h"

#include <stddef.h>

struct CTurretCamera : CHUDCamera
{
    const char* GetName() const override;
    void Attach(const IObjRW* object) override;
    bool Activate(const int* viewRect4) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned unused) override;
    bool OnEvent(unsigned msgID) override;

private:
    Vector m_Tether;               // [TurretCamera] tether, the place of the camera in the frame of
                                   // the view, in metres
    float m_Yaw;              // radians
    float m_TargetYaw;
    float m_Pitch;
    float m_TargetPitch;
    float m_YawKeyRate;              // -m_KeyRotateRate, 0 or m_KeyRotateRate
    float m_PitchKeyRate;
    float m_KeyRotateRate;
    float m_YawRotateSpeed;        // [TurretCamera] yaw_rotate_speed
    float m_PitchRotateSpeed;      // [TurretCamera] pitch_rotate_speed
    float m_AccelSpeed;            // [TurretCamera] accel_speed

    // Seconds since the mouse began to steer.
    float m_MouseAimTime;

    // The steps of ComputeView.
    bool ReadSteering(float deltaSeconds, float& outYaw, float& outPitch);
    void MoveTargetAngles(float yaw, float pitch);

public:

    CTurretCamera();

    // Moves the angles and gives the new view. True, with outView unchanged, without a ship.
    bool ComputeView(Transform* outView, float deltaSeconds);

    // False when the file cannot be opened.
    bool Load(const char* cockpitINIPath);
};

const char* TurretCameraGetName();
