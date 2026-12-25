// The view from the ship to the rear.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp (the rear-view camera).

#pragma once

#include "GameCam.h"

#include <stddef.h>

struct CRearViewCamera : CHUDCamera
{
    char const* GetName() const override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned unused) override;

private:
    Vector m_ViewPosition;  // [RearViewCamera] view_position, in metres in the frame of the view

public:
    CRearViewCamera();

    // False when the file cannot be opened.
    bool Load(const char* cockpitINIPath);
};

const char* RearViewCameraGetName();
