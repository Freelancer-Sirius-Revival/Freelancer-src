// Internal declarations of the renderer module: the render plugin and LOD set records, the
// shared VMesh data, group and key types, the retail FDUMP source paths, and the shared helper
// and global declarations (render pipeline, material library, math engine accessors).
//
// The TriMesh types are in TriMeshArch.h. The public interfaces are in src/include/RendComp/RendComp.h.
//
// Retail: RendComp.dll.

#pragma once

#include "RendComp/RendComp.h"
#include "DACOM/DacomComponentFactory.h"
#include "Render/Slots.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "ReadFile/ReadFile.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <vector>

enum MeshBoxIndex : int
{
    MESH_BOX_MAX_X = 0,
    MESH_BOX_MIN_X = 1,
    MESH_BOX_MAX_Y = 2,
    MESH_BOX_MIN_Y = 3,
    MESH_BOX_MAX_Z = 4,
    MESH_BOX_MIN_Z = 5,
    MESH_BOX_COUNT = 6,
};

// Retail __FILE__ strings, each passed as FDUMP's file argument by the functions of its source file.
// The TriMesh plugin destructor.
static const char* const FILE_TRI_MESH =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\TriMesh\\TriMesh.cpp";
// The TriMesh loader.
static const char* const FILE_TRI_MESH_ARCHETYPE =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\TriMesh\\TriMeshArchetype.cpp";
// Every RenderManager FDUMP.
static const char* const FILE_RENDER_MGR =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\RenderMgr.cpp";
static const char* const FILE_VMESH_DATA =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMeshData.cpp";
static const char* const FILE_VMESH_LIBRARY =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMeshLibrary.cpp";
static const char* const FILE_VMESH_WIRE =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMeshWire.cpp";
static const char* const FILE_VM_PART_ARCH =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\VMesh\\VMPartArch.cpp";
// The sphere archetype load.
static const char* const FILE_SPHERE_MESH_ARCHETYPE =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RendComp\\SphereMesh\\SphereMeshArchetype.cpp";

static const unsigned long REGISTER_PRIORITY = 0x80000000;
static const unsigned long HANDLE_FAIL = 0xFFFFFFFF;
// The far end of the one LOD range WalkPlugins gives an archetype a plugin claims
// (RendCompSetSingleLodDistance).
extern float g_SingleLodDistance;
// UpdateLevel picks a sphere mesh's level by distance; false: always the highest
// (RendCompSetSphereDetailByDistance).
extern bool g_SphereDetailByDistance;

// The six RendComp factories. All share CDacomComponentFactory's QueryInterface, AddRef and
// Release; each has its own CreateInstance.

// Registered inline in DllMain. CreateInstance in RenderManager.cpp.
struct CRenderManagerFactory final : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

// Registered by RegisterTriMesh. CreateInstance in TriMesh.cpp.
struct CTriMeshFactory final : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

// Registered by RegisterSphereMesh. CreateInstance in SphereMeshPlugin.cpp.
struct CSphereMeshFactory final : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

// Registered by RegisterVMesh. CreateInstance in FVMeshPlugin.cpp.
struct CVMeshPluginFactory final : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

// Registered by RegisterVMeshLibrary. CreateInstance in FVMeshLibrary.cpp.
struct CVMeshLibraryFactory final : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

// Registered by RegisterVMeshWire. CreateInstance in FVMeshWire.cpp.
struct CVMeshWireFactory final : CDacomComponentFactory
{
    using CDacomComponentFactory::CDacomComponentFactory;
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** out) override;
};

// The 0x10 descriptor RenderManager's plugin loader (LoadPlugins) hands DACOM CreateInstance
// for every [RenderManager] name. The VMesh factory requires exactly this size, and Parent and
// Engine non-null. InterfaceName is the [RenderManager] line, cut at the first tab/space/';'.
struct RenderPluginDesc : ComponentDesc
{
    IDAComponent* Parent;       // +0x08 the RenderManager's system container (m_Parent)
    IEngine* Engine;            // +0x0C g_Engine
};

static_assert(sizeof(RenderPluginDesc) == 0x10, "render plugin creation descriptor 0x10");

struct PluginNode
{
    PluginNode* Next;
    PluginNode* Prev;
    IRenderComponent* Plugin;
};

// One LOD of a render archetype {handle, plugin}, seeded {-1, 0} by FLODSet::Resize.
// The plugin pointer is a raw copy of the RenderManager plugin list value (no AddRef).
struct FLODEntry
{
    void* Handle;
    IRenderComponent* Plugin;
};

// The value of RenderManager's archetype map. Entries holds LODCount entries, LODRanges
// LODCount + 1 switch distances (Resize).
struct FLODSet
{
    std::vector<FLODEntry> Entries;
    int LODCount;
    int CurrentLOD;
    unsigned char RootLODSelection;            // bit 0 of Set/GetArchetypeRootLODSelection
    std::vector<float> LODRanges;      // Get/SetArchetypeLODRange, Pick

    FLODSet() : LODCount(0), CurrentLOD(0), RootLODSelection(0) {}

    void Resize(int count);
    void Assign(const FLODSet& src);
    FLODEntry* Pick(float distance);
};

struct VmeshGroup;

// The vertex and face data of one .vms mesh, built by VMeshDataLoad.
struct VmeshData
{
    unsigned long CRC;          // DACOM_CRC::GetCRC32(Name)
    char* Name;                 // _strdup of the .vms directory name (case kept)
    IMaterial** Materials;      // one per facegroup, zeroed (VMeshDataLoad)
    void* VertexBuffer;         // the group's VB (VmeshGroup::EnsureVB)
    unsigned long Fvf;          // the group's FVF
    unsigned long BaseVertex;   // first vertex of this mesh inside the group VB
    void* IndexBuffer;          // the group's IB (VmeshGroup::EnsureIB)
    unsigned long StartIndex;   // first index of this mesh inside the group IB
    VmeshData* Next;           // group list
    VmeshData* Prev;
    VmeshGroup* Group;
    int RefCount;
    float SizeKib;              // leaf size * (1/1024), "Memory_VMeshData" LogEvent
    VmeshDataHeader* Header;   // the whole VMeshData leaf, owned

    // Defined in VmeshData.cpp.
    int AddRef();

    int Release();

    // Defined in VmeshData.cpp.
    VmeshData* Construct(const char* name, unsigned long size);

    // Defined in VmeshData.cpp.
    void Destruct();
};

// VmeshDataHeader::Flags bit shared by the loader and the index buffer builder.
static const int VMESH_FACEGROUP_RELATIVE_INDICES = 1;

// Shared-buffer group.
struct VmeshGroup
{
    int GetCount() const { return m_Count; }

private:
    unsigned long m_VertexTotal;  // sum of member Header->Vertices
    unsigned long m_IndexTotal;   // sum of member Header->Indices
    unsigned long m_Fvf;          // 0 until the first member is added
    // The original has two dwords here that construction zeroes; nothing reads them.
    void* m_VertexBuffer;
    void* m_IndexBuffer;
    VmeshData* m_First;
    VmeshData* m_Last;
    int m_Count;

public:
    int EnsureVB();
    void DestroyVB();
    void DestroyIB();

    // Defined in FVMeshLibrary.cpp.
    void ReleaseBuffers();

    // Defined in FVMeshLibrary.cpp.
    bool Add(VmeshData* data);

    // Defined in FVMeshLibrary.cpp.
    int Remove(VmeshData* data);

    int EnsureIB(unsigned long baseVertex);
};

void ReleaseIf(IDAComponent* object);

// The four per-caller caches (zero-initialised), each filled through MathEngineCached.
extern CI3DMathEngine* g_MathTriMeshDraw; // TriMesh draw (PipelineApplySubmit)
extern CI3DMathEngine* g_MathSphere;      // sphere draw
extern CI3DMathEngine* g_MathVMesh;       // VMesh draw (CFVMeshPart::Draw)
extern CI3DMathEngine* g_MathRenderMgr;   // RenderManager

// Return borrowed pointers to the camera and instance transforms.
void PipelineApplySubmit(ICamera* camera, InstanceIndex inst, const void* extraXform,
                         const Transform** outCameraView, const Transform** outWorld);
void VectorNegate3(const Vector* src, Vector* dest);
Matrix* TransposeXform3X3(const Transform* src, Matrix* dest);
Vector* TransformPoint3(Vector* dest, const Transform* xform, const Vector* point);

// VMeshData layer (src/Engine/RendComp/VmeshData.cpp).
VmeshData* VMeshDataLoad(IFileSystem* file, const char* name);
VmeshData* VMeshDataFind(const NameKey* key);

// One channel of a VMeshData vertex range, described by the {channelId, fvfTestMask,
// elemByteSize} channel table.
struct VmeshChannelRecord
{
    void* Pointer;              // first element of the channel
    int ElemBytes;              // the channel table's element size
    int Stride;                 // FVF vertex stride
    int IndexArray;             // index array pointer (left unwritten by VMeshFillChannelRecord; matches RpVertexStream)
    int VertexCount;
};

bool VMeshChannelPresent(unsigned long fvf, unsigned int channelID);
int VMeshChannelByteOffset(unsigned long fvf, unsigned int channelID);
// For a whole mesh (vertexStart 0, vertexCount Header->Vertices) or a VmeshRef's range: false
// and out untouched when the channel is absent.
bool VMeshFillChannelRecord(const VmeshDataHeader* header, unsigned long vertexStart,
                            unsigned long vertexCount, unsigned int channelID,
                            VmeshChannelRecord* out);
// The vertex-source descriptor of a vertex range.
void VMeshBuildVertexDesc(const VmeshDataHeader* header, unsigned long vertexStart,
                          unsigned long vertexCount, RpVertexSrcDesc* out);

extern IRenderPipeline* g_Pipeline;
extern IRPDraw* g_Draw;
extern IRPIndexBuffer* g_IndexBuffer;
extern IRPVertexBuffer* g_VertexBuffer;
extern IVertexBufferManager* g_VBManager;
extern IMaterialLibrary* g_MaterialLibrary;
extern IEngine* g_Engine;
