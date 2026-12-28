// Retail: alchemy.dll, Src\ALIL\ImpFxDrawContext.cpp and Src\Alchemy\Alchemy.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "Decomp/TextBuffer.h"
#include "GenericFXObjectBase.h"
#include "Render/ICamera.h"

#include <vector>

namespace AlchemyImpl
{
    const unsigned int ALCHEMY_VB_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

    EffectDrawState g_DrawState;

    // Constants and variables local to this file.
    namespace
    {
        // The handle of the pipeline's own index buffer (IRPIndexBuffer::LockIB).
        void* const SCRATCH_INDEX_BUFFER = reinterpret_cast<void*>((std::uintptr_t)-1);

        std::vector<IGenericFx*> s_BatchLists[BATCH_LIST_COUNT];
    } // namespace

    // Returns the index of the vertex. Writes nothing when the requested number is reached.
    // Retail: 0x06208aa0
    unsigned short AlDrawContext::SubmitVertex(float x, float y, float z, unsigned long diffuse,
                                               float u, float v)
    {
        const long count = m_VertCount;
        if (count > (long)m_RequestedVerts)
            return (unsigned short)m_RequestedVerts;
        AlchemyVertex* const vert = m_LockedVerts;
        vert->x = x;
        vert->y = y;
        vert->z = z;
        vert->Diffuse = diffuse;
        vert->u = u;
        vert->v = v;
        m_LockedVerts = vert + 1;
        m_VertCount = (unsigned short)(count + 1);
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
        if (verts > g_DrawState.MaxVertices)
        {
            char message[256];
            FormatToBuffer(message,
                           "Max Vertices exceeded\n  (%lu) vertices requested from DynamicVB of size %lu\n",
                           verts, g_DrawState.MaxVertices);
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, message);
            return false;
        }
        if (indices > g_DrawState.MaxIndices)
        {
            char message[256];
            FormatToBuffer(message,
                           "Max Indices exceeded\n  (%lu) vertices requested from DynamicVB of size %lu\n",
                           indices, g_DrawState.MaxIndices);
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, message);
            return false;
        }

        m_InBegin = true;
        m_Prim = primitive;
        m_IndexCount = 0;
        m_VertCount = 0;
        m_VBOffset = 0;
        m_IBOffset = 0;
        const Genresult vbLock = g_DrawState.VertexBuffer->LockVB(
            g_DrawState.VBHandle, &m_VBOffset, reinterpret_cast<void**>(&m_LockedVerts), verts);
        const Genresult ibLock = g_DrawState.IndexBuffer->LockIB(
            SCRATCH_INDEX_BUFFER, &m_IBOffset, reinterpret_cast<void**>(&m_LockedIndices), indices);
        return vbLock >= 0 && ibLock >= 0;
    }

    // Unlocks both buffers. Returns the number of indices to draw, 0 when more was written than
    // requested.
    // Retail: 0x06241070
    unsigned long AlDrawContext::End()
    {
        if (!m_InBegin)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__, "End() called before Begin()\n");
            return 0;
        }
        g_DrawState.VertexBuffer->UnlockVB(g_DrawState.VBHandle);
        g_DrawState.IndexBuffer->UnlockIB(SCRATCH_INDEX_BUFFER);
        if ((long)m_RequestedVerts < (long)m_VertCount)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                    "MORE vertices submitted to vertex buffer, than requested at lock");
            m_IndexCount = 0;
        }
        if ((long)m_RequestedIndices < (long)m_IndexCount)
        {
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                    "MORE indices submitted to vertex buffer, than requested at lock");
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
            FdumpAt(FDUMP_ERROR, __FILE__, __LINE__,
                    "ALDrawContext::End() must be called before ALDrawContext::Draw()");
            return GR_GENERIC;
        }
        if (g_DrawState.VertexBuffer->SelectVB(g_DrawState.VBHandle) < 0)
            return GR_OK;
        if (g_DrawState.IndexBuffer->SelectIB(SCRATCH_INDEX_BUFFER, m_VBOffset, 0, 0) < 0)
            return GR_OK;
        g_DrawState.Draw->DrawIndexedPrimitive(m_Prim, 0, m_VertCount, m_IBOffset, m_IndexCount);
        return GR_OK;
    }

    void ClearBatchLists()
    {
        for (std::vector<IGenericFx*>& list : s_BatchLists)
            list.clear();
    }

    // Retail: 0x06201c70
    Genresult EnqueueAppearanceToList(AppearanceBatchList list, IDAComponent* appearance)
    {
        s_BatchLists[list].push_back(AsFXNode(appearance));
        return GR_OK;
    }

    // One draw call per list, which the first appearance in the list begins and ends.
    // Retail: 0x06201cc0
    void FlushAppearanceBatches()
    {
        for (const std::vector<IGenericFx*>& list : s_BatchLists)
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
