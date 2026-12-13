// CThornCamera and CThornCameraReference: the objects CAMERA and MONITOR entities are bound
// to, driving a slot of the Thorn camera pool. The classes are declared in ThornCamera.h.
//
// The Thorn camera pool (g_GFCameraPool) is defined here too.
//
// Retail: freelancer.exe, Client\Gf\ScriptCamera.cpp.

#include "ThornCamera.h"

#include "DACOM/DACOM.h"
#include "GameFlow/RoomCamera.h"

#include <stddef.h>
#include <cstdint>
#include <cstring>

// Helpers local to this file.
namespace
{
    // The slot defaults every writer of the pool uses (static init, Allocate, Free).
    void ResetSlot(GFCameraSlot& slot)
    {
        slot.Camera = nullptr;
        slot.Pos = {0.0f, 0.0f, 0.0f};
        MatrixSetIdentity(slot.Orient);
        slot.HalfFovXDeg = 35.0f;
        slot.ZNear = 0.25f;
        slot.ZFar = 1000000.0f;
    }
} // namespace

// A static object: the constructor sets the pool up at start, the destructor resets it at exit.
GFCameraPool g_GFCameraPool;

// Retail: 0x00450370
GFCameraPool::GFCameraPool()
{
    Reset();
}

// Retail: 0x00450440
GFCameraPool::~GFCameraPool()
{
    // The original runs the slot loop twice (defaults first, then defaults with the priority
    // and byte arrays); the second pass alone leaves the same state.
    Reset();
}

void GFCameraPool::Reset()
{
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        ResetSlot(Slots[index]);
        Priority[index] = -1;
        CanBeActive[index] = 0;
        Occupied[index] = 0;
    }
    ActiveIndex = -1;
}

// A new monitor takes over only if it outranks the active one. Ties keep the current view.
// Retail: 0x00450580
int GFCameraPool::Allocate(int slotPriority, CRoomCamera* camera, unsigned char slotCanBeActive)
{
    int slot = 0;
    for (slot = 0; slot < SLOT_COUNT; ++slot)
    {
        if (Occupied[slot] == 0)
            break;
    }
    if (slot == SLOT_COUNT)
        return -1;

    ResetSlot(Slots[slot]);
    Slots[slot].Camera = camera;
    Priority[slot] = slotPriority;
    CanBeActive[slot] = slotCanBeActive;
    Occupied[slot] = 1;

    int activePriority = EMPTY_PRIORITY;
    if (ActiveIndex != -1)
        activePriority = Priority[ActiveIndex];
    if (slotCanBeActive != 0 && slotPriority > activePriority)
        ActiveIndex = slot;
    return slot;
}

// When the active slot goes away, restore the winning view immediately. Ties favour lower slots.
// Retail: 0x00450680
void GFCameraPool::Free(int slot)
{
    // No range check, as in the original.
    const bool wasActive = slot == ActiveIndex;
    ResetSlot(Slots[slot]);
    Priority[slot] = -1;
    CanBeActive[slot] = 0;
    Occupied[slot] = 0;
    if (!wasActive)
        return;

    int best = -1;
    int bestPriority = EMPTY_PRIORITY;
    for (int index = 0; index < SLOT_COUNT; ++index)
    {
        if (Occupied[index] == 0 || CanBeActive[index] == 0)
            continue;
        if (Priority[index] > bestPriority)
        {
            bestPriority = Priority[index];
            best = index;
        }
    }
    ActiveIndex = best;
    if (best == -1)
        return;

    GFCameraSlot& next = Slots[best];
    RoomCameraSetPosition(next.Camera, &next.Pos);
    RoomCameraSetOrientation(next.Camera, &next.Orient);
    RoomCameraSetHalfFovX(next.Camera, next.HalfFovXDeg);
    RoomCameraSetZNear(next.Camera, next.ZNear);
    RoomCameraSetZFar(next.Camera, next.ZFar);
}

// Helpers local to this file.
namespace
{
    char const* const SCRIPT_CAMERA_FILE = "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptCamera.cpp";
    char const* const INVALID_CAMERA_REFERENCE =
        "%s(%d) : *** ERROR: Using invalid camera reference %s\n";

    // The pool slot of a camera. A camera has slot -1 when Allocate found the 256 slots full;
    // its getters then read a spare slot of zeros and its setters change nothing.
    GFCameraSlot& PoolSlotAt(int slot)
    {
        static GFCameraSlot s_NoSlot = {};
        if (slot < 0)
            return s_NoSlot;
        return g_GFCameraPool.Slots[slot];
    }

    // SetPosition and the head of SetTransform: to world through the script frame, into the
    // slot, RoomCameraSetPosition when this slot is the active one.
    void StorePoolPosition(Csys const& frame, int slot, Vector const* local3)
    {
        if (slot < 0)
            return;
        Vector const world = frame.TransFromFrame(*local3);
        GFCameraSlot& target = PoolSlotAt(slot);
        target.Pos = world;
        if (slot == g_GFCameraPool.ActiveIndex)
            RoomCameraSetPosition(target.Camera, &target.Pos);
    }

    // SetOrientation and the tail of SetTransform: the same for the orientation.
    void StorePoolOrientation(Csys const& frame, int slot, Matrix const* local)
    {
        if (slot < 0)
            return;
        Matrix const world = frame.TransFromFrame(*local);
        GFCameraSlot& target = PoolSlotAt(slot);
        target.Orient = world;
        if (slot == g_GFCameraPool.ActiveIndex)
            RoomCameraSetOrientation(target.Camera, &target.Orient);
    }

    void LoadPoolPosition(Csys const& frame, int slot, Vector* out3)
    {
        GFCameraSlot const& source = PoolSlotAt(slot);
        Vector const local = frame.TransToFrame(source.Pos);
        *out3 = local;
    }

    void LoadPoolOrientation(Csys const& frame, int slot, Matrix* out)
    {
        GFCameraSlot const& source = PoolSlotAt(slot);
        Matrix const local = frame.TransToFrame(source.Orient);
        *out = local;
    }

    Genresult ReportInvalidReference(char const* name, int line)
    {
        g_Fdump(FDUMP_ERROR, INVALID_CAMERA_REFERENCE, SCRIPT_CAMERA_FILE, line, name);
        return THORN_REFERENCE_MISSING;
    }
} // namespace

// ---------------------------------------------------------------------------------------
// CThornCamera
// ---------------------------------------------------------------------------------------

// Retail: 0x004507a0
CThornCamera::CThornCamera(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_PoolSlot(-1)
{
}

// Retail: 0x00450830
void CThornCamera::Register(CRoomCamera* camera, int priority, unsigned char canBeActive)
{
    m_PoolSlot = g_GFCameraPool.Allocate(priority, camera, canBeActive);
}

// The position first, then the rotation.
// Retail: 0x00450940
Genresult DACOM_API CThornCamera::SetTransform(const Transform* transform12)
{
    StorePoolPosition(GetFrame(), m_PoolSlot, &transform12->translation);
    StorePoolOrientation(GetFrame(), m_PoolSlot, &transform12->rotation);
    return GR_OK;
}

// Retail: 0x00450aa0
Genresult DACOM_API CThornCamera::GetTransform(Transform* outTransform12)
{
    LoadPoolPosition(GetFrame(), m_PoolSlot, &outTransform12->translation);
    LoadPoolOrientation(GetFrame(), m_PoolSlot, &outTransform12->rotation);
    return GR_OK;
}

// Retail: 0x00450880
Genresult DACOM_API CThornCamera::SetPosition(const Vector* position)
{
    StorePoolPosition(GetFrame(), m_PoolSlot, position);
    return GR_OK;
}

// Retail: 0x004508e0
Genresult DACOM_API CThornCamera::SetOrientation(const Matrix* orient9)
{
    StorePoolOrientation(GetFrame(), m_PoolSlot, orient9);
    return GR_OK;
}

// Retail: 0x004509f0
Genresult DACOM_API CThornCamera::GetPosition(Vector* outPosition)
{
    LoadPoolPosition(GetFrame(), m_PoolSlot, outPosition);
    return GR_OK;
}

// Retail: 0x00450a50
Genresult DACOM_API CThornCamera::GetOrientation(Matrix* outOrient9)
{
    LoadPoolOrientation(GetFrame(), m_PoolSlot, outOrient9);
    return GR_OK;
}

// The room camera is updated only when the slot is the active one. A camera without a slot
// changes nothing.
// Retail: 0x00450b40
Genresult DACOM_API CThornCamera::SetFov(const float* fov)
{
    if (m_PoolSlot < 0)
        return GR_OK;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *fov;
    slot.HalfFovXDeg = value;
    if (m_PoolSlot == g_GFCameraPool.ActiveIndex)
        slot.Camera->SetHalfFovXValue(&value);
    return GR_OK;
}

// Retail: 0x00450b80
Genresult DACOM_API CThornCamera::SetNear(const float* nearPlane)
{
    if (m_PoolSlot < 0)
        return GR_OK;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *nearPlane;
    slot.ZNear = value;
    if (m_PoolSlot == g_GFCameraPool.ActiveIndex)
        slot.Camera->SetZNearValue(&value);
    return GR_OK;
}

// Retail: 0x00450bc0
Genresult DACOM_API CThornCamera::SetFar(const float* farPlane)
{
    if (m_PoolSlot < 0)
        return GR_OK;
    GFCameraSlot& slot = PoolSlotAt(m_PoolSlot);
    float value;
    value = *farPlane;
    slot.ZFar = value;
    if (m_PoolSlot == g_GFCameraPool.ActiveIndex)
        slot.Camera->SetZFarValue(&value);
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

// m_PoolSlot keeps its value. A camera without a slot has none to free.
// Retail: 0x00450860
void CThornCamera::Stop()
{
    if (m_PoolSlot < 0)
        return;
    g_GFCameraPool.Free(m_PoolSlot);
}

// Retail: 0x00450870
InstanceIndex CThornCamera::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// ---------------------------------------------------------------------------------------
// CThornCameraReference -- every forwarder: no target -> the "Using invalid camera reference"
// FDUMP and -1; otherwise the target's function of the same name.
// ---------------------------------------------------------------------------------------

// Retail: 0x00450c60
CThornCameraReference::CThornCameraReference(Csys const& scriptFrame, GFScript* inOwner,
                                             ThornEntitySnap const* desc)
    : CThornReference(scriptFrame, inOwner, desc)
{
}

// Retail: 0x00450dc0
Genresult DACOM_API CThornCameraReference::SetTransform(const Transform* transform12)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x226);
    return GetTarget()->SetTransform(transform12);
}

// Retail: 0x00450ea0
Genresult DACOM_API CThornCameraReference::GetTransform(Transform* outTransform12)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x24d);
    return GetTarget()->GetTransform(outTransform12);
}

// Retail: 0x00450d20
Genresult DACOM_API CThornCameraReference::SetPosition(const Vector* position)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x20c);
    return GetTarget()->SetPosition(position);
}

// Retail: 0x00450d70
Genresult DACOM_API CThornCameraReference::SetOrientation(const Matrix* orient9)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x219);
    return GetTarget()->SetOrientation(orient9);
}

// Retail: 0x00450e00
Genresult DACOM_API CThornCameraReference::GetPosition(Vector* outPosition)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x233);
    return GetTarget()->GetPosition(outPosition);
}

// Retail: 0x00450e50
Genresult DACOM_API CThornCameraReference::GetOrientation(Matrix* outOrient9)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x240);
    return GetTarget()->GetOrientation(outOrient9);
}

// Retail: 0x00450ee0
Genresult DACOM_API CThornCameraReference::SetFov(const float* fov)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x25a);
    return GetTarget()->SetFov(fov);
}

// Retail: 0x00450f30
Genresult DACOM_API CThornCameraReference::SetNear(const float* nearPlane)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x267);
    return GetTarget()->SetNear(nearPlane);
}

// Retail: 0x00450f80
Genresult DACOM_API CThornCameraReference::SetFar(const float* farPlane)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x274);
    return GetTarget()->SetFar(farPlane);
}

// Retail: 0x00450fd0
Genresult DACOM_API CThornCameraReference::GetFov(float* outFov)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x281);
    return GetTarget()->GetFov(outFov);
}

// Retail: 0x00451020
Genresult DACOM_API CThornCameraReference::GetNear(float* outNear)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x28e);
    return GetTarget()->GetNear(outNear);
}

// Retail: 0x00451070
Genresult DACOM_API CThornCameraReference::GetFar(float* outFar)
{
    if (GetTarget() == nullptr)
        return ReportInvalidReference(GetName(), 0x29b);
    return GetTarget()->GetFar(outFar);
}

// Retail: 0x00450ce0
InstanceIndex CThornCameraReference::GetEngineInstance()
{
    if (GetTarget() == nullptr)
    {
        ReportInvalidReference(GetName(), 0x1ff);
        return (intptr_t)(-1);
    }
    return GetTarget()->GetEngineInstance();
}
