// The archetype and instance tree of the Engine component: archetype children,
// constraints, handles, the free list, hardpoint records, instance transforms,
// EngineInstance and CEngineObject.
//
// Not standalone: it relies on the types and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class EngineObject.

#pragma once

#include "EngBaseInternal.h"

// A part of a compound archetype. The engine manages the reference to Handle.
struct ArchetypeChild
{
    char Name[0x40];
    unsigned long CRC;
    struct ArchetypeHandle* Handle;
};

// A joint between two parts, read from their Cons record.
struct ConstraintRecord
{
    ArchetypeChild* ChildPart;
    ArchetypeChild* ParentPart;
    EngineJointBlock Joint;
};

// Lives in a block of g_ArchetypeHandlePool.
struct ArchetypeHandle
{
    std::string Name;
    unsigned long CRC;
    unsigned long RefCount;
    std::vector<ArchetypeChild> Children;
    std::vector<ConstraintRecord> Constraints;

    explicit ArchetypeHandle(const NameKey* source);
    unsigned long AddRef(CEngineObject* engine);
    unsigned long Release(CEngineObject* engine);

    ArchetypeChild* FindChildByCRC(unsigned long crc);
};

// The key is the CRC of the name.
typedef std::map<unsigned long, ArchetypeHandle*> ArchetypeMap;

// Free blocks are linked through their first word. A block's contents are not cleared.
struct EngBaseFreeList
{
    unsigned long ElementSize;
    void* FreeHead;
    long FreeLimit;
    long FreeCount;
    void* Alloc();
    void Free(void* element);
    void Drain();
};

struct EngineInstance;

// The key is the instance's address as a signed number.
typedef std::map<long, EngineInstance*> EngineInstanceMap;

struct HardpointRecord
{
    unsigned long CRC;
    std::string Name; // in lower case
    HardpointInfo Data;

    HardpointRecord(unsigned long crc, char const* name);
};

// The key is the archetype id.
typedef std::list<HardpointRecord> HardpointList;
typedef std::map<long, HardpointList> HardpointMap;

// The transform of an instance whose creator does not supply one.
struct CInstanceTransform : IEngineInstance
{
    void DACOM_API InitializeInstance(long inst) override;
    void DACOM_API CreateInstance(long inst) override;
    void DACOM_API DestroyInstance(long inst) override;
    void DACOM_API SetPosition(long inst, Vector const& pos) override;
    Vector const& DACOM_API GetPosition(long inst) const override;
    void DACOM_API SetOrientation(long inst, Matrix const& orient) override;
    Matrix const& DACOM_API GetOrientation(long inst) const override;
    void DACOM_API SetTransform(long inst, Transform const& newXform) override;
    Transform const& DACOM_API GetTransform(long inst) const override;
    void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                       Vector* outCenter) const override;
    void DACOM_API SetCenteredRadius(long inst, float newRadius,
                                       Vector const& newCenter) override;
    void DACOM_API SetInstanceFlags(long inst, unsigned long flags) override;
    unsigned long DACOM_API GetInstanceFlags(long inst) const override;
    bool DACOM_API JointChanged(long inst) override;

private:
    // InitializeInstance sets the transform, the radius and the centre.
    Transform m_Xform = {};
    float m_Radius = 0.0f;
    Vector m_Center = {};
    unsigned long m_InstanceFlags = 0;

public:
    void Free();
};

struct EngineInstance
{
    unsigned long Flags;
    // The engine frees them only with INSTANCE_FLAG_OWNED_TRANSFORM.
    IEngineInstance* Callbacks;
    ArchetypeHandle* Archetype;
    ArchetypeHandle* ParentArchetype;  // with a reference; keeps PartChild valid
    EngineInstance* Parent;
    EngineInstance* NextSibling;
    EngineInstance* PrevSibling;
    EngineInstance* FirstChild;
    EngineInstance* LastChild;
    unsigned long ChildCount;
    void* UserData;
    Transform LocalTransform;
    EngineJointBlock Relative;
    PosQuatSample JointState;
    bool WorldDirty;
    float Extent;       // cached subtree radius, -1 when invalid
    Vector ExtentVec;   // centre of the subtree sphere in local coordinates
    ArchetypeChild* PartChild;

private:
    bool ApplyJointToLocal();
    void InitInstanceMatrix();

public:

    // The instance's own bounding sphere.
    void GetOwnExtent(float* outExtent, Vector* outVec);
    void ConnectChild(EngineInstance* child, const EngineJointBlock* joint);
    void InvalidateExtentChain(bool fromThis);
    void SetExtentAndInvalidate(float extent, const Vector* center, bool selfOnly);
    void UnlinkChild(EngineInstance* node);
    EngineInstance* Root();
    bool ComposeWorld();
    void ComputeInstanceExtent(bool recursive, float* outExtent, Vector* outVec);
    // The subtree's bounding sphere in world space.
    void WorldSphere(float* radius, Vector& world);
    EngineInstance* Init(ArchetypeHandle* handle);
};

ArchetypeHandle* const INVALID_ARCHETYPE = reinterpret_cast<ArchetypeHandle*>(INVALID_ARCHETYPE_INDEX);
EngineInstance* const INVALID_INSTANCE = reinterpret_cast<EngineInstance*>(INVALID_INSTANCE_INDEX);

// Null for the invalid id. An id is the record's address.
inline EngineInstance* InstanceFromIndex(InstanceIndex index)
{
    if (index == INVALID_INSTANCE_INDEX)
        return nullptr;
    return reinterpret_cast<EngineInstance*>(index);
}

inline ArchetypeHandle* ArchetypeFromIndex(ArchetypeIndex index)
{
    if (index == INVALID_ARCHETYPE_INDEX)
        return nullptr;
    return reinterpret_cast<ArchetypeHandle*>(index);
}

inline InstanceIndex ToIndex(const EngineInstance* instance)
{
    return (InstanceIndex)instance;
}

inline ArchetypeIndex ToIndex(const ArchetypeHandle* handle)
{
    return (ArchetypeIndex)handle;
}

extern EngBaseFreeList g_InstancePool;
extern EngBaseFreeList g_TransformPool;
extern EngBaseFreeList g_ArchetypeHandlePool;

// The block of a destroyed instance can be in use again, which these tests do not notice.
inline bool IsValidInstance(EngineInstance const* instance)
{
    return instance != INVALID_INSTANCE && instance != nullptr;
}

inline bool IsValidArchetype(ArchetypeHandle const* handle)
{
    return handle != INVALID_ARCHETYPE && handle != nullptr;
}

inline void InitIdentity3X4(Transform* dest)
{
    *dest = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f), {0.0f, 0.0f, 0.0f}};
}

// Engine component lists, archetype map and root-instance cache.
struct CEngineObject : CCountedComponent<CEngineObject, IEngine>
{
private:
    IDAComponent* m_SearchPath = nullptr;
    EngineInstanceMap m_Instances;
    ArchetypeMap m_Archetypes;
    bool m_Initialized = false;
    // In the order of [Engine], each with a reference.
    std::list<EngineComponentEntry> m_Components;
    // The components that have an IEngineComponent facet; borrowed.
    std::list<EngineComponentEntry> m_EngineComponents;

    template<typename FunctionType>
    void ForEachEngineComponent(FunctionType function)
    {
        for (EngineComponentEntry& entry : m_EngineComponents)
            function(AsEngineComponent(entry.Object));
    }

    void AggregateEngineSection(ICOManager* dacom, IProfileParser* parser, void* section,
                                IDAComponent* systemContainer);
    void InitializeAggregates();
    void CollectEngineComponents();

public:
    CEngineObject();
    ~CEngineObject();

    // The engine's own interface, IEngine.
    IDAComponent* FindInterface(const char* iid);

    // The engine's own interface, then those of the aggregated components.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) override;
    unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) override;
    Genresult DACOM_API NotifyEngineComponents(float deltaSeconds) override;
    Genresult DACOM_API SetSearchPath(const char* path) override;
    Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) override;
    Genresult DACOM_API SetFilesystem(IDAComponent* newPath) override;
    Genresult DACOM_API GetSearchPath(IDAComponent** out) const override;
    Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory) override;
    ArchetypeIndex DACOM_API CreateCompoundArchetype(NameKey const* name) override;
    ArchetypeIndex DACOM_API CreateArchetypeHandle(NameKey const* name, IFileSystem* fileSystem) override;
    ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn, NameKey const* name) override;
    unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) override;
    unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) override;
    NameKey* DACOM_API GetArchetypeName(NameKey* out, ArchetypeIndex handle) override;
    ArchetypeIndex DACOM_API FindArchetype(NameKey const* name) override;
    Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                             void** out) override;
    bool DACOM_API IsCompoundArchetype(ArchetypeIndex handle) const override;
    Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle, ConstraintEnumProc callback, void* context) override;
    Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) override;
    InstanceIndex DACOM_API CreateInstanceFromName(NameKey const* name, IFileSystem* fileSystem,
                                             IEngineInstance* transform) override;
    InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle, IEngineInstance* transform) override;
    Genresult DACOM_API DestroyInstance(InstanceIndex instance) override;
    ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) override;
    NameKey* DACOM_API GetInstanceName(NameKey* out, InstanceIndex instance) override;
    Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags,
                                       float deltaSeconds) override;
    Genresult DACOM_API SetInstanceTransform(InstanceIndex instance, IEngineInstance* transform) override;
    Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance, IEngineInstance** out) const override;
    Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    Genresult DACOM_API SetInstanceUserData(InstanceIndex instance, void* value) override;
    void* DACOM_API GetInstanceUserData(InstanceIndex instance) const override;
    Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags, float extent,
                                          const Vector* vec) override;
    Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags, float* outExtent,
                                          Vector* outVec) override;
    void DACOM_API SetInstancePosition(InstanceIndex instance, const Vector* position) override;
    const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) const override;
    void DACOM_API SetInstanceOrientation(InstanceIndex instance, const Matrix* orient) override;
    const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) const override;
    void DACOM_API SetInstanceMatrix(InstanceIndex instance, const Transform* matrix) override;
    const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) const override;
    float* DACOM_API GetIdentityMatrix(void* unused) const override;
    float* DACOM_API GetIdentityMatrix2(void* unused) const override;
    void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) override;
    unsigned long DACOM_API GetTransformUser(InstanceIndex instance) const override;
    bool DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                               const EngineJointBlock* joint) override;
    bool DACOM_API DestroyJoint(InstanceIndex parent, InstanceIndex child) override;
    EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) override;
    bool DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                  const float* values) override;
    bool DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                  float* out) override;
    InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) const override;
    InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags,
                                               InstanceIndex cursor) const override;
    InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) override;
    const char* DACOM_API FindArchetypeChild(ArchetypeIndex handle, ArchetypeIndex childHandle) const override;
    ArchetypeHandle* LookupArchetype(NameKey const* name);
    void DestroyInstanceBody(EngineInstance* instance);
    Genresult LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs, unsigned long findHandle,
                                  IFileSystem* parentFs, ArchetypeChild* child);
    Genresult ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs, IFileSystem* parentFs);
    EngineInstance* CreateInstanceTree(ArchetypeHandle* handle, IEngineInstance* callbacks);

private:
    void ReportMissingPart(ArchetypeHandle const* handle, const char* role, const char* part, int line);
    void UpdateInstanceTree(EngineInstance const* instance, unsigned long flags, float deltaSeconds);

    void ReplaceSearchPath(IDAComponent* newPath);
    void FanoutCreateArchetype(ArchetypeHandle const* handle, IFileSystem* fileSystem);
    void FanoutDuplicateArchetype(ArchetypeHandle const* newHandle, ArchetypeHandle const* oldHandle);
    void FanoutUpdateInstance(EngineInstance const* instance, float deltaSeconds);
    EngineInstance* CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks);
    void InsertRootInstance(EngineInstance* instance);
    void EraseRootInstance(EngineInstance const* instance);
};
