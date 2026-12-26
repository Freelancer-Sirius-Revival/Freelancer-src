// The view from the cockpit, with the cockpit mesh.
//
// Retail: freelancer.exe, Client\space\Cockpit.cpp.

#pragma once

#include "GameCam.h"

#include "Common/Graphics/MeshHolder.h"

#include <stddef.h>

struct CFirstPersonCamera : CHUDCamera
{
    void ScaleEnvironmentEffects() override;
    const char* GetName() const override;
    void Attach(const IObjRW* object) override;
    void Deactivate() override;
    void Update(float deltaSeconds) override;
    void DrawScene(unsigned layerFlags, unsigned unused) override;

private:
    Vector m_CockpitHPPosition;        // the hardpoint "HpCockpit" in the frame of the ship
    Matrix m_CockpitHPOrientation;
    Vector m_HeadPosition;             // the camera part of the mesh, in the frame of the hardpoint
    Matrix m_HeadOrientation;
    Vector m_EyePosition;              // in the world

    // The identity.
    Matrix m_EyeOrientation;

    CMeshHolder m_Mesh;

    bool m_JustAttached;              // no update since Attach

public:
    CFirstPersonCamera();

    // Destroys the mesh.
    void ReleaseMesh();

    // Reads the section [Cockpit] and loads the cockpit mesh. A missing file is only a warning.
    void Load(const char* cockpitINIPath);
};

const char* FirstPersonCameraGetName();
