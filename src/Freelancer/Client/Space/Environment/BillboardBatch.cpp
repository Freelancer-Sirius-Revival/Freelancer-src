// Triangles in the shared vertex buffer.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "BillboardBatch.h"

#include "DALib/DALib.h"

bool BillboardBatch::Begin(int vertexCount)
{
    if (vertexCount <= 0)
        return false;
    if (DALib::g_VertexBuffer->LockVertexMemory(EFFECT_VERTEX_FVF, (unsigned int)vertexCount, &m_Lock) != GR_OK)
        return false;
    m_Next = static_cast<EffectVertex*>(m_Lock.Vertices);
    return true;
}

// Retail: 0x0054fd30
void BillboardBatch::Add(Vector const& position, unsigned color, float u, float v)
{
    *m_Next = {position, color, u, v};
    ++m_Next;
}

void BillboardBatch::Draw()
{
    unsigned int const count = (unsigned int)(m_Next - static_cast<EffectVertex*>(m_Lock.Vertices));
    m_Next = nullptr;
    DALib::g_VertexBuffer->UnlockVertexMemory(&m_Lock);
    if (count == 0)
        return;
    DALib::g_Pipeline->DrawPrimitiveVB(D3DPT_TRIANGLELIST, m_Lock.Listing.VertexBuffer,
                                       (unsigned int)m_Lock.Listing.BaseVertex, count, nullptr);
}
