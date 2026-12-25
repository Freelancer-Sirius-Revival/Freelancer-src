// The objects for the CAMERA and MONITOR entities of a Thorn script, and the pool of their cameras.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#pragma once

// A CThornCamera has a slot of the pool. Only the active slot moves the camera of the room. A
// CThornCameraReference forwards to a camera of another script.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"

class CRoomCamera;

// The cameras of all scripts. Of the slots that can be active, the one with the highest priority
// controls the camera of its room.

struct GFCameraSlot
{
    CRoomCamera* Camera;
    Vector Pos;
    Matrix Orient;
    float HalfFovXDeg;
    float ZNear;
    float ZFar;
};

struct GFCameraPool
{
    static const int SLOT_COUNT = 256;
    static const int EMPTY_PRIORITY = -256;
    static const int NO_SLOT = -1;
    static const int FREE_PRIORITY = -1;

    GFCameraSlot Slots[SLOT_COUNT];
    int Priority[SLOT_COUNT];
    bool CanBeActive[SLOT_COUNT];
    bool Occupied[SLOT_COUNT];
    int ActiveIndex;

    // Empties all slots.
    GFCameraPool();
    ~GFCameraPool();
    void Reset();

    // Returns the slot, or NO_SLOT when all are taken. The slot becomes active when it can and its
    // priority is higher than that of the active one. The camera does not change yet.
    int Allocate(int slotPriority, CRoomCamera* camera, bool slotCanBeActive);

    // When the slot was active, the next one takes over and its values go to its camera.
    void Free(int slot);
};

extern GFCameraPool g_GFCameraPool;

struct CThornCamera : CThornComponent
{
    CThornCamera(Csys const& scriptFrame, GFScript* owner, ThornEntitySnap const* desc);

    // Takes a slot of the pool.
    void Register(CRoomCamera* camera, int priority, bool canBeActive);

    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetNear(const float* nearPlane) override;
    Genresult DACOM_API SetFar(const float* farPlane) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    void Stop() override;
    InstanceIndex GetEngineInstance() const override;

private:
    int m_PoolSlot; // NO_SLOT until Register, and when the pool was full
};

struct CThornCameraReference : CThornReference
{
    // The caller sets the target.
    CThornCameraReference(Csys const& scriptFrame, GFScript* owner,
                          ThornEntitySnap const* desc);

    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    Genresult DACOM_API SetFov(const float* fov) override;
    Genresult DACOM_API SetNear(const float* nearPlane) override;
    Genresult DACOM_API SetFar(const float* farPlane) override;
    Genresult DACOM_API GetFov(float* outFov) override;
    Genresult DACOM_API GetNear(float* outNear) override;
    Genresult DACOM_API GetFar(float* outFar) override;

    InstanceIndex GetEngineInstance() const override;

};
