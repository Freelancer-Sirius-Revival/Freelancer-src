// Retail: alchemy.dll, Src\ALIL\ImpFxDrawContext.cpp and Src\Alchemy\Alchemy.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "Render/ICamera.h"

#include "GenericFXObjectBase.h"

#include <cstdio>
#include <cstring>

namespace AlchemyImpl
{
    // Constants local to this file.
    namespace
    {
        // The handle of the pipeline's own index buffer (IRPIndexBuffer::LockIB).
        constexpr std::uintptr_t SCRATCH_INDEX_BUFFER = (std::uintptr_t)-1;
    } // namespace

    const unsigned int ALCHEMY_VB_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned long BATCH_LIST_COUNT = 4;
    const char MSG_END_BEFORE_BEGIN[] = "End() called before Begin()\n";
    const char MSG_MORE_VERTS[] =
        "MORE vertices submitted to vertex buffer, than requested at lock";
    const char MSG_MORE_INDICES[] =
        "MORE indices submitted to vertex buffer, than requested at lock";
    const char MSG_MAX_VERTICES_EXCEEDED[] =
        "Max Vertices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char MSG_MAX_INDICES_EXCEEDED[] =
        "Max Indices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char MSG_END_BEFORE_DRAW[] =
        "ALDrawContext::End() must be called before ALDrawContext::Draw()";
    unsigned long g_MaxVertices = 4096;
    unsigned long g_DrawMaxVertices = 0;
    unsigned long g_DrawMaxIndices = 0;

    bool g_InDraw = false;
    IDAComponent* g_PipelineOuter = nullptr;
    IRenderPipeline* g_RenderPipeline = nullptr;
    ITextureLibrary2* g_TextureLibrary = nullptr;
    IRPVertexBuffer* g_RpVertexBuffer = nullptr;
    IRPIndexBuffer* g_RpIndexBuffer = nullptr;
    IRPDraw* g_RpDraw = nullptr;
    void* g_VBHandle = nullptr;
    // The camera of the draw in progress.
    ICamera* g_DrawCookie = nullptr;
    unsigned long g_DrawCounters[DRAW_COUNTER_COUNT] = {};
    bool g_UseDynamicVB = true;
    bool g_CopyToDynamicVB = true;

    std::vector<IGenericFx*> g_BatchLists[BATCH_LIST_COUNT];

    AlDrawContext g_BeamDrawContext = {};
    AlDrawContext g_DustDrawContext = {};
    AlDrawContext g_BasicDrawContext = {};
    AlDrawContext g_OrientedDrawContext = {};
    AlDrawContext g_PerpDrawContext = {};
    AlDrawContext g_RectDrawContext = {};
    void* g_DrawVBHandle = nullptr;

    static unsigned long MaxSignedDword(unsigned long left, unsigned long right)
    {
        return (long)left > (long)right ? left : right;
    }

    // Retail: 0x06202260
    static void SetAlchemyMaxVertices(unsigned long value)
    {
        g_MaxVertices = value;
        g_DrawMaxVertices = value;
    }

    // Retail: 0x06202270
    static void SetAlchemyMaxIndices(unsigned long value)
    {
        g_DrawMaxIndices = value;
    }

    // One quad per particle, for the beam one ring.
    // Retail: 0x06203480
    void ComputeDrawBufferHints()
    {
        unsigned long vertices = g_Defaults.BasicPoolSize * QUAD_VERTEX_COUNT;
        unsigned long indices = g_Defaults.BasicPoolSize * QUAD_INDEX_COUNT;
        vertices = MaxSignedDword(vertices, g_Defaults.RectPoolSize * QUAD_VERTEX_COUNT);
        indices = MaxSignedDword(indices, g_Defaults.RectPoolSize * QUAD_INDEX_COUNT);
        vertices = MaxSignedDword(vertices, g_Defaults.PerpPoolSize * QUAD_VERTEX_COUNT);
        indices = MaxSignedDword(indices, g_Defaults.PerpPoolSize * QUAD_INDEX_COUNT);
        vertices = MaxSignedDword(vertices, g_Defaults.OrientedPoolSize * QUAD_VERTEX_COUNT);
        indices = MaxSignedDword(indices, g_Defaults.OrientedPoolSize * QUAD_INDEX_COUNT);
        vertices = MaxSignedDword(vertices, g_Defaults.DustPoolSize * QUAD_VERTEX_COUNT);
        indices = MaxSignedDword(indices, g_Defaults.DustPoolSize * QUAD_INDEX_COUNT);
        vertices = MaxSignedDword(vertices, g_Defaults.BeamPoolSize * BEAM_RING_VERTEX_COUNT);
        indices = MaxSignedDword(indices, g_Defaults.BeamPoolSize * BEAM_RING_INDEX_COUNT);
        SetAlchemyMaxVertices(vertices);
        SetAlchemyMaxIndices(indices);
    }

    Genresult CallSelectVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->SelectVB(handle);
    }

    Genresult CallUnlockVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->UnlockVB(handle);
    }

    Genresult CallUnlockIB(IRPIndexBuffer* ib, void* handle)
    {
        if (ib == nullptr)
            return GR_GENERIC;
        return ib->UnlockIB(handle);
    }

    Genresult CallSelectIB(IRPIndexBuffer* ib, void* handle, unsigned int baseVertexIndex)
    {
        if (ib == nullptr)
            return GR_GENERIC;
        return ib->SelectIB(handle, baseVertexIndex, 0, 0);
    }

    Genresult CallDrawIndexed(IRPDraw* draw, unsigned long prim, unsigned int minIndex,
                              unsigned int numVerts, unsigned int startIndex, unsigned int count)
    {
        if (draw == nullptr)
            return GR_GENERIC;
        return draw->DrawIndexedPrimitive(prim, minIndex, numVerts,
                                                                  startIndex, count);
    }

    // Returns the index of the vertex. Writes nothing when the requested number is reached.
    // Retail: 0x06208aa0
    unsigned short AlDrawContext::SubmitVertex(float x, float y, float z, unsigned long diffuse,
                                               float u, float v)
    {
        const long count = VertCount;
        if (count > (long)m_RequestedVerts)
            return (unsigned short)m_RequestedVerts;
        AlchemyVertex* const vert = LockedVerts;
        vert->x = x;
        vert->y = y;
        vert->z = z;
        vert->Diffuse = diffuse;
        vert->u = u;
        vert->v = v;
        LockedVerts = vert + 1;
        VertCount = (unsigned short)(count + 1);
        return (unsigned short)count;
    }

    // Two triangles: (i0, i1, i2) and (i2, i1, i3). Writes nothing when they exceed the requested
    // number.
    // Retail: 0x06208b50
    void AlDrawContext::SubmitQuadIndices(unsigned short i0, unsigned short i1, unsigned short i2,
                                          unsigned short i3)
    {
        if ((long)m_IndexCount + (long)(QUAD_INDEX_COUNT - 1) > (long)m_RequestedIndices)
            return;
        unsigned short* const index = m_LockedIndices;
        index[0] = i0;
        index[1] = i1;
        index[2] = i2;
        index[3] = i2;
        index[4] = i1;
        index[5] = i3;
        m_IndexCount = (unsigned short)(m_IndexCount + QUAD_INDEX_COUNT);
        m_LockedIndices = index + QUAD_INDEX_COUNT;
    }

    // Writes nothing when the triangle exceeds the requested number.
    // Retail: 0x06208b00
    void AlDrawContext::SubmitTriangleIndices(unsigned short i0, unsigned short i1, unsigned short i2)
    {
        if ((long)m_IndexCount + (long)(TRIANGLE_INDEX_COUNT - 1) > (long)m_RequestedIndices)
            return;
        unsigned short* const index = m_LockedIndices;
        index[0] = i0;
        index[1] = i1;
        index[2] = i2;
        m_IndexCount = (unsigned short)(m_IndexCount + TRIANGLE_INDEX_COUNT);
        m_LockedIndices = index + TRIANGLE_INDEX_COUNT;
    }

    // Locks the vertex and the index buffer. False when a lock fails or the draw is too large for
    // the buffers.
    // Retail: 0x06240f50
    bool AlDrawContext::Begin(unsigned long primitive, unsigned long verts, unsigned long indices)
    {
        m_RequestedVerts = verts;
        m_RequestedIndices = indices;
        if ((long)g_DrawMaxVertices < (long)verts)
        {
            char message[256];
            _snprintf(message, sizeof(message), MSG_MAX_VERTICES_EXCEEDED, verts,
                      g_DrawMaxVertices);
            message[sizeof(message) - 1] = '\0';
            FdumpDrawContextError(__FILE__, __LINE__, message);
            return false;
        }
        if ((long)g_DrawMaxIndices < (long)indices)
        {
            char message[256];
            _snprintf(message, sizeof(message), MSG_MAX_INDICES_EXCEEDED, indices,
                      g_DrawMaxIndices);
            message[sizeof(message) - 1] = '\0';
            FdumpDrawContextError(__FILE__, __LINE__, message);
            return false;
        }

        m_InBegin = true;
        g_DrawVBHandle = g_InitializedAlchemy->GetVertexBufferHandle();
        m_Prim = primitive;
        m_IndexCount = 0;
        VertCount = 0;
        m_VBOffset = 0;
        m_IBOffset = 0;
        const Genresult vbLock = g_RpVertexBuffer->LockVB(
            g_DrawVBHandle, &m_VBOffset, reinterpret_cast<void**>(&LockedVerts), verts);
        const Genresult ibLock =
            g_RpIndexBuffer
                ->LockIB(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                         &m_IBOffset, reinterpret_cast<void**>(&m_LockedIndices), indices);
        return vbLock >= 0 && ibLock >= 0;
    }

    // Unlocks both buffers. Returns the number of indices to draw, 0 when more was written than
    // requested.
    // Retail: 0x06241070
    unsigned long AlDrawContext::End()
    {
        if (!m_InBegin)
        {
            FdumpDrawContextError(__FILE__, __LINE__, MSG_END_BEFORE_BEGIN);
            return 0;
        }
        CallUnlockVB(g_RpVertexBuffer, g_DrawVBHandle);
        CallUnlockIB(g_RpIndexBuffer, reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER));
        if ((long)m_RequestedVerts < (long)VertCount)
        {
            FdumpDrawContextError(__FILE__, __LINE__, MSG_MORE_VERTS);
            m_IndexCount = 0;
        }
        if ((long)m_RequestedIndices < (long)m_IndexCount)
        {
            FdumpDrawContextError(__FILE__, __LINE__, MSG_MORE_INDICES);
            m_IndexCount = 0;
        }
        m_InBegin = false;
        return m_IndexCount;
    }

    // GR_OK also when a buffer cannot be selected and nothing is drawn.
    // Retail: 0x06241180
    Genresult AlDrawContext::Draw()
    {
        if (m_InBegin)
        {
            FdumpDrawContextError(__FILE__, __LINE__, MSG_END_BEFORE_DRAW);
            return GR_GENERIC;
        }
        if (CallSelectVB(g_RpVertexBuffer, g_DrawVBHandle) < 0)
            return GR_OK;
        if (CallSelectIB(g_RpIndexBuffer, reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                         m_VBOffset) < 0)
            return GR_OK;
        CallDrawIndexed(g_RpDraw, m_Prim, 0, VertCount, m_IBOffset,
                        m_IndexCount);
        return GR_OK;
    }

    void ClearBatchLists()
    {
        for (std::vector<IGenericFx*>& list : g_BatchLists)
            list.clear();
    }

    // listIndex must be below BATCH_LIST_COUNT.
    // Retail: 0x06201c70
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance)
    {
        g_BatchLists[listIndex].push_back(AsFXNode(appearance));
        return GR_OK;
    }

    // One draw call per list, which the first appearance in the list begins and ends.
    // Retail: 0x06201cc0
    void FlushAppearanceBatches()
    {
        for (const std::vector<IGenericFx*>& list : g_BatchLists)
        {
            if (list.empty())
                continue;
            unsigned long totalVerts = 0;
            unsigned long totalIndices = 0;
            for (IGenericFx* appearance : list)
            {
                unsigned long verts = 0;
                unsigned long indices = 0;
                appearance->GetQueuedVertCount(&verts);
                appearance->GetQueuedIndexCount(&indices);
                totalVerts += verts;
                totalIndices += indices;
            }
            list.front()->BeginBatchedDraw(totalVerts, totalIndices);
            for (IGenericFx* appearance : list)
                appearance->FillBatchedGeometry();
            list.front()->EndBatchedDraw();
        }
    }
} // namespace AlchemyImpl
