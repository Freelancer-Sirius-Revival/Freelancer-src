// The instance tree of the Engine component: EngineInstance, extents, world composition, the
// joint kinematics, the IEngine methods that create, destroy, join and update instances, the
// joint parameters and the root-instance map.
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

// The instance pool; instance ids are addresses of its blocks.
EngBaseFreeList g_InstancePool = {sizeof(EngineInstance), nullptr, 0x40, 0};

// Helpers local to this file.
namespace
{
    void EngineComposeAncestors(EngineInstance* instance);

    void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);

    // A pool block, then Init. A null allocation yields null, which the callers dereference
    // with no failure branch.
    EngineInstance* AllocEngineInstance(ArchetypeHandle* handle)
    {
        EngineInstance* instance = static_cast<EngineInstance*>(g_InstancePool.Alloc());
        if (instance != nullptr)
            instance->Init(handle);
        return instance;
    }
} // namespace

void EngineInstance::InitInstanceMatrix()
{
    InitIdentity3X4(&LocalTransform);
}

// Retail: 0x0661eb80
EngineInstance* EngineInstance::Init(ArchetypeHandle* handle)
{
    *this = EngineInstance();
    Archetype = handle;
    Extent = -1.0f;
    WorldDirty = 1;
    JointState[3] = 1.0f;
    Relative.Type = 0xFFFFFFFF;
    InitInstanceMatrix();
    return this;
}

// Retail: 0x0661ec30
unsigned char EngineInstance::UnlinkChild(EngineInstance* node)
{
    if (node->PrevSibling == nullptr)
        FirstChild = node->NextSibling;
    else
        node->PrevSibling->NextSibling = node->NextSibling;
    if (node->NextSibling == nullptr)
        LastChild = node->PrevSibling;
    else
        node->NextSibling->PrevSibling = node->PrevSibling;
    ChildCount -= 1;
    node->Parent = nullptr;
    node->NextSibling = nullptr;
    node->PrevSibling = nullptr;
    return 1;
}

// Copy the joint payload into the child's Relative, then link it as the last child.
// Retail: 0x0661ec90
unsigned char EngineInstance::ConnectChild(EngineInstance* child, const unsigned long* payload)
{
    child->WorldDirty = 1;
    std::memcpy(&child->Relative, payload, sizeof(child->Relative));
    EngineInstance* last = LastChild;
    LastChild = child;
    if (last == nullptr)
        FirstChild = child;
    else
        last->NextSibling = child;
    child->NextSibling = nullptr;
    child->PrevSibling = last;
    ChildCount += 1;
    child->Parent = this;
    InvalidateExtentChain(1);
    return 1;
}

// Changing a part invalidates its whole subtree sphere. Replacing the cached subtree
// sphere invalidates only its ancestors.
// Retail: 0x0661ece0
void EngineInstance::SetExtentAndInvalidate(float extent, const Vector* center, unsigned char selfOnly)
{
    if (selfOnly != 0)
    {
        Callbacks->SetCenteredRadius((long)this, extent, *center);
        InvalidateExtentChain(selfOnly);
        return;
    }
    this->Extent = extent;
    ExtentVec = *center;
    InvalidateExtentChain(0);
}

// Retail: 0x0661ed40
void EngineInstance::GetOwnExtent(float* outExtent, Vector* outVec)
{
    Callbacks->GetCenteredRadius((long)this, outExtent, outVec);
}

// Walk up the parents, writing -1 to Extent until one already holds -1 (compared bit for
// bit). No test of this.
// Retail: 0x0661ed60
unsigned char EngineInstance::InvalidateExtentChain(unsigned char fromThis)
{
    EngineInstance* cursor = this;
    if (fromThis == 0)
        cursor = cursor->Parent;
    while (cursor != nullptr)
    {
        if (BitCast<unsigned long>(cursor->Extent) == 0xBF800000)
            break;
        cursor->Extent = -1.0f;
        cursor = cursor->Parent;
    }
    return 1;
}

// Helpers local to this file.
namespace
{
    // Distance in double for ComputeInstanceExtent: the three differences stay unrounded and
    // the squares are summed z, y, x.
    double ExtentDistance(const float* a, const float* b)
    {
        const double dx = (double)(a[0]) - (double)(b[0]);
        const double dy = (double)(a[1]) - (double)(b[1]);
        const double dz = (double)(a[2]) - (double)(b[2]);
        return std::sqrt(dz * dz + dy * dy + dx * dx);
    }
} // namespace

// The bounding sphere of the instance and its children, cached in Extent.
// Retail: 0x0661ed90
void EngineInstance::ComputeInstanceExtent(unsigned char recursive, float* outExtent,
                                            Vector* outVec)
{
    if (recursive == 0)
    {
        GetOwnExtent(outExtent, outVec);
        return;
    }
    if (Extent > 0.0f)
    {
        *outExtent = Extent;
        *outVec = ExtentVec;
        return;
    }

    const Transform* worldXf = &Callbacks->GetTransform((long)this);
    float ownR = 0.0f;
    Vector ownLocal;
    GetOwnExtent(&ownR, &ownLocal);
    float ownWorld[3];
    Acquire3DMathEngine()->TransformXform(*reinterpret_cast<Vector*>(ownWorld),
                                                  *worldXf,
                                                  ownLocal);

    float minV[3];
    float maxV[3];
    for (unsigned long axis = 0; axis < 3; ++axis)
    {
        minV[axis] = ownWorld[axis] - ownR;
        maxV[axis] = ownWorld[axis] + ownR;
    }

    EngineInstance* child = FirstChild;
    while (child != nullptr)
    {
        const Transform& childXf = child->Callbacks->GetTransform((long)child);
        float childR = 0.0f;
        Vector childLocal;
        child->ComputeInstanceExtent(1, &childR, &childLocal);
        float childWorld[3];
        Acquire3DMathEngine()->TransformXform(*reinterpret_cast<Vector*>(childWorld),
                                                      childXf,
                                                      childLocal);
        for (unsigned long axis = 0; axis < 3; ++axis)
        {
            const float lo = childWorld[axis] - childR;
            if (lo < minV[axis])
                minV[axis] = lo;
            const float hi = childWorld[axis] + childR;
            if (maxV[axis] < hi)
                maxV[axis] = hi;
        }
        child = child->NextSibling;
    }

    float centerW[3];
    centerW[0] = (maxV[0] + minV[0]) * 0.5f;
    centerW[1] = (maxV[1] + minV[1]) * 0.5f;
    centerW[2] = (maxV[2] + minV[2]) * 0.5f;
    const float spanZ = maxV[2] - minV[2];
    const float spanY = maxV[1] - minV[1];
    const float spanX = maxV[0] - minV[0];
    float widest = spanX < spanY ? spanY : spanX;
    if (widest < spanZ)
        widest = spanZ;
    float radius = widest * 0.5f;
    const double ownSphere = ExtentDistance(centerW, ownWorld) + (double)ownR;
    if (ownSphere > (double)radius)
        radius = (float)ownSphere;

    child = FirstChild;
    while (child != nullptr)
    {
        const Transform& childXf = child->Callbacks->GetTransform((long)child);
        float childR = 0.0f;
        Vector childLocal;
        child->ComputeInstanceExtent(1, &childR, &childLocal);
        float childWorld[3];
        Acquire3DMathEngine()->TransformXform(*reinterpret_cast<Vector*>(childWorld),
                                                      childXf,
                                                      childLocal);
        const float childSphere =
            (float)(ExtentDistance(childWorld, centerW) + (double)childR);
        if (childSphere > radius)
            radius = childSphere;
        child = child->NextSibling;
    }

    Vector localCenter;
    Acquire3DMathEngine()->InverseTransform(localCenter,
                                                    *worldXf,
                                                    *reinterpret_cast<const Vector*>(centerW));
    Extent = radius;
    ExtentVec = localCenter;
    *outExtent = radius;
    *outVec = localCenter;
}

// Helpers local to this file.
namespace
{
    // The transform's JointChanged; its result decides whether EngineWalkDirtyChildren recurses.
    unsigned char MarkInstanceWorldDirty(EngineInstance* instance)
    {
        return (unsigned char)instance->Callbacks->JointChanged((long)instance);
    }

    // Recurse only into branches whose callback requests propagation.
    // Retail: 0x0661f210
    void EngineWalkDirtyChildren(EngineInstance* instance)
    {
        for (EngineInstance* child = instance->FirstChild; child != nullptr; child = child->NextSibling)
        {
            if (MarkInstanceWorldDirty(child) != 0)
                EngineWalkDirtyChildren(child);
        }
    }

    // ComposeWorld's own lazily created 3DMathEngine.
    CI3DMathEngine* s_ComposeMath = nullptr;
} // namespace

// Compose the local joint transform with the parent before notifying descendants.
// Retail: 0x0661f250
unsigned char EngineInstance::ComposeWorld()
{
    if (Parent == nullptr)
        return 0;
    const unsigned long applied = ApplyJointToLocal(0);
    const Transform& parentWorld = Parent->Callbacks->GetTransform((long)Parent);
    Transform composed;
    MathEngineCached(s_ComposeMath)->MulTransform(composed, parentWorld, LocalTransform);
    Transform copy = composed;
    Callbacks->SetTransform((long)this, copy);
    if ((applied & 0xFF) != 0)
    {
        InvalidateExtentChain(1);
        if (MarkInstanceWorldDirty(this) != 0)
            EngineWalkDirtyChildren(this);
    }
    return 0;
}

// CreateArchetypeHandle, CreateInstance, ReleaseHandle.
// Retail: 0x066215d0
InstanceIndex DACOM_API CEngineObject::CreateInstanceFromName(NameKey* nameKey,
                                                              IFileSystem* fileSystem,
                                                      IEngineInstance* transform)
{
    ArchetypeName* name = nameKey;
    ArchetypeIndex handle = CreateArchetypeHandle(name, fileSystem);
    if (handle == (ArchetypeIndex)INVALID_ARCHETYPE)
        return (InstanceIndex)INVALID_INSTANCE;
    InstanceIndex instance = CreateInstance(handle, transform);
    ReleaseHandle(handle);
    return instance;
}

// A leaf holds its own archetype reference. Only compound roots enter the update list.
EngineInstance* CEngineObject::CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks)
{
    AddRefHandle((ArchetypeIndex)handle);
    EngineInstance* instance = AllocEngineInstance(handle);
    SetInstanceTransform((InstanceIndex)instance, callbacks);
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->CreateInstance((InstanceIndex)instance, (ArchetypeIndex)handle);
    instance->Callbacks->CreateInstance((long)instance);
    return instance;
}

// A compound root receives a second creation callback once all its joints are in place.
// Retail: 0x06621630
InstanceIndex DACOM_API CEngineObject::CreateInstance(ArchetypeIndex archetypeIndex,
                                                      IEngineInstance* transform)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(archetypeIndex);
    if (!IsValidArchetype(handle))
        return (InstanceIndex)INVALID_INSTANCE;
    if (handle->Children.empty())
        return (InstanceIndex)CreateLeafInstance(handle, transform);

    EngineInstance* root = CreateInstanceTree(handle, transform);
    if (root != INVALID_INSTANCE)
        root->Callbacks->CreateInstance((InstanceIndex)root);
    return (InstanceIndex)root;
}

// Destroy children first. Notify callbacks before unlinking and releasing the instance.
// Retail: 0x06621710
void CEngineObject::DestroyInstanceBody(EngineInstance* instance)
{
    while (instance->FirstChild != nullptr)
        DestroyInstanceBody(instance->FirstChild);
    instance->Callbacks->DestroyInstance((long)instance);
    if (instance->Parent != nullptr)
        instance->Parent->UnlinkChild(instance);
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->DestroyInstance((InstanceIndex)instance);
    if ((instance->Flags & INSTANCE_FLAG_OWNED_TRANSFORM) != 0 && instance->Callbacks != nullptr)
        static_cast<CInstanceTransform*>(instance->Callbacks)->Free();
    instance->Callbacks = nullptr;
    EraseRootInstance(instance);
    ReleaseHandle((ArchetypeIndex)instance->Archetype);
    if (instance->ParentArchetype != nullptr)
        ReleaseHandle((ArchetypeIndex)instance->ParentArchetype);
    g_InstancePool.Free(instance);
}

// Preserve the caller's sentinel as the result for a missing instance.
// Retail: 0x06621830
Genresult DACOM_API CEngineObject::DestroyInstance(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return (Genresult)instanceIndex;
    // A second destroy is detectable until the pool reuses this slot.
    if (instance->Callbacks == nullptr)
    {
        char message[0x100];
        std::snprintf(message, sizeof(message),
                      "Engine: destroy_instance: instance 0x%08lx is already destroyed; the call "
                      "is ignored",
                      (unsigned long)(uintptr_t)instance);
        FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, message);
        return GR_GENERIC;
    }
    DestroyInstanceBody(instance);
    return GR_OK;
}

// UpdateInstance on every engine component, no tests.
void CEngineObject::FanoutUpdateInstance(EngineInstance* instance, void* deltaBits)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->UpdateInstance((InstanceIndex)instance, deltaBits);
}

// Components see the updated parent before its children receive their world transforms.
// Retail: 0x06621ea0
void CEngineObject::UpdateInstanceTree(EngineInstance* instance, unsigned long flags,
                                       void* deltaBits)
{
    if ((flags & INSTANCE_UPDATE_COMPONENTS) != 0)
        FanoutUpdateInstance(instance, deltaBits);
    if ((flags & INSTANCE_UPDATE_SELF_ONLY) != 0)
        return;
    EngineInstance* child = instance->FirstChild;
    while (child != nullptr)
    {
        // Skipping the ancestor pass still updates each descendant.
        child->ComposeWorld();
        UpdateInstanceTree(child, flags, deltaBits);
        child = child->NextSibling;
    }
}

// Notify components before recomputing descendant transforms for every registered root.
// Retail: 0x06621de0
Genresult DACOM_API CEngineObject::NotifyEngineComponents(void* deltaBits)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->Notify(deltaBits);
    for (EngineInstanceMap::iterator it = m_Instances.begin(); it != m_Instances.end();
         ++it)
        UpdateInstanceTree(it->second, 0, nullptr);
    return GR_OK;
}

// Compose the ancestors, then UpdateInstanceTree.
// Retail: 0x06621e60
Genresult DACOM_API CEngineObject::UpdateInstance(InstanceIndex instanceIndex, unsigned long flags,
                                                  void* deltaBits)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance))
        return GR_OK;
    if ((flags & INSTANCE_UPDATE_SKIP_ANCESTORS) == 0)
        EngineComposeAncestors(instance);
    UpdateInstanceTree(instance, flags, deltaBits);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Compose the chain from the root down to this instance.
    // Retail: 0x06621f20
    void EngineComposeAncestors(EngineInstance* instance)
    {
        if (instance == nullptr || instance->Parent == nullptr)
            return;
        EngineComposeAncestors(instance->Parent);
        instance->ComposeWorld();
    }
} // namespace

// Attach a previously unparented subtree, update the root map and recompute its transforms.
// Retail: 0x06621f90
unsigned long DACOM_API CEngineObject::CreateJoint(InstanceIndex parentIndex,
                                                   InstanceIndex childIndex,
                                                     const unsigned long* payload)
{
    EngineInstance* parent = reinterpret_cast<EngineInstance*>(parentIndex);
    EngineInstance* child = reinterpret_cast<EngineInstance*>(childIndex);
    if (!IsValidInstance(parent))
        return 0;
    if (!IsValidInstance(child))
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "invalid instances.",
                                        parent, child));
        return 0;
    }
    if (child->Parent != nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "child already has a parent.\n",
                                        parent, child));
        return 0;
    }
    if ((long)child->ChildCount > 0)
        EraseRootInstance(child);
    parent->ConnectChild(child, payload);
    if (parent->ChildCount == 1 && parent->Parent == nullptr)
        InsertRootInstance(parent);
    UpdateInstance((InstanceIndex)child, 0, nullptr);
    return 1;
}

// The instance acted on is Child; Parent only feeds the messages.
// Retail: 0x06622140
unsigned long DACOM_API CEngineObject::DestroyJoint(InstanceIndex parentIndex,
                                                    InstanceIndex childIndex)
{
    EngineInstance* parent = reinterpret_cast<EngineInstance*>(parentIndex);
    EngineInstance* child = reinterpret_cast<EngineInstance*>(childIndex);
    if (!IsValidInstance(child))
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "child not found.",
                                        parent, child));
        return 0;
    }
    if (child->Parent == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "not connected.",
                                        parent, child));
        return 0;
    }
    EngineInstance* oldParent = child->Parent;
    oldParent->UnlinkChild(child);
    if (oldParent->ChildCount == 0 && oldParent->Parent == nullptr)
        EraseRootInstance(oldParent);
    if ((long)child->ChildCount > 0)
        InsertRootInstance(child);
    return 1;
}

// Helpers local to this file.
namespace
{
    // The instance-root map key: the instance pointer as a signed int, compared signed.
    long EngineInstanceKey(EngineInstance* instance)
    {
        return (long)((intptr_t)instance);
    }
} // namespace

// INVALID_INSTANCE starts the walk. Otherwise return the root following the given key.
// Retail: 0x066222a0
InstanceIndex DACOM_API CEngineObject::FindMappedInstance(InstanceIndex instanceIndex)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (instance == INVALID_INSTANCE)
    {
        if (m_Instances.empty())
            return (InstanceIndex)INVALID_INSTANCE;
        return m_Instances.begin()->first;
    }
    const long key = EngineInstanceKey(instance);
    EngineInstanceMap::iterator it;
    if (m_InstanceCacheValid != 0 && m_CachedInstance->first == key)
    {
        it = m_CachedInstance;
    }
    else
    {
        it = m_Instances.find(key);
        if (it != m_Instances.end())
        {
            m_CachedInstance = it;
            m_InstanceCacheValid = 1;
        }
    }
    if (it == m_Instances.end())
        return (InstanceIndex)INVALID_INSTANCE;
    ++it;
    if (it == m_Instances.end())
        return (InstanceIndex)INVALID_INSTANCE;
    return it->first;
}

EngineInstance* EngineInstance::Root()
{
    EngineInstance* root = this;
    while (root->Parent != nullptr)
        root = root->Parent;
    return root;
}

// Helpers local to this file.
namespace
{
    void CopyJointFloats(float* dest, const float* source, unsigned long count)
    {
        if (dest == nullptr || source == nullptr)
            return;
        unsigned long index = 0;
        while (index < count)
        {
            dest[index] = source[index];
            index += 1;
        }
    }
} // namespace

void EngineInstance::StoreJointState(unsigned long first, const float* values, unsigned long count)
{
    CopyJointFloats(JointState + first, values, count);
}

// Index zero selects the joint-specific values. Other indices return all seven floats.
// Retail: 0x066225b0
unsigned long DACOM_API CEngineObject::GetJointParams(InstanceIndex instanceIndex,
                                                      unsigned long index, float* out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance) || instance->Parent == nullptr || out == nullptr)
        return 0;
    if (index != 0)
    {
        CopyJointFloats(out, instance->JointState, 7);
        return 1;
    }

    const unsigned long type = instance->Relative.Type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        CopyJointFloats(out, instance->JointState, 1);
        return 1;
    }
    if (type == JOINT_TYPE_CYL)
    {
        CopyJointFloats(out, instance->JointState, 2);
        return 1;
    }
    if (type == JOINT_TYPE_SPHERE)
    {
        CopyJointFloats(out, instance->JointState + 3, 4);
        return 1;
    }
    if (type == JOINT_TYPE_TRANS)
    {
        CopyJointFloats(out, instance->JointState, 3);
        return 1;
    }
    if (type == JOINT_TYPE_LOOSE)
    {
        CopyJointFloats(out, instance->JointState, 7);
        return 1;
    }
    return 1;
}

// Index zero updates the joint's active parameters and marks the transform dirty.
// Other indices replace all seven values without clamping or marking the transform.
// Retail: 0x066226e0
unsigned long DACOM_API CEngineObject::SetJointParams(InstanceIndex instanceIndex,
                                                      unsigned long index,
                                                      const float* values)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(instanceIndex);
    if (!IsValidInstance(instance) || instance->Parent == nullptr || values == nullptr)
        return 0;
    if (index != 0)
    {
        // All 7 floats (the Loose case); only the Index == 0 path sets WorldDirty.
        instance->StoreJointState(0, values, 7);
        return 1;
    }

    instance->WorldDirty = 1;
    const unsigned long type = instance->Relative.Type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        const float input = values[0];
        const float minLimit = instance->Relative.Minimum;
        const float maxLimit = instance->Relative.Maximum;
        if (minLimit > input)
            instance->SetFirstJointState(minLimit);
        else if (maxLimit < input)
            instance->SetFirstJointState(maxLimit);
        else
            instance->SetFirstJointState(input);
        return 1;
    }
    if (type == JOINT_TYPE_CYL)
    {
        instance->StoreJointState(0, values, 2);
        return 1;
    }
    if (type == JOINT_TYPE_SPHERE)
    {
        instance->StoreJointState(3, values, 4);
        return 1;
    }
    if (type == JOINT_TYPE_TRANS)
    {
        instance->StoreJointState(0, values, 3);
        return 1;
    }
    if (type == JOINT_TYPE_LOOSE)
    {
        instance->StoreJointState(0, values, 7);
        return 1;
    }
    return 1;
}

void CEngineObject::ReportMissingPart(ArchetypeHandle* handle, const char* role, const char* part, int line)
{
    NameKey name;
    const char* archetype = GetArchetypeName(&name, (ArchetypeIndex)handle)->Name;
    char message[0x2000];
    _snprintf(message, sizeof(message), "Unable to find %s part '%s' in archetype '%s'",
              role, part, TextOrEmpty(archetype));
    FdumpAt(FDUMP_WARNING, __FILE__, line, message);
}

// Constraints can refer to later parts, so create every instance before linking any joints.
// Retail: 0x06622860
EngineInstance* CEngineObject::CreateInstanceTree(ArchetypeHandle* handle, IEngineInstance* callbacks)
{
    if (!IsValidArchetype(handle))
        return INVALID_INSTANCE;

    typedef std::map<unsigned long, EngineInstance*> PartInstanceMap;
    PartInstanceMap parts;
    for (ArchetypeChild& part : handle->Children)
    {
        EngineInstance* instance =
            reinterpret_cast<EngineInstance*>(CreateInstance((ArchetypeIndex)part.Handle, callbacks));
        if (instance == INVALID_INSTANCE)
            continue;

        instance->ParentArchetype = handle;
        instance->PartChild = &part;
        parts[part.CRC] = instance;
        AddRefHandle((ArchetypeIndex)handle);

        // Only the first successful part borrows the caller's transform.
        callbacks = nullptr;
    }

    EngineInstance* lastParent = nullptr;
    for (ConstraintRecord const& constraint : handle->Constraints)
    {
        if (constraint.ChildPart == nullptr || constraint.ParentPart == nullptr)
            continue;
        PartInstanceMap::iterator child = parts.find(constraint.ChildPart->CRC);
        if (child == parts.end())
        {
            ReportMissingPart(handle, "child", constraint.ChildPart->Name, __LINE__);
            continue;
        }
        PartInstanceMap::iterator parent = parts.find(constraint.ParentPart->CRC);
        if (parent == parts.end())
        {
            ReportMissingPart(handle, "parent", constraint.ParentPart->Name, __LINE__);
            continue;
        }

        lastParent = parent->second;
        if (!lastParent->ConnectChild(child->second, constraint.Payload))
            FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, "Unable to connect child to parent");
    }

    // Without a resolved joint, the part with the lowest CRC acts as the root.
    if (parts.empty())
        return INVALID_INSTANCE;
    EngineInstance* root = lastParent != nullptr ? lastParent->Root() : parts.begin()->second;
    InsertRootInstance(root);
    return root;
}

// The map insert with the pair {Instance, Instance}, then the cache update.
void CEngineObject::InsertRootInstance(EngineInstance* instance)
{
    EngineInstanceMap::iterator it =
        m_Instances.insert(EngineInstanceMap::value_type(EngineInstanceKey(instance), instance))
            .first;
    if (it != m_Instances.end())
    {
        m_CachedInstance = it;
        m_InstanceCacheValid = 1;
    }
}

// The erase, then the cache reset.
void CEngineObject::EraseRootInstance(EngineInstance* instance)
{
    const long key = EngineInstanceKey(instance);
    if (m_InstanceCacheValid != 0 && m_CachedInstance->first == key)
        m_InstanceCacheValid = 0;
    m_Instances.erase(key);
}

// Helpers local to this file.
namespace
{
    void CopyRelative3X3(Transform* dest, const EngineJointBlock* rel)
    {
        dest->rotation = rel->Orient;
    }

    void CopyRelativeTranslation(Transform* dest, const EngineJointBlock* rel)
    {
        dest->translation = rel->ChildPos;
    }

    void ApplyFixJoint(Transform* dest, const EngineJointBlock* rel)
    {
        CopyRelative3X3(dest, rel);
        CopyRelativeTranslation(dest, rel);
    }

    void AddVec3(Vector* dest, const float* a, const Vector* b)
    {
        dest->x = a[0] + b->x;
        dest->y = a[1] + b->y;
        dest->z = a[2] + b->z;
    }

    void ApplyTransJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        CopyRelative3X3(dest, rel);
        AddVec3(&dest->translation, jointState, &rel->ChildPos);
    }


    // The half-angle factor of the joint helpers below. They use only the 3DMathEngine's matrix
    // and quaternion helpers; there is no IK.
    const float JOINT_HALF_ANGLE = 0.5f;

    // Quaternion order is W, X, Y, Z; the float roundings are kept.
    void AxisAngleToQuat(Quaternion* outQuat, const Vector* axis, float angle)
    {
        const double half = (double)angle * (double)JOINT_HALF_ANGLE;
        const double sinValue = std::sin(half);
        const double x = axis->x;
        const double y = axis->y;
        const double z = axis->z;
        const double len = std::sqrt(x * x + y * y + z * z);
        const float k = (float)(sinValue / len);
        outQuat->w = (float)(std::cos(half));
        outQuat->x = (float)((double)k * x);
        outQuat->y = (float)((double)k * y);
        outQuat->z = (float)((double)k * z);
    }

    void SubVec3(Vector* dest, const Vector* a, const Vector* b)
    {
        dest->x = a->x - b->x;
        dest->y = a->y - b->y;
        dest->z = a->z - b->z;
    }

    // The 3DMathEngine every joint helper re-checks before each call.
    CI3DMathEngine* s_JointMath = nullptr;

    CI3DMathEngine* JointMath()
    {
        return MathEngineCached(s_JointMath);
    }

    // Rev / Sphere tail: T = parentPos - Dest 3x3 * childPos, float subtractions.
    void ApplyRestTranslation(Transform* dest, const EngineJointBlock* rel)
    {
        Vector rotated;
        JointMath()->TransformMatrix(rotated, dest->rotation, rel->ChildPos);
        SubVec3(&dest->translation, &rel->ParentPos, &rotated);
    }

    // Rev: the joint rotation multiplies on the LEFT of the rest 3x3.
    void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        Matrix rot;
        AxisAngleToQuat(&quat, &rel->Axis, jointState[0]);
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rot, rel->Orient);
        dest->rotation = product;
        ApplyRestTranslation(dest, rel);
    }

    // Preserve separate float rounding for Y/Z translation intermediates.
    void SlideTranslation(Vector* outT, const EngineJointBlock* rel, float slide, const Vector* v)
    {
        const double s = slide;
        const double ax = (double)rel->Axis.x * s;
        const float ty = (float)(s * (double)rel->Axis.y);
        const float tz = (float)(s * (double)rel->Axis.z);
        const float pz = (float)((double)tz + (double)rel->ParentPos.z);
        outT->x = (float)((ax + (double)rel->ParentPos.x) - (double)v->x);
        outT->y = (float)(((double)ty + (double)rel->ParentPos.y) - (double)v->y);
        outT->z = (float)((double)pz - (double)v->z);
    }

    // Slide along the axis while keeping the rest orientation.
    void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        CopyRelative3X3(dest, rel);
        Vector rotated;
        JointMath()->TransformMatrix(rotated, dest->rotation, rel->ChildPos);
        SlideTranslation(&dest->translation, rel, jointState[0], &rotated);
    }

    // Multiply the rest orientation on the right by the rotation from jointState[1].
    // The slide comes from jointState[0].
    void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        Matrix rot;
        AxisAngleToQuat(&quat, &rel->Axis, jointState[1]);
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rel->Orient, rot);
        dest->rotation = product;
        Vector rotated;
        JointMath()->TransformMatrix(rotated, dest->rotation, rel->ChildPos);
        SlideTranslation(&dest->translation, rel, jointState[0], &rotated);
    }

    // Rotate around the joint using the quaternion in jointState[3..6].
    void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        std::memcpy(&quat, jointState + 3, sizeof(quat));
        Matrix rot;
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rot, rel->Orient);
        dest->rotation = product;
        ApplyRestTranslation(dest, rel);
    }

    // Use jointState[3..6] for rotation and add jointState[0..2] to the child position.
    void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        std::memcpy(&quat, jointState + 3, sizeof(quat));
        Matrix rot;
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rot, rel->Orient);
        dest->rotation = product;
        AddVec3(&dest->translation, jointState, &rel->ChildPos);
    }
} // namespace

// Consume the dirty flag and rebuild the local transform for a recognized joint type.
// Retail: 0x06625560
unsigned long EngineInstance::ApplyJointToLocal(unsigned char force)
{
    if (WorldDirty == 0 && force == 0)
        return 0;
    WorldDirty = 0;
    const unsigned long type = Relative.Type;
    if (type == 0xFFFFFFFF)
        return 0;

    Transform* dest = &LocalTransform;
    const EngineJointBlock* rel = &Relative;
    const float* state = JointState;
    if (type == JOINT_TYPE_FIX)
        ApplyFixJoint(dest, rel);
    else if (type == JOINT_TYPE_PRIS)
        ApplyPrisJoint(dest, rel, state);
    else if (type == JOINT_TYPE_REV)
        ApplyRevJoint(dest, rel, state);
    else if (type == JOINT_TYPE_CYL)
        ApplyCylJoint(dest, rel, state);
    else if (type == JOINT_TYPE_SPHERE)
        ApplySphereJoint(dest, rel, state);
    else if (type == JOINT_TYPE_TRANS)
        ApplyTransJoint(dest, rel, state);
    else if (type == JOINT_TYPE_LOOSE)
        ApplyLooseJoint(dest, rel, state);
    else
        return 0;
    return 1;
}
