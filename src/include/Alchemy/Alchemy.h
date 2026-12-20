// Public interface of alchemy.dll, the effect and particle system: IAlchemy, IFxRuntime,
// IFxEffectLibrary and the records of the .ale effect files.
//
// The declarations are at global scope on purpose: DALib exports ::IAlchemy, ::IFxRuntime and
// ::IFxEffectLibrary under the retail mangled names, and AlchemyInternal.h pulls them into
// AlchemyImpl with using-declarations so both sides mean one type. Node implementations, particle
// pools and .ale chunks stay in src/Engine/Alchemy/. See docs/re/alchemy.md.
//
// Retail: alchemy.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

struct IAlchemy;
struct IFxEffect;
struct IFxEffectLibrary;
struct IFxMeshFactory;
struct IFileSystem;

// Node record in ALE file order. The archetype stores ParentID and ID first.
struct ALERec16
{
    unsigned long Kind;     // Zero selects a node prototype, nonzero creates an FxNode group.
    unsigned long NameHash;
    unsigned long ParentID; // 0x8000 for a root.
    unsigned long ID;
};
static_assert(sizeof(ALERec16) == 16, "ALE node record");

struct ALERec8
{
    unsigned long SourceID; // Emitter or appearance.
    unsigned long TargetID; // Corresponding appearance or field.
};
static_assert(sizeof(ALERec8) == 8, "ALE node association");

// The 16 bytes an ALE version 1.1 effect record carries after its name. The archetype keeps
// them for the save; nothing reads their contents.
struct ALEEffectHeader
{
    unsigned char Bytes[16];
};
static_assert(sizeof(ALEEffectHeader) == 16, "ALE effect header");

// A bounding sphere as IFxEffect::GetBoundingSphere writes it.
struct BoundingSphere
{
    Vector Center;
    float Radius;
};

struct IFxEffectArchetype : IDAComponent
{
    virtual Genresult DACOM_API ResetRecords() = 0;
    virtual Genresult DACOM_API SetName(const char* name) = 0;
    virtual const char* DACOM_API GetName() = 0;
    virtual Genresult DACOM_API AddRec16(const ALERec16* rec, unsigned long* outID,
                                         unsigned long requestedID) = 0;
    virtual Genresult DACOM_API RemoveRec16(unsigned long id) = 0;
    virtual Genresult DACOM_API SetRec16Parent(unsigned long id, unsigned long value) = 0;
    virtual Genresult DACOM_API AddRec8(const ALERec8* rec) = 0;
    virtual Genresult DACOM_API RemoveRec8(const ALERec8* rec) = 0;
    virtual unsigned long DACOM_API GetRec16Count() = 0;
    virtual unsigned long DACOM_API GetRec8Count() = 0;
    virtual Genresult DACOM_API GetRec16(unsigned long index, ALERec16* out) = 0;
    virtual Genresult DACOM_API GetRec8(unsigned long index, ALERec8* out) = 0;
    virtual Genresult DACOM_API GetRec16ByID(unsigned long id, ALERec16* out) = 0;
    virtual Genresult DACOM_API FindRec8Index(const ALERec8* rec,
                                             unsigned long* outIndex) = 0;
    virtual Genresult DACOM_API RemapRec16FieldD(unsigned long oldID,
                                                 unsigned long newID) = 0;
    virtual Genresult DACOM_API GetHeader16(ALEEffectHeader* out) = 0;
    virtual Genresult DACOM_API SetHeader16(const ALEEffectHeader* header) = 0;
    // ResetRecords, return 0. The factory calls it on every new archetype with the creation
    // descriptor.
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

// The two vertex buffer switches of IAlchemy::SetDrawFlags (the game options "use dynamic
// vertex buffer" and "copy to dynamic vertex buffer"); IAlchemy::GetUseDynamicVB and
// GetCopyToDynamicVB return them.
struct AlchemyDrawFlags
{
    bool UseDynamicVB;
    bool CopyToDynamicVB;
};

// The number of draw counters IAlchemy::CopyCounters writes.
constexpr unsigned long ALCHEMY_DRAW_COUNTER_COUNT = 9;

// Node-library contract shared by the standalone component and IAlchemy.
using NodeLibraryEnumCallback = int(__cdecl*)(IDAComponent* node, void* context);

struct IFxNodeLibrary : IDAComponent
{
    virtual Genresult DACOM_API LoadNodeLibrary(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API SaveNodeLibrary(IFileSystem* fileSystem) = 0;
    virtual unsigned long DACOM_API HashNodeName(const char* name) = 0;
    virtual Genresult DACOM_API InsertNode(const char* name, IDAComponent* node,
                                           unsigned long* outHash) = 0;
    virtual Genresult DACOM_API RemoveNodeByHash(unsigned long hash) = 0;
    virtual Genresult DACOM_API EnumerateNodes(NodeLibraryEnumCallback callback,
                                           void* context) = 0;
    virtual Genresult DACOM_API ClearNodeLibrary() = 0;
    virtual Genresult DACOM_API MakeUniqueName(const char* name, const char** out) = 0;
    virtual Genresult DACOM_API CreateNodeByHash(unsigned long hash, IDAComponent** out) = 0;
    virtual Genresult DACOM_API FindNodeByHash(unsigned long hash, IDAComponent** out) = 0;
};

// The Alchemy component: the node library of IFxNodeLibrary, the node tree, the particle
// vertex buffer and the draw bracket.
struct IAlchemy : IFxNodeLibrary
{
    virtual Genresult DACOM_API CreateVertexBuffer() = 0;
    virtual Genresult DACOM_API ReleaseVertexBuffer() = 0;
    virtual Genresult DACOM_API ComposeNodeTransforms(void* deltaBits, IDAComponent* startNode) = 0;
    // deltaBits holds the frame duration as the bits of a float.
    virtual Genresult DACOM_API UpdateNodes(void* deltaBits, IDAComponent* startNode) = 0;
    // cookie is the camera shared by the draw calls for this subtree.
    virtual Genresult DACOM_API DrawNodes(void* cookie, IDAComponent* startNode) = 0;
    virtual Genresult DACOM_API GetDrawCookie() = 0;
    virtual Genresult DACOM_API CreateNamedNode(const char* name, void* param2) = 0;
    virtual Genresult DACOM_API AttachNode(IDAComponent* parent, IDAComponent* child) = 0;
    virtual Genresult DACOM_API AttachNodeFiltered(void* filterArgument, IDAComponent* child) = 0;
    virtual Genresult DACOM_API DetachNode(IDAComponent* node) = 0;
    // Mark the subtree dead and detach it, children first.
    virtual Genresult DACOM_API SubmitNode(IDAComponent* node) = 0;
    virtual Genresult DACOM_API SubmitChildNodes(IDAComponent* node) = 0;
    virtual Genresult DACOM_API GetRootNode(IDAComponent** out) = 0;
    virtual Genresult DACOM_API FindNode(IDAComponent** out, void* searchKey,
                                         IDAComponent* startNode) = 0;
    virtual Genresult DACOM_API SetUpdateCallback(void* fn) = 0;
    virtual Genresult DACOM_API SetFilterCallback(void* fn) = 0;
    virtual Genresult DACOM_API BeginDraw() = 0;
    virtual Genresult DACOM_API EndDraw() = 0;
    virtual Genresult DACOM_API SetUseMaterialBatcher(unsigned char value) = 0;
    virtual Genresult DACOM_API GetUseMaterialBatcher() = 0;
    virtual Genresult DACOM_API EnqueueAppearance(void* listIndex, IDAComponent* appearance) = 0;
    virtual void* DACOM_API GetVertexBufferHandle() = 0;
    virtual Genresult DACOM_API SetDrawFlags(const AlchemyDrawFlags* flags) = 0;
    // Copies the draw counters of the current draw bracket into out[0] to
    // out[ALCHEMY_DRAW_COUNTER_COUNT - 1].
    virtual Genresult DACOM_API CopyCounters(unsigned long* out) = 0;
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
    virtual Genresult DACOM_API GetUseDynamicVB() = 0;
    virtual Genresult DACOM_API GetCopyToDynamicVB() = 0;
};

// The mesh appearance's instance object. Its only implementation is freelancer.exe's
// FLFxMesh; alchemy.dll consumes it. The method names follow what FLFxMesh does in each.
struct IFxMesh : IDAComponent
{
    // IEngine::SetInstanceMatrix.
    virtual Genresult DACOM_API SetTransform(const Transform* xform) = 0;
    // IEngine::GetInstanceTransform.
    virtual const Transform* DACOM_API GetTransform() = 0;
    // IEngine::UpdateInstance(inst, 0, deltaBits).
    virtual Genresult DACOM_API Update(void* deltaBits) = 0;
    // Draws with ZWRITEENABLE off and ZFUNC LESSEQUAL.
    virtual Genresult DACOM_API Render(void* camera) = 0;
    // Drops the material and the instance.
    virtual Genresult DACOM_API Destroy() = 0;
    // Returns -1.
    virtual Genresult DACOM_API Slot8(void* param1) = 0;
};

// The factory alchemy.dll keeps through IFxRuntime::BindMeshFactory; the mesh appearance
// calls CreateMesh with two of its own values, a world position and the out pointer. Its
// only implementation is freelancer.exe's FLFxMeshFactory. The interface has no destructor
// (no virtual destructors on DACOM interfaces), and the implementation deletes itself.
struct IFxMeshFactory : IDAComponent
{
    virtual Genresult DACOM_API CreateMesh(void* meshID, void* meshName, Vector const* position,
                                      IFxMesh** out) = 0;
};

struct IFxRuntime : IDAComponent
{
    virtual Genresult DACOM_API BindAlchemy(IAlchemy* alchemy) = 0;
    virtual Genresult DACOM_API BindUnknown(void* value) = 0;
    virtual Genresult DACOM_API BindEffectLibrary(IFxEffectLibrary* library) = 0;
    virtual Genresult DACOM_API GetAlchemy(void** out) = 0;
    virtual Genresult DACOM_API GetUnknown(void** out) = 0;
    virtual Genresult DACOM_API GetEffectLibrary(void** out) = 0;
    virtual Genresult DACOM_API BindMeshFactory(IFxMeshFactory* factory) = 0;
    virtual Genresult DACOM_API GetMeshFactory(void** out) = 0;
};

using EffectLibraryEnumCallback = int(__cdecl*)(IFxEffectArchetype* archetype, void* context);

struct IFxEffectLibrary : IDAComponent
{
    // Two independent raw bindings, stored without AddRef.
    virtual Genresult DACOM_API BindAlchemy(IAlchemy* alchemy, IFxNodeLibrary* nodeLibrary) = 0;
    virtual Genresult DACOM_API InsertArchetype(IFxEffectArchetype* archetype,
                                                unsigned long* outHash) = 0;
    virtual Genresult DACOM_API RemoveByHash(unsigned long hash) = 0;
    virtual Genresult DACOM_API CreateEffect(IDAComponent* rootParent, void* key,
                                             IFxEffect** out) = 0;
    virtual Genresult DACOM_API SaveALE(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API LoadALE(IFileSystem* fileSystem) = 0;
    virtual Genresult DACOM_API ClearEffects() = 0;
    virtual Genresult DACOM_API EnumerateArchetypes(EffectLibraryEnumCallback callback,
                                                    void* context) = 0;
    virtual Genresult DACOM_API FindByHash(unsigned long hash,
                                           IFxEffectArchetype** out) = 0;
    virtual Genresult DACOM_API MakeUniqueName(const char* name, const char** out) = 0;
    virtual Genresult DACOM_API RemapAllRec16FieldD(unsigned long oldID,
                                                    unsigned long newID) = 0;
    // ClearEffects, return 0. The factory calls it on every new library with the creation
    // descriptor.
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};

// Combine node classes to select which parts of an effect to query or stop.
enum FXNodeClass : unsigned long
{
    FX_NODE_CLASS_EMITTER = 0x1,
    FX_NODE_CLASS_FIELD = 0x2,
    FX_NODE_CLASS_APPEARANCE = 0x4,
    FX_NODE_CLASS_ALL = FX_NODE_CLASS_EMITTER | FX_NODE_CLASS_FIELD | FX_NODE_CLASS_APPEARANCE
};

// The transform slots of IFxEffect::SetTransform / GetTransform and of a node's
// GetNodeTransform / SetNodeTransform.
enum FXTransformSlot : unsigned long
{
    FX_TRANSFORM_WORLD = 0, // the composed world transform
    FX_TRANSFORM_LOCAL = 1  // the raw local transform
};

struct IFxEffect : IDAComponent
{
    virtual Genresult DACOM_API SetTransform(unsigned long slot, const Transform* source) = 0;
    // Forwards to a node's GetNodeTransform.
    virtual Genresult DACOM_API GetTransform(unsigned long slot, Transform** out) = 0;
    // Forwards to every node's SetNodeAge.
    virtual Genresult DACOM_API SetAge(float age) = 0;
    // Forwards to every node's SetNodeOuterTime.
    virtual Genresult DACOM_API SetOuterTime(float outerTime) = 0;
    virtual Genresult DACOM_API ComposeTransforms(void* deltaBits) = 0;
    virtual Genresult DACOM_API Update(void* deltaBits) = 0;
    virtual Genresult DACOM_API Draw(void* cookie) = 0;
    // Return the matching node without adding a reference. A miss leaves out untouched.
    virtual Genresult DACOM_API FindNodeByID(void* id, void** out) = 0;
    // Returns 1 when no live nodes of the selected classes remain.
    virtual Genresult DACOM_API IsFinished(unsigned long nodeClasses) = 0;
    virtual Genresult DACOM_API EnumerateNodes(void* callback, void* context) = 0;
    // Stop only emitters to let existing particles fade, or select all classes for teardown.
    virtual Genresult DACOM_API DestroyNodes(unsigned long nodeClasses) = 0;
    // Forwards to every node's SetNodeLODInput.
    virtual Genresult DACOM_API SetLODInput(float lodInput) = 0;
    virtual Genresult DACOM_API GetBoundingSphere(BoundingSphere* outSphere) = 0;
    virtual Genresult DACOM_API GetBoundComponent(void** out) = 0;
    // The scalar deleting destructor's slot.
    virtual Genresult DACOM_API DestructorSlot() = 0;
    virtual Genresult DACOM_API Initialize(ComponentDesc* desc) = 0;
};
