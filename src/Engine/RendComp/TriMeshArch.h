// The archetype of a TriMesh: its vertices, face groups and texture animation, with the functions
// that edit them.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h"

#include <cstddef>
#include <memory>
#include <vector>

struct IMaterial;

enum MeshLockSlot : int
{
    MESH_LOCK_POSITION = 0,
    MESH_LOCK_NORMAL = 1,
    MESH_LOCK_TEX0 = 2,
    MESH_LOCK_TEX1 = 3,
    MESH_LOCK_DIFFUSE = 4,
    MESH_LOCK_EDGE_ANGLES = 5,
    MESH_LOCK_EXTRA0 = 6,
    MESH_LOCK_EXTRA1 = 7,
    MESH_LOCK_EXTRA2 = 8,
    MESH_LOCK_EXTRA3 = 9,
    MESH_LOCK_COUNT = 10,
};

// The order in which the file is read. The first five MeshLockSlot values are the same.
enum VertexStreamKind : int
{
    STREAM_POSITION,
    STREAM_NORMAL,
    STREAM_TEX0,
    STREAM_TEX1,
    STREAM_DIFFUSE,
    STREAM_COUNT
};

// How a vertex stream is stored in the file and in the vertex format.
struct VertexStreamInfo
{
    unsigned long Channel;
    const char* PoolLeaf;
    const char* IndexLeaf;
    unsigned long ElementBytes;
    unsigned long FvfClear;
    unsigned long FvfSet;
    unsigned long FvfOnRemove;
};

extern const VertexStreamInfo VERTEX_STREAMS[STREAM_COUNT];

const RpVertexStream& StreamOf(const RpVertexSrcDesc& desc, VertexStreamKind kind);
RpVertexStream& StreamOf(RpVertexSrcDesc& desc, VertexStreamKind kind);
// Null for an edge or extra channel.
RpVertexStream* StreamOfChannel(RpVertexSrcDesc& desc, unsigned long channel);
bool FvfHasStream(unsigned long fvf, VertexStreamKind kind);
// -1 for another channel.
int ExtraStreamIndex(unsigned long channel);

enum TriMeshArchFlag : unsigned long
{
    TRI_MESH_ARCH_LOADED = 0x1,
    TRI_MESH_ARCH_SPHERE_CACHED = 0x2,
    TRI_MESH_ARCH_BOX_CACHED = 0x4,
    TRI_MESH_ARCH_CENTER_CACHED = 0x8
};

// The groups are drawn in this order. After a group of the third bucket or later, the next groups
// cannot use the shared vertices in video memory.
enum TriMeshBucket : int
{
    TRI_BUCKET_OPAQUE = 0,
    TRI_BUCKET_TRANSLUCENT_OR_BATCHED = 1,
    TRI_BUCKET_NO_REUSE = 2,
    TRI_BUCKET_OTHER = 3,
    TRI_BUCKET_UNBOUND = 4,
    TRI_BUCKET_COUNT = 5
};

struct TriMeshGroup
{
    static constexpr unsigned long EXTRA_STREAM_COUNT = 4;

    TriMeshGroup() = default;
    ~TriMeshGroup();
    TriMeshGroup(const TriMeshGroup&) = delete;
    TriMeshGroup& operator=(const TriMeshGroup&) = delete;

    void CopyFrom(const TriMeshGroup* source);
    void SetIndices(unsigned long count, const unsigned short* source);
    void SetEdges(unsigned long count, const unsigned short* indices, const float* angles);
    void Rebase();
    void Unrebase();
    void CopyHeader(const TriMeshGroup* source);
    bool HasChannels(unsigned long channels) const;
    void ConvertStripToList();
    void PrivatizeVertices();

    void AllocateExtraStreams();
    void FreeExtraStreams();
    // Null when the group does not have the channel.
    RpVertexStream* ChannelStream(unsigned long channel);

    unsigned long Type = D3DPT_TRIANGLELIST;   // or D3DPT_TRIANGLESTRIP
    unsigned long MaterialCRC = 0;             // of the name in lower case
    IMaterial* Material = nullptr;
    // Data of the material, set by the editor of the mesh.
    void* MaterialContext = nullptr;
    unsigned long MinIndex = 0;                // smallest index in the file; it is subtracted from Indices
    unsigned long MaxIndex = 0;                // largest index in the file
    std::unique_ptr<unsigned short[]> Indices;
    unsigned long IndexCount = 0;
    std::unique_ptr<unsigned short[]> EdgeIndices; // two for each edge, into the positions
    std::unique_ptr<float[]> EdgeAngles;           // one for each edge
    unsigned long EdgeCount = 0;               // number of edge indices
    RpVertexSrcDesc* Vertices = nullptr;
    RpVertexSrcDesc* SharedVertices = nullptr; // those of the archetype
    unsigned long* ExtraIndexCounts = nullptr;
    RpVertexStream* ExtraStreams = nullptr;    // for the channels MESH_CHANNEL_EXTRA0 to EXTRA3
    unsigned long Bucket = TRI_BUCKET_UNBOUND; // TriMeshBucket
};

// In TriMeshUVAnim::Lookup: the entry has no vertex.
constexpr int UV_SKIP_VERTEX = -1;

// The animation of the texture coordinates. The texts are the names in the file.
struct TriMeshUVAnim
{
    unsigned long LookupCount = 0;     // "UV0_anim_lookup"
    std::unique_ptr<long[]> Lookup;    // the vertex of each entry, or UV_SKIP_VERTEX
    unsigned long FrameCount = 0;      // "UV0_frame_count"
    std::unique_ptr<float[]> Frames;   // "UV0_anim": u and v for each entry and frame
    float Fps = 0.0f;                  // "UV0_fps"
    unsigned long Interpolate = 0;     // "UV0_interpolate"
    float Period = 0.0f;               // seconds
};

std::unique_ptr<TriMeshGroup> TriMeshGroupCopy(const TriMeshGroup* source);
void TriMeshStreamFree(RpVertexStream* stream);
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest,
                       unsigned long indexCount);
void TriMeshDescFree(RpVertexSrcDesc* desc);
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest);
RpVertexSrcDesc* TriMeshDescNew();

class CTriMeshAnim;

class CTriMeshArch : public IMeshEdit
{
public:
    class CHookFacet : public IMatHookUp
    {
    private:
        CTriMeshArch* m_Owner;

    public:
        explicit CHookFacet(CTriMeshArch* owner) : m_Owner(owner) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        int DACOM_API HookUpMaterials() override;
    };

    class CRenderableFacet : public IRenderableMesh
    {
    private:
        CTriMeshArch* m_Owner;

    public:
        explicit CRenderableFacet(CTriMeshArch* owner) : m_Owner(owner) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
        int DACOM_API GetVertexCount(int* out) override;
        int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) override;
        int DACOM_API GetIndexCount(int* out) override;
        int DACOM_API CopyIndices(unsigned short** dest, int count) override;
    };

    int HookUpMaterials() { return m_HookFacet.HookUpMaterials(); }
    const std::vector<std::unique_ptr<TriMeshGroup>>& GetGroups() const { return m_Groups; }
    const TriMeshUVAnim& GetUVAnim() const { return m_UVAnim; }

private:
    CHookFacet m_HookFacet;
    CRenderableFacet m_RenderableFacet;
    std::vector<std::unique_ptr<TriMeshGroup>> m_Groups;
public:
    RpVertexSrcDesc Vertices = {};        // shared by the face groups
private:
    TriMeshUVAnim m_UVAnim;
    // TriMeshArchFlag bits.
    unsigned long m_Flags;
    char m_Name[MAX_PATH];                      // the path in the file system
    Vector m_Center;
    float m_Box[MESH_BOX_COUNT];
    Vector m_SphereCenter;
    float m_SphereRadius;                    // -1 when not computed
    // The open face group; m_Groups.size() when none is open.
    size_t m_Cursor;
    unsigned long m_LockedMask;
    // Copies of the indices of the locked channels.
    std::unique_ptr<unsigned short[]> m_Locked[MESH_LOCK_COUNT];
    bool m_Editing;
    IMaterialLibrary* m_MaterialLibrary;
    IRenderPipeline* m_Pipeline;
    IVertexBufferManager* m_VBManager;

    int SelectFaceGroup(int index, bool editing);
    void LoadGeometry(IFileSystem* file);
    void LoadUVAnimation(IFileSystem* file);
    void LoadFaceGroups(IFileSystem* file, int tristrips);

public:
    CTriMeshArch();
    ~CTriMeshArch();

    bool CursorAtEnd() const { return m_Cursor == m_Groups.size(); }

    int Reset();
    int Load(IFileSystem* file, IRenderPipeline* pipeline, IVertexBufferManager* vbManager,
             IMaterialLibrary* library, int tristrips);
    int Clone(CTriMeshArch** out);
    int CompactVertices();
    int GetBox(float* out);
    int GetSphere(Vector* outCenter, float* outRadius);
    int GetCenter(Vector* out);
    int LockChannel(unsigned long channel);
    int UnlockChannel(unsigned long channel);
    int LockEdgeAngles();
    int UnlockEdgeAngles();
    int TriangleCount();
    int VertexCount();
    int PrivatizeCursorGroup();
    int ShareGroupVertices(bool all);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    int DACOM_API GetFaceGroupCount(int* out) override;
    int DACOM_API OpenFaceGroup(int index) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override;
    int DACOM_API CloseFaceGroupChannels() override;
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override;
    int DACOM_API UnlockFaceGroupChannels() override;
    int DACOM_API GetFaceGroupData(MeshChannel channel, MeshStreamView* out) override;
    int DACOM_API GetFaceGroupIndices(MeshChannel channel, MeshIndexView* out) override;
    int DACOM_API GetFaceGroupIndexCount(MeshIndexSelector selector, unsigned long* out) override;

    int DACOM_API OpenFaceGroupForEdit(int index) override;
    int DACOM_API ResetMesh() override;
    int DACOM_API RefreshMaterials(unsigned long flags) override;
    int DACOM_API AddFaceGroup(unsigned int primitiveType) override;
    int DACOM_API RemoveFaceGroup(int index) override;
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override;
    int DACOM_API GetFaceGroupMaterialContext(void** out) const override;
    int DACOM_API SetFaceGroupMaterialContext(void* context) override;
    int DACOM_API SetFaceGroupData(MeshChannel channel, const MeshStreamView& source) override;
    int DACOM_API SetFaceGroupIndices(MeshChannel channel, const unsigned short* indices, int count) override;
    int DACOM_API SetFaceGroupIndexCount(MeshIndexSelector selector, int count) override;
    int DACOM_API AddFaceGroupChannels(unsigned long flags) override;
    int DACOM_API RemoveFaceGroupChannels(unsigned long flags) override;

    CTriMeshAnim* CreateInstance(InstanceIndex instID);
};
