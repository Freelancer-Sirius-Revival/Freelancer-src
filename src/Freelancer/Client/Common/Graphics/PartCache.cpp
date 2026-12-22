// Builds the wireframe of an object from its wire or mesh data and draws it.
//
// Retail: freelancer.exe, Client\cmn\cached_wire.cpp (the part cache).

#include "PartCache.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "DACOM/IIDs.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Render/IMesh.h"
#include "Render/FvfSize.h"
#include "RendComp/RendComp.h"
#include "Render/Slots.h"
#include "X86Math/X86Math.h"

#include <cstdint>
#include <cstring>
#include <set>

namespace
{
    // The most indices of a whole wireframe.
    const int MAX_WIRE_INDICES = 16000;

    const unsigned OPAQUE_WHITE = 0xFFFFFFFF;

    const unsigned short REMAP_UNUSED = 0xFFFF;

    // The first edge with this angle or a smaller one ends the edges that are drawn of its group.
    const double WIRE_EDGE_MIN_ANGLE = 0.1;

    // Retail: 0x00526a20
    void ReleaseCom(IDAComponent** pp)
    {
        IDAComponent* component = *pp;
        if (component != nullptr)
        {
            component->Release();
            *pp = nullptr;
        }
    }

    // Releases the interface at the end of the scope.
    struct PartComHolder
    {
        IDAComponent* Ptr = nullptr;

        PartComHolder() = default;
        PartComHolder(PartComHolder const&) = delete;
        PartComHolder& operator=(PartComHolder const&) = delete;
        ~PartComHolder()
        {
            ReleaseCom(&Ptr);
        }
    };

    // The CRCs of the VMeshData that LogBadWire has reported.
    std::set<unsigned> s_ReportedBadWires;

    // Reports each VMeshData once.
    void LogBadWire(unsigned meshCRC, unsigned meshVertex, unsigned meshVertices,
                    unsigned remapCount)
    {
        if (!s_ReportedBadWires.insert(meshCRC).second)
            return;
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: VMeshWire of VMeshData 0x%08x uses vertex %u of a mesh with "
              "%u vertices or more than its %u remapped vertices; the part is left out of the "
              "wireframe\n",
              __FILE__, __LINE__, meshCRC, meshVertex, meshVertices, remapCount);
    }
} // namespace

// Retail: 0x00405f80
PartCacheEntry::PartCacheEntry()
{
    m_InstanceID = INVALID_INSTANCE_INDEX;
    m_Tag = OPAQUE_WHITE;
    m_Hidden = false;
    m_Active = true;
}

// Retail: 0x004058e0
void PartCache::Clear()
{
    m_Entries.clear();
    m_TotalIndices = 0;
    m_TotalVertices = 0;
    m_MergedIndices.clear();
}

void PartCacheEntry::AddVertex(Vector const& source, Transform const& xform)
{
    Vector const transformed = TransformPoint(xform, source);
    m_Vertices.push_back({transformed.x, transformed.y, transformed.z, m_Tag});
}

// The entry stays empty without mesh or wire data, or when the wire does not fit the mesh.
// Retail: 0x00405fb0
void PartCacheEntry::BuildFromWire(IVMeshWire* wire, Transform const* xform)
{
    unsigned char* headerBytes = static_cast<unsigned char*>(wire->GetMeshData());
    unsigned char* partBytes = static_cast<unsigned char*>(wire->GetWireData());
    if (headerBytes == nullptr || partBytes == nullptr)
        return;

    VmeshDataHeader const* meshHeader = reinterpret_cast<VmeshDataHeader*>(headerBytes);
    VwireDataHeader const* partHeader = reinterpret_cast<VwireDataHeader*>(partBytes);

    unsigned const remapCount = partHeader->RemapCount;
    if (remapCount == 0)
        return;

    unsigned const stride = FvfStride(meshHeader->Fvf);

    m_Vertices.reserve(remapCount);
    m_Indices.reserve(partHeader->Count);

    // The new index of each mesh vertex, counted from IBBias.
    unsigned short const headerVerts = meshHeader->Vertices;
    std::vector<unsigned short> remap(headerVerts, REMAP_UNUSED);

    unsigned char const* vertexPool = meshHeader->VertexArray();
    unsigned short const* partIndices = partHeader->IndexArray();
    unsigned short const ibBias = partHeader->IBBias;
    for (unsigned index = 0; index < partHeader->Count; ++index)
    {
        unsigned short const rawIndex = partIndices[index];
        unsigned const meshVertex = (unsigned)ibBias + (unsigned)rawIndex;
        bool const fits = meshVertex < headerVerts &&
            (remap[rawIndex] != REMAP_UNUSED || m_Vertices.size() < remapCount);
        if (!fits)
        {
            LogBadWire(partHeader->CRC, meshVertex, headerVerts, remapCount);
            m_Vertices.clear();
            m_Indices.clear();
            return;
        }
        if (remap[rawIndex] == REMAP_UNUSED)
        {
            remap[rawIndex] = (unsigned short)m_Vertices.size();
            AddVertex(*reinterpret_cast<Vector const*>(vertexPool + meshVertex * stride), *xform);
        }
        m_Indices.push_back(remap[rawIndex]);
    }
}

// Called twice: the first call counts the indices, the second one stores them and each used vertex
// once.
// Retail: 0x00406230
unsigned PartCacheEntry::BuildFromMesh(IMeshRead* mesh, Transform const* xform, unsigned indexCount)
{
    std::vector<unsigned short> remap;
    unsigned acceptedIndices = 0;
    MeshStreamView positions = {};

    bool const fill = indexCount != 0;
    if (fill)
    {
        m_Indices.reserve(indexCount);
        mesh->OpenFaceGroup(0);
        mesh->OpenFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES);

        mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_INDICES, &positions);
        mesh->CloseFaceGroup();
        remap.assign(positions.Count, REMAP_UNUSED);
    }

    int groupCountCell = 0;
    mesh->GetFaceGroupCount(&groupCountCell);
    unsigned const groupCount = (unsigned)groupCountCell;

    for (unsigned groupIndex = 0; groupIndex < groupCount; ++groupIndex)
    {
        if (mesh->OpenFaceGroup((int)groupIndex) < 0)
            continue;

        if (mesh->OpenFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES | MESH_CHANNEL_EDGE_ANGLES) ==
            GR_NOT_FOUND)
        {
            mesh->CloseFaceGroup();
            return 0;
        }
        mesh->LockFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES | MESH_CHANNEL_EDGE_ANGLES);

        MeshStreamView angles = {};
        MeshIndexView angleIndices = {};
        MeshIndexView rawIndices = {};
        mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_ANGLES, &angles);
        mesh->GetFaceGroupIndices(MESH_CHANNEL_EDGE_ANGLES, &angleIndices);
        mesh->GetFaceGroupIndices(MESH_CHANNEL_EDGE_INDICES, &rawIndices);

        for (unsigned pair = 0; pair < (rawIndices.Count >> 1); ++pair)
        {
            float angle;
            std::memcpy(&angle, angles.Element(angleIndices.Data[pair]), sizeof(angle));
            if (angle <= WIRE_EDGE_MIN_ANGLE)
                break;

            acceptedIndices += 2;

            if (!fill)
                continue;

            for (unsigned end = 0; end < 2; ++end)
            {
                unsigned const rawIndex = rawIndices.Data[pair * 2 + end];
                unsigned short mapped = remap[rawIndex];
                if (mapped == REMAP_UNUSED)
                {
                    mapped = (unsigned short)m_Vertices.size();
                    remap[rawIndex] = mapped;

                    Vector source;
                    std::memcpy(&source, positions.Element(rawIndex), sizeof(source));
                    AddVertex(source, *xform);
                }

                m_Indices.push_back(mapped);
            }
        }

        mesh->CloseFaceGroup();
    }

    return acceptedIndices;
}

// The mesh edges are used only when the instance has no wire data.
void PartCacheEntry::Build(InstanceIndex instance, unsigned tag)
{
    m_Tag = tag;
    m_InstanceID = instance;

    IEngine* const engine = DALib::g_Engine;
    Transform const transform = *engine->GetInstanceTransform(instance);
    PartComHolder wire;
    if (engine->QueryInstance(instance, IID_IVMeshWire, reinterpret_cast<void**>(&wire.Ptr)) >= 0)
    {
        BuildFromWire(static_cast<IVMeshWire*>(wire.Ptr), &transform);
        return;
    }

    PartComHolder mesh;
    if (engine->QueryInstance(instance, IID_IMeshRead, reinterpret_cast<void**>(&mesh.Ptr)) >= 0)
        BuildFromMeshEdges(static_cast<IMeshRead*>(mesh.Ptr), &transform);
}

// Retail: 0x00406200
void PartCacheEntry::BuildFromMeshEdges(IMeshRead* mesh, Transform const* xform)
{
    unsigned const indexCount = BuildFromMesh(mesh, xform, 0);
    if (indexCount != 0)
        BuildFromMesh(mesh, xform, indexCount);
}

PartCacheEntry* PartCache::FindRecord(InstanceIndex instance)
{
    for (PartCacheEntry& entry : m_Entries)
    {
        if (entry.m_InstanceID == instance)
            return &entry;
    }
    return nullptr;
}

void PartCacheEntry::Activate(unsigned tag)
{
    m_Active = true;
    if (tag == m_Tag)
        return;
    m_Tag = tag;
    for (PartCacheVertex& vertex : m_Vertices)
        vertex.Tag = tag;
}

// Retail: 0x00405930
void PartCache::MarkHidden(InstanceIndex instance, bool recurseChildren)
{
    PartCacheEntry* found = FindRecord(instance);
    if (found != nullptr)
        found->m_Hidden = true;

    if (!recurseChildren)
        return;

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        found = FindRecord(child);
        if (found != nullptr)
            found->m_Hidden = true;
        child = DALib::g_Engine->GetRelatedInstance(instance, RELATED_DESCENDANTS, child);
    }
}

// Retail: 0x004059d0
void PartCache::ClearHiddenActive()
{
    for (size_t partIndex = 1; partIndex < m_Entries.size(); ++partIndex)
    {
        PartCacheEntry& entry = m_Entries[partIndex];
        if (entry.m_Hidden)
            entry.m_Active = false;
    }
}

// Retail: 0x00405a00
bool PartCache::ActivatePart(InstanceIndex instance, bool recurseChildren, unsigned tag)
{
    bool foundFlag = false;

    PartCacheEntry* found = FindRecord(instance);
    if (found != nullptr)
    {
        foundFlag = true;
        found->Activate(tag);
    }

    if (!recurseChildren)
        return foundFlag;

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        found = FindRecord(child);
        if (found != nullptr)
        {
            foundFlag = true;
            found->Activate(tag);
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, RELATED_DESCENDANTS, child);
    }
    return foundFlag;
}

// The parts are stored relative to the root, so the root gets the identity transform while they are
// read.
// Retail: 0x00405b10
bool PartCache::Build(InstanceIndex instance, unsigned tag)
{
    if (instance == INVALID_INSTANCE_INDEX)
        return false;

    IEngine* engine = DALib::g_Engine;

    Clear();

    Transform savedTransform = *engine->GetInstanceTransform(instance);

    Transform identity;
    TransformSetIdentity(identity);
    engine->SetInstanceMatrix(instance, &identity);
    engine->UpdateInstance(instance, 0, 0.0f);

    m_Entries.emplace_back();
    m_Entries.back().Build(instance, tag);
    InstanceIndex child =
        engine->GetRelatedInstance(instance, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        m_Entries.emplace_back();
        m_Entries.back().Build(child, tag);
        child = engine->GetRelatedInstance(instance, RELATED_DESCENDANTS, child);
    }
    for (PartCacheEntry const& entry : m_Entries)
    {
        m_TotalIndices += (unsigned)entry.m_Indices.size();
        m_TotalVertices += (unsigned)entry.m_Vertices.size();
    }

    engine->SetInstanceMatrix(instance, &savedTransform);
    engine->UpdateInstance(instance, 0, 0.0f);

    if ((int)m_TotalIndices > MAX_WIRE_INDICES)
    {
        g_Fdump(FDUMP_TRACE1,
              "%s(%d) : TRACE_1:General:%s",
              __FILE__, __LINE__,
              "way too many indicies in the wireframe object");
        Clear();
        return false;
    }

    m_MergedIndices.resize(m_TotalIndices);
    return true;
}

namespace
{
    // Pairs of render state and value, ended by a 0.
    unsigned long const PART_DRAW_STATES_OFF[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                                D3DRS_ALPHABLENDENABLE, 0, 0};
    unsigned long const PART_DRAW_COLOUR_VERTEX_ON[] = {D3DRS_COLORVERTEX, 1,
                                                     D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1,
                                                     0};
    unsigned long const PART_DRAW_COLOUR_VERTEX_OFF[] = {D3DRS_COLORVERTEX, 0, 0};
    // Pairs of texture stage state and value, ended by a 0.
    unsigned long const PART_DRAW_STAGE0[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                             D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                             D3DTSS_COLORARG2, D3DTA_CURRENT,
                                             D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                             D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                             D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    void PartDrawApplyStates(IRenderPipeline* pipeline, unsigned long const* table)
    {
        unsigned long state = table[0];
        unsigned long const* cursor = table;
        while (state != 0)
        {
            pipeline->SetRenderState((D3DRENDERSTATETYPE)state, (int)cursor[1]);
            state = cursor[2];
            cursor += 2;
        }
    }
} // namespace

// Retail: 0x00406510
void PartCache::Draw(ICamera* camera, Transform const* xform)
{
    PartDrawApplyStates(DALib::g_Pipeline, PART_DRAW_STATES_OFF);
    DALib::g_Pipeline->SetTextureStageTexture(0, nullptr);
    PartDrawApplyStates(DALib::g_Pipeline, PART_DRAW_COLOUR_VERTEX_ON);
    if (m_TotalVertices == 0)
    {
        return;
    }

    RpVertexSrcDesc source;
    source.Flags = RP_VERTEX_SRC_INTERLEAVED;
    source.Position.ByteSize = 3 * sizeof(float);
    source.Position.Stride = sizeof(PartCacheVertex);
    source.Position.IndexArray = nullptr;
    source.Diffuse.ByteSize = sizeof(PartCacheVertex::Tag);
    source.Diffuse.Stride = sizeof(PartCacheVertex);
    source.Diffuse.IndexArray = nullptr;
    source.SrcFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE;
    unsigned indexTotal = 0;
    VertexMemoryLock lockOut;
    DALib::g_VertexBuffer->LockVertexMemory(D3DFVF_XYZ | D3DFVF_DIFFUSE, m_TotalVertices, &lockOut);

    int const stride = (int)FvfStride(lockOut.Listing.Fvf);

    unsigned vertexTotal = 0;
    for (PartCacheEntry const& entry : m_Entries)
    {
        if (!entry.m_Active || entry.m_Vertices.empty())
        {
            continue;
        }
        for (unsigned short const index : entry.m_Indices)
        {
            m_MergedIndices[indexTotal] = (unsigned short)(index + (unsigned short)vertexTotal);
            ++indexTotal;
        }

        unsigned const vertexCount = (unsigned)entry.m_Vertices.size();
        source.Position.Base = reinterpret_cast<unsigned char const*>(entry.m_Vertices.data());
        source.Position.Count = vertexCount;
        source.Diffuse.Base = reinterpret_cast<unsigned char const*>(&entry.m_Vertices[0].Tag);
        source.Diffuse.Count = vertexCount;
        source.SrcCount = vertexCount;
        unsigned char* const dest =
            static_cast<unsigned char*>(lockOut.Vertices) + stride * (int)vertexTotal;
        DALib::g_VertexBuffer->CopyVertexData(dest, lockOut.Listing.Fvf, &source, 0, vertexCount);
        vertexTotal += vertexCount;
    }
    DALib::g_VertexBuffer->UnlockVertexMemory(&lockOut);

    unsigned long const* stage = PART_DRAW_STAGE0;
    unsigned long type = stage[0];
    while (type != 0)
    {
        DALib::g_Pipeline->SetTextureStageState(0, (int)type, (int)stage[1]);
        type = stage[2];
        stage += 2;
    }

    // A pipeline that does not answer gets one modelview.
    int combined = 1;
    DALib::g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &combined);
    if (combined != 0)
    {
        Transform const* const view =
            camera->GetViewTransform();
        Transform product = MultiplyTransforms(*view, *xform);
        DALib::g_Pipeline->SetModelview(&product);
    }
    else
    {
        DALib::g_Pipeline->SetWorld(xform);
        DALib::g_Pipeline->SetView(camera->GetViewTransform());
    }

    DALib::g_Pipeline->DrawIndexedPrimitiveVB(D3DPT_LINELIST, lockOut.Listing.VertexBuffer,
                                            (unsigned)lockOut.Listing.BaseVertex, vertexTotal,
                                            m_MergedIndices.data(), indexTotal, 0);
    PartDrawApplyStates(DALib::g_Pipeline, PART_DRAW_COLOUR_VERTEX_OFF);
}

// A child may get one level more than it has.
// Retail: 0x00402580
int BindRendererLods(InstanceIndex instance, int preferredLOD, RendererLODMap* saved)
{
    int largestMax = 0;
    if (instance == INVALID_INSTANCE_INDEX)
        return 0;

    if (saved != nullptr)
    {
        int current = 0;
        if (DALib::g_Renderer->GetInstanceCurrentLOD(instance, &current) >= 0)
            (*saved)[instance] = current;
    }

    int lodCount = 0;
    DALib::g_Renderer->GetInstanceLODCount(instance, &lodCount);
    int maxIndex = 0;
    if (lodCount > 0)
        maxIndex = lodCount - 1;
    int lod = preferredLOD;
    if (preferredLOD > maxIndex)
        lod = maxIndex;
    DALib::g_Renderer->SetInstanceLOD(instance, lod);
    if (maxIndex > 0)
        largestMax = maxIndex;

    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (saved != nullptr)
        {
            int current = 0;
            if (DALib::g_Renderer->GetInstanceCurrentLOD(child, &current) >= 0)
                (*saved)[child] = current;
        }

        int childCount = 0;
        DALib::g_Renderer->GetInstanceLODCount(child, &childCount);
        int childMax = 0;
        if (childCount > 0)
            childMax = childCount - 1;
        int childLOD = preferredLOD;
        if (preferredLOD > childMax + 1)
            childLOD = childMax + 1;
        DALib::g_Renderer->SetInstanceLOD(child, childLOD);
        if (childMax > largestMax)
            largestMax = childMax;

        child = DALib::g_Engine->GetRelatedInstance(instance, RELATED_DESCENDANTS, child);
    }
    return largestMax;
}

// Retail: 0x00402720
void RestoreRendererLods(RendererLODMap const& saved)
{
    for (auto const& [inst, savedDetail] : saved)
    {
        int detailIndex = savedDetail;

        int lodCount = 0;
        DALib::g_Renderer->GetInstanceLODCount(inst, &lodCount);
        int maxIndex = 0;
        if (lodCount > 0)
            maxIndex = lodCount - 1;
        if (detailIndex > maxIndex)
            detailIndex = maxIndex;

        DALib::g_Renderer->SetInstanceLOD(inst, detailIndex);
    }
}
