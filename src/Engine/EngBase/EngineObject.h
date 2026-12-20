// The archetype and instance tree of the Engine component: archetype children,
// constraints, handles, the free list, hardpoint records, instance transforms,
// EngineInstance and CEngineObject.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there.
//
// Retail: EngBase.dll, class EngineObject.

#pragma once

#include "EngBaseInternal.h"

// Caller name wrapper: the name text and its CRC; LookupArchetype reads the CRC.
using ArchetypeName = NameKey;

// Compound child value; its archetype handle is managed by the engine.
struct ArchetypeChild
{
    char Name[0x40];
    unsigned long CRC;
    struct ArchetypeHandle* Handle;
};

// An element of ArchetypeHandle::Constraints. The payload starts with the joint type; the rest
// is remapped from the UTF record (not linear).
struct ConstraintRecord
{
    ArchetypeChild* ChildPart;
    ArchetypeChild* ParentPart;
    unsigned long Payload[ENGINE_JOINT_PAYLOAD_DWORDS];  // 0x17, EngBase/EngBase.h
};

// Pooled archetype handle; destroy members before returning storage.
struct ArchetypeHandle
{
    std::string Name;
    unsigned long CRC;
    unsigned long RefCount;
    std::vector<ArchetypeChild> Children;
    std::vector<ConstraintRecord> Constraints;

    explicit ArchetypeHandle(const ArchetypeName* source);
    unsigned long AddRef(CEngineObject* engine);
    unsigned long Release(CEngineObject* engine);

    ArchetypeChild* FindChildByCRC(unsigned long crc);
};

// Archetype handles indexed by name CRC.
typedef std::map<unsigned long, ArchetypeHandle*> ArchetypeMap;

// Cached blocks are uninitialized; the first word links free entries.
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

// Root instances indexed by signed pointer keys.
typedef std::map<long, EngineInstance*> EngineInstanceMap;

// Owns a lowercase name and the hardpoint's 0x48-byte payload.
struct HardpointRecord
{
    unsigned long CRC;
    char* Name;
    HardpointInfo Data;

    HardpointRecord(unsigned long crc, char const* name);
    HardpointRecord(HardpointRecord const& other);
    ~HardpointRecord();
    HardpointRecord& operator=(HardpointRecord const& other) = delete;
};

// One list of records per archetype, in a map keyed by the archetype id (the destructor prints
// it with %d).
typedef std::list<HardpointRecord> HardpointList;
typedef std::map<long, HardpointList> HardpointMap;

// Engine-owned IEngineInstance; only m_InstanceFlags is initialized by the constructor.
struct CInstanceTransform : IEngineInstance
{
    CInstanceTransform() { m_InstanceFlags = 0; } // Every other member keeps the block's bytes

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
    Transform m_Xform;
    float m_Radius;
    Vector m_Center;
    unsigned long m_InstanceFlags;

public:
    void Free();
};

// One instance in the engine's instance tree: its parent and sibling links, children, local
// transform, joint, extent and the compound part it was created for.
struct EngineInstance
{
    unsigned long Flags;
    // Only INSTANCE_FLAG_OWNED_TRANSFORM permits the engine to free these callbacks.
    IEngineInstance* Callbacks;
    ArchetypeHandle* Archetype;
    ArchetypeHandle* ParentArchetype;  // Keeps PartChild alive even after the joint is detached.
    EngineInstance* Parent;
    EngineInstance* NextSibling;
    EngineInstance* PrevSibling;
    EngineInstance* FirstChild;
    EngineInstance* LastChild;
    unsigned long ChildCount;
    void* UserData;
    Transform LocalTransform;
    // ApplyJointToLocal applies it to LocalTransform.
    EngineJointBlock Relative;  // 0x17 dwords, EngBase/EngBase.h
    float JointState[7];
    unsigned char WorldDirty;
    float Extent;       // Cached subtree radius, -1 when invalidated.
    Vector ExtentVec;   // Sphere center in local coordinates.
    ArchetypeChild* PartChild;

private:
    unsigned long ApplyJointToLocal(unsigned char force);
    void InitInstanceMatrix();

public:

    // Copy count values into JointState starting at first.
    void StoreJointState(unsigned long first, const float* values, unsigned long count);
    void SetFirstJointState(float value) { JointState[0] = value; }

    // Read the instance's own bounding sphere through its callbacks.
    void GetOwnExtent(float* outExtent, Vector* outVec);
    unsigned char ConnectChild(EngineInstance* child, const unsigned long* payload);
    unsigned char InvalidateExtentChain(unsigned char fromThis);
    void SetExtentAndInvalidate(float extent, const Vector* center, unsigned char selfOnly);
    unsigned char UnlinkChild(EngineInstance* node);
    EngineInstance* Root();
    unsigned char ComposeWorld();
    void ComputeInstanceExtent(unsigned char recursive, float* outExtent, Vector* outVec);
    // The subtree sphere's radius and its centre in world space (EngineInstance.cpp).
    void WorldSphere(float* radius, float* world);
    EngineInstance* Init(ArchetypeHandle* handle);
};

// The invalid archetype and instance handles as record pointers.
ArchetypeHandle* const INVALID_ARCHETYPE = reinterpret_cast<ArchetypeHandle*>(INVALID_ARCHETYPE_INDEX);
EngineInstance* const INVALID_INSTANCE = reinterpret_cast<EngineInstance*>(INVALID_INSTANCE_INDEX);

// The record behind an id; null for the invalid id. An id is the record's address.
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

// The id of a record; a null record gives the id 0.
inline InstanceIndex ToIndex(const EngineInstance* instance)
{
    return (InstanceIndex)instance;
}

inline ArchetypeIndex ToIndex(const ArchetypeHandle* handle)
{
    return (ArchetypeIndex)handle;
}

// The pools of instances (EngineInstance.cpp), engine-owned transforms (InstanceTransform.cpp)
// and archetype handles (EngineArchetype.cpp). Each starts empty with a limit of 0x40 cached
// blocks.
extern EngBaseFreeList g_InstancePool;
extern EngBaseFreeList g_TransformPool;
extern EngBaseFreeList g_ArchetypeHandlePool;

// Packed 3x3 orientation followed by translation (12 floats). Defined in EngineObject.cpp.
extern Transform g_IdentityTransform;

// These checks only reject the two sentinel values. A pool slot can be reused after destruction.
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
    *dest = g_IdentityTransform;
}

// Engine component lists, archetype map and root-instance cache.
struct CEngineObject : IEngine
{
private:
    IDAComponent* m_SearchPath = nullptr;
    EngineInstanceMap m_Instances;
    ArchetypeMap m_Archetypes;
    unsigned char m_Initialized = 0;
    // The aggregated components in [Engine] order; the engine holds a reference to each.
    std::list<EngineComponentEntry> m_Components;
    // Their IEngineComponent facets, borrowed.
    std::list<EngineComponentEntry> m_EngineComponents;
    unsigned long m_RefCount = 1;

    // Call Function on every engine component, in list order.
    template<typename FunctionType>
    void ForEachEngineComponent(FunctionType function)
    {
        for (EngineComponentEntry& entry : m_EngineComponents)
            function(AsEngineComponent(entry.Object));
    }

    // The steps of LoadEngineComponents (EngineObject.cpp).
    void AggregateEngineSection(ICOManager* dacom, IProfileParser* parser, void* section,
                                IDAComponent* systemContainer);
    void InitializeAggregates();
    void CollectEngineComponents();

public:
    CEngineObject();
    ~CEngineObject();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API LoadEngineComponents(IDAComponent* systemContainer) override;
    unsigned long DACOM_API EnumerateEngineComponents(
        int(__cdecl* callback)(const char*, void*)) override;
    Genresult DACOM_API NotifyEngineComponents(void* deltaBits) override;
    Genresult DACOM_API SetSearchPath(const char* path) override;
    Genresult DACOM_API QuerySearchPath(char* dest, unsigned long maxChars) override;
    Genresult DACOM_API SetFilesystem(IDAComponent* newPath) override;
    Genresult DACOM_API GetSearchPath(IDAComponent** out) override;
    Genresult DACOM_API CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory) override;
    ArchetypeIndex DACOM_API CreateCompoundArchetype(NameKey* name) override;
    ArchetypeIndex DACOM_API CreateArchetypeHandle(NameKey* name, IFileSystem* fileSystem) override;
    ArchetypeIndex DACOM_API DuplicateArchetype(ArchetypeIndex archIn, NameKey* name) override;
    unsigned long DACOM_API AddRefHandle(ArchetypeIndex handle) override;
    unsigned long DACOM_API ReleaseHandle(ArchetypeIndex handle) override;
    NameKey* DACOM_API GetArchetypeName(NameKey* out, ArchetypeIndex handle) override;
    ArchetypeIndex DACOM_API FindArchetype(NameKey* name) override;
    Genresult DACOM_API QueryEngineComponent(ArchetypeIndex archetype, const char* iid,
                                             void** out) override;
    unsigned long DACOM_API IsCompoundArchetype(ArchetypeIndex handle) override;
    Genresult DACOM_API EnumerateArchetypeConstraints(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*),
        void* context) override;
    Genresult DACOM_API EnumerateArchetypeChildren(
        ArchetypeIndex handle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*),
        void* context) override;
    InstanceIndex DACOM_API CreateInstanceFromName(NameKey* name, IFileSystem* fileSystem,
                                             IEngineInstance* transform) override;
    InstanceIndex DACOM_API CreateInstance(ArchetypeIndex handle, IEngineInstance* transform) override;
    Genresult DACOM_API DestroyInstance(InstanceIndex instance) override;
    ArchetypeIndex DACOM_API GetInstanceArchetype(InstanceIndex instance) override;
    NameKey* DACOM_API GetInstanceName(NameKey* out, InstanceIndex instance) override;
    Genresult DACOM_API UpdateInstance(InstanceIndex instance, unsigned long flags,
                                       void* deltaBits) override;
    Genresult DACOM_API SetInstanceTransform(InstanceIndex instance, IEngineInstance* transform) override;
    Genresult DACOM_API GetInstanceTransformObject(InstanceIndex instance, IEngineInstance** out) override;
    Genresult DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    Genresult DACOM_API SetInstanceUserData(InstanceIndex instance, void* value) override;
    void* DACOM_API GetInstanceUserData(InstanceIndex instance) override;
    Genresult DACOM_API SetInstanceExtent(InstanceIndex instance, unsigned long flags, float extent,
                                          const Vector* vec) override;
    Genresult DACOM_API GetInstanceExtent(InstanceIndex instance, unsigned long flags, float* outExtent,
                                          Vector* outVec) override;
    void DACOM_API SetInstancePosition(InstanceIndex instance, const Vector* position) override;
    const Vector* DACOM_API GetInstancePosition(InstanceIndex instance) override;
    void DACOM_API SetInstanceOrientation(InstanceIndex instance, const Matrix* orient) override;
    const Matrix* DACOM_API GetInstanceOrientation(InstanceIndex instance) override;
    void DACOM_API SetInstanceMatrix(InstanceIndex instance, const Transform* matrix) override;
    const Transform* DACOM_API GetInstanceTransform(InstanceIndex instance) override;
    // Shared with NoOp43 and the hardpoint's UpdateInstance. Its purpose is not known.
    Genresult DACOM_API NoOp41(void* param1, void* param2) override;
    float* DACOM_API GetIdentityMatrix(void* param1) override;
    // Its purpose is not known.
    Genresult DACOM_API NoOp43(void* param1, void* param2) override;
    float* DACOM_API GetIdentityMatrix2(void* param1) override;
    void DACOM_API SetTransformUser(InstanceIndex instance, unsigned long user) override;
    unsigned long DACOM_API GetTransformUser(InstanceIndex instance) override;
    unsigned long DACOM_API CreateJoint(InstanceIndex parent, InstanceIndex child,
                                         const unsigned long* payload) override;
    unsigned long DACOM_API DestroyJoint(InstanceIndex parent, InstanceIndex child) override;
    EngineJointBlock* DACOM_API GetInstanceRelative(InstanceIndex instance) override;
    unsigned long DACOM_API SetJointParams(InstanceIndex instance, unsigned long index,
                                            const float* values) override;
    unsigned long DACOM_API GetJointParams(InstanceIndex instance, unsigned long index,
                                            float* out) override;
    InstanceIndex DACOM_API FindMappedInstance(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetInstanceParent(InstanceIndex instance) override;
    InstanceIndex DACOM_API GetRelatedInstance(InstanceIndex from, unsigned long flags, InstanceIndex cursor) override;
    InstanceIndex DACOM_API GetInstanceRoot(InstanceIndex instance) override;
    void* DACOM_API FindArchetypeChild(ArchetypeIndex handle, ArchetypeIndex childHandle) override;
    // Its purpose is not known.
    unsigned long DACOM_API RejectOperation(void* param1, void* param2) override;
    ArchetypeHandle* LookupArchetype(ArchetypeName* name);
    void DestroyInstanceBody(EngineInstance* instance);
    Genresult LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs, unsigned long findHandle,
                                  IFileSystem* parentFs, ArchetypeChild* child);
    Genresult ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs, IFileSystem* parentFs);
    EngineInstance* CreateInstanceTree(ArchetypeHandle* handle, IEngineInstance* callbacks);

private:
    void ReportMissingPart(ArchetypeHandle* handle, const char* role, const char* part, int line);
    void UpdateInstanceTree(EngineInstance* instance, unsigned long flags, void* deltaBits);

    // Steps shared by several methods.
    void ReplaceSearchPath(IDAComponent* newPath);
    void FanoutCreateArchetype(ArchetypeHandle* handle, IFileSystem* fileSystem);
    void FanoutDuplicateArchetype(ArchetypeHandle* newHandle, ArchetypeHandle* oldHandle);
    void FanoutUpdateInstance(EngineInstance* instance, void* deltaBits);
    EngineInstance* CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks);
    void InsertRootInstance(EngineInstance* instance);
    void EraseRootInstance(EngineInstance* instance);
};
