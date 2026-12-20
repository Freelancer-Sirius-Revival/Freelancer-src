// The engine-owned instance transform (CInstanceTransform) with its pool,
// IEngine::SetInstanceTransform, and the free list EngBaseFreeList.
//
// Retail: EngBase.dll, Src\EngBase\Engine\engine.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Decomp/BitCast.h"
#include "ReadFile/ReadFile.h"
#include "Decomp/TextOrEmpty.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

EngBaseFreeList g_TransformPool = {sizeof(CInstanceTransform), nullptr, FREE_BLOCK_LIMIT, 0};

// Helpers local to this file.
namespace
{
    // A pool block, then the constructor. The rest of the block is left as the allocator hands
    // it out (InitializeInstance fills it).
    CInstanceTransform* AllocInstanceTransform()
    {
        void* block = g_TransformPool.Alloc();
        if (block == nullptr)
            return nullptr;
        return new (block) CInstanceTransform;
    }
} // namespace

// Returns 0.
// Retail: 0x0661f320
bool DACOM_API CInstanceTransform::JointChanged(long inst)
{
    (void)inst;
    return false;
}

// The destructor, then the block goes back to g_TransformPool.
// Retail: 0x0661f330
void CInstanceTransform::Free()
{
    this->~CInstanceTransform();
    g_TransformPool.Free(this);
}

// m_InstanceFlags is not touched.
// Retail: 0x0661f340
void DACOM_API CInstanceTransform::InitializeInstance(long inst)
{
    (void)inst;
    InitIdentity3X4(&m_Xform);
    m_Radius = 0.0f;
    m_Center = {0.0f, 0.0f, 0.0f};
}

// No body; DestroyInstance shares it.
// Retail: 0x06612160
void DACOM_API CInstanceTransform::CreateInstance(long inst)
{
    (void)inst;
}

// Retail: 0x06612160
void DACOM_API CInstanceTransform::DestroyInstance(long inst)
{
    (void)inst;
}

// Retail: 0x0661f380
void DACOM_API CInstanceTransform::SetPosition(long inst, Vector const& pos)
{
    (void)inst;
    m_Xform.translation = pos;
}

// Retail: 0x0661f3a0
Vector const& DACOM_API CInstanceTransform::GetPosition(long inst) const
{
    (void)inst;
    return m_Xform.translation;
}

// Retail: 0x0661f3b0
void DACOM_API CInstanceTransform::SetOrientation(long inst, Matrix const& orient)
{
    (void)inst;
    m_Xform.rotation = orient;
}

// Shares its body with GetTransform.
// Retail: 0x0661f3d0
Matrix const& DACOM_API CInstanceTransform::GetOrientation(long inst) const
{
    (void)inst;
    return m_Xform.rotation;
}

// Retail: 0x0661f3d0
Transform const& DACOM_API CInstanceTransform::GetTransform(long inst) const
{
    (void)inst;
    return m_Xform;
}

// Retail: 0x0661f3e0
void DACOM_API CInstanceTransform::SetTransform(long inst, Transform const& newXform)
{
    (void)inst;
    m_Xform = newXform;
}

// Retail: 0x0661f400
void DACOM_API CInstanceTransform::GetCenteredRadius(long inst, float* outRadius,
                                                       Vector* outCenter) const
{
    (void)inst;
    *outRadius = m_Radius;
    *outCenter = m_Center;
}

// Retail: 0x0661f430
void DACOM_API CInstanceTransform::SetCenteredRadius(long inst, float newRadius,
                                                       Vector const& newCenter)
{
    (void)inst;
    m_Radius = newRadius;
    m_Center = newCenter;
}

// Retail: 0x0661f460
void DACOM_API CInstanceTransform::SetInstanceFlags(long inst, unsigned long flags)
{
    (void)inst;
    m_InstanceFlags = flags;
}

// Retail: 0x0661f470
unsigned long DACOM_API CInstanceTransform::GetInstanceFlags(long inst) const
{
    (void)inst;
    return m_InstanceFlags;
}

// Helpers local to this file.
namespace
{
    void CopyTransformState(IEngineInstance* dest, IEngineInstance* source,
                            EngineInstance* instance)
    {
        // Always through the interface on both sides. The two locals of the centered radius
        // pair start at zero.
        dest->SetTransform(ToIndex(instance), source->GetTransform(ToIndex(instance)));
        float radius = 0.0f;
        Vector center = {0.0f, 0.0f, 0.0f};
        source->GetCenteredRadius(ToIndex(instance), &radius, &center);
        dest->SetCenteredRadius(ToIndex(instance), radius, center);
        const unsigned long user = source->GetInstanceFlags(ToIndex(instance));
        dest->SetInstanceFlags(ToIndex(instance), user);
    }
} // namespace

// Caller callbacks are borrowed. Install the new ownership flag before checking for reuse,
// but free the old storage according to the saved flag after its final callback.
// Retail: 0x066218d0
Genresult DACOM_API CEngineObject::SetInstanceTransform(InstanceIndex instanceIndex,
                                                        IEngineInstance* transform)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return GR_OK;
    bool const ownedOldTransform = (instance->Flags & INSTANCE_FLAG_OWNED_TRANSFORM) != 0;
    IEngineInstance* old = instance->Callbacks;
    IEngineInstance* attached = transform;
    if (attached == nullptr)
    {
        instance->Flags |= INSTANCE_FLAG_OWNED_TRANSFORM;
        attached = AllocInstanceTransform();
    }
    else
    {
        instance->Flags &= ~INSTANCE_FLAG_OWNED_TRANSFORM;
    }

    if (attached == old)
        return GR_OK;

    attached->InitializeInstance(instanceIndex);
    if (old != nullptr)
    {
        CopyTransformState(attached, old, instance);
        old->DestroyInstance(instanceIndex);
        if (ownedOldTransform)
            static_cast<CInstanceTransform*>(old)->Free();
    }
    instance->Callbacks = attached;
    return GR_OK;
}

// An element's first word is the next link. The memory is not cleared.
// Retail: 0x06625bd0
void* EngBaseFreeList::Alloc()
{
    void* element = FreeHead;
    if (element != nullptr)
    {
        FreeHead = *(void**)element;
        FreeCount -= 1;
        return element;
    }
    return std::malloc(ElementSize);
}

// A negative limit means unbounded.
// Retail: 0x06625c00
void EngBaseFreeList::Free(void* element)
{
    if (FreeLimit > FreeCount || FreeLimit < 0)
    {
        FreeCount += 1;
        *(void**)element = FreeHead;
        FreeHead = element;
        return;
    }
    std::free(element);
}

// Live elements are not tracked and are not touched.
// Retail: 0x06625c40
void EngBaseFreeList::Drain()
{
    void* element = FreeHead;
    while (element != nullptr)
    {
        void* next = *(void**)element;
        std::free(element);
        element = next;
    }
    FreeCount = 0;
    FreeHead = nullptr;
}
