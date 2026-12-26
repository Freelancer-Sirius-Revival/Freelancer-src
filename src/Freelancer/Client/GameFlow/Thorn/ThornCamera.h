// The objects for the CAMERA and MONITOR entities of a Thorn script, and the pool of their cameras.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#pragma once

// A CThornCamera has a slot of the pool. Only the active slot moves the camera of the room. A
// CThornCameraReference forwards to a camera of another script.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

class CRoomCamera;

struct CThornCamera : CThornComponent
{
    CThornCamera(const Csys& scriptFrame, GFScript* owner, const ThornEntitySnap* desc);

    // Takes a slot of the pool. originalPicture: see CRoomCamera::SetOriginalPicture.
    void Register(CRoomCamera* camera, int priority, bool canBeActive,
                  bool originalPicture = false);

    Genresult DACOM_API SetTransform(const Transform* transform) override;
    Genresult DACOM_API GetTransform(Transform* outTransform) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient) override;

    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetNear(const float* nearPlane) override;
    Genresult DACOM_API SetFar(const float* farPlane) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;

private:
    // Relative to the script frame. The slot has the pose in world space.
    void StorePosition(const Vector& position);
    void StoreOrientation(const Matrix& orientation);
    Vector LoadPosition() const;
    Matrix LoadOrientation() const;

    int m_PoolSlot; // -1 until Register, and when the pool was full
};

struct CThornCameraReference : CThornReference
{
    // The caller sets the target.
    CThornCameraReference(const Csys& scriptFrame, GFScript* owner,
                          const ThornEntitySnap* desc);

    Genresult DACOM_API SetTransform(const Transform* transform) override;
    Genresult DACOM_API GetTransform(Transform* outTransform) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient) override;

    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetNear(const float* nearPlane) override;
    Genresult DACOM_API SetFar(const float* farPlane) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    InstanceIndex GetEngineInstance() const override;

};
