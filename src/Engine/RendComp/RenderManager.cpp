// CRenderManager, the renderer component (IEngineComponent and IRenderer2): loads the mesh
// plugins listed in [RenderManager], hands each new archetype to the first plugin that claims
// it, and forwards instance, geometry and LOD calls to the owning plugin.
//
// Instances share their archetype's FLODSet. MultiLevel supplies the Level<N> nodes and
// Switch2 supplies the distances used by FLODSet::Pick.
//
// Retail: RendComp.dll, Src\RendComp\RenderMgr.cpp.

#include "RendCompInternal.h"
#include "LuaProfile/LuaProfile.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"
#include "Decomp/BitCast.h"
#include "Render/ICamera.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <utility>
#include <vector>

// The archetype map.
typedef std::map<int, FLODSet> ArchetypeMap;

// Constants local to this file.
namespace
{
    enum ViewportEdge : int
    {
        VIEWPORT_LEFT = 0,
        VIEWPORT_TOP = 1,
        VIEWPORT_RIGHT = 2,
        VIEWPORT_BOTTOM = 3
    };

    constexpr double WIDE_VIEW_TANGENT_FACTOR = 1.01;
    constexpr double MIN_CULL_RADIUS = 0.001;
    constexpr float FALLBACK_CULL_RADIUS = 1.0f;
    constexpr int LOD_SELECT_ROOT = 1;
} // namespace

// Helpers local to this file.
namespace
{
    int ArchetypeKey(ArchetypeIndex handle)
    {
        return (int)handle;
    }

    // The horizontal view tangent the level of detail is picked with. The client's Hor+ cameras
    // keep the 4:3 half-angle of the same height and widen the frustum on a screen wider than
    // 4:3; such a camera gets the tangent of its stored angle, so that a wide screen picks the
    // levels a 4:3 screen of the same height picks. A frustum counts as widened only in a
    // viewport wider than 4:3 and with a tangent above the stored angle's by more than rounding.
    double LodViewTangent(const int* viewport, double viewTangent, float halfFovXDeg)
    {
        const long long width = (long long)viewport[VIEWPORT_RIGHT] - viewport[VIEWPORT_LEFT] + 1;
        const long long height = (long long)viewport[VIEWPORT_BOTTOM] - viewport[VIEWPORT_TOP] + 1;
        if (height <= 0 || width * 3 <= height * 4)
            return viewTangent;
        const double storedTangent = tan((double)halfFovXDeg * DEGREES_TO_RADIANS_DOUBLE);
        if (storedTangent > 0.0 && viewTangent > storedTangent * WIDE_VIEW_TANGENT_FACTOR)
            return storedTangent;
        return viewTangent;
    }

    // The largest of the matrix's three axis lengths; the cull radius and the LOD distance scale
    // with it.
    float LargestAxisLength(const Transform& m)
    {
        const float len2 = (float)(std::sqrt((double)m.rotation.e[2][2] * m.rotation.e[2][2] +
                                             (double)m.rotation.e[1][2] * m.rotation.e[1][2] +
                                             (double)m.rotation.e[0][2] * m.rotation.e[0][2]));
        const float len1 = (float)(std::sqrt((double)m.rotation.e[2][1] * m.rotation.e[2][1] +
                                             (double)m.rotation.e[1][1] * m.rotation.e[1][1] +
                                             (double)m.rotation.e[0][1] * m.rotation.e[0][1]));
        const double len0Wide = std::sqrt((double)m.rotation.e[2][0] * m.rotation.e[2][0] +
                                          (double)m.rotation.e[1][0] * m.rotation.e[1][0] +
                                          (double)m.rotation.e[0][0] * m.rotation.e[0][0]);
        const float len0 = (float)len0Wide;
        const float larger = (len0Wide < (double)len1) ? len1 : len0;
        return (larger < len2) ? len2 : larger;
    }

    // The matrix the plugin draws with: mat as given when there is none or DRAW_MATRIX_READY is
    // set; otherwise mat with the offset rotation and the conjugation by world that the flags ask
    // for, built in composed. Those two flags are then cleared and DRAW_MATRIX_READY is set.
    const Transform* ComposeDrawMatrix(const Transform* mat, const Transform* world,
                                       unsigned long& flags, Transform& composed)
    {
        if (mat == nullptr || (flags & DRAW_MATRIX_READY) != 0)
            return mat;
        const Transform* source = mat;
        Transform rotated;
        if ((flags & DRAW_ROTATE_OFFSET) != 0)
        {
            Vector offset;
            RendCompMath()->Rotate(offset, *mat, mat->translation);
            rotated.rotation = mat->rotation;
            rotated.translation = offset;
            source = &rotated;
            flags &= ~DRAW_ROTATE_OFFSET;
        }
        composed = *source;
        if ((flags & DRAW_CONJUGATE) != 0)
        {
            Vector offset;
            TransformPoint3(&offset, world, &world->translation);
            Transform inverse;
            VectorNegate3(&offset, &inverse.translation);
            TransposeXform3X3(world, &inverse.rotation);
            Transform worldTimesMatrix;
            RendCompMath()->MulTransform(worldTimesMatrix, *world, composed);
            const Transform left = worldTimesMatrix;
            Transform conjugated;
            RendCompMath()->MulTransform(conjugated, left, inverse);
            composed = conjugated;
            flags &= ~DRAW_CONJUGATE;
        }
        flags |= DRAW_MATRIX_READY;
        return &composed;
    }

    // The instance's extent sphere (a radius below 0.001 counts as 1) in view space: depth gets
    // the distance of its centre along the view axis, and the result is its rank against the
    // camera frustum, SPHERE_INSIDE with DRAW_NO_CULL.
    int CullRank(ICamera* camera, InstanceIndex inst, const Transform* world, float scale,
                 unsigned long flags, float& depth)
    {
        float radius = 0.0f;
        Vector center;
        g_Services.Engine->GetInstanceExtent(inst, INSTANCE_EXTENT_SELF, &radius, &center);
        if (radius < MIN_CULL_RADIUS)
            radius = FALLBACK_CULL_RADIUS;
        Vector worldCenter;
        RendCompMath()->TransformXform(worldCenter, *world, center);
        const Transform* view = (camera->GetViewTransform());
        Vector viewCenter;
        RendCompMath()->TransformXform(viewCenter, *view, worldCenter);
        depth = (viewCenter.z < 0.0f) ? -viewCenter.z : viewCenter.z;
        if ((flags & DRAW_NO_CULL) != 0)
            return SPHERE_INSIDE;
        return camera->ClassifySphere(&viewCenter, radius * scale);
    }
} // namespace

class CRenderManager : public IEngineComponent, public IRenderer2
{
public:
    CRenderManager();
    ~CRenderManager();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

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

    int DACOM_API QueryGeometry(ArchetypeIndex id, float lod, void* queryMode, void* flags,
                                void* param5, int* out, void* param7) override;
    int DACOM_API GetBounds(ArchetypeIndex id, float lod, float* out) override;
    int DACOM_API GetCentroid(ArchetypeIndex id, float lod, void* out) override;
    int DACOM_API NoOp(void* param1, void* param2, void* param3, void* param4, void* param5,
                       void* param6, void* param7) override;
    int DACOM_API RenderInstance(void* camera, InstanceIndex inst, float threshold, unsigned long flags, const Transform* xform,
                        void* extra) override;
    int DACOM_API GetInstanceLODCount(InstanceIndex inst, int* out) override;
    int DACOM_API GetInstanceCurrentLOD(InstanceIndex inst, int* out) override;
    int DACOM_API SetInstanceLOD(InstanceIndex inst, int index) override;
    int DACOM_API GetArchetypeLODCount(ArchetypeIndex id, int* out) override;
    int DACOM_API GetArchetypeCurrentLOD(ArchetypeIndex id, int* out) override;
    int DACOM_API SetArchetypeLOD(ArchetypeIndex id, int index) override;
    int DACOM_API GetArchetypeLODRange(ArchetypeIndex id, int index, float* outNearDistance,
                                       float* outFarDistance) override;
    int DACOM_API SetArchetypeLODRange(ArchetypeIndex id, int index, float nearDistance,
                                       float farDistance) override;
    int DACOM_API GetInstanceLODRange(InstanceIndex inst, int index, float* outNearDistance,
                                      float* outFarDistance) override;
    int DACOM_API SetInstanceLODRange(InstanceIndex inst, int index, float nearDistance,
                                      float farDistance) override;
    int DACOM_API QueryGeometryAtLOD(ArchetypeIndex id, void* lodIndex, void* queryMode,
                                     void* flags, void* param5, int* out, void* param7) override;
    int DACOM_API SetArchetypeRootLODSelection(ArchetypeIndex id, void* param2,
                                               unsigned long flags) override;
    int DACOM_API SetInstanceRootLODSelection(InstanceIndex id, void* param2, void* flags) override;
    int DACOM_API GetArchetypeRootLODSelection(ArchetypeIndex key, void* param2,
                                               unsigned long* out) override;
    int DACOM_API GetInstanceRootLODSelection(InstanceIndex id, void* param2,
                                              unsigned long* out) override;

    // Non-delegating inner IDAComponent. The engine keeps this one in its component list; the
    // outer interfaces above forward QI/AddRef/Release to m_Outer.
    struct CInner : public IDAComponent
    {
    private:
        unsigned long m_RefCount;
        CRenderManager* m_Owner;

    public:
        void Init(CRenderManager* owner)
        {
            m_RefCount = 1;
            m_Owner = owner;
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // The aggregate wiring: with an outer, the outer receives the inner unknown; without one
    // the inner unknown is the outer.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
    {
        m_Outer = outer;
        if (m_Outer != nullptr)
            *innerOut = static_cast<IDAComponent*>(&m_Inner);
        else
            m_Outer = &m_Inner;
    }

private:
    ArchetypeMap m_Archetypes;
    IDAComponent* m_Parent;     // SetParentFromDesc, from the creation descriptor's SystemContainer
    IDAComponent* m_Outer;      // the creation descriptor's Outer, or &m_Inner when not aggregated
    CInner m_Inner;
    bool m_PluginsLoaded;
    std::vector<IRenderComponent*> m_Plugins; // in [RenderManager] order

public:
    FLODSet* FindSet(ArchetypeIndex archetype);
    ArchetypeIndex InstanceArchetype(InstanceIndex inst);
    int DrawSelectedLOD(ICamera* camera, InstanceIndex inst, float threshold, unsigned long flags,
                        float scale, float depth, const Transform* drawMatrix, void* extra,
                        int rank);
    int MergeChildRanks(ICamera* camera, InstanceIndex inst, float threshold, unsigned long flags,
                        const Transform* drawMatrix, void* extra, int rank);
    int MultiLevel(int id, IFileSystem* file);
    int WalkPlugins(int id, IFileSystem* file);
    int LoadPlugins();
    int UnloadPlugins();
    int SetParentFromDesc(EngineComponentDesc* desc);
};

// Drop both arrays, then CurrentLOD = 0 and LODCount = count; a non-zero count gets count
// empty entries and count + 1 switch floats, which the vector zero-fills.
// Retail: 0x06c31f30
void FLODSet::Resize(int count)
{
    Entries.clear();
    LODRanges.clear();
    CurrentLOD = 0;
    LODCount = count;
    if (count == 0)
        return;
    FLODEntry empty;
    empty.Handle = nullptr;
    empty.Plugin = nullptr;
    Entries.assign((size_t)count, empty);
    LODRanges.assign((size_t)count + 1, 0.0f);
}

// Resize to the source's count, copy every entry and switch value (the last
// switch value too, only when the count is positive), then the flag byte.
// Retail: 0x06c31eb0
void FLODSet::Assign(const FLODSet& src)
{
    Resize(src.LODCount);
    if (LODCount > 0)
    {
        int index = 0;
        for (; index < LODCount; ++index)
        {
            Entries[index].Handle = src.Entries[index].Handle;
            Entries[index].Plugin = src.Entries[index].Plugin;
            LODRanges[index] = src.LODRanges[index];
        }
        LODRanges[index] = src.LODRanges[index];
    }
    RootLODSelection = src.RootLODSelection;
}

// Distance < 0 (ordered) -> none. Otherwise the first LOD whose upper switch value
// LODRanges[i + 1] is >= distance (an unordered compare never matches); none -> null.
// Retail: 0x06c32040
FLODEntry* FLODSet::Pick(float distance)
{
    if (distance < 0.0f)
        return nullptr;
    for (int index = 0; index < LODCount; ++index)
    {
        if (LODRanges[index + 1] >= distance)
            return &Entries[index];
    }
    return nullptr;
}

// The engine pointer is zeroed here; it is a borrowed pointer, see Initialize.
// Retail: 0x06c32090
CRenderManager::CRenderManager()
    : m_Parent(nullptr)
    , m_Outer(nullptr)
    , m_PluginsLoaded(false)
{
    m_Inner.Init(this);
    g_Services.Engine = nullptr;
}

CRenderManager::~CRenderManager()
{
    for (ArchetypeMap::const_iterator it = m_Archetypes.begin(); it != m_Archetypes.end(); ++it)
    {
        char line[256];
        _snprintf(line, sizeof(line), "RenderMgr: dtor: Archetype %d has dangling render data\n",
                  it->first);
        line[sizeof(line) - 1] = '\0';
        FdumpAt(FDUMP_NOTICE, __FILE__, __LINE__, line);
    }
    ReleaseIf(m_Parent);
    m_Parent = nullptr;
    ReleaseIf(g_Services.MaterialLibrary);
    ReleaseIf(g_Services.IndexBuffer);
    ReleaseIf(g_Services.VertexBuffer);
    ReleaseIf(g_Services.Draw);
    ReleaseIf(g_Services.Pipeline);
    ReleaseIf(g_Services.VBManager);
    g_Services = RendCompServices();
    UnloadPlugins();
}

// Outer IEngineComponent / IRenderer2 IUnknown: both faces forward to the controlling outer.
// Retail: 0x06c34db0
Genresult DACOM_API CRenderManager::QueryInterface(const char* iid, void** out)
{
    return m_Outer->QueryInterface(iid, out);
}

// Retail: 0x06c34dc0
unsigned long DACOM_API CRenderManager::AddRef()
{
    return m_Outer->AddRef();
}

// Retail: 0x06c34dd0
unsigned long DACOM_API CRenderManager::Release()
{
    return m_Outer->Release();
}

// The renderer and engine facets share the controlling outer.
struct RenderManagerIIDEntry
{
    const char* InterfaceID;
    int Renderer; // 1 = the IRenderer2 base, 0 = the IEngineComponent base
};

// Constants local to this file.
namespace
{
    const RenderManagerIIDEntry RENDER_MANAGER_IID_MAP[] = {
        {IID_IRenderer2, 1},
        {IID_IRenderer, 1},
        {IID_IEngineComponent, 0},
        {IID_IAggregateComponent, 0},
        {nullptr, 0},
    };
} // namespace

// Retail: 0x06c34cb0
Genresult DACOM_API CRenderManager::CInner::QueryInterface(const char* iid, void** out)
{
    for (int index = 0; RENDER_MANAGER_IID_MAP[index].InterfaceID != nullptr; ++index)
    {
        if (std::strcmp(RENDER_MANAGER_IID_MAP[index].InterfaceID, iid) != 0)
            continue;
        IDAComponent* found = nullptr;
        if (RENDER_MANAGER_IID_MAP[index].Renderer != 0)
            found = static_cast<IRenderer2*>(m_Owner);
        else
            found = static_cast<IEngineComponent*>(m_Owner);
        found->AddRef();
        *out = found;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// Retail: 0x06c306b0
unsigned long DACOM_API CRenderManager::CInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Decrement if non-zero; on zero pin the count at 1 for the teardown, destroy the owner and
// return 0.
// Retail: 0x06c34d70
unsigned long DACOM_API CRenderManager::CInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    delete m_Owner;
    return 0;
}

// Release every plugin, first to last, then empty the list.
// Retail: 0x06c33bf0
int CRenderManager::UnloadPlugins()
{
    for (IRenderComponent* plugin : m_Plugins)
        plugin->Release();
    m_Plugins.clear();
    m_PluginsLoaded = false;
    return 0;
}

// Load in profile order. This order determines which plugin claims each mesh.
// Retail: 0x06c33a10
int CRenderManager::LoadPlugins()
{
    if (m_PluginsLoaded)
        UnloadPlugins();
    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(IID_IProfileParser, (void**)(&parser)) < 0)
    {
        // The message ends in "\n" (unlike the section-not-found one below).
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                "RenderMgr: load_engine_components: unable to acquire IID_IProfileParser\n");
        ReleaseIf(parser);
        return -1;
    }

    void* section = parser->OpenSection(NAME_RENDER_MANAGER, IProfileParser::OPEN_SECTION_FLAGS);
    if (section == nullptr)
    {
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__,
                "RenderMgr: load_engine_components: [RenderManager] section not found!");
        ReleaseIf(parser);
        return -1;
    }

    char line[0x400];
    int lineIndex = 0;
    while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
    {
        if (line[0] != ';')
        {
            char* cut = line;
            while (*cut != '\0' && *cut != '\t' && *cut != ' ' && *cut != ';')
                cut += 1;
            *cut = '\0';

            RenderPluginDesc desc;
            desc.Size = sizeof(RenderPluginDesc);
            desc.InterfaceName = line;
            desc.Parent = m_Parent;
            desc.Engine = g_Services.Engine;
            void* child = nullptr;
            if (DACOM_Acquire()->CreateInstance(&desc, &child) >= 0)
                m_Plugins.push_back(static_cast<IRenderComponent*>(child));
        }
        lineIndex += 1;
    }
    parser->CloseSection(section);
    m_PluginsLoaded = true;
    ReleaseIf(parser);
    return 0;
}

// Acquire the render interfaces before loading plugins. Only a borrowed engine pointer remains.
int DACOM_API CRenderManager::Initialize()
{
    if (m_Parent == nullptr)
        return -1;
    if (m_Parent->QueryInterface(IID_IRenderPipeline8B, (void**)(&g_Services.Pipeline)) < 0)
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, "RenderMgr: Failed to get IID_IRenderPipeline");
    if (g_Services.Pipeline != nullptr)
    {
        if (m_Parent->QueryInterface(IID_IVertexBufferManager, (void**)(&g_Services.VBManager)) < 0)
            return -1;
        if (g_Services.Pipeline->QueryInterface(IID_IRPVertexBuffer, (void**)(&g_Services.VertexBuffer)) < 0)
            return -1;
        if (g_Services.Pipeline->QueryInterface(IID_IRPIndexBuffer, (void**)(&g_Services.IndexBuffer)) < 0)
            return -1;
        if (g_Services.Pipeline->QueryInterface(IID_IRPDraw, (void**)(&g_Services.Draw)) < 0)
            return -1;
    }
    if (m_Parent->QueryInterface(IID_IMaterialLibrary, (void**)(&g_Services.MaterialLibrary)) < 0)
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, "RenderMgr: Failed to get IID_IMaterialLibrary");
    if (QueryInterface(IID_IEngine, (void**)(&g_Services.Engine)) < 0)
    {
        FdumpAt(FDUMP_WARNING, __FILE__, __LINE__, "RenderMgr: Initialize: unable to acquire IID_IEngine\n");
        return -1;
    }
    g_Services.Engine->Release();
    return (LoadPlugins() >= 0) ? 0 : -1;
}

FLODSet* CRenderManager::FindSet(ArchetypeIndex archetype)
{
    ArchetypeMap::iterator found = m_Archetypes.find(ArchetypeKey(archetype));
    if (found == m_Archetypes.end())
        return nullptr;
    return &found->second;
}

// The instance's archetype, INVALID_ARCHETYPE_INDEX when it has none. The engine's handle is
// released at once.
ArchetypeIndex CRenderManager::InstanceArchetype(InstanceIndex inst)
{
    const ArchetypeIndex arch = g_Services.Engine->GetInstanceArchetype(inst);
    if (arch != INVALID_ARCHETYPE_INDEX)
        g_Services.Engine->ReleaseHandle(arch);
    return arch;
}

// Switch2 gives one more boundary than there are levels. Keep the last claim at each level
// and unwind earlier levels in reverse order on failure.
// Retail: 0x06c33c50
int CRenderManager::MultiLevel(int id, IFileSystem* fileArg)
{
    IFileSystem* file = fileArg;
    FileSystemDesc desc;
    desc.Init("MultiLevel", "FileSystem");
    IFileSystem* child = nullptr;
    ArchetypeMap::iterator found = m_Archetypes.find(id);
    if (found == m_Archetypes.end() ||
        file->CreateInstance(&desc, (void**)(&child)) < 0)
    {
        if (child != nullptr)
            child->Release();
        return -1;
    }
    FLODSet& set = found->second;

    FileSystemDesc switchDesc;
    switchDesc.Init("Switch2", "FileSystem");
    std::vector<float> switchData;
    const int switchHandle = child->OpenByDesc(&switchDesc);
    if (switchHandle != (int)NO_FILE_HANDLE)
    {
        // Whole floats are read; a leaf whose size is no multiple of 4 (damaged model) has its
        // trailing bytes left unread.
        switchData.resize(child->GetSize((unsigned long)switchHandle, 0) / sizeof(float));
        unsigned long readOut = 0;
        if (!switchData.empty() &&
            child->Read((unsigned long)switchHandle, switchData.data(),
                        switchData.size() * sizeof(float), &readOut, 0) == 0)
            switchData.clear();
        child->CloseFile((unsigned long)switchHandle);
    }
    if (!switchData.empty())
    {
        set.Resize((int)(switchData.size() - 1));
        set.LODRanges = switchData;
    }
    else
    {
        set.Resize(1);
    }

    char levelName[16] = "Level";
    IFileSystem* level = nullptr;
    const int levelCount = set.LODCount;
    int index = 0;
    bool failed = false;
    for (; index < levelCount; ++index)
    {
        _itoa(index, levelName + (sizeof("Level") - 1), 10);
        FileSystemDesc levelDesc;
        levelDesc.Init(levelName, "FileSystem");
        bool claimedFlag = false;
        if (level != nullptr)
        {
            level->Release();
            level = nullptr;
        }
        if (child->CreateInstance(&levelDesc, (void**)(&level)) < 0 || m_Plugins.empty())
        {
            failed = true;
            break;
        }
        // Every plugin is asked and the last claim is kept; the handle a later claim replaces
        // is destroyed. WalkPlugins stops at the first.
        for (IRenderComponent* plugin : m_Plugins)
        {
            void* claimed = plugin->Claim(level);
            if (claimed == nullptr)
                continue;

            if (claimedFlag)
                set.Entries[index].Plugin->DestroyHandle(set.Entries[index].Handle);
            set.Entries[index].Handle = claimed;
            set.Entries[index].Plugin = plugin;
            claimedFlag = true;
        }
        if (!claimedFlag)
        {
            failed = true;
            break;
        }
    }

    if (failed)
    {
        for (int undo = index - 1; undo >= 0; --undo)
            set.Entries[undo].Plugin->DestroyHandle(set.Entries[undo].Handle);
        set.Resize(0);
        if (level != nullptr)
            level->Release();
        child->Release();
        return -1;
    }
    if (level != nullptr)
        level->Release();
    child->Release();
    return 0;
}

float g_SingleLodDistance = 1000000.0f;

void __cdecl RendCompSetSingleLodDistance(float distance)
{
    g_SingleLodDistance = distance;
}

// The first plugin in list order that claims the file becomes the only LOD, switch
// {0, g_SingleLodDistance}.
// Retail: 0x06c33fe0
int CRenderManager::WalkPlugins(int id, IFileSystem* file)
{
    ArchetypeMap::iterator found = m_Archetypes.find(id);
    if (found == m_Archetypes.end())
        return -1;
    for (IRenderComponent* plugin : m_Plugins)
    {
        void* claimed = plugin->Claim(file);
        if (claimed == nullptr)
            continue;
        FLODSet& set = found->second;
        set.Resize(1);
        set.LODRanges[0] = 0.0f;
        set.LODRanges[1] = g_SingleLodDistance;
        set.Entries[0].Handle = claimed;
        set.Entries[0].Plugin = plugin;
        return 0;
    }
    return -1;
}

// MultiLevel, then the single-LOD plugin walk; when both fail the entry is erased again.
// Retail: 0x06c32520
int DACOM_API CRenderManager::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    const int id = ArchetypeKey(archetype);
    std::pair<ArchetypeMap::iterator, bool> inserted =
        m_Archetypes.insert(ArchetypeMap::value_type(id, FLODSet()));
    if (!inserted.second)
        return 0;
    if (MultiLevel(id, fileSystem) >= 0)
        return 1;
    if (WalkPlugins(id, fileSystem) >= 0)
        return 1;
    m_Archetypes.erase(id);
    return 0;
}

// Clone each plugin handle after copying the ranges. A failed clone leaves a null handle.
int DACOM_API CRenderManager::DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype)
{
    ArchetypeMap::iterator source = m_Archetypes.find(ArchetypeKey(oldArchetype));
    if (source == m_Archetypes.end())
        return 0;
    std::pair<ArchetypeMap::iterator, bool> inserted =
        m_Archetypes.insert(ArchetypeMap::value_type(ArchetypeKey(newArchetype), FLODSet()));
    if (!inserted.second)
        return 0;
    FLODSet& dest = inserted.first->second;
    dest.Assign(source->second);
    const int count = source->second.LODCount;
    for (int index = 0; index < count; ++index)
    {
        FLODEntry& entry = dest.Entries[index];
        entry.Handle = entry.Plugin->CloneHandle(source->second.Entries[index].Handle);
    }
    return 0;
}

// Returns 0.
// Retail: 0x06c327a0
int DACOM_API CRenderManager::DestroyArchetype(ArchetypeIndex archetype)
{
    ArchetypeMap::iterator found = m_Archetypes.find(ArchetypeKey(archetype));
    if (found == m_Archetypes.end())
        return 0;
    FLODSet& set = found->second;
    const int count = set.LODCount;
    for (int index = 0; index < count; ++index)
        set.Entries[index].Plugin->DestroyHandle(set.Entries[index].Handle);
    m_Archetypes.erase(found);
    return 0;
}

int DACOM_API CRenderManager::QueryArchetype(ArchetypeIndex archetype, const char* iid, void** out)
{
    FLODSet* set = FindSet(archetype);
    if (set == nullptr)
        return -1;
    if (set->CurrentLOD == set->LODCount)
    {
        *out = nullptr;
        return GR_NOT_FOUND;
    }
    FLODEntry& entry = set->Entries[set->CurrentLOD];
    return entry.Plugin->QueryHandle(entry.Handle, iid, out);
}

// Create all levels, rolling back earlier ones in reverse order on the first failure.
int DACOM_API CRenderManager::CreateInstance(InstanceIndex instance, ArchetypeIndex archetype)
{
    FLODSet* set = FindSet(archetype);
    if (set == nullptr)
        return 0;
    const int count = set->LODCount;
    for (int index = 0; index < count; ++index)
    {
        if (set->Entries[index].Plugin->CreateMeshInstance(instance, set->Entries[index].Handle))
            continue;
        for (int undo = index - 1; undo >= 0; --undo)
            set->Entries[undo].Plugin->DestroyMeshInstance(instance, set->Entries[undo].Handle);
        return 0;
    }
    return 1;
}

int DACOM_API CRenderManager::DestroyInstance(InstanceIndex instance)
{
    const ArchetypeIndex arch = InstanceArchetype(instance);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    FLODSet* set = FindSet(arch);
    if (set == nullptr)
        return 0;
    const int count = set->LODCount;
    for (int index = 0; index < count; ++index)
        set->Entries[index].Plugin->DestroyMeshInstance(instance, set->Entries[index].Handle);
    return 0;
}

// Broadcast to every plugin, including those outside the current LOD. deltaBits carries the bits
// of a float: the seconds the animations advance.
// Retail: 0x06c32a40
int DACOM_API CRenderManager::UpdateInstance(InstanceIndex instance, void* deltaBits)
{
    const float seconds = BitCast<float>((unsigned long)(uintptr_t)deltaBits);
    for (IRenderComponent* plugin : m_Plugins)
        plugin->UpdateMeshInstance(instance, seconds);
    return 0;
}

int DACOM_API CRenderManager::QueryInstance(InstanceIndex instance, const char* iid, void** out)
{
    const ArchetypeIndex arch = InstanceArchetype(instance);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    FLODSet* set = FindSet(arch);
    if (set == nullptr)
        return -1;
    if (set->CurrentLOD == set->LODCount)
    {
        *out = nullptr;
        return GR_NOT_FOUND;
    }
    FLODEntry& entry = set->Entries[set->CurrentLOD];
    return entry.Plugin->QueryMeshInstance(instance, entry.Handle, iid, out);
}

// Pass the update to each plugin for all its mesh instances (deltaBits as in UpdateInstance).
// Retail: 0x06c324f0
int DACOM_API CRenderManager::Notify(void* deltaBits)
{
    const float seconds = BitCast<float>((unsigned long)(uintptr_t)deltaBits);
    for (IRenderComponent* plugin : m_Plugins)
        plugin->UpdateMeshInstances(seconds);
    return 0;
}

// Select the level by distance and ask its plugin.
int DACOM_API CRenderManager::QueryGeometry(ArchetypeIndex id, float lod, void* queryMode,
                                            void* flags, void* /*param5*/, int* out, void* /*param7*/)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return 0;
    FLODEntry* entry = set->Pick(lod);
    if (entry == nullptr)
        return 0;
    return entry->Plugin->QueryGeometry(entry->Handle, (int)((intptr_t)queryMode),
                                        (unsigned long)((uintptr_t)flags), out) ? 1 : 0;
}

// Retail: 0x06c33350
int DACOM_API CRenderManager::GetBounds(ArchetypeIndex id, float lod, float* out)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return 0;
    FLODEntry* entry = set->Pick(lod);
    if (entry == nullptr)
        return 0;
    return entry->Plugin->GetBounds(entry->Handle, out) ? 1 : 0;
}

// As GetBounds.
// Retail: 0x06c333d0
int DACOM_API CRenderManager::GetCentroid(ArchetypeIndex id, float lod, void* out)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return 0;
    FLODEntry* entry = set->Pick(lod);
    if (entry == nullptr)
        return 0;
    return entry->Plugin->GetCentroid(entry->Handle, static_cast<Vector*>(out)) ? 1 : 0;
}

// Retail: 0x06c33450
int DACOM_API CRenderManager::NoOp(void* /*param1*/, void* /*param2*/, void* /*param3*/,
                                   void* /*param4*/, void* /*param5*/, void* /*param6*/,
                                   void* /*param7*/)
{
    return 0;
}

// Cull the instance, select its archetype's current LOD and merge the child visibility ranks.
// Children can still draw when the parent is outside the frustum.
// Retail: 0x06c32a80
int DACOM_API CRenderManager::RenderInstance(void* cameraArg, InstanceIndex inst, float threshold, unsigned long flags,
                                    const Transform* mat, void* extra)
{
    if (threshold < 0.0f)
        return SPHERE_OUTSIDE;

    ICamera* camera = static_cast<ICamera*>(cameraArg);
    const Transform* world = static_cast<const Transform*>(g_Services.Engine->GetInstanceTransform(inst));
    const float scale = (mat != nullptr) ? LargestAxisLength(*mat) : 1.0f;
    Transform composed;
    const Transform* drawMatrix = ComposeDrawMatrix(mat, world, flags, composed);
    float depth = 0.0f;
    int rank = CullRank(camera, inst, world, scale, flags, depth);
    if (rank >= SPHERE_STRADDLING)
        rank = DrawSelectedLOD(camera, inst, threshold, flags, scale, depth, drawMatrix, extra, rank);
    if ((flags & DRAW_NO_CHILDREN) != 0)
        return rank;
    return MergeChildRanks(camera, inst, threshold, flags, drawMatrix, extra, rank);
}

// Draw the LOD the flags select (the current one, the first one, or the one for the view
// distance) and make it the archetype's current LOD. When none is selected the current LOD
// becomes LODCount and the rank SPHERE_OUTSIDE; an instance without a render archetype keeps
// its rank.
int CRenderManager::DrawSelectedLOD(ICamera* camera, InstanceIndex inst, float threshold,
                                    unsigned long flags, float scale, float depth,
                                    const Transform* drawMatrix, void* extra, int rank)
{
    const ArchetypeIndex arch = InstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return rank;
    FLODSet* set = FindSet(arch);
    if (set == nullptr)
        return rank;
    unsigned long submitFlags = flags;
    FLODEntry* entry = nullptr;
    if ((flags & DRAW_KEEP_CURRENT) != 0)
    {
        if (set->CurrentLOD < set->LODCount)
            entry = set->Entries.data() + set->CurrentLOD;
    }
    else if ((flags & DRAW_PICK_SWITCH) == 0)
    {
        entry = set->Entries.data();
    }
    else
    {
        if (set->RootLODSelection)
            g_Services.Engine->GetInstanceRoot(inst);
        const float halfFovXDeg = camera->GetHalfFovXDeg();
        const int* viewport = camera->GetViewport();
        const float halfWidth = (float)((viewport[VIEWPORT_RIGHT] - viewport[VIEWPORT_LEFT] + 1) / 2);
        const float xScale = (float)(camera->GetXScaleOverNear()); // rounded to float
        const double zNear = camera->GetZNear();
        const double viewTangent = LodViewTangent(
            viewport, (double)halfWidth / (zNear * xScale), halfFovXDeg);
        const float distance = (float)(viewTangent / scale * depth * threshold);
        submitFlags &= ~DRAW_PICK_SWITCH;
        entry = set->Pick(distance);
    }

    if (entry == nullptr)
    {
        set->CurrentLOD = set->LODCount;
        return SPHERE_OUTSIDE;
    }
    set->CurrentLOD = (int)(entry - set->Entries.data());
    entry->Plugin->BindMeshInstance(inst, entry->Handle);
    entry->Plugin->RenderInstance(camera, inst, submitFlags, drawMatrix, static_cast<IMaterial*>(extra));
    return rank;
}

// Each child draws with the same arguments; a child rank that differs from the running rank
// merges into the larger one, capped at SPHERE_STRADDLING.
int CRenderManager::MergeChildRanks(ICamera* camera, InstanceIndex inst, float threshold,
                                    unsigned long flags, const Transform* drawMatrix, void* extra,
                                    int rank)
{
    InstanceIndex child = g_Services.Engine->GetRelatedInstance(
        inst, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        const int childRank = RenderInstance(camera, child, threshold, flags,
                                    drawMatrix, extra);
        if (rank != childRank)
        {
            const int larger = (rank < childRank) ? childRank : rank;
            rank = (larger > SPHERE_STRADDLING) ? SPHERE_STRADDLING : larger;
        }
        child = g_Services.Engine->GetRelatedInstance(inst, RELATED_CHILDREN, child);
    }
    return rank;
}

// Retail: 0x06c33460
int DACOM_API CRenderManager::GetInstanceLODCount(InstanceIndex inst, int* out)
{
    const ArchetypeIndex arch = InstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    return GetArchetypeLODCount(arch, out);
}

// Retail: 0x06c334b0
int DACOM_API CRenderManager::GetInstanceCurrentLOD(InstanceIndex inst, int* out)
{
    const ArchetypeIndex arch = InstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    return GetArchetypeCurrentLOD(arch, out);
}

// A successful bind changes the shared archetype selection. LODCount clears it and still returns -1.
int DACOM_API CRenderManager::SetInstanceLOD(InstanceIndex inst, int index)
{
    const ArchetypeIndex arch = InstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    FLODSet* set = FindSet(arch);
    if (set == nullptr)
        return -1;
    int result = -1;
    if (index < set->LODCount)
    {
        if (set->Entries[index].Plugin->BindMeshInstance(inst, set->Entries[index].Handle))
        {
            set->CurrentLOD = index;
            result = 0;
        }
    }
    else if (index == set->LODCount)
    {
        set->CurrentLOD = index;
    }
    return result;
}

// Retail: 0x06c335b0
int DACOM_API CRenderManager::GetArchetypeLODCount(ArchetypeIndex id, int* out)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return -1;
    *out = set->LODCount;
    return 0;
}

// Retail: 0x06c33610
int DACOM_API CRenderManager::GetArchetypeCurrentLOD(ArchetypeIndex id, int* out)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return -1;
    *out = set->CurrentLOD;
    return 0;
}

// LODCount means no level is selected. The signed test has no lower bound.
// Retail: 0x06c33670
int DACOM_API CRenderManager::SetArchetypeLOD(ArchetypeIndex id, int index)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr || index > set->LODCount)
        return -1;
    set->CurrentLOD = index;
    return 0;
}

// Retail: 0x06c33780
int DACOM_API CRenderManager::GetArchetypeLODRange(ArchetypeIndex id, int index,
                                                   float* outNearDistance, float* outFarDistance)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr || index >= set->LODCount)
        return -1;
    *outNearDistance = set->LODRanges[index];
    *outFarDistance = set->LODRanges[index + 1];
    return 0;
}

// Each boundary is shared with the adjacent level. Reject reversed or unordered endpoints.
// Retail: 0x06c33800
int DACOM_API CRenderManager::SetArchetypeLODRange(ArchetypeIndex id, int index, float nearDistance,
                                                   float farDistance)
{
    if (!(nearDistance <= farDistance))
        return -1;
    FLODSet* set = FindSet(id);
    if (set == nullptr || index >= set->LODCount)
        return -1;
    set->LODRanges[index] = nearDistance;
    set->LODRanges[index + 1] = farDistance;
    return 0;
}

// Retail: 0x06c336e0
int DACOM_API CRenderManager::GetInstanceLODRange(InstanceIndex inst, int index,
                                                  float* outNearDistance, float* outFarDistance)
{
    const ArchetypeIndex arch = InstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    return GetArchetypeLODRange(arch, index, outNearDistance, outFarDistance);
}

// Retail: 0x06c33730
int DACOM_API CRenderManager::SetInstanceLODRange(InstanceIndex inst, int index, float nearDistance,
                                                  float farDistance)
{
    const ArchetypeIndex arch = InstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    return SetArchetypeLODRange(arch, index, nearDistance, farDistance);
}

// Ask the plugin of LOD lodIndex.
// Retail: 0x06c332b0
int DACOM_API CRenderManager::QueryGeometryAtLOD(ArchetypeIndex id, void* lodIndex, void* queryMode,
                                                 void* flags, void* /*param5*/, int* out, void* /*param7*/)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return 0;
    const int index = (int)((intptr_t)lodIndex);
    if (index >= set->LODCount)
        return 0;
    FLODEntry& entry = set->Entries[index];
    return entry.Plugin->QueryGeometry(entry.Handle, (int)((intptr_t)queryMode),
                                       (unsigned long)((uintptr_t)flags), out) ? 1 : 0;
}

// Retail: 0x06c33890
int DACOM_API CRenderManager::SetArchetypeRootLODSelection(ArchetypeIndex id, void* /*param2*/,
                                                           unsigned long flags)
{
    FLODSet* set = FindSet(id);
    if (set == nullptr)
        return -1;
    set->RootLODSelection = (flags & LOD_SELECT_ROOT) != 0;
    return 0;
}

// Retail: 0x06c33900
int DACOM_API CRenderManager::SetInstanceRootLODSelection(InstanceIndex id, void* param2,
                                                          void* flags)
{
    const ArchetypeIndex arch = InstanceArchetype(id);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    return SetArchetypeRootLODSelection(arch, param2, (unsigned long)((uintptr_t)flags));
}

// Retail: 0x06c33950
int DACOM_API CRenderManager::GetArchetypeRootLODSelection(ArchetypeIndex key, void* /*param2*/,
                                                           unsigned long* out)
{
    *out = 0;
    FLODSet* set = FindSet(key);
    if (set == nullptr)
        return -1;
    if (set->RootLODSelection)
        *out |= LOD_SELECT_ROOT;
    return 0;
}

// Retail: 0x06c339c0
int DACOM_API CRenderManager::GetInstanceRootLODSelection(InstanceIndex id, void* param2,
                                                          unsigned long* out)
{
    const ArchetypeIndex arch = InstanceArchetype(id);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    return GetArchetypeRootLODSelection(arch, param2, out);
}

// The descriptor's SystemContainer, AddRef'd; none -> -2.
// Retail: 0x06c32350
int CRenderManager::SetParentFromDesc(EngineComponentDesc* desc)
{
    if (desc == nullptr || desc->SystemContainer == nullptr)
        return GR_INVALID_PARMS;
    m_Parent = desc->SystemContainer;
    m_Parent->AddRef();
    return GR_OK;
}

// Attach the aggregate first. A missing system container also invalidates the returned inner pointer.
// Retail: 0x06c34b90
Genresult DACOM_API CRenderManagerFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != sizeof(EngineComponentDesc) || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    EngineComponentDesc* extended = static_cast<EngineComponentDesc*>(desc);

    CRenderManager* object = new (std::nothrow) CRenderManager();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    object->AttachOuter(extended->Outer, extended->InnerOut);

    const int result = object->SetParentFromDesc(extended);
    if (result != GR_OK)
    {
        if (extended->InnerOut != nullptr)
            *extended->InnerOut = nullptr;
        delete object;
        *out = nullptr;
        return result;
    }
    *out = static_cast<IEngineComponent*>(object);
    return GR_OK;
}
