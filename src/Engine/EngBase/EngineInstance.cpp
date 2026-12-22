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

// An instance id is the address of a block of this pool.
EngBaseFreeList g_InstancePool = {sizeof(EngineInstance), nullptr, FREE_BLOCK_LIMIT, 0};

// Helpers local to this file.
namespace
{
    void EngineComposeAncestors(EngineInstance* instance);

    void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState);
    void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState);
    void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState);
    void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState);
    void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState);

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
    Extent = INVALID_EXTENT;
    WorldDirty = true;
    JointState.Quat.w = 1.0f;
    Relative.Type = JOINT_TYPE_NONE;
    InitInstanceMatrix();
    return this;
}

// Retail: 0x0661ec30
void EngineInstance::UnlinkChild(EngineInstance* node)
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
}

// Retail: 0x0661ec90
void EngineInstance::ConnectChild(EngineInstance* child, const EngineJointBlock* joint)
{
    child->WorldDirty = true;
    child->Relative = *joint;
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
    InvalidateExtentChain(true);
}

// With selfOnly the instance's own sphere changes, which invalidates its subtree sphere. Otherwise
// the cached subtree sphere changes, which invalidates only the spheres of the ancestors.
// Retail: 0x0661ece0
void EngineInstance::SetExtentAndInvalidate(float extent, const Vector* center, bool selfOnly)
{
    if (selfOnly)
    {
        Callbacks->SetCenteredRadius(ToIndex(this), extent, *center);
        InvalidateExtentChain(true);
        return;
    }
    this->Extent = extent;
    ExtentVec = *center;
    InvalidateExtentChain(false);
}

// Retail: 0x0661ed40
void EngineInstance::GetOwnExtent(float* outExtent, Vector* outVec)
{
    Callbacks->GetCenteredRadius(ToIndex(this), outExtent, outVec);
}

// Marks the cached spheres of the ancestors as invalid (-1), up to the first invalid one.
// Retail: 0x0661ed60
void EngineInstance::InvalidateExtentChain(bool fromThis)
{
    EngineInstance* cursor = this;
    if (!fromThis)
        cursor = cursor->Parent;
    while (cursor != nullptr)
    {
        if (BitCast<unsigned long>(cursor->Extent) == BitCast<unsigned long>(INVALID_EXTENT))
            break;
        cursor->Extent = INVALID_EXTENT;
        cursor = cursor->Parent;
    }
}

// Helpers local to this file.
namespace
{
    double ExtentDistance(const Vector& a, const Vector& b)
    {
        const double dx = (double)a.x - (double)b.x;
        const double dy = (double)a.y - (double)b.y;
        const double dz = (double)a.z - (double)b.z;
        return std::sqrt(dz * dz + dy * dy + dx * dx);
    }

    void IncludeSphereAxis(float& low, float& high, float center, float radius)
    {
        const float lo = center - radius;
        if (lo < low)
            low = lo;
        const float hi = center + radius;
        if (high < hi)
            high = hi;
    }
} // namespace

// The bounding sphere of the instance and its children in world space.
void EngineInstance::WorldSphere(float* radius, Vector& world)
{
    const Transform& xf = Callbacks->GetTransform(ToIndex(this));
    Vector local;
    ComputeInstanceExtent(true, radius, &local);
    world = TransformPoint(xf, local);
}

// The recursive result is cached in Extent.
// Retail: 0x0661ed90
void EngineInstance::ComputeInstanceExtent(bool recursive, float* outExtent,
                                            Vector* outVec)
{
    if (!recursive)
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

    const Transform* worldXf = &Callbacks->GetTransform(ToIndex(this));
    float ownR = 0.0f;
    Vector ownLocal;
    GetOwnExtent(&ownR, &ownLocal);
    Vector const ownWorld = TransformPoint(*worldXf, ownLocal);

    Vector minV = {ownWorld.x - ownR, ownWorld.y - ownR, ownWorld.z - ownR};
    Vector maxV = {ownWorld.x + ownR, ownWorld.y + ownR, ownWorld.z + ownR};

    EngineInstance* child = FirstChild;
    while (child != nullptr)
    {
        float childR = 0.0f;
        Vector childWorld;
        child->WorldSphere(&childR, childWorld);
        IncludeSphereAxis(minV.x, maxV.x, childWorld.x, childR);
        IncludeSphereAxis(minV.y, maxV.y, childWorld.y, childR);
        IncludeSphereAxis(minV.z, maxV.z, childWorld.z, childR);
        child = child->NextSibling;
    }

    Vector centerW = {(maxV.x + minV.x) * 0.5f, (maxV.y + minV.y) * 0.5f,
                      (maxV.z + minV.z) * 0.5f};
    const float spanZ = maxV.z - minV.z;
    const float spanY = maxV.y - minV.y;
    const float spanX = maxV.x - minV.x;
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
        float childR = 0.0f;
        Vector childWorld;
        child->WorldSphere(&childR, childWorld);
        const float childSphere =
            (float)(ExtentDistance(childWorld, centerW) + (double)childR);
        if (childSphere > radius)
            radius = childSphere;
        child = child->NextSibling;
    }

    Vector const localCenter = InverseTransformPoint(*worldXf, centerW);
    Extent = radius;
    ExtentVec = localCenter;
    *outExtent = radius;
    *outVec = localCenter;
}

// Helpers local to this file.
namespace
{
    // True when the change must also reach the instance's children.
    bool MarkInstanceWorldDirty(EngineInstance* instance)
    {
        return instance->Callbacks->JointChanged(ToIndex(instance)) != 0;
    }

    // Only branches whose callback asks for it are walked further.
    // Retail: 0x0661f210
    void EngineWalkDirtyChildren(EngineInstance* instance)
    {
        for (EngineInstance* child = instance->FirstChild; child != nullptr; child = child->NextSibling)
        {
            if (MarkInstanceWorldDirty(child))
                EngineWalkDirtyChildren(child);
        }
    }

} // namespace

// The world transform must be complete before the descendants are marked.
// Retail: 0x0661f250
bool EngineInstance::ComposeWorld()
{
    if (Parent == nullptr)
        return false;
    const bool applied = ApplyJointToLocal();
    const Transform& parentWorld = Parent->Callbacks->GetTransform(ToIndex(Parent));
    Transform copy = MultiplyTransforms(parentWorld, LocalTransform);
    Callbacks->SetTransform(ToIndex(this), copy);
    if (applied)
    {
        InvalidateExtentChain(true);
        if (MarkInstanceWorldDirty(this))
            EngineWalkDirtyChildren(this);
    }
    return false;
}

// Retail: 0x066215d0
InstanceIndex DACOM_API CEngineObject::CreateInstanceFromName(NameKey* nameKey,
                                                              IFileSystem* fileSystem,
                                                      IEngineInstance* transform)
{
    ArchetypeName* name = nameKey;
    ArchetypeIndex handle = CreateArchetypeHandle(name, fileSystem);
    if (handle == INVALID_ARCHETYPE_INDEX)
        return INVALID_INSTANCE_INDEX;
    InstanceIndex instance = CreateInstance(handle, transform);
    ReleaseHandle(handle);
    return instance;
}

// Holds its own reference to the archetype. Only compound roots join the update list.
EngineInstance* CEngineObject::CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks)
{
    AddRefHandle(ToIndex(handle));
    EngineInstance* instance = AllocEngineInstance(handle);
    SetInstanceTransform(ToIndex(instance), callbacks);
    ForEachEngineComponent([&](IEngineComponent* component)
    { component->CreateInstance(ToIndex(instance), ToIndex(handle)); });
    instance->Callbacks->CreateInstance(ToIndex(instance));
    return instance;
}

// A compound root gets a second creation callback when all its joints are in place.
// Retail: 0x06621630
InstanceIndex DACOM_API CEngineObject::CreateInstance(ArchetypeIndex archetypeIndex,
                                                      IEngineInstance* transform)
{
    ArchetypeHandle* handle = ArchetypeFromIndex(archetypeIndex);
    if (handle == nullptr)
        return INVALID_INSTANCE_INDEX;
    if (handle->Children.empty())
        return ToIndex(CreateLeafInstance(handle, transform));

    EngineInstance* root = CreateInstanceTree(handle, transform);
    if (root != INVALID_INSTANCE)
        root->Callbacks->CreateInstance(ToIndex(root));
    return ToIndex(root);
}

// The children are destroyed first. The callback runs while the instance is still linked.
// Retail: 0x06621710
void CEngineObject::DestroyInstanceBody(EngineInstance* instance)
{
    while (instance->FirstChild != nullptr)
        DestroyInstanceBody(instance->FirstChild);
    instance->Callbacks->DestroyInstance(ToIndex(instance));
    if (instance->Parent != nullptr)
        instance->Parent->UnlinkChild(instance);
    ForEachEngineComponent([&](IEngineComponent* component)
    { component->DestroyInstance(ToIndex(instance)); });
    if ((instance->Flags & INSTANCE_FLAG_OWNED_TRANSFORM) != 0 && instance->Callbacks != nullptr)
        static_cast<CInstanceTransform*>(instance->Callbacks)->Free();
    instance->Callbacks = nullptr;
    EraseRootInstance(instance);
    ReleaseHandle(ToIndex(instance->Archetype));
    if (instance->ParentArchetype != nullptr)
        ReleaseHandle(ToIndex(instance->ParentArchetype));
    g_InstancePool.Free(instance);
}

// Returns the id itself when there is no instance.
// Retail: 0x06621830
Genresult DACOM_API CEngineObject::DestroyInstance(InstanceIndex instanceIndex)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return (Genresult)instanceIndex;
    // A second destroy is noticed only until the pool reuses the block.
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

void CEngineObject::FanoutUpdateInstance(EngineInstance* instance, float deltaSeconds)
{
    ForEachEngineComponent([&](IEngineComponent* component)
    { component->UpdateInstance(ToIndex(instance), deltaSeconds); });
}

// Components see the updated parent before its children get their world transforms.
// Retail: 0x06621ea0
void CEngineObject::UpdateInstanceTree(EngineInstance* instance, unsigned long flags,
                                       float deltaSeconds)
{
    if ((flags & INSTANCE_UPDATE_COMPONENTS) != 0)
        FanoutUpdateInstance(instance, deltaSeconds);
    if ((flags & INSTANCE_UPDATE_SELF_ONLY) != 0)
        return;
    EngineInstance* child = instance->FirstChild;
    while (child != nullptr)
    {
        // The descendants are updated also when the ancestors are not.
        child->ComposeWorld();
        UpdateInstanceTree(child, flags, deltaSeconds);
        child = child->NextSibling;
    }
}

// Every component is notified before the transforms of any instance are computed.
// Retail: 0x06621de0
Genresult DACOM_API CEngineObject::NotifyEngineComponents(float deltaSeconds)
{
    ForEachEngineComponent([&](IEngineComponent* component)
    { component->Notify(deltaSeconds); });
    for (EngineInstanceMap::iterator it = m_Instances.begin(); it != m_Instances.end();
         ++it)
        UpdateInstanceTree(it->second, 0, 0.0f);
    return GR_OK;
}

// Retail: 0x06621e60
Genresult DACOM_API CEngineObject::UpdateInstance(InstanceIndex instanceIndex, unsigned long flags,
                                                  float deltaSeconds)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr)
        return GR_OK;
    if ((flags & INSTANCE_UPDATE_SKIP_ANCESTORS) == 0)
        EngineComposeAncestors(instance);
    UpdateInstanceTree(instance, flags, deltaSeconds);
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06621f20
    void EngineComposeAncestors(EngineInstance* instance)
    {
        if (instance == nullptr || instance->Parent == nullptr)
            return;
        EngineComposeAncestors(instance->Parent);
        instance->ComposeWorld();
    }
} // namespace

// The child must be a root. It leaves the root map, and its subtree gets new transforms.
// Retail: 0x06621f90
bool DACOM_API CEngineObject::CreateJoint(InstanceIndex parentIndex,
                                          InstanceIndex childIndex,
                                          const EngineJointBlock* joint)
{
    EngineInstance* parent = InstanceFromIndex(parentIndex);
    EngineInstance* child = InstanceFromIndex(childIndex);
    if (parent == nullptr)
        return false;
    if (child == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "invalid instances.",
                                        parent, child));
        return false;
    }
    if (child->Parent != nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "child already has a parent.\n",
                                        parent, child));
        return false;
    }
    if ((long)child->ChildCount > 0)
        EraseRootInstance(child);
    parent->ConnectChild(child, joint);
    if (parent->ChildCount == 1 && parent->Parent == nullptr)
        InsertRootInstance(parent);
    UpdateInstance(ToIndex(child), 0, 0.0f);
    return true;
}

// Retail: 0x06622140
bool DACOM_API CEngineObject::DestroyJoint(InstanceIndex parentIndex,
                                           InstanceIndex childIndex)
{
    EngineInstance* parent = InstanceFromIndex(parentIndex);
    EngineInstance* child = InstanceFromIndex(childIndex);
    if (child == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "child not found.",
                                        parent, child));
        return false;
    }
    if (child->Parent == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                FormatFdumpText(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "not connected.",
                                        parent, child));
        return false;
    }
    EngineInstance* oldParent = child->Parent;
    oldParent->UnlinkChild(child);
    if (oldParent->ChildCount == 0 && oldParent->Parent == nullptr)
        EraseRootInstance(oldParent);
    if ((long)child->ChildCount > 0)
        InsertRootInstance(child);
    return true;
}

// Helpers local to this file.
namespace
{
    // The root map sorts by this signed key.
    long EngineInstanceKey(EngineInstance* instance)
    {
        return (long)((intptr_t)instance);
    }
} // namespace

// INVALID_INSTANCE returns the first root, any other id the root after it.
// Retail: 0x066222a0
InstanceIndex DACOM_API CEngineObject::FindMappedInstance(InstanceIndex instanceIndex)
{
    if (instanceIndex == INVALID_INSTANCE_INDEX)
    {
        if (m_Instances.empty())
            return INVALID_INSTANCE_INDEX;
        return m_Instances.begin()->first;
    }
    EngineInstanceMap::iterator it =
        m_Instances.find(EngineInstanceKey(InstanceFromIndex(instanceIndex)));
    if (it == m_Instances.end())
        return INVALID_INSTANCE_INDEX;
    ++it;
    if (it == m_Instances.end())
        return INVALID_INSTANCE_INDEX;
    return it->first;
}

EngineInstance* EngineInstance::Root()
{
    EngineInstance* root = this;
    while (root->Parent != nullptr)
        root = root->Parent;
    return root;
}

// Index 0 returns the values the joint type uses, any other index all seven floats.
// Retail: 0x066225b0
bool DACOM_API CEngineObject::GetJointParams(InstanceIndex instanceIndex,
                                             unsigned long index, float* out)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr || instance->Parent == nullptr || out == nullptr)
        return false;
    if (index != 0)
    {
        std::memmove(out, &instance->JointState, sizeof(instance->JointState));
        return true;
    }

    const JointStateRange range = JointStateOf(instance->Relative.Type);
    if (range.First == JOINT_QUAT_OFFSET)
        std::memmove(out, &instance->JointState.Quat, sizeof(Quaternion));
    else if (range.Count != 0)
        std::memmove(out, &instance->JointState, range.Count * sizeof(float));
    return true;
}

// Index 0 sets the values the joint type uses, within the joint's limits, and marks the transform
// as changed. Any other index replaces all seven values without limits and without the mark.
// Retail: 0x066226e0
bool DACOM_API CEngineObject::SetJointParams(InstanceIndex instanceIndex,
                                             unsigned long index,
                                             const float* values)
{
    EngineInstance* instance = InstanceFromIndex(instanceIndex);
    if (instance == nullptr || instance->Parent == nullptr || values == nullptr)
        return false;
    if (index != 0)
    {
        std::memmove(&instance->JointState, values, sizeof(instance->JointState));
        return true;
    }

    instance->WorldDirty = true;
    const unsigned long type = instance->Relative.Type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        const float input = values[0];
        const float minLimit = instance->Relative.Minimum;
        const float maxLimit = instance->Relative.Maximum;
        if (minLimit > input)
            instance->JointState.Pos.x = minLimit;
        else if (maxLimit < input)
            instance->JointState.Pos.x = maxLimit;
        else
            instance->JointState.Pos.x = input;
        return true;
    }
    const JointStateRange range = JointStateOf(type);
    if (range.First == JOINT_QUAT_OFFSET)
        std::memmove(&instance->JointState.Quat, values, sizeof(Quaternion));
    else if (range.Count != 0)
        std::memmove(&instance->JointState, values, range.Count * sizeof(float));
    return true;
}

void CEngineObject::ReportMissingPart(ArchetypeHandle* handle, const char* role, const char* part, int line)
{
    NameKey name;
    const char* archetype = GetArchetypeName(&name, ToIndex(handle))->Name;
    char message[0x2000];
    _snprintf(message, sizeof(message), "Unable to find %s part '%s' in archetype '%s'",
              role, part, TextOrEmpty(archetype));
    FdumpAt(FDUMP_WARNING, __FILE__, line, message);
}

// Constraints can name later parts, so every instance exists before the first joint.
// Retail: 0x06622860
EngineInstance* CEngineObject::CreateInstanceTree(ArchetypeHandle* handle, IEngineInstance* callbacks)
{
    if (!IsValidArchetype(handle))
        return INVALID_INSTANCE;

    typedef std::map<unsigned long, EngineInstance*> PartInstanceMap;
    PartInstanceMap parts;
    for (ArchetypeChild& part : handle->Children)
    {
        const InstanceIndex created = CreateInstance(ToIndex(part.Handle), callbacks);
        if (created == INVALID_INSTANCE_INDEX)
            continue;
        EngineInstance* instance = InstanceFromIndex(created);

        instance->ParentArchetype = handle;
        instance->PartChild = &part;
        parts[part.CRC] = instance;
        AddRefHandle(ToIndex(handle));

        // Only the first part that is created uses the caller's transform.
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
        lastParent->ConnectChild(child->second, &constraint.Joint);
    }

    // Without a joint, the part with the lowest CRC is the root.
    if (parts.empty())
        return INVALID_INSTANCE;
    EngineInstance* root = lastParent != nullptr ? lastParent->Root() : parts.begin()->second;
    InsertRootInstance(root);
    return root;
}

void CEngineObject::InsertRootInstance(EngineInstance* instance)
{
    m_Instances.insert(EngineInstanceMap::value_type(EngineInstanceKey(instance), instance));
}

void CEngineObject::EraseRootInstance(EngineInstance* instance)
{
    m_Instances.erase(EngineInstanceKey(instance));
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

    void AddVec3(Vector* dest, const Vector& a, const Vector& b)
    {
        dest->x = a.x + b.x;
        dest->y = a.y + b.y;
        dest->z = a.z + b.z;
    }

    void ApplyTransJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState)
    {
        CopyRelative3X3(dest, rel);
        AddVec3(&dest->translation, jointState.Pos, rel->ChildPos);
    }


    const float JOINT_HALF_ANGLE = 0.5f;

    // The rounding to float decides the last bit of the joint transform.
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

    void ApplyRestTranslation(Transform* dest, const EngineJointBlock* rel)
    {
        Vector rotated = RotateVector(dest->rotation, rel->ChildPos);
        SubVec3(&dest->translation, &rel->ParentPos, &rotated);
    }

    // The joint rotation is applied after the rest orientation.
    void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState)
    {
        Quaternion quat;
        AxisAngleToQuat(&quat, &rel->Axis, jointState.Pos.x);
        Matrix const rot = QuaternionToMatrix(quat);
        dest->rotation = MultiplyMatrices(rot, rel->Orient);
        ApplyRestTranslation(dest, rel);
    }

    // The rounding of y and z to float decides the last bit of the translation.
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

    // The part keeps its rest orientation.
    void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState)
    {
        CopyRelative3X3(dest, rel);
        Vector rotated = RotateVector(dest->rotation, rel->ChildPos);
        SlideTranslation(&dest->translation, rel, jointState.Pos.x, &rotated);
    }

    // The slide is in x and the angle in y of the joint state.
    void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState)
    {
        Quaternion quat;
        AxisAngleToQuat(&quat, &rel->Axis, jointState.Pos.y);
        Matrix const rot = QuaternionToMatrix(quat);
        dest->rotation = MultiplyMatrices(rel->Orient, rot);
        Vector rotated = RotateVector(dest->rotation, rel->ChildPos);
        SlideTranslation(&dest->translation, rel, jointState.Pos.x, &rotated);
    }

    void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState)
    {
        Matrix const rot = QuaternionToMatrix(jointState.Quat);
        dest->rotation = MultiplyMatrices(rot, rel->Orient);
        ApplyRestTranslation(dest, rel);
    }

    void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const PosQuatSample& jointState)
    {
        Matrix const rot = QuaternionToMatrix(jointState.Quat);
        dest->rotation = MultiplyMatrices(rot, rel->Orient);
        AddVec3(&dest->translation, jointState.Pos, rel->ChildPos);
    }
} // namespace

// Retail: 0x06625560
bool EngineInstance::ApplyJointToLocal()
{
    if (!WorldDirty)
        return false;
    WorldDirty = false;
    const unsigned long type = Relative.Type;
    if (type == JOINT_TYPE_NONE)
        return false;

    Transform* dest = &LocalTransform;
    const EngineJointBlock* rel = &Relative;
    const PosQuatSample& state = JointState;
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
        return false;
    return true;
}
