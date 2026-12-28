// The declarations that the sources of the deformable characters share. CDeformable is the
// component of the engine, CDeformInstance a character.
//
// Retail: Deformable2.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/DacomComponentFactory.h"
#include "ReadFile/ReadFile.h"
#include "DeformFile.h"
#include "X86Math/X86Math.h"
#include "LuaProfile/LuaProfile.h"
#include "EngBase/EngBase.h"
#include "Deformable2/IDeformable.h"
#include "Render/IRenderPipeline.h"
#include "Render/IMaterial.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include <cstddef>
#include <list>
#include <vector>

// The component answers to these names and to the ones with a version.
static const char* const IID_DEFORMABLE_SHORT = "IDeformable";
static const char* const IID_ENGINE_COMPONENT_SHORT = "IEngineComponent";
static const char* const DEFORMABLE_COMPONENT_NAME = "Deformable";
static const char* const DEFORMABLE_SECTION = "Deformable";
static const char* const DEFORM_RATE_KEY = "DeformRate";
static const char EYE_MATERIAL_NAME[] = "EyeMaterial";
static const char* const EYE_MATERIAL_PATTERN = "^eye*";

static const int MAX_BONE_COUNT = 150;

struct UVDeformBinding;

// Triangles with the same material.
struct FaceGroup
{
    IMaterial* Material = nullptr;
    UVDeformBinding* UVBinding = nullptr;
    // The smallest and the largest vertex of the group. Indices counts from IndexMin.
    unsigned long IndexMin = 0;
    unsigned long IndexMax = 0;
    std::vector<unsigned short> Indices; // three for each triangle
    int UVBoneIndex = -1;                // row of m_UVDeform, or -1

    int Draw(MaterialSubmitContext* context, int startIndex);
};

// How a bone moves the texture coordinates of an eye.
struct UVDeformRecord
{
    int BoneID;
    int VertexCount;
    float PlaneDistance;
    float BoneXToU;
    float BoneYToV;
    float MinDu;
    float MaxDu;
    float MinDv;
    float MaxDv;
};

class CBoneRuntime;

// What the draw passes to an EyeMaterial, as MaterialSubmitContext::MaterialContext.
struct UVDeformBinding
{
    UVDeformRecord* Record;
    CBoneRuntime* Bone;
    // Counts the eyes that were moved.
    unsigned long EyeUVTransformCount;
};

// How much a bone moves a vertex.
struct SkinPair
{
    int BoneID;
    float Weight;
};

struct SkinVertex
{
    int BoneCount;
    const SkinPair* Pairs; // in m_SkinPairs
};

enum DeformPartFlag
{
    DEFORM_PART_LOD_CHANGED = 0x1, // the vertex and the index buffer are out of date
    DEFORM_PART_SKIN_STALE = 0x2,  // the vertex buffer is out of date
};

struct DeformPart;
class FLODHolder;

struct DeformVBDesc;
struct DeformIBDesc;
struct ICamera;

struct MeshUV
{
    float U;
    float V;
};

struct DeformVertex
{
    Vector Position;
    Vector Normal;
};

// The layout of D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1.
struct DeformBufferVertex
{
    Vector Position;
    Vector Normal;
    float U;
    float V;
};
static_assert(sizeof(DeformBufferVertex) == 32, "the Direct3D vertex layout");

class CDeformMesh
{
private:
    int m_RefCount;
    unsigned long m_NameCRC;

public:
    explicit CDeformMesh(const char* name);
    virtual int GetIndexCount() const;
    virtual int GetVertexCapacity() const;
    virtual bool FillIndexBuffer(DeformIBDesc* ib);
    // force also skins the bones that did not move.
    virtual bool Skin(FLODHolder* holder, DeformVBDesc* vb, bool force);
    virtual bool GetBoundSphere(float* outRadius, Vector* outCenter);
    virtual bool Draw(ICamera* camera, DeformPart* part) = 0;
    // False for a mesh that was loaded for a skeleton with another number of bones.
    virtual bool FitsSkeleton(const FLODHolder* holder) const;
    virtual ~CDeformMesh();

    void AddRef();

    int Release();
};

// A mesh from a .dfm file.
class CMeshArchetype : public CDeformMesh
{
public:
    explicit CMeshArchetype(const char* name);
    ~CMeshArchetype() override;
    int GetIndexCount() const override;
    int GetVertexCapacity() const override;
    bool FillIndexBuffer(DeformIBDesc* ib) override;
    bool Skin(FLODHolder* holder, DeformVBDesc* vb, bool force) override;
    bool GetBoundSphere(float* outRadius, Vector* outCenter) override;
    bool Draw(ICamera* camera, DeformPart* part) override;
    bool FitsSkeleton(const FLODHolder* holder) const override;

private:
    // Logs the first problem of the loaded tables. The mesh is not used then.
    bool AreTablesUsable(const FLODHolder* holder) const;

    void FitBoundSphere();
    void EnlargeBoundSphere();

    // For each place in the vertex buffer, its vertex.
    std::vector<unsigned long> m_PointIndices;
    std::vector<FaceGroup> m_FaceGroups;
    std::vector<DeformVertex> m_Vertices;
    std::vector<SkinPair> m_SkinPairs;   // those of all vertices
    std::vector<SkinVertex> m_SkinTable; // one for each vertex
    // The vertices that each bone moves.
    std::vector<std::vector<unsigned short>> m_BoneVerts;
    std::vector<unsigned char> m_VertexDirtyFlags; // one for each vertex
    // Since the last draw.
    unsigned int m_SkinnedVertexCount = 0;
    unsigned int m_SkinnedBoneCount = 0;
    unsigned long m_EyeUVTransformCount = 0;
    std::vector<MeshUV> m_UVData;
    // For each place in the vertex buffer, its entry of m_UVData.
    std::vector<unsigned long> m_UVIndices;
    std::vector<UVDeformRecord> m_UVDeform;
    // For each vertex, its places in the vertex buffer.
    std::vector<std::vector<unsigned int>> m_Remap;
    // False when the mesh does not follow the bones.
    bool m_Skinned = false;
    bool m_SphereReady = false;
    Vector m_SphereCenter = {0.0f, 0.0f, 0.0f};
    float m_SphereRadius = 0.0f;

    friend class CDeformInstance;

public:
    void SetSkinned(bool value) { m_Skinned = value; }

    void BuildVertexRemap();

    // Marks the vertices of all bones that moved, or of all bones with force.
    void MarkChangedBones(FLODHolder* holder, const Transform& inverseRoot, bool force);
    void BindUVBoneIDsToFaceGroups();

    void FillStreamDesc(RpVertexSrcDesc* out);

    bool LoadGeometry(IFileSystem* fs);

    // The parts of the node "Geometry". False when a table does not fit the others.
    bool ReadVertices(IFileSystem* fs);
    bool ReadTextureCoordinates(IFileSystem* fs);
    bool ReadSkinPairs(IFileSystem* fs);
    bool ReadUVDeformRecords(IFileSystem* fs);

    bool LoadTables(FLODHolder* holder, IFileSystem* fs);

    bool LoadFaceGroups(IFileSystem* fs);

    void BuildBoneVertexLists(FLODHolder* holder);
};

// A rigid mesh as part of a character.
class CVmeshWrapper : public CDeformMesh
{
public:
    CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part);
    ~CVmeshWrapper() override;
    bool GetBoundSphere(float* outRadius, Vector* outCenter) override;
    bool Draw(ICamera* camera, DeformPart* part) override;

private:
    ArchetypeIndex m_EngineHandle;
    IVMeshPart* m_VMeshPart;
};

// The EyeMaterial classes live in EyeMaterial.h/.cpp.

// The Deformable component.
class CDeformable final : public CAggregatedComponent<CDeformable, IDeformable, IEngineComponent>
{
public:
    CDeformable();
    ~CDeformable();

    // IDeformable, IEngineComponent and IAggregateComponent.
    IDAComponent* FindInterface(const char* iid);

    Genresult InitializeFromDescriptor(EngineComponentDesc* desc);

    Genresult DACOM_API Create(void** outInstance, DeformPartTable const* parts, void* forwardSink, void* sinkContext,
                                void* unused) override;
    Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable const* parts, void* forwardSink,
                                    void* sinkContext,
                                      void* unused) override;
    Genresult DACOM_API Destroy(void* instance) override;
    Genresult DACOM_API Play(void* instance, int* out, void* animScript, const char* animName,
                             float startTime, float blendDuration, float speed, float weight,
                             unsigned long eventFlags, float heading, void* sinkContext) override;
    Genresult DACOM_API PlayAlt(void* instance, int* out, void* animScript, const char* animName,
                                float startTime, float blendDuration, float speed, float weight,
                                unsigned long eventFlags, float heading, InstanceIndex joint) override;
    Genresult DACOM_API DestroyAll(void* instance) override;
    Genresult DACOM_API DestroyHandle(void* instance, int handle) override;
    Genresult DACOM_API StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                  float blendDuration) override;
    Genresult DACOM_API StopAim(void* instance, void* node) override;
    Genresult DACOM_API SetLOD(void* instance, float dt, int const* lodIDs) override;
    Genresult DACOM_API Draw(void* instance, ICamera* camera, void* lodIDs, void* renderArg,
                              int* outVisibility, unsigned int flags) override;
    Genresult DACOM_API GetFirstBone(void* instance, int* out) override;
    Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) override;
    Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) override;
    Genresult DACOM_API SetHeight(void* instance, float height) override;
    Genresult DACOM_API GetListCount(void* instance, int* out) override;
    Genresult DACOM_API CopyList(void* instance, int* out) override;
    Genresult DACOM_API GetOffset(void* instance, float* out) override;
    Genresult DACOM_API WalkHardpoints(void* instance, HardpointUserFn userFn, void* userData) override;
    Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) override;
    Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius, Vector* outCenter) override;
    int DACOM_API Initialize() override;
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;
    int DACOM_API DestroyInstance(InstanceIndex instance) override;
    int DACOM_API UpdateInstance(InstanceIndex instance, float deltaSeconds) override;
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    int DACOM_API Notify(float deltaSeconds) override;
};

// One bone of a skeleton: Archetype holds the bone's engine archetype handle, BoneToRoot its
// bone-to-root transform.
struct BoneSlot
{
    int Archetype;
    Transform BoneToRoot;
};

struct Skeleton
{
    float Scale;
    int BoneCount;
    BoneSlot Bones[MAX_BONE_COUNT];
    ArchetypeIndex EngineHandle;
    int RefCount;

    // The matrices of the bones are not set.
    Skeleton();

    void DestroyHandles();

    bool Load(const char* name, IFileSystem* fs);

    int Release();

    void AddRef();
};

enum BoneFlag
{
    // The setters set BONE_FLAG_POSE_CHANGED. Only for the root and for bones without a joint; for
    // the others JointChanged does it.
    BONE_FLAG_TRACK_SETTERS = 0x1,
    // The bone moved since the last skinning.
    BONE_FLAG_POSE_CHANGED = 0x2,
};

// A bone, as the instance object of the engine.
class CBoneRuntime : public IEngineInstance
{
public:
    InstanceIndex Instance;
    BoneSlot* Source;
    Transform LocalTransform;
    unsigned char Flags;
    Transform WorldMatrix;

    void ResetWorldMatrix() { TransformSetIdentity(WorldMatrix); }

    void MarkPoseChanged()
    {
        if ((Flags & BONE_FLAG_TRACK_SETTERS) != 0)
            Flags = (unsigned char)(Flags | BONE_FLAG_POSE_CHANGED);
    }
    void ClearPoseChanged() { Flags = (unsigned char)(Flags & ~BONE_FLAG_POSE_CHANGED); }

    CBoneRuntime();

    void DACOM_API InitializeInstance(long inst) override;
    void DACOM_API CreateInstance(long inst) override;
    void DACOM_API DestroyInstance(long inst) override;
    void DACOM_API SetPosition(long inst, Vector const& pos) override;
    Vector const& DACOM_API GetPosition(long inst) const override;
    void DACOM_API SetOrientation(long inst, Matrix const& orient) override;
    Matrix const& DACOM_API GetOrientation(long inst) const override;
    void DACOM_API SetTransform(long inst, Transform const& xform) override;
    Transform const& DACOM_API GetTransform(long inst) const override;
    void DACOM_API GetCenteredRadius(long inst, float* outRadius,
                                       Vector* outCenter) const override;
    void DACOM_API SetCenteredRadius(long inst, float radius,
                                       Vector const& center) override;
    void DACOM_API SetInstanceFlags(long inst, unsigned long instFlags) override;
    unsigned long DACOM_API GetInstanceFlags(long inst) const override;
    bool DACOM_API JointChanged(long inst) override;

    void ComposeWorldMatrix(const Transform* inverseRoot);
};

// The skeleton of a part, shared by its meshes.
class FLODHolder
{
private:
    Skeleton* m_Skeleton;
    CBoneRuntime* m_BoneSlots;
    int m_BindCursor;              // number of bones that have an instance
    int m_RefCount;

public:
    Skeleton* GetSkeleton() const { return m_Skeleton; }
    CBoneRuntime* GetBoneSlots() const { return m_BoneSlots; }
    int GetBindCursor() const { return m_BindCursor; }

    FLODHolder()
        : m_Skeleton(nullptr),
          m_BoneSlots(nullptr),
          m_BindCursor(0),
          m_RefCount(1)
    {
    }

    bool AttachSkeleton(Skeleton* skel);

    CBoneRuntime* BindOneBoneRuntime(int index, InstanceIndex boneInst);

    bool LinkBoneByArchetype(InstanceIndex boneInst, int archetype);

    void AddRef();

    int Release();

    void DestroyBody();

    void DestroyBoneInstances();

    // The holder whose bones the engine is creating, or null.
    static FLODHolder* GetBoneLinkTarget() { return s_BoneLinkTarget; }

private:
    // Sets s_BoneLinkTarget while it exists.
    class BoneLinkScope;

    static FLODHolder* s_BoneLinkTarget;
};

enum IkNodeKind : unsigned char
{
    IK_NODE_ANIMATION = 0,
    IK_NODE_AIM = 1,
};

// A running animation or aim of a character. The address of an aim is its handle for StopAim.
struct IkListNode
{
    IkNodeKind Kind;
    union
    {
        unsigned long PlaybackID;
        class CIkEvent* Event;
    };

    int Handle() const { return Kind == IK_NODE_ANIMATION ? (int)PlaybackID : (int)(ptrdiff_t)Event; }
};

IkListNode* const INVALID_AIM_NODE = reinterpret_cast<IkListNode*>((ptrdiff_t)-1);
unsigned long const NO_IK_PLAYBACK = 0xFFFFFFFF;

enum IkStateFlag
{
    IK_STATE_STOPPED = 0x1,    // the joints keep their rotation
    IK_STATE_SPHERE_AXIS = 0x2, // the last joint turns too
};

struct IkDlsFrame;

// A joint of the chain of an aim.
struct IkJoint
{
    InstanceIndex Instance = INVALID_INSTANCE_INDEX;
    unsigned long ChannelKey = 0;
    Matrix StartRotation = {};    // when the aim began
    Quaternion Rotation = {};     // the result of the last round
    bool Locked = false;
};

// An aim. The mixer calls it for each joint. After Stop it must live until the mixer has released
// its first channel.
class CIkEvent : public IChannelOwner
{
public:
    // The targets of the aim are borrowed.
    CIkEvent(const DeformAimDesc& aim, bool sphereAxis);
    ~CIkEvent();
    CIkEvent(const CIkEvent&) = delete;
    CIkEvent& operator=(const CIkEvent&) = delete;

    bool Apply(float* sampled, unsigned long channelKey, const ChannelBinding* binding,
               float time) override;

    // jointIDs starts at the root. False, without joints, when there are too many.
    bool SetJoints(const DeformAimDesc& aim, const std::vector<int>& jointIDs);

    void CreateChannels(float blendDuration, int rootInstance);

    void Stop();

    bool HasLeftMixer() const;

private:
    std::vector<IkJoint> m_Joints; // from the root on
    int m_StartJoint;
    int m_EndJoint;
    Vector* m_TargetPosition;         // borrowed
    Matrix* m_TargetOrientation;         // borrowed
    // IkAimFlag.
    unsigned long m_AimFlags;
    int m_LockCount;
    unsigned char m_StateFlags;
    float m_Damping;
    int m_ApplyTick;           // calls of Apply in this round; the first one solves the chain

    void SolveChain();
    void FillJacobian(IkDlsFrame* frame);

    void SolveSingleJoint(InstanceIndex joint, const EngineJointBlock* bone);

    void ReadStart(IkDlsFrame* frame);
    void FillRestPull(const IkDlsFrame* frame, float* pull);
    void StepJoints(IkDlsFrame* frame, const float* delta);
    void FillError(IkDlsFrame* frame);
    void AddRestPull(IkDlsFrame* frame);
    void SolveStep(IkDlsFrame* frame);
    void WriteQuats(const IkDlsFrame* frame);
};

struct DeformVBDesc
{
    VBListing Listing;
    int Capacity;
};

struct DeformIBDesc
{
    IBScratch Scratch;
    int Capacity;
};

// A part of a character, with a mesh for each LOD.
struct DeformPart
{
    FLODHolder* LOD;
    CDeformMesh* Current;
    CDeformMesh** Meshes;
    int MeshCount;
    int LODIndex;
    DeformVBDesc VB;
    DeformIBDesc IB;
    // DeformPartFlag.
    unsigned char Flags;

    void BindMeshes(FLODHolder* holder, CDeformMesh** meshes, int count);
    void Reset();

    bool SelectLOD(int lodIndex);

    void MarkSkinDirty();

    DeformPart();

    bool BoundSphere(float* outRadius, Vector* outCenter);

    bool DrawLive(ICamera* camera, void* /*renderArg*/);
};

// A character. It passes the notifications of its animations to forwardSink.
class CDeformInstance : public IChannelSink
{
public:
    void DACOM_API OnKeys(unsigned long channelKey, void const* context,
                          ChannelKeyBatch const* batch) override;
    void DACOM_API OnOpaqueNotification(void const* argumentA, void const* argumentB) override;
    void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                          void const* context) override;

    void DestroyAllList();

    void StopAimNode(IkListNode* node);

    void DestroyListByHandle(int handle);

    void SweepExpiredList();

    IkListNode* AllocAimEvent(const DeformAimDesc* aim, float blendDuration);

    CDeformInstance();

    static void SetSkinInterval(float seconds) { s_SkinInterval = seconds; }

    bool ConnectParts(DeformPartTable const* parts, void* forwardSink, void* sinkContext);

    void Teardown();

    void DrawParts(void* /*lodIDs*/, ICamera* camera, int* outVisibility, void* renderArg,
                   unsigned long flags);

    int PlayAnim(void* animScript, const char* animName, float startTime, float blendDuration,
                 float speed, float weight, unsigned long eventFlags, float heading,
                 void* sinkContext);

    int PlayAnimChain(void* animScript, const char* animName, float startTime, float blendDuration,
                      float speed, float weight, unsigned long eventFlags, float heading, InstanceIndex joint);

    bool WalkHardpoints(HardpointUserFn userFn, void* userData);

    // dt is in seconds.
    void SelectLODs(float dt, const int* lodIDs);

    void SetPosePosition(const Vector& pos);

    void SetPoseOrientation(const Matrix& orientation);

    float GetHeight() const { return m_BaseHeight; }

    void SetHeight(float height);

    // INVALID_INSTANCE_INDEX without parts.
    InstanceIndex RootBoneInstance() const;

    // Without those that have ended.
    int CountList();

    // Also those that have ended.
    void CopyList(int* out) const;

    // False without parts.
    bool GetMeshStats(unsigned int* out) const;

    // False without parts or without a size.
    bool GetBoundSphere(float* outRadius, Vector* outCenter) const;

private:
    // False when an animation holds one of the joints.
    bool CollectJointChain(const DeformAimDesc& aim, std::vector<int>* jointIDs, bool* sphereAxis);

    bool LoadPart(DeformPartDesc* entry, DeformPart& part);
    bool LoadMeshes(DeformPartDesc* entry, DeformPart& part, FLODHolder* holder,
                    IFileSystem* rootFs, const char* stem);
    void DestroyUnattachedBones();
    void DestroyLoadedParts();

    // Null when no running animation has the channel.
    const IkListNode* FindAnimationOfChannel(unsigned long channelKey) const;

    CBoneRuntime& RootBone() const { return m_Parts[0].LOD->GetBoneSlots()[0]; }

    int m_PartCount;
    DeformPart* m_Parts;
    std::list<IkListNode> m_Nodes; // in the order of the starts
    IChannelSink* m_ForwardSink;
    void* m_DefaultSinkContext;   // for a Play without one
    float m_BaseHeight;
    float m_RootHeightOffset;     // height above m_BaseHeight after the last animation
    // Seconds between two skinnings, 0 for each draw.
    static float s_SkinInterval;
    // Seconds until the next skinning. The start value is random.
    float m_TimeUntilSkin;
};

// ---- File-scope helpers shared between the Deformable2 source files -----------------------

// Deformable.cpp. The module's interfaces: the component constructor zeroes them,
// InitializeFromDescriptor sets Engine and Initialize the others. A held interface keeps its
// reference until the component releases its render caches; a borrowed one is released right
// after its query and stays valid while EngBase lives.
struct DeformServices
{
    IEngine* Engine = nullptr;                   // borrowed
    IMaterialLibrary* MaterialLibrary = nullptr; // held
    IRenderPipeline* Pipeline = nullptr;         // held
    IRPVertexBuffer* VertexBuffer = nullptr;     // held
    IRPIndexBuffer* IndexBuffer = nullptr;       // held
    IAnimation2* Animation = nullptr;            // borrowed
    IChannel* Channel = nullptr;                 // borrowed
    IRenderer2* Renderer = nullptr;              // borrowed
};
extern DeformServices g_Services;

// MeshArchetype.cpp.
extern const char* const PARENT_NODE;

// DeformMesh.cpp.
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            bool skinned);

