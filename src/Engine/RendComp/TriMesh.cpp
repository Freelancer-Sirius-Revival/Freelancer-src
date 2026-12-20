// The TriMesh render plugin: CTriMeshAnim, the animated instance of a TriMesh archetype with its
// material and UV animation, CTriMeshPlugin, the plugin that creates and draws them, and the
// TriMesh factory's CreateInstance.
//
// The plugin's base classes are declared in RenderPlugin.h. The TriMesh archetype data is
// declared in TriMeshArch.h and loaded in TriMeshArch.cpp.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#include "RendCompInternal.h"
#include "LuaProfile/LuaProfile.h"
#include "Decomp/BitCast.h"
#include "RenderPlugin.h"
#include "TriMeshArch.h"
#include "Decomp/MsvcrtCompat.h" // MsvcrtAtoi: MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string>
#include <vector>

class CTriMeshAnim;

// Constants local to this file.
namespace
{
    constexpr int UV_SKIP_VERTEX = -1;
} // namespace

// Helpers local to this file.
namespace
{
    Genresult TriMeshAnimQueryInterface(CTriMeshAnim* anim, const char* iid, void** out);

    // The buffer TriMeshPluginReadProfile reads the "Tristrips" value into.
    char s_TriMeshProfileValue[0x400];

    // A missing parser leaves the caller's setting alone. With a parser, Tristrips defaults to on.
    Genresult TriMeshPluginReadProfile(int* flag, const RenderPluginDesc* desc)
    {
        if (desc->Parent == nullptr || desc->Engine == nullptr)
            return GR_INVALID_PARMS;
        ICOManager* dacom = DACOM_Acquire();
        IProfileParser* first = nullptr;
        if (dacom->QueryInterface(IID_IProfileParser, (void**)(&first)) < 0)
        {
            if (first != nullptr)
                first->Release();
            return GR_OK;
        }
        IProfileParser* parser = nullptr;
        if (first != nullptr)
        {
            parser = first;
            parser->AddRef();
        }
        if (parser != nullptr ||
            dacom->QueryInterface(IID_IProfileParser, (void**)(&parser)) == 0)
        {
            *flag = 1;
            void* section = parser->OpenSection(NAME_TRI_MESH, IProfileParser::OPEN_SECTION_FLAGS);
            if (section != nullptr)
            {
                if (parser->GetString(section, "Tristrips", s_TriMeshProfileValue,
                                      sizeof(s_TriMeshProfileValue)) != 0)
                {
                    const char tokenChars[] = "0123456789truefalsynoxTRUEFALSYNOX+-";
                    const size_t span = std::strspn(s_TriMeshProfileValue, tokenChars);
                    if (span != 0)
                        s_TriMeshProfileValue[span] = '\0';
                    if (_stricmp(s_TriMeshProfileValue, "true") == 0)
                        *flag = 1;
                    else if (_stricmp(s_TriMeshProfileValue, "yes") == 0)
                        *flag = 1;
                    else if (_stricmp(s_TriMeshProfileValue, "false") == 0)
                        *flag = 0;
                    else if (_stricmp(s_TriMeshProfileValue, "no") == 0)
                        *flag = 0;
                    else if (std::strchr(s_TriMeshProfileValue, 'x') != nullptr ||
                             std::strchr(s_TriMeshProfileValue, 'X') != nullptr)
                        *flag = (int)(std::strtoul(s_TriMeshProfileValue, nullptr, 16));
                    else
                        *flag = MsvcrtAtoi(s_TriMeshProfileValue);
                }
                parser->CloseSection(section);
            }
        }
        if (parser != nullptr)
            parser->Release();
        if (first != nullptr)
            first->Release();
        return GR_OK;
    }

    // MSVCRT _ftol: truncation towards zero into a 64-bit integer; the callers keep the low
    // 32 bits.
    unsigned long TriMeshFtol(double value)
    {
        return (unsigned long)((long long)value);
    }
} // namespace

// Animated TriMesh instance with material and UV-animation facets.
class CTriMeshAnim : public IMesh
{
public:
    class CHookFacet : public IMatHookUp
    {
    private:
        CTriMeshAnim* m_Owner;

    public:
        explicit CHookFacet(CTriMeshAnim* owner)
            : m_Owner(owner)
        {
        }

        // Retail: 0x06c29ac0
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }

        // Returns 1.
        // Retail: 0x06c27670
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        // Forwards to the live archetype's HookUpMaterials.
        // Retail: 0x06c29830
        int DACOM_API HookUpMaterials() override
        {
            return m_Owner->m_MeshLive->HookUpMaterials();
        }
    };

    class CAnimFacet : public ITriMeshAnim
    {
    private:
        CTriMeshAnim* m_Owner;

    public:
        explicit CAnimFacet(CTriMeshAnim* owner)
            : m_Owner(owner)
        {
        }

        // Retail: 0x06c29ad0
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }

        // Returns 1.
        // Retail: 0x06c27690
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        // Advance the instance's UVs in seconds. Subtract at most one period and reserve the last
        // frame as the interpolation endpoint.
        void AdvanceUVAnimation(float dt) override
        {
            CTriMeshAnim* anim = m_Owner;
            if (anim->m_UVTrack == nullptr)
                return;
            const TriMeshUVAnim* uv = &anim->m_MeshLive->GetUVAnim();
            float* dest = (float*)((unsigned char*)anim->m_UVTrack->Base);
            if (uv->LookupCount == 0)
                return;
            const double sum = (double)dt + (double)anim->m_Clock;
            anim->m_Clock = (float)sum;
            if (sum >= (double)uv->Period)
                anim->m_Clock = (float)(sum - (double)uv->Period);
            const double position = (double)anim->m_Clock * (double)uv->Fps;
            const unsigned long frame = TriMeshFtol(position) % (uv->FrameCount - 1);
            const float t = (float)(position - (double)((long)frame));
            const unsigned long count = uv->LookupCount;
            if (uv->Interpolate != 0)
            {
                const float* a = uv->Frames + count * frame * 2;
                const float* b = uv->Frames + (count * frame + count) * 2;
                for (unsigned long index = 0; index < count; ++index)
                {
                    const long slot = uv->Lookup[index];
                    if (slot == UV_SKIP_VERTEX)
                        continue;
                    const float u = (float)(
                        ((double)b[index * 2] - a[index * 2]) * t + a[index * 2]);
                    const float v = (float)(
                        ((double)b[index * 2 + 1] - a[index * 2 + 1]) * t + a[index * 2 + 1]);
                    dest[slot * 2] = u;
                    dest[slot * 2 + 1] = v;
                }
                return;
            }
            const unsigned long previous = TriMeshFtol(
                ((double)anim->m_Clock - (double)dt) * (double)uv->Fps);
            if (frame == previous)
                return;
            const float* a = uv->Frames + count * frame * 2;
            for (unsigned long index = 0; index < count; ++index)
            {
                const long slot = uv->Lookup[index];
                if (slot == UV_SKIP_VERTEX)
                    continue;
                dest[slot * 2] = a[index * 2];
                dest[slot * 2 + 1] = a[index * 2 + 1];
            }
        }
    };

    CTriMeshArch* GetMesh() const { return m_Mesh; }
    CTriMeshArch* GetMeshLive() const { return m_MeshLive; }
    void BindMesh(CTriMeshArch* mesh)
    {
        m_Mesh = mesh;
        m_MeshLive = mesh;
    }
    void AdvanceUVAnimation(float dt) { m_AnimFacet.AdvanceUVAnimation(dt); }

private:
    CHookFacet m_HookFacet;
    CAnimFacet m_AnimFacet;
    CTriMeshArch* m_Mesh;
    CTriMeshArch* m_MeshLive;
    RpVertexStream* m_UVTrack;     // TriMeshStreamCopy copy of the UV0 stream
    float m_Clock;                  // UV0_anim clock
    InstanceIndex m_InstID;

public:
    // Retail: 0x06c292b0
    CTriMeshAnim()
        : m_HookFacet(this)
        , m_AnimFacet(this)
        , m_Mesh(nullptr)
        , m_MeshLive(nullptr)
        , m_UVTrack(nullptr)
        , m_Clock(0.0f)
        , m_InstID(INVALID_INSTANCE_INDEX)
    {
    }

    // An archetype with UV0_anim lookup entries also gets a track copied from its texcoord-0
    // stream with SrcCount entries (TriMeshStreamCopy).
    // Retail: 0x06c29310
    int Init(CTriMeshArch* mesh, InstanceIndex instID)
    {
        m_MeshLive = mesh;
        m_Mesh = mesh;
        m_InstID = instID;
        if (mesh->GetUVAnim().LookupCount > 0)
        {
            m_UVTrack = new RpVertexStream;
            TriMeshStreamCopy(&mesh->Vertices.Tex[0], m_UVTrack, mesh->Vertices.SrcCount);
        }
        return 0;
    }

    // A track is freed with TriMeshStreamFree.
    // Retail: 0x06c29360
    int Reset()
    {
        m_MeshLive = nullptr;
        m_Mesh = nullptr;
        m_InstID = INVALID_INSTANCE_INDEX;
        if (m_UVTrack != nullptr)
        {
            TriMeshStreamFree(m_UVTrack);
            delete m_UVTrack;
            m_UVTrack = nullptr;
        }
        return 0;
    }

    // Temporarily substitute the instance UV stream. The batcher must copy animated vertices
    // before the archetype's stream is restored.
    int Draw(ICamera* camera, unsigned long flags, const void* extraXform, IMaterial* extra)
    {
        if (m_MeshLive == nullptr || m_InstID == INVALID_INSTANCE_INDEX)
            return 0;
        const Transform* cameraView = nullptr;
        const Transform* world = nullptr;
        PipelineApplySubmit(camera, m_InstID, extraXform, &cameraView, &world);

        CTriMeshArch* arch = m_MeshLive;
        RpVertexSrcDesc* desc = &arch->Vertices;
        unsigned long drawFlags = flags | MATERIAL_SUBMIT_KEEP_VERTICES | MATERIAL_SUBMIT_KEEP_INDICES;
        // The archetype's texcoord-0 stream, saved while the instance's UV0 track is drawn.
        RpVertexStream savedUV0 = {};
        if (m_UVTrack != nullptr)
        {
            savedUV0 = desc->Tex[0];
            desc->Tex[0] = *m_UVTrack;
            drawFlags &= ~(unsigned long)MATERIAL_SUBMIT_KEEP_VERTICES;
        }

        VertexMemoryLock lock;
        std::memset(&lock, 0, sizeof(lock));
        if (desc->Flags != 0 && (drawFlags & MESH_SUBMIT_NO_VERTEX_COPY) == 0 && !arch->GetPrebuiltListing(&lock.Listing.VertexBuffer))
        {
            IVertexBufferManager* manager = g_Services.VBManager;
            if (manager->LockVertexMemory(desc->SrcFvf, desc->SrcCount, &lock) >= 0)
            {
                manager->CopyVertexData(lock.Vertices, lock.Listing.Fvf, desc, 0, desc->SrcCount);
                manager->UnlockVertexMemory(&lock);
            }
        }

        MaterialSubmitContext context;
        std::memset(&context, 0, sizeof(context));
        context.Inst = m_InstID;
        context.World = world;
        context.View = cameraView;
        context.VertexListing = &lock.Listing;
        for (size_t index = 0; index < arch->GetGroups().size(); ++index)
        {
            TriMeshGroup* group = arch->GetGroups()[index];
            if (group->Vertices != group->SharedVertices)
                context.VertexListing = nullptr;
            context.SourceVertices = group->Vertices;
            context.Indices = group->Indices;
            IMaterial* material = group->Material;
            context.MaterialContext = group->MaterialContext;
            context.ReplacedMaterial = nullptr;
            if (extra != nullptr)
            {
                context.ReplacedMaterial = material;
                context.MaterialContext = group->MaterialContext;
                material = extra;
            }
            if (group->IndexCount == 0 || material == nullptr)
                continue;
            material->Bind(&context);
            material->Submit(&context, group->Type, group->MinIndex, group->MaxIndex - group->MinIndex + 1, 0,
                             group->IndexCount, drawFlags);
            material->Teardown(&context);
            if ((long)group->Bucket >= TRI_BUCKET_NO_REUSE)
                context.VertexListing = nullptr;
        }

        if (m_UVTrack != nullptr)
            desc->Tex[0] = savedUV0;
        return 1;
    }

    // Retail: 0x06c292f0
    virtual ~CTriMeshAnim()
    {
        Reset();
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, IID_IMesh))
        {
            *out = static_cast<IMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(iid, IID_IMatHookUp))
        {
            *out = static_cast<IMatHookUp*>(&m_HookFacet);
            return GR_OK;
        }
        if (Iids::Equal(iid, IID_IDAComponent))
        {
            *out = static_cast<IMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(iid, IID_ITriMeshAnim))
        {
            *out = static_cast<ITriMeshAnim*>(&m_AnimFacet);
            return GR_OK;
        }
        return GR_GENERIC;
    }

    // Returns 1.
    // Retail: 0x06c2b100
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    // Each forwards to the same IMesh method of the live archetype.
    int DACOM_API ResetMesh() override
    {
        return m_MeshLive->ResetMesh();
    }
    int DACOM_API NoOp() override
    {
        return m_MeshLive->NoOp();
    }
    int DACOM_API RefreshMaterials(unsigned long flags) override
    {
        return m_MeshLive->RefreshMaterials(flags);
    }
    // Retail: 0x06c29880
    int DACOM_API RejectOperation(void*) override
    {
        return GR_NOT_IMPLEMENTED;
    }
    // Retail: 0x06c29890
    int DACOM_API RejectOperation() override
    {
        return GR_NOT_IMPLEMENTED;
    }
    int DACOM_API GetFaceGroupCount(int* out) override
    {
        return m_MeshLive->GetFaceGroupCount(out);
    }
    int DACOM_API OpenFaceGroup(int index, int mode) override
    {
        return m_MeshLive->OpenFaceGroup(index, mode);
    }
    int DACOM_API CloseFaceGroup() override
    {
        return m_MeshLive->CloseFaceGroup();
    }
    int DACOM_API AddFaceGroup(void* primitiveType) override
    {
        return m_MeshLive->AddFaceGroup(primitiveType);
    }
    int DACOM_API RemoveFaceGroup(int index) override
    {
        return m_MeshLive->RemoveFaceGroup(index);
    }
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override
    {
        return m_MeshLive->GetFaceGroupPrimitiveType(out);
    }
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override
    {
        return m_MeshLive->GetFaceGroupMaterial(out);
    }
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override
    {
        return m_MeshLive->SetFaceGroupMaterial(material);
    }
    int DACOM_API GetFaceGroupMaterialContext(void** out) override
    {
        return m_MeshLive->GetFaceGroupMaterialContext(out);
    }
    int DACOM_API SetFaceGroupMaterialContext(void* context) override
    {
        return m_MeshLive->SetFaceGroupMaterialContext(context);
    }
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override
    {
        return m_MeshLive->OpenFaceGroupChannels(flags);
    }
    int DACOM_API CloseFaceGroupChannels() override
    {
        return m_MeshLive->CloseFaceGroupChannels();
    }
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override
    {
        return m_MeshLive->LockFaceGroupChannels(mask);
    }
    int DACOM_API UnlockFaceGroupChannels() override
    {
        return m_MeshLive->UnlockFaceGroupChannels();
    }
    int DACOM_API GetFaceGroupData(int channel, void** outData, void** outStride,
                                   void** outElementSize, void** outCount) override
    {
        return m_MeshLive->GetFaceGroupData(channel, outData, outStride, outElementSize, outCount);
    }
    int DACOM_API SetFaceGroupData(int channel, void* data, void* dataStride, void* elementSize,
                                   void* elementCount) override
    {
        return m_MeshLive->SetFaceGroupData(channel, data, dataStride, elementSize, elementCount);
    }
    int DACOM_API GetFaceGroupIndices(int channel, void** outIndices, void** outCount) override
    {
        return m_MeshLive->GetFaceGroupIndices(channel, outIndices, outCount);
    }
    int DACOM_API SetFaceGroupIndices(int channel, void* src, int count) override
    {
        return m_MeshLive->SetFaceGroupIndices(channel, src, count);
    }
    int DACOM_API GetFaceGroupIndexCount(int selector, void** out) override
    {
        return m_MeshLive->GetFaceGroupIndexCount(selector, out);
    }
    int DACOM_API SetFaceGroupIndexCount(int selector, int count) override
    {
        return m_MeshLive->SetFaceGroupIndexCount(selector, count);
    }
    int DACOM_API AddFaceGroupChannels(unsigned long flags) override
    {
        return m_MeshLive->AddFaceGroupChannels(flags);
    }
    int DACOM_API RemoveFaceGroupChannels(unsigned long flags) override
    {
        return m_MeshLive->RemoveFaceGroupChannels(flags);
    }
};

// Helpers local to this file.
namespace
{
    Genresult TriMeshAnimQueryInterface(CTriMeshAnim* anim, const char* iid, void** out)
    {
        return anim->QueryInterface(iid, out);
    }
} // namespace

// A failed init returns -1 without freeing the instance.
// Retail: 0x06c25730
int CTriMeshArch::CreateInstance(InstanceIndex instID, CTriMeshAnim** out)
{
    *out = nullptr;
    CTriMeshAnim* anim = new CTriMeshAnim();
    if (anim->Init(this, instID) < 0)
        return -1;
    *out = anim;
    return 0;
}

class CTriMeshPlugin : public CMeshPlugin<CTriMeshAnim>
{
private:
    int m_Tristrips; // Initialize fills it, Claim passes it on

public:
    CTriMeshPlugin()
        : m_Tristrips(1)
    {
    }

    // Instances still mapped are reported, not freed.
    // Retail: 0x06c21080
    ~CTriMeshPlugin()
    {
        ForEachInstance([](InstanceIndex instID, CTriMeshAnim* /*Anim*/) {
            char line[0x2000];
            _snprintf(line, sizeof(line), "TriMesh: dtor: instance %d dangling\n", (int)instID);
            FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__, line);
        });
    }

    // See TriMeshPluginReadProfile.
    // Retail: 0x06c211a0
    Genresult Initialize(const RenderPluginDesc* desc)
    {
        return TriMeshPluginReadProfile(&m_Tristrips, desc);
    }

    // The clone is CTriMeshArch::Clone.
    // Retail: 0x06c214d0
    void* DACOM_API CloneHandle(void* handle) override
    {
        if (!IsValidHandle(handle))
            return nullptr;
        CTriMeshArch* clone = nullptr;
        if (static_cast<CTriMeshArch*>(handle)->Clone(&clone) < 0)
            return nullptr;
        return clone;
    }

    // All TriMesh levels of an instance share the animation and extent created by the first level.
    bool DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!IsValidHandle(handle))
            return false;
        if (FindInstance(instID) != nullptr)
            return true;
        CTriMeshArch* arch = static_cast<CTriMeshArch*>(handle);
        CTriMeshAnim* anim = nullptr;
        if (arch->CreateInstance(instID, &anim) < 0)
            return false;
        AddInstance(instID, anim);
        Vector center = {0.0f, 0.0f, 0.0f};
        float radius = 0.0f;
        arch->GetSphere(&center, &radius);
        g_Services.Engine->SetInstanceExtent(instID, INSTANCE_EXTENT_SELF, radius, &center);
        return true;
    }

    // Advance the instance's UV animation.
    void DACOM_API UpdateMeshInstance(InstanceIndex instID, float seconds) override
    {
        CTriMeshAnim* anim = FindInstance(instID);
        if (anim != nullptr)
            anim->AdvanceUVAnimation(seconds);
    }

    // As UpdateMeshInstance, for every instance.
    void DACOM_API UpdateMeshInstances(float seconds) override
    {
        ForEachInstance([seconds](InstanceIndex /*instID*/, CTriMeshAnim* anim) {
            if (anim != nullptr)
                anim->AdvanceUVAnimation(seconds);
        });
    }

    Genresult DACOM_API QueryMeshInstance(InstanceIndex instID, void* /*handle*/, const char* iid,
                                          void** out) override
    {
        CTriMeshAnim* anim = FindInstance(instID);
        if (anim == nullptr)
            return GR_GENERIC;
        return (TriMeshAnimQueryInterface(anim, iid, out) >= 0) ? GR_OK : GR_GENERIC;
    }

    // Switch the instance to the chosen LOD only while its live and bound archetypes agree.
    // Retail: 0x06c21a00
    bool DACOM_API BindMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!IsValidHandle(handle))
            return false;
        CTriMeshAnim* anim = FindInstance(instID);
        if (anim == nullptr)
            return false;
        if (anim->GetMeshLive() != anim->GetMesh())
            return false;
        anim->BindMesh(static_cast<CTriMeshArch*>(handle));
        return true;
    }

    // Retail: 0x06c21450
    void* DACOM_API Claim(IFileSystem* file) override
    {
        CTriMeshArch* arch = new CTriMeshArch();
        if (arch->ResetMesh() >= 0 &&
            arch->Load(file, g_Services.Pipeline, g_Services.VBManager,
                       g_Services.MaterialLibrary, m_Tristrips) >= 0)
            return arch;
        delete arch;
        return nullptr;
    }

    // Deletes the archetype; there is no reference count.
    // Retail: 0x06c21510
    void DACOM_API DestroyHandle(void* handle) override
    {
        if (IsValidHandle(handle))
            delete static_cast<CTriMeshArch*>(handle);
    }

    // Query 0 / 2 = triangle count, 3 = vertex count.
    // Retail: 0x06c215a0
    bool DACOM_API QueryGeometry(void* handle, int query, unsigned long flags, int* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        if (!QueryGeometryCanWrite(query, flags, out))
            return false;
        CTriMeshArch* mesh = static_cast<CTriMeshArch*>(handle);
        if (query == GEOMETRY_QUERY_VERTICES)
            *out = mesh->VertexCount();
        else
            *out = mesh->TriangleCount();
        return true;
    }

    // The GetBox result is not checked.
    // Retail: 0x06c21620
    bool DACOM_API GetBounds(void* handle, float* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        static_cast<CTriMeshArch*>(handle)->GetBox(out);
        return true;
    }

    // The GetCenter result is not checked.
    // Retail: 0x06c219a0
    bool DACOM_API GetCentroid(void* handle, Vector* out) override
    {
        if (!IsValidHandle(handle))
            return false;
        static_cast<CTriMeshArch*>(handle)->GetCenter(out);
        return true;
    }

    // Draw the mesh previously bound to the instance, translating draw flags to material flags.
    bool DACOM_API RenderInstance(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                  const Transform* xform, IMaterial* override) override
    {
        CTriMeshAnim* anim = FindInstance(inst);
        if (anim == nullptr)
            return false;
        unsigned long remapped = 0;
        if ((flags & DRAW_SKIP_DEPTH_COMPUTATION) == 0)
            remapped = MATERIAL_SUBMIT_COMPUTE_DEPTH;
        if ((flags & 0x1000) != 0)
            remapped |= 0x2;
        if ((flags & DRAW_NO_VERTEX_COPY) != 0)
            remapped |= MESH_SUBMIT_NO_VERTEX_COPY;
        return anim->Draw(camera, remapped, xform, override) != 0;
    }
};

// Only a 0x10 creation descriptor whose name matches the factory's (else *out = 0, -3); then
// the plugin is created and Initialize runs; a failure destroys the plugin.
// Retail: 0x06c22210
Genresult DACOM_API CTriMeshFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != sizeof(RenderPluginDesc) || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    RenderPluginDesc* extended = static_cast<RenderPluginDesc*>(desc);
    CTriMeshPlugin* plugin = new (std::nothrow) CTriMeshPlugin();
    if (plugin == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    const Genresult result = plugin->Initialize(extended);
    if (result != GR_OK)
    {
        delete plugin;
        *out = nullptr;
        return result;
    }
    *out = static_cast<IRenderComponent*>(plugin);
    return result;
}
