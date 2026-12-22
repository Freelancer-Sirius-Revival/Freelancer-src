// The records and helper functions that the sources of the renderer share.
//
// Retail: RendComp.dll.

#pragma once

#include "RendComp/RendComp.h"
#include "DACOM/AggregatedComponent.h"
#include "DACOM/CountedComponent.h"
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

inline bool IsValidHandle(const void* handle)
{
    return handle != nullptr;
}

// The distance up to which a model with one level of detail is drawn.
extern float g_SingleLodDistance;

// Each registers one component; called by DllMain in this order. RegisterVMesh also registers the VMesh library
// and the VMesh wire component.
void RegisterRenderManager();  // RenderManager.cpp
void RegisterTriMesh();        // TriMesh.cpp
void RegisterSphereMesh();     // SphereMeshPlugin.cpp
void RegisterVMesh();          // FVMeshPlugin.cpp
void RegisterVMeshLibrary();   // FVMeshLibrary.cpp
void RegisterVMeshWire();      // FVMeshWire.cpp

// What the renderer gives a plugin's factory.
struct RenderPluginDesc : ComponentDesc
{
    IDAComponent* Parent;
    IEngine* Engine;
};

// One level of detail. The plugin is not owned.
struct FLODEntry
{
    void* Handle;
    IRenderComponent* Plugin;
};

// The levels of an archetype. LODRanges has the LODCount + 1 distances between them.
struct FLODSet
{
    std::vector<FLODEntry> Entries;
    int LODCount;
    int CurrentLOD;
    bool RootLODSelection;
    std::vector<float> LODRanges;

    FLODSet() : LODCount(0), CurrentLOD(0), RootLODSelection(false) {}

    void Resize(int count);
    void Assign(const FLODSet& src);
    FLODEntry* Pick(float distance);
};

struct VmeshGroup;

// Names the mesh data of a .vms file. Two model files can have different data with the same name,
// so the size and the header of the leaf belong to the name.
struct VmeshDataID
{
    unsigned long CRC;          // of the name of the .vms file
    unsigned long LeafSize;     // 0 for any data with this name
    VmeshDataHeader Header;     // empty when LeafSize is 0
};

// The mesh data of one .vms file, shared by all parts that use it.
struct VmeshData
{
    unsigned long CRC;
    unsigned long LeafSize;
    char* Name;                 // the name of the .vms file
    IMaterial** Materials;      // one for each face group
    void* VertexBuffer;         // of the group
    unsigned long Fvf;
    unsigned long BaseVertex;   // of this mesh in the buffer of the group
    void* IndexBuffer;          // of the group
    unsigned long StartIndex;   // of this mesh in the buffer of the group
    VmeshData* Next;
    VmeshData* Prev;
    VmeshGroup* Group;
    int RefCount;
    VmeshDataHeader* Header;   // the whole leaf, owned

    VmeshData(const char* name, VmeshDataHeader* header, unsigned long leafSize);
    ~VmeshData();

    int AddRef();
    int Release();
};

// Bit of VmeshDataHeader::Flags.
static const int VMESH_FACEGROUP_RELATIVE_INDICES = 1;

// Meshes with the same vertex format, which share a vertex and an index buffer.
struct VmeshGroup
{
    int GetCount() const { return m_Count; }

private:
    unsigned long m_VertexTotal;
    unsigned long m_IndexTotal;
    unsigned long m_Fvf;          // 0 before the first mesh
    void* m_VertexBuffer;
    void* m_IndexBuffer;
    VmeshData* m_First;
    VmeshData* m_Last;
    int m_Count;

public:
    int EnsureVB();
    void DestroyVB();
    void DestroyIB();

    void ReleaseBuffers();

    // False when the mesh has another vertex format.
    bool Add(VmeshData* data);

    // Returns the number of meshes left. The last one deletes the group.
    int Remove(VmeshData* data);

    int EnsureIB(unsigned long baseVertex);
};

void ReleaseIf(IDAComponent* object);

// The outputs are borrowed.
void PipelineApplySubmit(ICamera* camera, InstanceIndex inst, const void* extraXform,
                         const Transform** outCameraView, const Transform** outWorld);
void VectorNegate3(const Vector* src, Vector* dest);
Matrix* TransposeXform3X3(const Transform* src, Matrix* dest);

VmeshData* VMeshDataLoad(IFileSystem* file, const char* name);
// The result is borrowed; null when the data is not loaded.
VmeshData* VMeshDataFind(const VmeshDataID& id);
// The mesh data that a part of a model file uses. file is the model file or a node in it.
VmeshDataID VMeshDataIDForPart(IFileSystem* file, unsigned long crc);

struct MeshStreamView;

bool VMeshChannelPresent(unsigned long fvf, unsigned int channelID);
int VMeshChannelByteOffset(unsigned long fvf, unsigned int channelID);
// False, without writing out, when the vertices do not have the channel.
bool VMeshFillChannelRecord(const VmeshDataHeader* header, unsigned long vertexStart,
                            unsigned long vertexCount, unsigned int channelID,
                            MeshStreamView* out);
void VMeshBuildVertexDesc(const VmeshDataHeader* header, unsigned long vertexStart,
                          unsigned long vertexCount, RpVertexSrcDesc* out);

// The interfaces of the module. CRenderManager::Initialize fills the record and its destructor
// releases it. The mesh library also uses it and is created before the manager.
struct RendCompServices
{
    IRenderPipeline* Pipeline;
    IRPDraw* Draw;
    IRPIndexBuffer* IndexBuffer;
    IRPVertexBuffer* VertexBuffer;
    IVertexBufferManager* VBManager;
    IMaterialLibrary* MaterialLibrary;
    IEngine* Engine; // borrowed: the engine owns the manager
};

extern RendCompServices g_Services;
