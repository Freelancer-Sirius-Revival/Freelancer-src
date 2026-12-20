// The public ABI of RendComp.dll: the documented interface ids, the component names and the
// on-disk records of its meshes.
//
// Method names describe observed behavior; the slot order is unchanged. See docs/re/render.md.
//
// Retail: RendComp.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Render/IMaterial.h"


static const char* const NAME_RENDER_MANAGER = "RenderManager";
static const char* const NAME_VMESH = "VMesh";
static const char* const NAME_TRI_MESH = "TriMesh";
static const char* const NAME_SPHERE_MESH = "SphereMesh";
static const char* const NAME_VMESH_LIBRARY = "VMeshLibrary";
static const char* const NAME_VMESH_WIRE = "VMeshWire";

// IEngineComponent is declared in src/include/EngBase/EngBase.h.

// The flags of IRenderer2::RenderInstance that g_RenderManager's RenderInstance acts on, and
// DRAW_NO_VERTEX_COPY, which only the plugins read. The plugins' RenderInstance take further
// bits (0x1000, 0x4000) that are only passed on. The client sets 0x200 too, which nothing in
// RendComp reads.
enum RenderInstanceFlag
{
    DRAW_PICK_SWITCH = 0x08,     // pick the LOD by distance (FLODSet::Pick)
    DRAW_ROTATE_OFFSET = 0x10,   // rotate the matrix offset by its own 3x3
    DRAW_CONJUGATE = 0x20,      // matrix := World * matrix * World^-1
    DRAW_MATRIX_READY = 0x40,    // the matrix is used as given
    DRAW_KEEP_CURRENT = 0x80,    // draw the current LOD
    DRAW_NO_CULL = 0x100,        // skip ICamera ClassifySphere, rank 4
    DRAW_NO_CHILDREN = 0x2000,   // do not recurse into child instances
    // Passed on to the plugins: the TriMesh plugin then draws without copying the vertices
    // into vertex memory (its part flag 0x80).
    DRAW_NO_VERTEX_COPY = 0x8000,
};

// ICamera is declared in ICamera.h.
struct ICamera;

struct IRenderer2 : IDAComponent
{

    // Choose an LOD by distance and pass the same float bits to its plugin.
    virtual int DACOM_API QueryGeometry(ArchetypeIndex id, float lod, void* queryMode, void* flags,
                                        void* param5, int* out, void* param7) = 0;
    virtual int DACOM_API GetBounds(ArchetypeIndex id, float lod, float* out) = 0;
    virtual int DACOM_API GetCentroid(ArchetypeIndex id, float lod, void* out) = 0;
    virtual int DACOM_API NoOp(void* param1, void* param2, void* param3, void* param4, void* param5,
                               void* param6, void* param7) = 0;
    virtual int DACOM_API RenderInstance(void* camera, InstanceIndex inst, float threshold, unsigned long flags,
                                const Transform* xform, void* extra) = 0;
    virtual int DACOM_API GetInstanceLODCount(InstanceIndex inst, int* out) = 0;
    virtual int DACOM_API GetInstanceCurrentLOD(InstanceIndex inst, int* out) = 0;
    virtual int DACOM_API SetInstanceLOD(InstanceIndex inst, int index) = 0;
    virtual int DACOM_API GetArchetypeLODCount(ArchetypeIndex id, int* out) = 0;
    virtual int DACOM_API GetArchetypeCurrentLOD(ArchetypeIndex id, int* out) = 0;
    virtual int DACOM_API SetArchetypeLOD(ArchetypeIndex id, int index) = 0;
    virtual int DACOM_API GetArchetypeLODRange(ArchetypeIndex id, int index, float* outNearDistance,
                                               float* outFarDistance) = 0;
    virtual int DACOM_API SetArchetypeLODRange(ArchetypeIndex id, int index, float nearDistance,
                                               float farDistance) = 0;

    virtual int DACOM_API GetInstanceLODRange(InstanceIndex inst, int index, float* outNearDistance,
                                              float* outFarDistance) = 0;
    virtual int DACOM_API SetInstanceLODRange(InstanceIndex inst, int index, float nearDistance,
                                              float farDistance) = 0;
    // Select an explicit index and pass the bits of 1.0f as the plugin's LOD.
    virtual int DACOM_API QueryGeometryAtLOD(ArchetypeIndex id, void* lodIndex, void* queryMode,
                                             void* flags, void* param5, int* out, void* param7) = 0;
    virtual int DACOM_API SetArchetypeRootLODSelection(ArchetypeIndex id, void* param2,
                                                       unsigned long flags) = 0;
    // Change the selection on the instance's shared archetype.
    virtual int DACOM_API SetInstanceRootLODSelection(InstanceIndex id, void* param2,
                                                      void* flags) = 0;
    virtual int DACOM_API GetArchetypeRootLODSelection(ArchetypeIndex key, void* param2,
                                                       unsigned long* out) = 0;
    virtual int DACOM_API GetInstanceRootLODSelection(InstanceIndex id, void* param2,
                                                      unsigned long* out) = 0;
};

// A mesh plugin of the RenderManager. A handle is the plugin's archetype for one LOD level.
struct IRenderComponent : IDAComponent
{
    // The handle for the LOD level in file; null when the plugin does not claim it.
    virtual void* DACOM_API Claim(IFileSystem* file) = 0;
    // A copy of the handle's archetype; null when the plugin does not copy.
    virtual void* DACOM_API CloneHandle(void* handle) = 0;
    virtual void DACOM_API DestroyHandle(void* handle) = 0;
    virtual Genresult DACOM_API QueryHandle(void* handle, const char* iid, void** out) = 0;
    virtual bool DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) = 0;
    virtual void DACOM_API DestroyMeshInstance(InstanceIndex instID, void* handle) = 0;
    // Advance the instance's animation by seconds.
    virtual void DACOM_API UpdateMeshInstance(InstanceIndex instID, float seconds) = 0;
    virtual Genresult DACOM_API QueryMeshInstance(InstanceIndex instID, void* handle, const char* iid,
                                                  void** out) = 0;
    virtual void DACOM_API UpdateMeshInstances(float seconds) = 0;
    // The triangle count (query 0 or 2) or the vertex count (query 3) into *outCount; false
    // for a query the plugin does not answer.
    virtual bool DACOM_API QueryGeometry(void* handle, int query, unsigned long flags, int* outCount) = 0;
    virtual bool DACOM_API GetBounds(void* handle, float* out) = 0;
    virtual bool DACOM_API GetCentroid(void* handle, Vector* out) = 0;
    // Draw the instance at the LOD the last BindMeshInstance chose.
    virtual bool DACOM_API RenderInstance(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                          const Transform* xform, IMaterial* override) = 0;
    virtual bool DACOM_API BindMeshInstance(InstanceIndex inst, void* handle) = 0;
};

// IMesh — see Render/IMesh.h (shared with FLMaterialsInternal.h).

struct IMatHookUp : IDAComponent
{
    virtual int DACOM_API HookUpMaterials() = 0;
};

struct IRenderableMesh : IDAComponent
{
    virtual int DACOM_API GetVertexCount(int* out) = 0;
    virtual int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) = 0;
    virtual int DACOM_API GetIndexCount(int* out) = 0;
    // Pass the exact count reported by GetIndexCount. TriMesh copies only the first group.
    virtual int DACOM_API CopyIndices(unsigned short** dest, int count) = 0;
};

struct VmeshRef;
struct VmeshDataHeader;
struct VmeshFacegroup;

// VMesh archetype facet queried as IID_IVMeshLibrary.
// The library component exposes a different facet for the same IID.
struct IVMeshPart : IDAComponent
{
    // Draw every facegroup of the part.
    virtual bool DACOM_API Draw(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                const Transform* xform, IMaterial* override) = 0;
    // Make the group VB/IB current; fills a VB listing {VB, FVF, base vertex} and an IB scratch
    // {IB, start index}.
    virtual bool DACOM_API Prepare(VBListing* listing, IBScratch* scratch) = 0;
    virtual VmeshRef* DACOM_API GetRef() = 0;
    virtual VmeshDataHeader* DACOM_API GetHeader() = 0;     // 0 without data
};

struct ISphereMesh : IDAComponent
{
    virtual int DACOM_API SetLODDistanceScale(float value) = 0;
    virtual int DACOM_API GetLODDistanceScale(float* out) = 0;
    virtual int DACOM_API NoOp05(void* param1) = 0;
    virtual int DACOM_API NoOp06(void* param1) = 0;
    virtual int DACOM_API SetMaxTessellationLevel(int value) = 0;
    virtual int DACOM_API GetMaxTessellationLevel(int* out) = 0;
    virtual int DACOM_API SetRadius(float value) = 0;
    virtual int DACOM_API GetRadius(float* out) = 0;
    virtual int DACOM_API RequestRebuild(void* param1) = 0;
    virtual int DACOM_API GetMaterialCount(int* outCount) = 0;
    virtual int DACOM_API SetMaterial(int index, IMaterial* material) = 0;
    virtual int DACOM_API GetMaterial(int index, IMaterial** out) = 0;
};

struct ITriMeshAnim : IDAComponent
{
    virtual void AdvanceUVAnimation(float dt) = 0;
};

// The g_VMeshLibrary loading face (DALib / MaterialLib::Load).
struct IVMeshLibrary : IDAComponent
{
    virtual void* DACOM_API Load(IFileSystem* file, int lodFilter) = 0;
    virtual void DACOM_API Unload(void* handle) = 0;
};

// IVMeshWire — see Render/IMesh.h (shared with FLMaterialsInternal.h).

// VMeshData leaf header. Facegroups (0xC each) follow at +0x10, then Indices ushorts, then the
// vertices (stride from Fvf). +0x01..+0x03 are unread.
#pragma pack(push, 1)
struct VmeshDataHeader
{
    // +0x00 bit0 set = facegroup-relative indices (VmeshGroup::EnsureIB);
    // clear = "mesh in old format" (VMeshDataLoad refuses it)
    unsigned char Flags;
    unsigned char Unread01[3];  // +0x01..+0x03 unread
    unsigned long PrimitiveType; // +0x04 IMaterial::Submit PrimType, IMesh GetFaceGroupPrimitiveType
    unsigned short FaceGroups;  // +0x08
    unsigned short Indices;     // +0x0A
    unsigned short Fvf;         // +0x0C
    unsigned short Vertices;    // +0x0E

    // The arrays that follow the header in the leaf.
    const VmeshFacegroup* Facegroups() const;
    VmeshFacegroup* Facegroups();
    const unsigned short* IndexArray() const;
    unsigned short* IndexArray();
    const unsigned char* VertexArray() const;
    unsigned char* VertexArray();
};

// VMeshRef record 0x3C. +0x00 unread. +0x04 is the VMeshData CRC.
struct VmeshRef
{
    unsigned long Field_0x00;   // +0x00 unread
    unsigned long CRC;          // +0x04 VMeshData key (CFVMeshPart::HookUp)
    unsigned short VertexStart; // +0x08 VMeshFillChannelRecord / CFVMeshPart::Prepare
    unsigned short VertexCount; // +0x0A
    unsigned short IndexStart;  // +0x0C CFVMeshPart::Prepare / Draw
    unsigned short IndexCount;  // +0x0E IRenderableMesh GetIndexCount / CopyIndices
    unsigned short FacegroupStart; // +0x10
    unsigned short FacegroupCount; // +0x12
    unsigned long Bounds[6];    // +0x14 bounding box, copied out whole by IRenderComponent GetBounds
    Vector Center;              // +0x2C (CreateMeshInstance / GetCentroid)
    float Radius;               // +0x38 (CreateMeshInstance / SetInstanceExtent)
};

// Facegroup 0xC (header +0x10 + 12 * index).
struct VmeshFacegroup
{
    unsigned long MaterialCRC;  // +0x00 IMaterialLibrary FindMaterialByCRC key (CFVMeshPart::HookUp)
    unsigned short VertexBegin; // +0x04 added onto each index (VmeshGroup::EnsureIB), Submit Start
    unsigned short VertexEnd;   // +0x06 Submit Count = End - Begin + 1 (CFVMeshPart::Draw)
    unsigned short IndexCount;  // +0x08
    unsigned short Field_0x0a;  // +0x0A
};

// VWireData header 0x10 before the index array. +0x00/+0x02 unread.
struct VwireDataHeader
{
    unsigned short Field_0x00;  // +0x00
    unsigned short Field_0x02;  // +0x02
    unsigned long CRC;          // +0x04 VMeshData key (GetMeshData / Draw)
    unsigned short IBBias;      // +0x08 added to VmeshData::BaseVertex for SelectIB (Draw)
    unsigned short RemapCount;  // +0x0A unread in RendComp (the exe part cache reads it)
    unsigned short Count;       // +0x0C index count: CopyIndices and the draw count
    unsigned short NumVertices; // +0x0E IRPDraw numVertices

    // The Count indices that follow the header in the leaf.
    const unsigned short* IndexArray() const
    {
        return reinterpret_cast<const unsigned short*>(this + 1);
    }
};
#pragma pack(pop)

static_assert(sizeof(VmeshDataHeader) == 0x10, "VMeshData header 0x10");

static_assert(sizeof(VmeshRef) == 0x3C, "VMeshRef 0x3C");
static_assert(sizeof(VmeshFacegroup) == 0xC, "facegroup 0xC");
static_assert(sizeof(VwireDataHeader) == 0x10, "VWireData header 0x10");

inline const VmeshFacegroup* VmeshDataHeader::Facegroups() const
{
    return reinterpret_cast<const VmeshFacegroup*>(this + 1);
}

inline VmeshFacegroup* VmeshDataHeader::Facegroups()
{
    return reinterpret_cast<VmeshFacegroup*>(this + 1);
}

inline const unsigned short* VmeshDataHeader::IndexArray() const
{
    return reinterpret_cast<const unsigned short*>(Facegroups() + FaceGroups);
}

inline unsigned short* VmeshDataHeader::IndexArray()
{
    return reinterpret_cast<unsigned short*>(Facegroups() + FaceGroups);
}

inline const unsigned char* VmeshDataHeader::VertexArray() const
{
    return reinterpret_cast<const unsigned char*>(IndexArray() + Indices);
}

inline unsigned char* VmeshDataHeader::VertexArray()
{
    return reinterpret_cast<unsigned char*>(IndexArray() + Indices);
}
