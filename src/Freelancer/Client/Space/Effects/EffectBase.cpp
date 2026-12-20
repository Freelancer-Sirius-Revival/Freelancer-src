// The effect base class: reference counting, attach to a watched object, freeze to world, world
// transform, camera test, and the effect pool allocator.
//
// The class is declared in EffectBase.h.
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
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Graphics/ShapeDB.h"

#include "DALib/DALib.h"
#include "Common/IObjInspectImpl.h"
#include "Alchemy/Alchemy.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "EngBase/EngBase.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>

// Constants local to this file.
namespace
{
    // The block size of the effect pool: a particle effect (a beam and a tractor beam have the
    // same size). Every other size goes to malloc.
    constexpr unsigned EFFECT_POOL_BLOCK_SIZE = sizeof(CParticleEffect);
    // Heap's maxFreeCount: a negative count keeps every freed block for reuse.
    constexpr int HEAP_NO_FREE_LIMIT = -1;
} // namespace

// Variables local to this file.
namespace
{
    // The Common.dll Heap pool for particle-sized effects, without a free-count limit.
    // EffectAlloc and EffectFree allocate and free through it, EffectSystemShutdown shrinks it.
    Heap s_EffectHeap(EFFECT_POOL_BLOCK_SIZE, HEAP_NO_FREE_LIMIT);

    // A second Heap of the same kind. Nothing in the exe allocates from it; kept because
    // EffectSystemShutdown shrinks it.
    Heap s_EffectHeapSecond(EFFECT_POOL_BLOCK_SIZE, HEAP_NO_FREE_LIMIT);
} // namespace

// Retail: 0x004f7140
void EffectSystemShutdown()
{
    // Called from the client teardown.
    // Every effect in every bucket is killed and released.
    EffectTypeListKillAll();

    // The FLFxMeshFactory.
    if (g_FLFXMeshFactory != nullptr)
    {
        g_FLFXMeshFactory->Release();
        g_FLFXMeshFactory = nullptr;
    }

    g_EffectShapeDB.Clear();

    s_EffectHeap.Shrink();
    s_EffectHeapSecond.Shrink();
}

// Retail: 0x004f79a0
void* EffectAlloc(unsigned size)
{
    // A block of the pool's size from the pool, anything else malloc.
    if (size != EFFECT_POOL_BLOCK_SIZE)
        return malloc(size);
    return s_EffectHeap.Malloc();
}

// Retail: 0x004f79c0
void EffectFree(void* ptr, unsigned size)
{
    if (size != EFFECT_POOL_BLOCK_SIZE)
    {
        free(ptr);
        return;
    }
    s_EffectHeap.Free(ptr);
}

void CEffectBase::operator delete(void* memory, size_t size)
{
    EffectFree(memory, (unsigned)size);
}

// Retail: 0x004f79f0
CEffectBase::CEffectBase(unsigned typeID)
{
    // Every field after the vtable pointer cleared.
    std::memset((unsigned char*)this + sizeof(void*), 0, sizeof(CEffectBase) - sizeof(void*));
    Priority = 1.0f;
    // Identity rotation.
    MatrixSetIdentity(LocalXform.rotation);
    EngineIndex = INVALID_INSTANCE_INDEX;
    RefCount = 1;
    EffectTypeID = typeID;
    TypeLink.Prev = nullptr;
    TypeLink.Next = nullptr;
    TypeLink.Owner = nullptr;
}

// Retail: 0x004f7a80
void CEffectBase::AddRef()
{
    ++RefCount;
}

// Retail: 0x004f7a90
int CEffectBase::Release()
{
    // A signed count below 1 runs the deleting destructor.
    int const next = (int)RefCount - 1;
    RefCount = (unsigned)next;
    if (next < 1)
    {
        delete this;
    }
    return next;
}

// Use the archetype's type only when the effect has no positive type ID of its own.
// Retail: 0x004f7ab0
unsigned char CEffectBase::Start(EffectArch* arch)
{
    if (arch == nullptr)
        return 1;

    // A signed test on the type id.
    if ((int)EffectTypeID <= 0)
        EffectTypeID = (unsigned)arch->EffectType;
    EffectTypeInfo const* const info =
        EffectTypeInfoByIndex((int)EffectTypeID);
    if (info != nullptr)
        Priority = info->Priority;
    return 1;
}

// Retail: 0x004f8dd0
CEffectBase::~CEffectBase()
{
    // Only a non-empty watcher is reset.
    if (Watcher.Target() != nullptr)
        Watcher.Set(nullptr);
}

void CEffectBase::SetIntensity(float /*Intensity*/)
{
    // Empty.
}

// Replace the attachment and clear any drift inherited from an earlier instance.
// Retail: 0x004f7d20
void CEffectBase::Attach(IObjRW* owner, int engineIndex, Transform const* localXform)
{
    // The owner's CWatchable; null stays null.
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

// Helpers local to this file.
namespace
{
    // Lazily filled at every use site.
    CI3DMathEngine* EffectMathEngine()
    {
        return MathEngineCached(g_EffectMathEngine);
    }
} // namespace

// The body FreezeToWorld runs once it knows the index is set and the watcher holds an
// object; CEffectBase::Kill and CParticleEffect::Kill run the same steps.
void CEffectBase::BakeInstance()
{
    const InstanceIndex instance = EngineIndex;

    // The instance's CObject velocity.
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

    // The watcher and the index are tested again (the object may have been the one the
    // velocity call just touched); only then is the instance transform multiplied in.
    Transform product;
    Transform const* source = &LocalXform;
    if (WatchedObject() != nullptr && EngineIndex != INVALID_INSTANCE_INDEX)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                EngineIndex);
        EffectMathEngine()->MulTransform(product, *instanceXform, LocalXform);
        source = &product;
    }

    // Two copies through a temporary: source -> temp -> LocalXform.
    Transform const temp = *source;
    LocalXform = temp;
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
    Vector* const pos = &LocalXform.translation;
    Vector const* const vel = &FrozenVelocity;
    float const stepZ = dt * vel->z;
    pos->x = (float)((double)dt * vel->x + pos->x);
    pos->y = (float)((double)dt * vel->y + pos->y);
    pos->z = stepZ + pos->z;
}

// Carry the instance velocity into world space. A lost owner deactivates an attached effect.
// Retail: 0x004f7db0
void CEffectBase::FreezeToWorld()
{
    if (EngineIndex == INVALID_INSTANCE_INDEX)
        return;

    if (WatchedObject() == nullptr)
    {
        LinkToTypeList();
        // The effect is marked dead. The original calls itself here with the index still set
        // and the watcher still empty, and recurses until the stack runs out.
        EffectFlags = (unsigned char)(EffectFlags | EFFECT_FLAG_DEACTIVATED);
        return;
    }

    BakeInstance();
}

// Link before marking the effect dead so the bucket walk can release it.
// Retail: 0x004f7bd0
void CEffectBase::Kill()
{
    LinkToTypeList();

    if (EngineIndex != INVALID_INSTANCE_INDEX)
    {
        if (WatchedObject() == nullptr)
        {
            // The effect is marked dead. The original calls itself here with nothing changed and
            // recurses until the stack runs out.
            EffectFlags = (unsigned char)(EffectFlags | EFFECT_FLAG_DEACTIVATED);
            return;
        }
        BakeInstance();
    }

    EffectFlags = (unsigned char)(EffectFlags | EFFECT_FLAG_DEACTIVATED);
}

// Retail: 0x004f7ef0
void CEffectBase::GetWorldTransform(Transform* out) const
{
    if (WatchedObject() != nullptr && EngineIndex != INVALID_INSTANCE_INDEX)
    {
        Transform const* const instanceXform = DALib::g_Engine->GetInstanceTransform(
                EngineIndex);
        Transform product;
        EffectMathEngine()->MulTransform(product, *instanceXform, LocalXform);
        *out = product;
        return;
    }
    *out = LocalXform;
}

// Retail: 0x004f7b50
unsigned char CEffectBase::InCameraView(CSpaceCamera* cam)
{
    // The effect's own GetWorldPos gives the world position and radius.
    Vector worldPos;
    float const radius = GetWorldPos(&worldPos);

    ICamera* const camIface = AsCamera(cam);
    Transform const* const viewXform =
        camIface->GetViewTransform();
    Vector viewPos;
    EffectMathEngine()->TransformXform(viewPos, *viewXform, worldPos);

    // The camera's sphere classification; SPHERE_STRADDLING and up is visible.
    Vector centre = viewPos;
    int const classValue = camIface->ClassifySphere(&centre, radius);
    return (unsigned char)(classValue >= SPHERE_STRADDLING ? 1 : 0);
}
