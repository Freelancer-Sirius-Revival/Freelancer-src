// Declarations of the TriMesh archetype: the vertex stream table, face groups and the UV
// animation state of a TriMesh instance.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMeshArchetype.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Shading/Shading.h"

#include <cstddef>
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

// The five vertex streams of a RpVertexSrcDesc, in the order Load reads them; the first five
// MeshLockSlot values follow the same order.
enum VertexStreamKind : int
{
    STREAM_POSITION,
    STREAM_NORMAL,
    STREAM_TEX0,
    STREAM_TEX1,
    STREAM_DIFFUSE,
    STREAM_COUNT
};

// Per-stream facts: the IMesh channel bit, the UTF leaves of the pool and of its corner indices,
// the element size, the FVF bits a present stream clears and sets, and the bits a removed stream
// leaves set (the texture count of the remaining set).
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
// The stream of one channel bit; null for the edge and extra channels.
RpVertexStream* StreamOfChannel(RpVertexSrcDesc& desc, unsigned long channel);
// Whether an FVF has the stream: its bit, or for a texture set a large enough texture count.
bool FvfHasStream(unsigned long fvf, VertexStreamKind kind);
// The extra stream (0 to 3) of an extra channel bit; -1 for any other channel.
int ExtraStreamIndex(unsigned long channel);

// CTriMeshArch::m_Flags.
enum TriMeshArchFlag : unsigned long
{
    TRI_MESH_ARCH_LOADED = 0x1,
    TRI_MESH_ARCH_SPHERE_CACHED = 0x2,
    TRI_MESH_ARCH_BOX_CACHED = 0x4,
    // GetCenter records and tests it.
    TRI_MESH_ARCH_CENTER_CACHED = 0x8
};

// Draw can reuse a vertex listing through the first two buckets.
// After each later bucket's submission it discards the listing.
enum TriMeshBucket : int
{
    TRI_BUCKET_OPAQUE = 0,
    TRI_BUCKET_TRANSLUCENT_OR_BATCHED = 1,
    TRI_BUCKET_NO_REUSE = 2,
    TRI_BUCKET_OTHER = 3,
    TRI_BUCKET_UNBOUND = 4,
    TRI_BUCKET_COUNT = 5
};

// One face group starts as an unbound triangle list.
struct TriMeshGroup
{
    static constexpr unsigned long EXTRA_STREAM_COUNT = 4;

    void Initialize();
    void ReleaseResources();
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
    // The stream a lockable channel indexes: a stream of Vertices, or the extra stream of an
    // extra channel (null while the group has no extra streams). Null for other channels.
    RpVertexStream* ChannelStream(unsigned long channel);

    unsigned long Type;             // D3D primitive type: 4 list, 5 strip
    unsigned long MaterialCRC;         // CRC of the lower-cased "Material_name"
    IMaterial* Material;               // bound by the hook-up (HookUpMaterials)
    // IMesh Get/SetFaceGroupMaterialContext; Draw passes it into the submit context's
    // MaterialContext.
    void* MaterialContext;
    unsigned long MinIndex;            // Rebase: smallest raw index, subtracted out
    unsigned long MaxIndex;            // Rebase: largest raw index
    unsigned short* Indices;           // "Face_indices" / "Tristrip_indices", rebased
    unsigned long IndexCount;
    unsigned short* EdgeIndices;       // "Edge_indices" (position indices)
    float* EdgeAngles;                 // "Edge_angles", EdgeCount / 2 entries
    unsigned long EdgeCount;         // number of endpoint indices, two per edge
    RpVertexSrcDesc* Vertices;        // the vertex source this group draws from
    RpVertexSrcDesc* SharedVertices;  // the archetype's Vertices; == Vertices when shared
    unsigned long* ExtraIndexCounts;   // AllocateExtraStreams: per extra stream count
    RpVertexStream* ExtraStreams;     // four streams, IMesh channels 0x4000..
    unsigned long Bucket;              // hook-up sort key 0..4 (IMaterial flags)
};

// The UV0 animation block of the archetype (zeroed by the constructor and the reset).
struct TriMeshUVAnim
{
    unsigned long LookupCount;  // "UV0_anim_lookup" entries
    long* Lookup;               // vertex slot per entry, -1 = skip
    unsigned long FrameCount;   // "UV0_frame_count"
    float* Frames;              // "UV0_anim": LookupCount (u, v) pairs per frame
    float Fps;                  // "UV0_fps"
    unsigned long Interpolate;  // "UV0_interpolate"
    float Period;               // (FrameCount - 1) / Fps
};

// Group-level helpers.
TriMeshGroup* TriMeshGroupCopy(const TriMeshGroup* source);
void TriMeshStreamFree(RpVertexStream* stream);
void TriMeshStreamCopy(const RpVertexStream* source, RpVertexStream* dest,
                       unsigned long indexCount);
void TriMeshDescFree(RpVertexSrcDesc* desc);
void TriMeshDescCopy(const RpVertexSrcDesc* source, RpVertexSrcDesc* dest);
RpVertexSrcDesc* TriMeshDescNew();
TriMeshGroup* TriMeshGroupNew();

class CTriMeshAnim;

class CTriMeshArch : public IMesh
{
public:
    // The IMatHookUp facet. QueryInterface forwards to the archetype; AddRef and Release
    // return 1.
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

    // The IRenderableMesh facet. QueryInterface forwards to the archetype; AddRef and Release
    // return 1.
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
    const std::vector<TriMeshGroup*>& GetGroups() const { return m_Groups; }
    const TriMeshUVAnim& GetUVAnim() const { return m_UVAnim; }

private:
    CHookFacet m_HookFacet;
    CRenderableFacet m_RenderableFacet;
    std::vector<TriMeshGroup*> m_Groups;
public:
    RpVertexSrcDesc Vertices;             // the shared vertex source (Load, CompactVertices)
private:
    TriMeshUVAnim m_UVAnim;
    // TriMeshArchFlag: bit0 loaded, bit1 sphere cached, bit2 box cached, bit3 centroid computed.
    unsigned long m_Flags;
    char m_Name[MAX_PATH];                      // the node path
    Vector m_Center;
    float m_Box[MESH_BOX_COUNT];
    Vector m_SphereCenter;
    float m_SphereRadius;                    // -1.0f after a reset
    // Handed to Draw via GetPrebuiltListing as a ready vertex listing; it is only ever zeroed.
    void* m_PrebuiltVertexBuffer;
    // The edit cursor, an index into m_Groups; m_Cursor == m_Groups.size() means none is open.
    size_t m_Cursor;
    unsigned long m_LockedMask;              // channels locked by LockFaceGroupChannels
    unsigned short* m_Locked[MESH_LOCK_COUNT];            // per-channel locked index copies
    int m_EditMode;                          // OpenFaceGroup mode (2 = private geometry)
    IMaterialLibrary* m_MaterialLibrary;     // set by Load
    IRenderPipeline* m_Pipeline;
    IVertexBufferManager* m_VBManager;

public:
    CTriMeshArch();
    ~CTriMeshArch();

    bool CursorAtEnd() const { return m_Cursor == m_Groups.size(); }

    // Non-interface members.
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
    bool GetPrebuiltListing(void** out);
    int PrivatizeCursorGroup();
    int ShareGroupVertices(bool all);

    // IDAComponent.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    // IMesh.
    int DACOM_API ResetMesh() override;
    int DACOM_API NoOp() override;
    int DACOM_API RefreshMaterials(unsigned long flags) override;
    int DACOM_API RejectOperation(void* param1) override;
    int DACOM_API RejectOperation() override;
    int DACOM_API GetFaceGroupCount(int* out) override;
    int DACOM_API OpenFaceGroup(int index, int mode) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API AddFaceGroup(void* primitiveType) override;
    int DACOM_API RemoveFaceGroup(int index) override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override;
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override;
    int DACOM_API GetFaceGroupMaterialContext(void** out) override;
    int DACOM_API SetFaceGroupMaterialContext(void* context) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override;
    int DACOM_API CloseFaceGroupChannels() override;
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override;
    int DACOM_API UnlockFaceGroupChannels() override;
    int DACOM_API GetFaceGroupData(int channel, void** outData, void** outStride,
                                   void** outElementSize, void** outCount) override;
    int DACOM_API SetFaceGroupData(int channel, void* data, void* dataStride, void* elementSize,
                                   void* elementCount) override;
    int DACOM_API GetFaceGroupIndices(int channel, void** outIndices, void** outCount) override;
    int DACOM_API SetFaceGroupIndices(int channel, void* src, int count) override;
    int DACOM_API GetFaceGroupIndexCount(int selector, void** out) override;
    int DACOM_API SetFaceGroupIndexCount(int selector, int count) override;
    int DACOM_API AddFaceGroupChannels(unsigned long flags) override;
    int DACOM_API RemoveFaceGroupChannels(unsigned long flags) override;

    // Defined in TriMesh.cpp.
    int CreateInstance(InstanceIndex instID, CTriMeshAnim** out);
};
