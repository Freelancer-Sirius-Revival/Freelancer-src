// The objects for CAMERA and MONITOR entities, and the pool of their cameras.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#include "ThornCamera.h"

#include "DACOM/DACOM.h"
#include "GameFlow/RoomCamera.h"

#include <stddef.h>
#include <cstdint>
#include <cstring>

namespace
{
    struct GFCameraSlot
    {
        CRoomCamera* Camera;
        Vector Pos;
        Matrix Orient;
        float HalfFovXDeg;
        float ZNear;
        float ZFar;
        int Priority;
        bool CanBeActive;
        bool OriginalPicture; // see CRoomCamera::SetOriginalPicture
        bool Occupied;
    };

    // The cameras of all scripts. Of the slots that can be active, the one with the highest
    // priority controls the camera of its room.
    struct GFCameraPool
    {
        static const int SLOT_COUNT = 256;
        static const int EMPTY_PRIORITY = -256;
        static const int NO_SLOT = -1;

        GFCameraSlot Slots[SLOT_COUNT];
        int ActiveIndex;

        // Empties all slots.
        GFCameraPool();
        ~GFCameraPool();
        void Reset();

        // Returns the slot, or NO_SLOT when all are taken. The slot becomes active when it can and
        // its priority is higher than that of the active one. The camera does not change yet.
        int Allocate(int slotPriority, CRoomCamera* camera, bool slotCanBeActive);

        // When the slot was active, the next one takes over and its values go to its camera.
        void Free(int slot);
    };

    GFCameraPool s_GFCameraPool;

    void ResetSlot(GFCameraSlot& slot)
    {
        slot.Camera = nullptr;
        slot.Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(slot.Orient);
        slot.HalfFovXDeg = 35.0f;
        slot.ZNear = 0.25f;
        slot.ZFar = 1000000.0f;
        slot.Priority = 0;
        slot.CanBeActive = false;
        slot.OriginalPicture = false;
        slot.Occupied = false;
    }
} // namespace

// Retail: 0x00450370
GFCameraPool::GFCameraPool()
{
    Reset();
}

// Retail: 0x00450440
GFCameraPool::~GFCameraPool()
{
    Reset();
}

void GFCameraPool::Reset()
{
    for (GFCameraSlot& slot : Slots)
        ResetSlot(slot);
    ActiveIndex = NO_SLOT;
}

// Retail: 0x00450580
int GFCameraPool::Allocate(int slotPriority, CRoomCamera* camera, bool slotCanBeActive)
{
    int index = 0;
    while (index < SLOT_COUNT && Slots[index].Occupied)
        ++index;
    if (index == SLOT_COUNT)
        return NO_SLOT;

    GFCameraSlot& slot = Slots[index];
    ResetSlot(slot);
    slot.Camera = camera;
    slot.Priority = slotPriority;
    slot.CanBeActive = slotCanBeActive;
    slot.Occupied = true;

    const int activePriority = ActiveIndex != NO_SLOT ? Slots[ActiveIndex].Priority : EMPTY_PRIORITY;
    if (slotCanBeActive && slotPriority > activePriority)
        ActiveIndex = index;
    return index;
}

// The slot with the lower index wins when priorities are equal.
// Retail: 0x00450680
void GFCameraPool::Free(int slot)
{
    const bool wasActive = slot == ActiveIndex;
    CRoomCamera* const camera = Slots[slot].Camera;
    ResetSlot(Slots[slot]);
    if (!wasActive)
        return;
    camera->SetOriginalPicture(false);

    int best = NO_SLOT;
    int bestPriority = EMPTY_PRIORITY;
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        if (!Slots[index].Occupied || !Slots[index].CanBeActive)
            continue;
        if (Slots[index].Priority > bestPriority)
        {
            bestPriority = Slots[index].Priority;
            best = index;
        }
    }
    ActiveIndex = best;
    if (best == NO_SLOT)
        return;

    const GFCameraSlot& next = Slots[best];
    next.Camera->SetPosition(next.Pos);
    next.Camera->SetOrientation(next.Orient);
    next.Camera->SetOriginalPicture(next.OriginalPicture);
    next.Camera->SetHalfFovX(next.HalfFovXDeg);
    next.Camera->SetZNear(next.ZNear);
    next.Camera->SetZFar(next.ZFar);
}

namespace
{
    const char* const INVALID_CAMERA_REFERENCE =
        "%s(%d) : *** ERROR: Using invalid camera reference %s\n";

    // A camera without a slot reads zeros.
    GFCameraSlot& PoolSlotAt(int slot)
    {
        static GFCameraSlot s_NoSlot = {};
        if (slot < 0)
            return s_NoSlot;
        return s_GFCameraPool.Slots[slot];
    }

    Genresult ReportInvalidReference(const char* name, int line)
    {
        g_Fdump(FDUMP_ERROR, INVALID_CAMERA_REFERENCE, __FILE__, line, name);
        return THORN_REFERENCE_MISSING;
    }
} // namespace

// Retail: 0x004507a0
CThornCamera::CThornCamera(const Csys& scriptFrame, GFScript* owner,
                           const ThornEntitySnap* desc)
    : CThornComponent(scriptFrame, owner, desc),
      m_PoolSlot(GFCameraPool::NO_SLOT)
{
}

// Retail: 0x00450830
void CThornCamera::Register(CRoomCamera* camera, int priority, bool canBeActive,
                            bool originalPicture)
{
    m_PoolSlot = s_GFCameraPool.Allocate(priority, camera, canBeActive);
    if (m_PoolSlot < 0)
        return;
    PoolSlotAt(m_PoolSlot).OriginalPicture = originalPicture;
    if (m_PoolSlot == s_GFCameraPool.ActiveIndex)
        camera->SetOriginalPicture(originalPicture);
}

void CThornCamera::StorePosition(const Vector& position)
{
    if (m_PoolSlot < 0)
        return;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    slot.Pos = GetFrame().TransFromFrame(position);
    if (m_PoolSlot == s_GFCameraPool.ActiveIndex)
        slot.Camera->SetPosition(slot.Pos);
}

void CThornCamera::StoreOrientation(const Matrix& orientation)
{
    if (m_PoolSlot < 0)
        return;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    slot.Orient = GetFrame().TransFromFrame(orientation);
    if (m_PoolSlot == s_GFCameraPool.ActiveIndex)
        slot.Camera->SetOrientation(slot.Orient);
}

Vector CThornCamera::LoadPosition() const
{
    return GetFrame().TransToFrame(PoolSlotAt(m_PoolSlot).Pos);
}

Matrix CThornCamera::LoadOrientation() const
{
    return GetFrame().TransToFrame(PoolSlotAt(m_PoolSlot).Orient);
}

// Retail: 0x00450940
Genresult DACOM_API CThornCamera::SetTransform(const Transform* transform)
{
    StorePosition(transform->translation);
    StoreOrientation(transform->rotation);
    return GR_OK;
}

// Retail: 0x00450aa0
Genresult DACOM_API CThornCamera::GetTransform(Transform* outTransform)
{
    outTransform->translation = LoadPosition();
    outTransform->rotation = LoadOrientation();
    return GR_OK;
}

// Retail: 0x00450880
Genresult DACOM_API CThornCamera::SetPosition(const Vector* position)
{
    StorePosition(*position);
    return GR_OK;
}

// Retail: 0x004508e0
Genresult DACOM_API CThornCamera::SetOrientation(const Matrix* orient)
{
    StoreOrientation(*orient);
    return GR_OK;
}

// Retail: 0x004509f0
Genresult DACOM_API CThornCamera::GetPosition(Vector* outPosition)
{
    *outPosition = LoadPosition();
    return GR_OK;
}

// Retail: 0x00450a50
Genresult DACOM_API CThornCamera::GetOrientation(Matrix* outOrient)
{
    *outOrient = LoadOrientation();
    return GR_OK;
}

// A camera without a slot changes nothing.
// Retail: 0x00450b40
Genresult DACOM_API CThornCamera::SetFov(const float* fov)
{
    if (m_PoolSlot < 0)
        return GR_OK;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    slot.HalfFovXDeg = *fov;
    if (m_PoolSlot == s_GFCameraPool.ActiveIndex)
        slot.Camera->SetHalfFovX(slot.HalfFovXDeg);
    return GR_OK;
}

// Retail: 0x00450b80
Genresult DACOM_API CThornCamera::SetNear(const float* nearPlane)
{
    if (m_PoolSlot < 0)
        return GR_OK;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    slot.ZNear = *nearPlane;
    if (m_PoolSlot == s_GFCameraPool.ActiveIndex)
        slot.Camera->SetZNear(slot.ZNear);
    return GR_OK;
}

// Retail: 0x00450bc0
Genresult DACOM_API CThornCamera::SetFar(const float* farPlane)
{
    if (m_PoolSlot < 0)
        return GR_OK;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    slot.ZFar = *farPlane;
    if (m_PoolSlot == s_GFCameraPool.ActiveIndex)
        slot.Camera->SetZFar(slot.ZFar);
    return GR_OK;
}

// Retail: 0x00450c00
Genresult DACOM_API CThornCamera::GetFov(float* outFov)
{
    *outFov = PoolSlotAt(m_PoolSlot).HalfFovXDeg;
    return GR_OK;
}

// Retail: 0x00450c20
Genresult DACOM_API CThornCamera::GetNear(float* outNear)
{
    *outNear = PoolSlotAt(m_PoolSlot).ZNear;
    return GR_OK;
}

// Retail: 0x00450c40
Genresult DACOM_API CThornCamera::GetFar(float* outFar)
{
    *outFar = PoolSlotAt(m_PoolSlot).ZFar;
    return GR_OK;
}

// Retail: 0x00450860
void CThornCamera::Stop()
{
    if (m_PoolSlot < 0)
        return;
    s_GFCameraPool.Free(m_PoolSlot);
}

// Retail: 0x00450870
InstanceIndex CThornCamera::GetEngineInstance() const
{
    return INVALID_INSTANCE_INDEX;
}

// Each function logs an error when the target is missing.

// Retail: 0x00450c60
CThornCameraReference::CThornCameraReference(const Csys& scriptFrame, GFScript* owner,
                                             const ThornEntitySnap* desc)
    : CThornReference(scriptFrame, owner, desc)
{
}

// Retail: 0x00450dc0
Genresult DACOM_API CThornCameraReference::SetTransform(const Transform* transform)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->SetTransform(transform);
}

// Retail: 0x00450ea0
Genresult DACOM_API CThornCameraReference::GetTransform(Transform* outTransform)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->GetTransform(outTransform);
}

// Retail: 0x00450d20
Genresult DACOM_API CThornCameraReference::SetPosition(const Vector* position)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->SetPosition(position);
}

// Retail: 0x00450d70
Genresult DACOM_API CThornCameraReference::SetOrientation(const Matrix* orient)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->SetOrientation(orient);
}

// Retail: 0x00450e00
Genresult DACOM_API CThornCameraReference::GetPosition(Vector* outPosition)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->GetPosition(outPosition);
}

// Retail: 0x00450e50
Genresult DACOM_API CThornCameraReference::GetOrientation(Matrix* outOrient)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->GetOrientation(outOrient);
}

// Retail: 0x00450ee0
Genresult DACOM_API CThornCameraReference::SetFov(const float* fov)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->SetFov(fov);
}

// Retail: 0x00450f30
Genresult DACOM_API CThornCameraReference::SetNear(const float* nearPlane)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->SetNear(nearPlane);
}

// Retail: 0x00450f80
Genresult DACOM_API CThornCameraReference::SetFar(const float* farPlane)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->SetFar(farPlane);
}

// Retail: 0x00450fd0
Genresult DACOM_API CThornCameraReference::GetFov(float* outFov)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->GetFov(outFov);
}

// Retail: 0x00451020
Genresult DACOM_API CThornCameraReference::GetNear(float* outNear)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->GetNear(outNear);
}

// Retail: 0x00451070
Genresult DACOM_API CThornCameraReference::GetFar(float* outFar)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), __LINE__);
    return GetTarget()->GetFar(outFar);
}

// Retail: 0x00450ce0
InstanceIndex CThornCameraReference::GetEngineInstance() const
{
    if (GetTarget() == nullptr)
    {
        ReportInvalidReference(GetName(), __LINE__);
        return INVALID_INSTANCE_INDEX;
    }
    return GetTarget()->GetEngineInstance();
}
