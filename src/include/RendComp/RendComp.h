// The interfaces of the renderer and the file records of its meshes. See docs/re/render.md.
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

// Flags of IRenderer2::RenderInstance. Other bits are passed on to the plugins.
enum RenderInstanceFlag
{
    DRAW_PICK_SWITCH = 0x08,     // pick the level of detail by distance
    DRAW_ROTATE_OFFSET = 0x10,   // rotate the offset of the matrix by the matrix
    DRAW_CONJUGATE = 0x20,      // relative to the world: world * matrix * inverse world
    DRAW_MATRIX_READY = 0x40,    // the matrix is used as it is
    DRAW_KEEP_CURRENT = 0x80,    // draw the current level of detail
    DRAW_NO_CULL = 0x100,        // draw also outside the view
    DRAW_NO_CHILDREN = 0x2000,   // leave out the child instances
    // The TriMesh plugin draws from its own vertices.
    DRAW_NO_VERTEX_COPY = 0x8000,
};

struct ICamera;

struct IRenderer2 : IDAComponent
{

    // lod is a distance.
    virtual int DACOM_API QueryGeometry(ArchetypeIndex id, float lod, int queryMode, unsigned long flags,
                                        void* unusedA, int* out, void* unusedB) = 0;
    virtual int DACOM_API GetBounds(ArchetypeIndex id, float lod, float* out) = 0;
    virtual int DACOM_API GetCentroid(ArchetypeIndex id, float lod, void* out) = 0;
    virtual int DACOM_API RenderInstance(ICamera* camera, InstanceIndex inst, float threshold, unsigned long flags,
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
    // lodIndex is the number of the level.
    virtual int DACOM_API QueryGeometryAtLOD(ArchetypeIndex id, int lodIndex, int queryMode,
                                             unsigned long flags, void* unusedA, int* out, void* unusedB) = 0;
    virtual int DACOM_API SetArchetypeRootLODSelection(ArchetypeIndex id, void* unused,
                                                       unsigned long flags) = 0;
    // The selection belongs to the archetype and so changes all its instances.
    virtual int DACOM_API SetInstanceRootLODSelection(InstanceIndex id, void* unused,
                                                      unsigned long flags) = 0;
    virtual int DACOM_API GetArchetypeRootLODSelection(ArchetypeIndex key, void* unused,
                                                       unsigned long* out) = 0;
    virtual int DACOM_API GetInstanceRootLODSelection(InstanceIndex id, void* unused,
                                                      unsigned long* out) = 0;
};

// A mesh plugin. A handle is the plugin's archetype for one level of detail.
struct IRenderComponent : IDAComponent
{
    // Null when the plugin cannot read the file.
    virtual void* DACOM_API Claim(IFileSystem* file) = 0;
    // Null when the plugin cannot copy.
    virtual void* DACOM_API CloneHandle(void* handle) = 0;
    virtual void DACOM_API DestroyHandle(void* handle) = 0;
    virtual Genresult DACOM_API QueryHandle(void* handle, const char* iid, void** out) = 0;
    virtual bool DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) = 0;
    virtual void DACOM_API DestroyMeshInstance(InstanceIndex instID, void* handle) = 0;
    // Advances the animation.
    virtual void DACOM_API UpdateMeshInstance(InstanceIndex instID, float seconds) = 0;
    virtual Genresult DACOM_API QueryMeshInstance(InstanceIndex instID, void* handle, const char* iid,
                                                  void** out) = 0;
    virtual void DACOM_API UpdateMeshInstances(float seconds) = 0;
    // query 0 or 2 asks for the triangles, 3 for the vertices. False for another query.
    virtual bool DACOM_API QueryGeometry(void* handle, int query, unsigned long flags, int* outCount) = 0;
    virtual bool DACOM_API GetBounds(void* handle, float* out) = 0;
    virtual bool DACOM_API GetCentroid(void* handle, Vector* out) = 0;
    // Draws the level of the last BindMeshInstance.
    virtual bool DACOM_API RenderInstance(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                          const Transform* xform, IMaterial* override) = 0;
    virtual bool DACOM_API BindMeshInstance(InstanceIndex inst, void* handle) = 0;
};

struct IMatHookUp : IDAComponent
{
    virtual int DACOM_API HookUpMaterials() = 0;
};

struct IRenderableMesh : IDAComponent
{
    virtual int DACOM_API GetVertexCount(int* out) = 0;
    virtual int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) = 0;
    virtual int DACOM_API GetIndexCount(int* out) = 0;
    // count must be the result of GetIndexCount. A TriMesh copies only its first face group.
    virtual int DACOM_API CopyIndices(unsigned short** dest, int count) = 0;
};

struct VmeshRef;
struct VmeshDataHeader;
struct VmeshFacegroup;

// The part interface of a VMesh. IID_IVMeshLibrary asks a part for this interface and the library
// for IVMeshLibrary.
struct IVMeshPart : IDAComponent
{
    virtual bool DACOM_API Draw(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                const Transform* xform, IMaterial* override) = 0;
    // Selects the buffers and returns the place of the part in them. False when that fails.
    virtual bool DACOM_API Prepare(VBListing* listing, IBScratch* scratch) = 0;
    virtual VmeshRef* DACOM_API GetRef() const = 0;
    virtual VmeshDataHeader* DACOM_API GetHeader() const = 0;     // null without data
};

struct ISphereMesh : IDAComponent
{
    virtual int DACOM_API SetLODDistanceScale(float value) = 0;
    virtual int DACOM_API GetLODDistanceScale(float* out) = 0;
    virtual int DACOM_API SetMaxTessellationLevel(int value) = 0;
    virtual int DACOM_API GetMaxTessellationLevel(int* out) = 0;
    virtual int DACOM_API SetRadius(float value) = 0;
    virtual int DACOM_API GetRadius(float* out) = 0;
    virtual int DACOM_API RequestRebuild(void* unused) = 0;
    virtual int DACOM_API GetMaterialCount(int* outCount) = 0;
    virtual int DACOM_API SetMaterial(int index, IMaterial* material) = 0;
    virtual int DACOM_API GetMaterial(int index, IMaterial** out) const = 0;
};

struct ITriMeshAnim : IDAComponent
{
    virtual void AdvanceUVAnimation(float dt) = 0;
};

struct IVMeshLibrary : IDAComponent
{
    virtual void* DACOM_API Load(IFileSystem* file, int lodFilter) = 0;
    virtual void DACOM_API Unload(void* handle) = 0;
};

// The start of a VMeshData leaf. The face groups, the indices and the vertices follow.
#pragma pack(push, 1)
struct VmeshDataHeader
{
    // Bit 0: the indices are relative to their face group. Older files without it are not loaded.
    unsigned char Flags;
    unsigned char Unread01[3];
    unsigned long PrimitiveType; // D3DPRIMITIVETYPE
    unsigned short FaceGroups;
    unsigned short Indices;
    unsigned short Fvf;
    unsigned short Vertices;

    const VmeshFacegroup* Facegroups() const;
    VmeshFacegroup* Facegroups();
    const unsigned short* IndexArray() const;
    unsigned short* IndexArray();
    const unsigned char* VertexArray() const;
    unsigned char* VertexArray();
};

// The VMeshRef leaf: a part of the mesh data with the number CRC.
struct VmeshRef
{
    unsigned long Size;         // of this record; not read
    unsigned long CRC;          // of the name of the .vms file
    unsigned short VertexStart;
    unsigned short VertexCount;
    unsigned short IndexStart;
    unsigned short IndexCount;
    unsigned short FacegroupStart;
    unsigned short FacegroupCount;
    unsigned long Bounds[6];    // bounding box
    Vector Center;
    float Radius;
};

struct VmeshFacegroup
{
    unsigned long MaterialCRC;
    unsigned short VertexBegin; // added to the indices of the group
    unsigned short VertexEnd;   // included
    unsigned short IndexCount;
    unsigned short Unused;      // 0xcc in the stock files; not read
};

// The start of a VWireData leaf; the indices follow.
struct VwireDataHeader
{
    unsigned short HeaderSize;  // of this record; not read
    unsigned short UnusedZero;  // not read
    unsigned long CRC;          // of the mesh data
    unsigned short IBBias;      // first vertex in the mesh data
    unsigned short RemapCount;  // read by the client
    unsigned short Count;       // indices
    unsigned short NumVertices;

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
