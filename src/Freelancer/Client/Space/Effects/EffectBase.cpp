// The base class of all effects.
//
// Retail: freelancer.exe, Client\space\Effect.cpp.

#include "EffectBase.h"

#include "BeamEffect.h"
#include "ParticleEffect.h"
#include "Space/Objects/GameObj.h"
#include "Common/Heap.h"
#include "EffectTypes.h"
#include "EffectTypeBucket.h"
#include "EffectVertexBatch.h"
#include "Common/Graphics/FLFXMesh.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/EffectArch.h"
#include "Common/Graphics/ShapeDB.h"

#include "DALib/DALib.h"
#include "Common/IObjInspectImpl.h"
#include "Alchemy/Alchemy.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace
{
    // The size of a particle effect. Beams have the same size.
    constexpr unsigned EFFECT_POOL_BLOCK_SIZE = sizeof(CParticleEffect);
    // Freed blocks are kept for the next effect.
    constexpr int HEAP_NO_FREE_LIMIT = -1;
} // namespace

namespace
{
    // For particle effects and beams.
    Heap s_EffectHeap(EFFECT_POOL_BLOCK_SIZE, HEAP_NO_FREE_LIMIT);
} // namespace

// Retail: 0x004f7140
void EffectSystemShutdown()
{
    EffectTypeListKillAll();

    if (g_FLFXMeshFactory != nullptr)
    {
        g_FLFXMeshFactory->Release();
        g_FLFXMeshFactory = nullptr;
    }

    g_EffectShapeDB.Clear();

    s_EffectHeap.Shrink();
}

// Retail: 0x004f79a0
void* CEffectBase::operator new(size_t size) noexcept
{
    if (size != EFFECT_POOL_BLOCK_SIZE)
        return malloc(size);
    return s_EffectHeap.Malloc();
}

// Retail: 0x004f79c0
void CEffectBase::operator delete(void* memory, size_t size)
{
    if (size != EFFECT_POOL_BLOCK_SIZE)
    {
        free(memory);
        return;
    }
    s_EffectHeap.Free(memory);
}

// Retail: 0x004f79f0
CEffectBase::CEffectBase(unsigned typeID)
    : Vis(nullptr), EffectFlags(0), Priority(1.0f), EngineIndex(INVALID_INSTANCE_INDEX),
      FrozenVelocity{}, RefCount(1), EffectTypeID(typeID), TypeLink{}
{
    TransformSetIdentity(LocalXform);
}

// Retail: 0x004f7a80
void CEffectBase::AddRef()
{
    ++RefCount;
}

// Retail: 0x004f7a90
int CEffectBase::Release()
{
    int const next = (int)RefCount - 1;
    RefCount = (unsigned)next;
    if (next < 1)
    {
        delete this;
    }
    return next;
}

// A type that the effect has already stays.
// Retail: 0x004f7ab0
bool CEffectBase::Start(EffectArch* arch)
{
    if (arch == nullptr)
        return true;

    if ((int)EffectTypeID <= 0)
        EffectTypeID = (unsigned)arch->EffectType;
    Priority = EffectTypeInfoByIndex((int)EffectTypeID)->Priority;
    return true;
}

// Retail: 0x004f8dd0
CEffectBase::~CEffectBase()
{
    // Set(nullptr) needs a target.
    if (Watcher.Target() != nullptr)
        Watcher.Set(nullptr);
}

void CEffectBase::SetIntensity(float /*Intensity*/)
{
}

// The speed of an earlier attachment is removed.
// Retail: 0x004f7d20
void CEffectBase::Attach(IObjRW* owner, int engineIndex, Transform const* localXform)
{
    CWatchable const* const watchablePtr = owner;
    if (watchablePtr != Watcher.Target())
        Watcher.Set(watchablePtr);
    this->EngineIndex = engineIndex;
    this->LocalXform = *localXform;
    std::memset(&FrozenVelocity, 0, sizeof(FrozenVelocity));
}

IObjRW* CEffectBase::WatchedObject() const
{
    return ::WatchedObject(Watcher);
}

// Must have an instance and an owner.
void CEffectBase::BakeInstance()
{
    const InstanceIndex instance = EngineIndex;

    Vector* const velocity = &FrozenVelocity;
    CObject* const object = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
    if (object != nullptr)
    {
        Vector const v = object->GetVelocity();
        *velocity = v;
    }
    else
    {
        velocity->z = 0.0f;
        velocity->y = 0.0f;
        velocity->x = 0.0f;
    }

    // GetVelocity can remove the object, so it is tested again.
    if (WatchedObject() != nullptr && EngineIndex != INVALID_INSTANCE_INDEX)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                EngineIndex);
        LocalXform = MultiplyTransforms(*instanceXform, LocalXform);
    }
    EngineIndex = INVALID_INSTANCE_INDEX;
}

// Retail: 0x004f7d80
void CEffectBase::SetOwner(CClientGameobj* owner)
{
    CWatchable const* const target =
        (owner != nullptr) ? static_cast<CWatchable const*>(static_cast<IObjRW*>(owner))
                           : nullptr;
    Watcher.Set(target);
}

void CEffectBase::ApplyFrozenVelocity(float dt)
{
    LocalXform.translation += FrozenVelocity * dt;
}

// The effect keeps the speed of its owner. Without an owner it ends.
// Retail: 0x004f7db0
void CEffectBase::FreezeToWorld()
{
    if (EngineIndex == INVALID_INSTANCE_INDEX)
        return;

    if (WatchedObject() == nullptr)
    {
        LinkToTypeList();
        // Freelancer 1.1 crashes here.
        EffectFlags = (unsigned char)(EffectFlags | EFFECT_FLAG_DEACTIVATED);
        return;
    }

    BakeInstance();
}

// Linked first, because the draw of the list releases dead effects.
// Retail: 0x004f7bd0
void CEffectBase::Kill()
{
    LinkToTypeList();

    if (EngineIndex != INVALID_INSTANCE_INDEX)
    {
        if (WatchedObject() == nullptr)
        {
            // Freelancer 1.1 crashes here.
            EffectFlags = (unsigned char)(EffectFlags | EFFECT_FLAG_DEACTIVATED);
            return;
        }
        BakeInstance();
    }

    EffectFlags = (unsigned char)(EffectFlags | EFFECT_FLAG_DEACTIVATED);
}

bool CEffectBase::IsBehindCamera(ICamera* camera, Vector const& viewPos, float radius)
{
    return !(camera->GetZNear() < -viewPos.z + radius);
}

bool CEffectBase::IsTooFar(Vector const& viewPos, float radius, float perf) const
{
    EffectTypeInfo const* const typeInfo = EffectTypeInfoByIndex((int)EffectTypeID);
    float const pbubbleNear = typeInfo->PbubbleNear * g_EffectDistanceScale;
    float const pbubbleFar = typeInfo->PbubbleFar * g_EffectDistanceScale;
    float const limit = (pbubbleFar - pbubbleNear) * (1.0f - perf) + pbubbleNear;
    return !(limit > -viewPos.z - radius);
}

bool CEffectBase::IsBesideView(CSpaceCamera* cam, Vector const& viewPos, float radius)
{
    float const distX = fabsf(viewPos.x) * cam->PlaneX.x + viewPos.z * cam->PlaneX.z;
    float const distY = fabsf(viewPos.y) * cam->PlaneY.y + viewPos.z * cam->PlaneY.z;
    return !(distX <= radius) || !(distY <= radius);
}

// Retail: 0x004f7ef0
void CEffectBase::GetWorldTransform(Transform* out) const
{
    if (WatchedObject() != nullptr && EngineIndex != INVALID_INSTANCE_INDEX)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                EngineIndex);
        *out = MultiplyTransforms(*instanceXform, LocalXform);
        return;
    }
    *out = LocalXform;
}

// Retail: 0x004f7b50
bool CEffectBase::InCameraView(CSpaceCamera* cam)
{
    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    ICamera* const camIface = AsCamera(cam);
    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector const viewPos = TransformPoint(*viewXform, worldPos);

    Vector centre = viewPos;
    int const classValue = camIface->ClassifySphere(&centre, radius);
    return classValue >= SPHERE_STRADDLING;
}
