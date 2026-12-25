// The camera interface that the render modules use.
//
// Retail: interface "1.11_ICamera".

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

// The results of ICamera::ClassifySphere. CSpaceCamera never returns SPHERE_TOO_SMALL.
enum SphereClass
{
    SPHERE_OUTSIDE = 1,
    SPHERE_TOO_SMALL = 2,    // on the screen
    SPHERE_STRADDLING = 3,
    SPHERE_INSIDE = 4,
};

// The client has two cameras with this interface: CSpaceCamera and the room camera. They differ at
// GetViewport and SetProperty; the room camera must not be asked for these.
struct ICamera : IDAComponent
{
    virtual const Vector* DACOM_API GetPosition() const = 0;
    virtual const Matrix* DACOM_API GetOrientation() const = 0;
    // Left, top, right and bottom, all inclusive.
    virtual int const* DACOM_API GetViewport() const = 0;
    virtual float DACOM_API GetHalfFovXDeg() const = 0;
    virtual float DACOM_API GetFovYDeg() const = 0;
    virtual float DACOM_API GetZNear() const = 0;
    virtual float DACOM_API GetZFar() const = 0;
    virtual float DACOM_API GetAspect() const = 0;
    virtual double DACOM_API GetXScaleOverNear() const = 0;
    virtual double DACOM_API GetYScaleOverNear() const = 0;
    // False, without writing the outputs, for a point in front of the near plane.
    virtual bool DACOM_API Project(float* outX, float* outY, float* outZ,
                                   const Vector* world) = 0;
    // The direction in the world that belongs to a point on the screen.
    virtual void DACOM_API Unproject(Vector* outWorld3, float screenX, float screenY) = 0;
    // Returns a SphereClass.
    virtual int DACOM_API ClassifySphere(const Vector* center, float radius) = 0;
    virtual const Transform* DACOM_API GetViewTransform() = 0;
    // Calls Project.
    virtual bool DACOM_API ProjectVec(Vector* out3, const Vector* world) = 0;
    virtual void GetVelocity(Vector* out3) = 0;
    // Keys: fovx, fovy, znear, zfar. False for another key.
    virtual bool SetProperty(char const* key, char const* value) = 0;

    Transform GetTransform() const
    {
        Transform transform;
        transform.rotation = *GetOrientation();
        transform.translation = *GetPosition();
        return transform;
    }
};
