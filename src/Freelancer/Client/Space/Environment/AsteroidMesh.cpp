// A mesh of an asteroid field, uploaded once per frame and drawn at many places.
//
// Retail: freelancer.exe, Client\Space\CliAsteroid.cpp.

#include "AsteroidMesh.h"

#include "Common/Csys.h"
#include "DALib/DALib.h"
#include "Render/IMaterial.h"
#include "Render/IMesh.h"
#include "Render/RenderPipeline.h"
#include "Render/Slots.h"
#include "Render/StateTables.h"
#include "RendComp/RendComp.h"

namespace
{
    // D3DRS_ALPHAREF
    constexpr int ASTEROID_ALPHA_REF_OPAQUE = 0x7f;

    // An index has 16 bits.
    constexpr size_t MAX_MESH_VERTICES = 0xffff;

    // A stream of the descriptor.
    void SetVertexStream(RpVertexStream& stream, void const* first, unsigned byteSize, unsigned count)
    {
        stream.Base = static_cast<unsigned char const*>(first);
        stream.ByteSize = byteSize;
        stream.Stride = sizeof(AsteroidMeshVertex);
        stream.IndexArray = nullptr;
        stream.Count = count;
    }

    // Retail: 0x0051feb0
    void FillVertexSource(RpVertexSrcDesc* desc, AsteroidMeshVertex const* vertices, unsigned short vertCount)
    {
        unsigned int const count = (unsigned int)vertCount;
        desc->Flags = RP_VERTEX_SRC_INTERLEAVED;
        SetVertexStream(desc->Position, &vertices->Position, sizeof(vertices->Position), count);
        SetVertexStream(desc->Normal, &vertices->Normal, sizeof(vertices->Normal), count);
        SetVertexStream(desc->Diffuse, &vertices->Diffuse, sizeof(vertices->Diffuse), count);
        SetVertexStream(desc->Tex[0], &vertices->Tex[0], sizeof(vertices->Tex[0]), count);
        SetVertexStream(desc->Tex[1], &vertices->Tex[1], sizeof(vertices->Tex[1]), count);
        desc->SrcFvf = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;
        desc->SrcCount = count;
    }
} // namespace

AsteroidMesh::~AsteroidMesh()
{
    Clear();
}

void AsteroidMesh::Clear()
{
    m_Vertices.clear();
    m_Indices.clear();
    if (m_Material != nullptr)
    {
        m_Material->Release();
        m_Material = nullptr;
    }
}

void AsteroidMesh::TakeMaterial(IMeshRead* mesh)
{
    mesh->OpenFaceGroup(0);
    if (m_Material == nullptr)
        mesh->GetFaceGroupMaterial(&m_Material);
    mesh->GetFaceGroupPrimitiveType(&m_PrimitiveType);
    mesh->CloseFaceGroup();
}

void AsteroidMesh::Append(IRenderableMesh* mesh, Matrix const& orient, Vector const& offset)
{
    size_t const firstVertex = m_Vertices.size();
    int vertCount = 0;
    mesh->GetVertexCount(&vertCount);
    m_Vertices.resize(firstVertex + (unsigned)vertCount);
    mesh->CopyVertexData(m_Vertices.data() + firstVertex,
                         D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2, 0, vertCount);

    if (m_Vertices.size() > MAX_MESH_VERTICES && firstVertex <= MAX_MESH_VERTICES)
    {
        g_Fdump(FDUMP_WARNING,
                "%s(%d) : *** WARNING: the asteroids of a cube have more than %u vertices; the field is "
                "drawn wrong",
                __FILE__, __LINE__, (unsigned)MAX_MESH_VERTICES);
    }

    size_t const firstIndex = m_Indices.size();
    int indexCount = 0;
    mesh->GetIndexCount(&indexCount);
    m_Indices.resize(firstIndex + (unsigned)indexCount);
    unsigned short* const newIndices = m_Indices.data() + firstIndex;
    unsigned short* dest = newIndices;
    mesh->CopyIndices(&dest, indexCount);
    for (int i = 0; i < indexCount; ++i)
        newIndices[i] = (unsigned short)(newIndices[i] + firstVertex);

    for (size_t vertexIndex = firstVertex; vertexIndex < m_Vertices.size(); ++vertexIndex)
    {
        AsteroidMeshVertex& vertex = m_Vertices[vertexIndex];
        vertex.Position = RotateVector(orient, vertex.Position) + offset;
        vertex.Normal = RotateVector(orient, vertex.Normal);
    }
}

bool AsteroidMesh::Upload(VertexMemoryLock& outLock) const
{
    RpVertexSrcDesc source = {};
    FillVertexSource(&source, m_Vertices.data(), (unsigned short)m_Vertices.size());

    IVertexBufferManager* const vbMgr = DALib::g_VertexBuffer;
    if (vbMgr->LockVertexMemory(source.SrcFvf, source.SrcCount, &outLock) < 0)
        return false;
    vbMgr->CopyVertexData(outLock.Vertices, outLock.Listing.Fvf, &source, 0, source.SrcCount);
    vbMgr->UnlockVertexMemory(&outLock);

    if (m_Material != nullptr)
        m_Material->Bind(nullptr);
    return true;
}

void AsteroidMesh::Draw(VertexMemoryLock const& lock, D3DMATERIAL8 const& material, bool& blending) const
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (material.Diffuse.a >= 1.0f)
    {
        SetAsteroidBlend(false);
        blending = false;
    }
    else if (!blending)
    {
        SetAsteroidBlend(true);
        blending = true;
    }

    pipe->SetMaterial(&material);
    pipe->DrawIndexedPrimitiveVB(m_PrimitiveType, lock.Listing.VertexBuffer,
                                 (unsigned int)lock.Listing.BaseVertex,
                                 (unsigned short)m_Vertices.size(), m_Indices.data(),
                                 (unsigned int)m_Indices.size(), 0);
}

void SetAsteroidBlend(bool blending)
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    PipelineApplyRsTable(pipe, blending ? RS_LIT_BLEND : RS_LIT_OPAQUE);
    pipe->SetRenderState(D3DRS_ALPHAREF, blending ? ASTEROID_ALPHA_REF_BLEND : ASTEROID_ALPHA_REF_OPAQUE);
}

void SetAsteroidTransform(Transform const& world, Transform const& view)
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int viewSpaceLights = 1;
    pipe->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &viewSpaceLights);
    if (viewSpaceLights != 0)
    {
        Transform const modelview = MultiplyTransforms(view, world);
        pipe->SetModelview(&modelview);
    }
    else
    {
        pipe->SetWorld(&world);
        pipe->SetView(&view);
    }
}

D3DMATERIAL8 AsteroidMaterial(ColorRGB const& diffuse, ColorRGB const& ambient, bool lit)
{
    D3DMATERIAL8 material = {};
    material.Diffuse.r = diffuse.r;
    material.Diffuse.g = diffuse.g;
    material.Diffuse.b = diffuse.b;
    ColorRGB const& shown = lit ? ambient : diffuse;
    material.Ambient.r = shown.r;
    material.Ambient.g = shown.g;
    material.Ambient.b = shown.b;
    return material;
}
