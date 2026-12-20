// Internal declarations of the deformable character module: skeleton, bone runtime, LOD holder,
// deformable meshes and parts, the IK event and the character instance.
//
// CDeformable is the DACOM component (IDeformable plus IEngineComponent) that EngBase attaches
// to an engine; CDeformInstance is one drawn character. Mesh data is shared through the name
// CRC cache of CDeformMesh. The public interfaces are in src/include/EngBase/EngBase.h and src/include/Deformable2/IDeformable.h.
//
// Retail: Deformable2.dll.

#pragma once

#include "DACOM/DACOM.h"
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
#include <vector>

// Unversioned aliases: the component accepts both the "1.11_"-stamped ids (IID_IDeformable,
// IID_IEngineComponent) and these bare names.
static const char* const IID_DEFORMABLE_SHORT = "IDeformable";
static const char* const IID_ENGINE_COMPONENT_SHORT = "IEngineComponent";
static const char* const DEFORMABLE_COMPONENT_NAME = "Deformable";
static const char* const DEFORMABLE_SECTION = "Deformable";
static const char* const DEFORM_RATE_KEY = "DeformRate";
static const char* const EYE_MATERIAL_NAME = "EyeMaterial";
static const char* const EYE_MATERIAL_PATTERN = "^eye*";

static const int MAX_BONE_COUNT = 150;

// FileSystemDesc and IFileSystem come from ReadFile.h.

struct UVDeformBinding;

// One face group of a mesh: primitive kind, material, index range and indices (rebased to
// IndexMin on load).
struct FaceGroup
{
    unsigned long Kind;       // D3DPT_TRIANGLELIST
    unsigned long MaterialCRC;
    IMaterial* Material;
    UVDeformBinding* UVBinding;
    unsigned long IndexMin;
    unsigned long IndexMax;
    unsigned short* Indices;
    unsigned long IndexCount;
    unsigned long UVBoneIndex; // m_UVDeform row: -1 none; 0 for EyeMaterial groups

    FaceGroup();

    int Draw(MaterialSubmitContext* context, int startIndex);
};

// One row of the nine UV deformation streams LoadUVDeformTables zips.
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

struct CBoneRuntime;

// The binding CMeshArchetype::Draw keeps on its stack and hangs off a UV-deformed face group's
// UVBinding, which FaceGroup::Draw hands the material as the context's MaterialContext. The
// draw zeroes all three, fills the first two per group, and copies the third into
// m_EyeUVTransformCount afterwards.
struct UVDeformBinding
{
    UVDeformRecord* Record;   // m_UVDeform[group->UVBoneIndex]
    CBoneRuntime* Bone;        // m_BoneSlots[Record->BoneID]
    // CEyeMaterial::Bind counts every eye texture transform it sets.
    unsigned long EyeUVTransformCount;
};

// Bone_id_chain + Bone_weight_chain pair.
struct SkinPair
{
    int BoneID;
    float Weight;
};

struct SkinVertex
{
    int BoneCount;
    SkinPair* Pairs;
};

// DeformPart::Flags.
enum DeformPartFlag
{
    DEFORM_PART_LOD_CHANGED = 0x1, // rebuild both buffers
    DEFORM_PART_SKIN_STALE = 0x2,  // re-skin the vertex buffer
};

struct DeformPart;
struct FLODHolder;

// Shared polymorphic interface for DFM meshes and VMesh wrappers.
struct DeformVBDesc;
struct DeformIBDesc;
struct ICamera;

// One texture coordinate pair of the UV0 node.
struct MeshUV
{
    float U;
    float V;
};

// One vertex of a mesh: a Points position and its Vertex_normals normal.
struct DeformVertex
{
    Vector Position;
    Vector Normal;
};

// One vertex of a part's vertex buffer, in the layout of the FVF
// D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1.
struct DeformBufferVertex
{
    Vector Position;
    Vector Normal;
    float U;
    float V;
};
static_assert(sizeof(DeformBufferVertex) == 32, "the Direct3D vertex layout");

struct CDeformMesh
{
private:
    int m_RefCount;
    unsigned long m_NameCRC;

public:
    explicit CDeformMesh(const char* name);
    virtual int GetIndexCount();
    virtual int GetVertexCapacity();
    // Fills the part's index buffer.
    virtual bool FillIndexBuffer(DeformIBDesc* ib);
    // Skins into the part's vertex buffer; force re-skins every bone.
    virtual bool Skin(FLODHolder* holder, DeformVBDesc* vb, bool force);
    virtual bool GetBoundSphere(float* outRadius, Vector* outCenter);
    virtual bool Draw(ICamera* camera, DeformPart* part) = 0;
    virtual ~CDeformMesh();

    void AddRef();

    int Release();
};

// A deformable mesh read from a part's UTF file: face groups, skinned geometry and UV
// deformation tables.
struct CMeshArchetype : CDeformMesh
{
    explicit CMeshArchetype(const char* name);
    ~CMeshArchetype() override;
    int GetIndexCount() override;
    int GetVertexCapacity() override;
    bool FillIndexBuffer(DeformIBDesc* ib) override;
    bool Skin(FLODHolder* holder, DeformVBDesc* vb, bool force) override;
    bool GetBoundSphere(float* outRadius, Vector* outCenter) override;
    bool Draw(ICamera* camera, DeformPart* part) override;

private:
    // FVF, D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1 after loading
    unsigned long m_VertexFormat;
    int m_PointIndexCount;
    unsigned long* m_PointIndices;
    int m_FaceGroupCount;        // the groups loaded, at most m_FaceGroups.size()
    std::vector<FaceGroup> m_FaceGroups;  // as many as the Count node gives
    // Read only by GetVertexCapacity, which adds it to m_PointIndexCount. Nothing writes it, so
    // it stays 0.
    unsigned long m_ExtraVertexCount;
    int m_VertexCount;            // the Points positions
    DeformVertex* m_Vertices;
    SkinPair* m_SkinPairs;       // flattened id/weight
    SkinVertex* m_SkinTable;     // vertexCount * 8
    // Per bound bone: the vertices it moves.
    std::vector<std::vector<unsigned short>> m_BoneVerts;
    unsigned char* m_VertexDirtyFlags;            // byte[VertexCount]
    int m_VertexFlagCount;          // = VertexCount
    // Per-draw skinning and UV transform counters.
    unsigned int m_SkinnedVertexCount;
    unsigned int m_SkinnedBoneCount;
    unsigned long m_EyeUVTransformCount;
    int m_UVCount;                // UV0 bytes >> 3
    MeshUV* m_UVData;             // UV0
    unsigned long* m_UVIndices;            // UV0_indices
    int m_UVDeformCount;          // LoadUVDeformTables rows
    UVDeformRecord* m_UVDeform;  // count * 0x24
    // Per source vertex: the Point_indices slots that use it (BuildVertexRemap).
    std::vector<std::vector<unsigned int>> m_Remap;
    // The loading LOD index < DeformPartDesc::LODLimit: bones are skinned; else they stay
    // identity.
    unsigned char m_Skinned;
    unsigned char m_SphereReady;  // GetBoundSphere cache
    Vector m_SphereCenter;
    float m_SphereRadius;

    // GetMeshStats sums the vertex and per-draw counters.
    friend class CDeformInstance;

public:
    void SetSkinned(unsigned char value) { m_Skinned = value; }

    void BuildVertexRemap();

    // The first step of Skin: clears the changed flag of every bound bone that has it (all of
    // them when force is set) and marks the vertices of those that move vertices.
    void MarkChangedBones(FLODHolder* holder, const Transform& inverseRoot, bool force);
    void BindUVBoneIDsToFaceGroups();

    void FillStreamDesc(RpVertexSrcDesc* out);

    bool LoadGeometry(IFileSystem* fs);

    bool LoadUVDeformTables(IFileSystem* fs);

    bool LoadTables(FLODHolder* holder, IFileSystem* fs);

    bool LoadFaceGroups(IFileSystem* fs);

    // The tail of LoadTables.
    void BuildBoneVertexLists(FLODHolder* holder);
};

// Lets a VMesh part serve as a deformable mesh.
struct CVmeshWrapper : CDeformMesh
{
    CVmeshWrapper(const char* name, ArchetypeIndex handle, IVMeshPart* part);
    ~CVmeshWrapper() override;
    bool Draw(ICamera* camera, DeformPart* part) override;

private:
    ArchetypeIndex m_EngineHandle; // the engine archetype handle
    // Referenced from the constructor on: what the engine's component query answers for the
    // VMesh library IID on the archetype -- RendComp's VMesh part answers that IID with its
    // IVMeshPart face, whose Draw CVmeshWrapper::Draw calls.
    IVMeshPart* m_VMeshPart;
};

// The EyeMaterial classes live in EyeMaterial.h/.cpp.

// Shared implementation and its concrete DACOM aggregate wrapper.
struct CDeformable : IDeformable, IEngineComponent
{
    CDeformable();
    ~CDeformable();

    Genresult DACOM_API Create(void** outInstance, DeformPartTable* parts, void* forwardSink, void* sinkContext,
                                void* param5) override;
    Genresult DACOM_API CreateUnused(void* param1, void* param2, void* param3, void* param4,
                                     void* param5, void* param6, void* param7) override;
    Genresult DACOM_API CreateAlias(void** outInstance, DeformPartTable* parts, void* forwardSink, void* sinkContext,
                                      void* param5) override;
    Genresult DACOM_API Destroy(void* instance) override;
    Genresult DACOM_API Play(void* instance, int* out, void* animScript, const char* animName,
                             void* startTime, void* blendDuration, void* speed, void* weight,
                             void* eventFlags, void* heading, void* sinkContext) override;
    Genresult DACOM_API PlayAlt(void* instance, int* out, void* animScript, const char* animName,
                                void* startTime,
                                void* blendDuration, void* speed, void* weight, void* eventFlags,
                                void* heading, InstanceIndex joint) override;
    Genresult DACOM_API DestroyAll(void* instance) override;
    Genresult DACOM_API DestroyHandle(void* instance, int handle) override;
    Genresult DACOM_API StartAim(void* instance, void** out, const DeformAimDesc* aimDesc,
                                  float blendDuration) override;
    Genresult DACOM_API StopAim(void* instance, void* node) override;
    Genresult DACOM_API Slot13(void* param1) override;
    Genresult DACOM_API Slot14(void* param1) override;
    Genresult DACOM_API SetLOD(void* instance, float dt, int* lodIDs) override;
    Genresult DACOM_API Draw(void* instance, void* camera, void* lodIDs, void* renderArg,
                              int* outLOD, unsigned int flags) override;
    Genresult DACOM_API Slot17(void* param1, void* param2, void* param3, void* param4) override;
    Genresult DACOM_API GetFirstBone(void* instance, int* out) override;
    Genresult DACOM_API SetPosePos(void* instance, const Vector* pos) override;
    Genresult DACOM_API SetPoseOri(void* instance, const Matrix* ori) override;
    Genresult DACOM_API Slot21(void* param1, void* param2) override;
    Genresult DACOM_API Slot22(void* param1, void* param2) override;
    Genresult DACOM_API Slot23(void* param1, void* param2) override;
    Genresult DACOM_API SetHeight(void* instance, float height) override;
    Genresult DACOM_API Slot25(void* param1, void* param2, void* param3, void* param4) override;
    Genresult DACOM_API GetListCount(void* instance, int* out) override;
    Genresult DACOM_API CopyList(void* instance, int* out) override;
    Genresult DACOM_API Slot28(void* param1, void* param2) override;
    Genresult DACOM_API Slot29(void* param1, void* param2, void* param3, void* param4, void* param5,
                               void* param6, void* param7, void* param8, void* param9) override;
    Genresult DACOM_API Slot30(void* param1, void* param2) override;
    Genresult DACOM_API Slot31(void* param1, void* param2) override;
    Genresult DACOM_API Slot32(void* param1, void* param2) override;
    Genresult DACOM_API Slot33(void* param1, void* param2, void* param3) override;
    Genresult DACOM_API Slot34(void* param1, void* param2, void* param3, void* param4) override;
    Genresult DACOM_API GetOffset(void* instance, float* out) override;
    Genresult DACOM_API WalkHardpoints(void* instance, void* userFn, void* userData) override;
    Genresult DACOM_API GetMeshStats(void* instance, unsigned int* out) override;
    Genresult DACOM_API GetBoundSphere(void* instance, float* outRadius, Vector* outCenter) override;
    int DACOM_API Initialize() override;
    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex instance, ArchetypeIndex archetype) override;
    int DACOM_API DestroyInstance(InstanceIndex instance) override;
    int DACOM_API UpdateInstance(InstanceIndex instance, void* deltaBits) override;
    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;
    int DACOM_API Notify(void* deltaBits) override;
};

// Nondelegating unknown owned by the concrete aggregate.
struct CDeformableObject;

struct CDeformableInner : IDAComponent
{
private:
    unsigned long m_RefCount;
    CDeformableObject* m_Owner;

public:
    // The live inner unknown: one reference, pointing at its object.
    void Init(CDeformableObject* owner)
    {
        m_RefCount = 1;
        m_Owner = owner;
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
};

// The Deformable component object the factory creates.
struct CDeformableObject : CDeformable
{
private:
    IDAComponent* m_Controlling; // descriptor outer or the inner unknown
    CDeformableInner m_Inner;

    // The factory wires the inner unknown and the controlling unknown.
    friend struct CDeformableComponentFactory;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult ApplyCreateInstanceInit(EngineComponentDesc* desc);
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

    // An empty skeleton with one reference. The bone matrices stay uninitialized until Load
    // copies them.
    Skeleton();

    void DestroyHandles();

    bool Load(const char* name, IFileSystem* fs);

    int Release();

    void AddRef();
};

// CBoneRuntime::Flags.
enum BoneFlag
{
    // Setters mark the pose changed on the root and on bones created separately in AttachSkeleton.
    BONE_FLAG_TRACK_SETTERS = 0x1,
    // A Set* call or JointChanged marked the pose; the skinning pass clears it.
    BONE_FLAG_POSE_CHANGED = 0x2,
};

// Engine instance callbacks: local pose, dirty flags and computed world pose.
struct CBoneRuntime : IEngineInstance
{
    InstanceIndex Instance;   // engine instance, INVALID_INSTANCE_INDEX until bound
    BoneSlot* Source;        // &Skeleton->Bones[i]
    Transform LocalTransform; // rotation followed by position
    unsigned char Flags;
    Transform WorldMatrix;

    void ResetWorldMatrix() { TransformSetIdentity(WorldMatrix); }

    // Sets BONE_FLAG_POSE_CHANGED when the bone tracks its setters.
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

// The reference-counted skeleton and bone runtime slots a part's meshes share.
struct FLODHolder
{
private:
    Skeleton* m_Skeleton;
    CBoneRuntime* m_BoneSlots;
    int m_BindCursor;              // LinkBoneByArchetype walk (also the bound slot count after binding)
    int m_RefCount;

public:
    Skeleton* GetSkeleton() const { return m_Skeleton; }
    CBoneRuntime* GetBoneSlots() const { return m_BoneSlots; }
    int GetBindCursor() const { return m_BindCursor; }

    // The empty holder with one reference.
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
};

// The list holds both animation handles and aim events.
enum IkNodeKind
{
    IK_NODE_ANIMATION = 0,
    IK_NODE_AIM = 1,
};

struct IkListNode
{
    unsigned char Kind; // IkNodeKind
    union
    {
        unsigned long PlaybackID; // IK_NODE_ANIMATION
        class CIkEvent* Event;    // IK_NODE_AIM
    };

    // The public list API uses one integer handle for both kinds of node.
    int Handle() const { return Kind == IK_NODE_ANIMATION ? (int)PlaybackID : (int)(ptrdiff_t)Event; }

    float StartHeight; // the root height PlayAnim played at
    IkListNode* Prev;
    IkListNode* Next;
};

// Sentinel values for aim handles and animation IDs.
IkListNode* const INVALID_AIM_NODE = reinterpret_cast<IkListNode*>((ptrdiff_t)-1);
unsigned long const NO_IK_PLAYBACK = 0xFFFFFFFF;

// CIkEvent::m_StateFlags.
enum IkStateFlag
{
    IK_STATE_STOPPED = 0x1,    // set by CIkEvent::Stop: Apply returns the current joint rotation
    IK_STATE_SPHERE_AXIS = 0x2, // SolveChain turns the last joint for a position-only target
};

// The locals of one damped-least-squares solve (DeformIK.cpp).
struct IkDlsFrame;

// Each joint channel borrows this event as its owner callback. StopAim releases the
// joint registrations, but the event stays alive until the mixer lets go of its first channel.
class CIkEvent : public IChannelOwner
{
public:
    // The event of owner for jointIDs, the chain from the root side; with sphereAxis the last
    // joint turns for a position-only target. The event borrows the aim's target position and orientation.
    CIkEvent(IkListNode* owner, const DeformAimDesc& aim, const std::vector<int>& jointIDs,
             bool sphereAxis);
    ~CIkEvent();
    CIkEvent(const CIkEvent&) = delete;
    CIkEvent& operator=(const CIkEvent&) = delete;

    int Apply(float* sampled, unsigned long channelKey, const ChannelBinding* binding,
                        float time) override;

    bool SetJointCount(unsigned int jointCount);

    // One quaternion channel per joint, root side first, each played at once.
    void CreateChannels(float blendDuration, int rootInstance);

    // Marks the event stopped and unregisters its joints.
    void Stop();

    // Stopped, and the mixer no longer holds the first channel.
    bool HasLeftMixer() const;

private:
    IkListNode* m_Owner;
    int* m_JointIDs;
    Matrix* m_BindMats;        // one per joint
    int m_StartJoint;
    int m_EndJoint;
    unsigned long* m_ChannelKeys; // one IChannel key per joint, in chain order
    Quaternion* m_Quats;       // one per joint
    Vector* m_TargetPosition;         // DeformAimDesc::TargetPos
    Matrix* m_TargetOrientation;         // DeformAimDesc::TargetOrient
    // DeformAimDesc::Flags: bit 0 m_TargetPosition is a point (else a direction), 0x20 / 0x40
    // position / orientation target, 0x80 no rest pull and no joint-limit clamp.
    unsigned long m_AimFlags;
    unsigned char* m_LockBytes;
    int m_LockCount;           // DeformAimDesc::LockCount; the locked joint ids follow the descriptor
    unsigned char m_StateFlags; // IkStateFlag bits
    float m_Damping;           // DeformAimDesc::Damping, the DLS damping factor
    int m_ApplyTick;           // Apply calls this round; solves on 0, wraps at m_JointCount
    int m_JointCount;

    // The damped-least-squares solve of a chain of two or more joints.
    void SolveChain();

    // The single-joint path of Apply.
    void SolveSingleJoint(InstanceIndex joint, const EngineJointBlock* bone);

    // The steps both DLS solvers share.
    void ReadStart(IkDlsFrame* frame);
    void FillRestPull(const IkDlsFrame* frame, float* pull);
    void StepJoints(IkDlsFrame* frame, const float* delta);
    bool SolveRound(IkDlsFrame* frame);
    void WriteQuats(const IkDlsFrame* frame);
};

// Material-context VB listing followed by its allocation capacity.
struct DeformVBDesc
{
    VBListing Listing;
    int Capacity;
};

// The part's dynamic index buffer: {handle, lock offset, capacity}; Scratch is the index buffer
// scratch the material context points at.
struct DeformIBDesc
{
    IBScratch Scratch;
    int Capacity;
};

// One drawable part of a character: its LOD holder, one mesh per LOD and its vertex and index
// buffers.
struct DeformPart
{
    FLODHolder* LOD;
    CDeformMesh* Current;
    CDeformMesh** Meshes;        // MeshCount of them (BindMeshes)
    int MeshCount;
    int LODIndex;
    DeformVBDesc VB;
    DeformIBDesc IB;
    // DeformPartFlag bits; Construct sets DEFORM_PART_LOD_CHANGED and DrawLive clears both after
    // a draw.
    unsigned char Flags;

    bool BindMeshes(FLODHolder* holder, CDeformMesh** meshes, int count);
    void Reset();

    bool SelectLOD(int lodIndex);

    void MarkSkinDirty();

    DeformPart();

    bool BoundSphere(float* outRadius, Vector* outCenter);

    bool DrawLive(ICamera* camera, void* /*renderArg*/);
};

// Callback of CDeformInstance::WalkHardpoints: bone instance, hardpoint name, user data.
typedef void(__cdecl* HardpointUserFn)(InstanceIndex, char const*, void*);

// A character built from parts: their LOD holders and meshes, and the list of its running
// animations and aims. Playback notifications forward to the caller-provided channel sink.
class CDeformInstance : public IChannelSink
{
public:
    void DACOM_API OnKeys(unsigned long channelKey, void* context,
                          ChannelKeyBatch* batch) override;
    void DACOM_API OnOpaqueNotification(void* param1, void* param2) override;
    void DACOM_API OnLoop(unsigned long channelKey, Transform* xform,
                          void* context) override;

    void DestroyAllList();

    // `this` is not read.
    void StopAimNode(IkListNode* node);

    void DestroyListByHandle(int handle);

    void SweepExpiredList();

    IkListNode* AllocAimEvent(const DeformAimDesc* aim, float blendDuration);

    // Draws the instance's skin phase when a deformation rate is configured.
    CDeformInstance();

    bool ConnectParts(DeformPartTable* parts, void* forwardSink, void* sinkContext);

    void Teardown();

    void DrawParts(void* /*lodIDs*/, ICamera* camera, int* outLOD, void* renderArg,
                   unsigned long flags);

    // blendDuration and weight go to IAnimation2 as raw dwords.
    int PlayAnim(void* animScript, const char* animName, float startTime, void* blendDuration,
                 float speed, void* weight, unsigned long eventFlags, float heading,
                 void* sinkContext);

    int PlayAnimChain(void* animScript, const char* animName, void* startTime, void* blendDuration, void* speed,
                      void* weight, void* eventFlags, void* heading, InstanceIndex joint);

    bool WalkHardpoints(HardpointUserFn userFn, void* userData);

    // Selects each part's mesh and advances the shared skin timer by dt.
    void SelectLODs(float dt, const int* lodIDs);

    void SetPosePosition(const Vector& pos);

    void SetPoseOrientation(const Matrix& orientation);

    float GetHeight() const { return m_BaseHeight; }

    void SetHeight(float height);

    // The root bone's engine instance, INVALID_INSTANCE_INDEX before the parts exist.
    InstanceIndex RootBoneInstance() const;

    // Prunes expired entries first.
    int CountList();

    // Animation handles and aim event pointers in list order, without pruning.
    void CopyList(int* out) const;

    // False without parts.
    bool GetMeshStats(unsigned int* out) const;

    // False without parts or when the radius is not positive.
    bool GetBoundSphere(float* outRadius, Vector* outCenter) const;

private:
    // The first step of AllocAimEvent: registers the joints from the end up to the excluded
    // root and lists them root side first. False when a joint is held by an animation.
    bool CollectJointChain(const DeformAimDesc& aim, std::vector<int>* jointIDs, bool* sphereAxis);

    // The steps of ConnectParts.
    bool LoadPart(DeformPartDesc* entry, DeformPart& part);
    void DestroyUnattachedBones();
    void DestroyLoadedParts();

    // List primitives.
    void UnlinkListNode(IkListNode* node);
    void LinkListNode(IkListNode* node);
    void DeleteListNode(IkListNode* node);

    // The first part's root bone. The parts must exist.
    CBoneRuntime& RootBone() const { return m_Parts[0].LOD->GetBoneSlots()[0]; }

    int m_PartCount;
    DeformPart* m_Parts;  // counted array
    IkListNode* m_ListHead;
    IkListNode* m_ListTail;
    int m_ListCount;
    IChannelSink* m_ForwardSink;  // Create's forwardSink: the sink the notifications go on to
    void* m_DefaultSinkContext;   // Create's sinkContext: the sink context of a Play without one
    float m_BaseHeight;           // SetHeight; added to the pose Y
    float m_RootHeightOffset;     // SweepExpiredList: root bone Y - m_BaseHeight
    // Seconds to the next skin update. Each instance starts at a random phase.
    float m_TimeUntilSkin;
};

// ---- File-scope helpers shared between the Deformable2 source files -----------------------

// Deformable.cpp. The module's interfaces: the component constructor zeroes them,
// ApplyCreateInstanceInit sets g_Engine and Initialize the others. A held interface keeps its
// reference until the component releases its render caches; a borrowed one is released right
// after its query and stays valid while EngBase lives.
extern IEngine* g_Engine;                    // borrowed
extern IMaterialLibrary* g_MaterialLibrary;  // held
extern IRenderPipeline* g_Pipeline;          // held
extern IRPVertexBuffer* g_VertexBuffer;      // held
extern IRPIndexBuffer* g_IndexBuffer;        // held
extern IAnimation2* g_Animation;             // borrowed
extern IChannel* g_Channel;                  // borrowed, a facet of the IAnimation2 object
extern IRenderer2* g_Renderer;               // borrowed
extern float g_DeformRate; // seconds between skin updates, zero for every update

// Skeleton.cpp. The holder whose skeleton instance FLODHolder::AttachSkeleton is creating;
// CDeformable::CreateInstance binds each bone instance of it. Null at other times.
extern FLODHolder* g_BoneLinkHolder;

// MeshArchetype.cpp
extern const char* const PARENT_NODE;

// DeformMesh.cpp
CDeformMesh* LoadDeformMesh(FLODHolder* holder, IFileSystem* meshFs, const char* name,
                            unsigned char skinned);

