// The draw calls of the render pipeline and the vertex memory for them. Each draw first sends the
// cached states to the device.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp.

#include "RP9Internal.h"
#include "Decomp/TextBuffer.h"
#define ENGINE_SETTINGS_EXPORTS
#include "Decomp/EngineSettings.h"

#include <cstdint>

// Variables local to this file.
namespace
{
    bool s_LogStreamSourceErrors = true;
} // namespace

void __cdecl Rp9SetLogStreamSourceErrors(bool log)
{
    s_LogStreamSourceErrors = log;
}

void CDirectX9::FlushDrawState(IDirect3DDevice9* device)
{
    m_RenderStates.Flush(device);
    Rp9StreamCache& cache = m_StreamCache;
    bool streamDone = false;
    if ((cache.Flags.Dirty & STREAM_DIRTY_INDICES) != 0)
    {
        cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty & ~STREAM_DIRTY_INDICES);
        Rp9IB const* ib = cache.IndexBuffer;
        IDirect3DIndexBuffer9* ibGPU = nullptr;
        if (ib != nullptr)
            ibGPU = ib->GPU;
        // Direct3D 9 takes the base vertex with the draw call instead.
        const HRESULT indicesHr = device->SetIndices(ibGPU);
        if (indicesHr >= 0)
            m_DeviceBaseVertex = (INT)cache.BaseVertex;
        if (indicesHr < 0)
        {
            FdumpHr("flush_indices: %s", indicesHr, __LINE__, __FILE__);
            streamDone = true;
        }
    }
    if (!streamDone && (cache.Flags.Dirty & STREAM_DIRTY_VERTEX_SOURCE) != 0)
    {
        cache.Flags.Dirty = (unsigned char)(cache.Flags.Dirty & ~STREAM_DIRTY_VERTEX_SOURCE);
        Rp9VB const* vb = cache.VertexBuffer;
        IDirect3DVertexBuffer9* vbGPU = nullptr;
        unsigned long shader = 0;
        if (vb == nullptr)
        {
            shader = cache.Fvf;
        }
        else
        {
            vbGPU = vb->GPU;
            if (cache.Fvf != 0)
                shader = cache.Fvf;
            else
                shader = vb->Fvf;
        }
        bool shaderOk = true;
        if (shader != 0)
        {
            const HRESULT shaderHr = device->SetFVF(shader);
            if (shaderHr < 0)
            {
                FdumpHr("flush_vertex_shader: %s", shaderHr, __LINE__, __FILE__);
                shaderOk = false;
            }
        }
        if (shaderOk)
        {
            const HRESULT streamHr =
                device->SetStreamSource(0, vbGPU, 0, FvfStride(shader));
            if (streamHr < 0 && s_LogStreamSourceErrors)
                FdumpHr("flush_stream_source: %s", streamHr, __LINE__, __FILE__);
        }
    }
    m_Transforms.Projection.Commit(device, D3DTS_PROJECTION);
    m_Transforms.View.Commit(device, D3DTS_VIEW);
    m_Transforms.World.Commit(device, D3DTS_WORLD);
    m_LightManager.Flush(device);
}

// Retail: 0x06d010cf
unsigned int CDirectX9::PrimCountFromVerts(unsigned long prim, unsigned int count)
{
    // Signed, so that a negative count gives no primitives.
    switch (prim)
    {
    case D3DPT_POINTLIST:
        return count;
    case D3DPT_LINELIST:
        return (unsigned int)((int)count / 2);
    case D3DPT_LINESTRIP:
        return count - 1;
    case D3DPT_TRIANGLELIST:
        return (unsigned int)((int)count / 3);
    case D3DPT_TRIANGLESTRIP:
        return count - 2;
    case D3DPT_TRIANGLEFAN:
        return count - 2;
    default:
        return 0;
    }
}

// count is the number of indices.
// Retail: 0x06d111e1
Genresult DACOM_API CDirectX9::DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count)
{
    const Genresult ready =
        NeedBuffers("draw_indexed_primitive() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return ready;
    HRESULT hr = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    if ((int)primCount <= 0)
        return (Genresult)(hr);
    FlushDrawState(m_Device);
    hr = m_Device->DrawIndexedPrimitive((D3DPRIMITIVETYPE)(prim), m_DeviceBaseVertex, minIndex,
                                        numVertices, startIndex, primCount);
    if (hr < 0)
        FdumpHr("draw_indexed_primitive: %s", hr, __LINE__, __FILE__);
    return (Genresult)(hr);
}

// Retail: 0x06d1067f
Genresult DACOM_API CDirectX9::DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                            unsigned int count, void* /*unused*/)
{
    const Genresult ready = NeedBuffers(
        "draw_primitive() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    if ((int)count <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    const unsigned int stride = FvfStride(fvf);
    result = m_Device->DrawPrimitiveUP((D3DPRIMITIVETYPE)(prim), primCount, verts, stride);
    m_StreamCache.Reset();
    if (FAILED(result))
        FdumpHr("draw_primitive: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// Retail: 0x06d1097d
Genresult DACOM_API CDirectX9::DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                                     const void* verts, unsigned int vertCount,
                                                     const void* indices, unsigned int indexCount,
                                                     unsigned long unused)
{
    (void)unused;
    const Genresult ready = NeedBuffers(
        "draw_indexed_primitive() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
    if ((int)primCount <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);
    const unsigned int stride = FvfStride(fvf);
    result = m_Device->DrawIndexedPrimitiveUP((D3DPRIMITIVETYPE)(prim), 0, vertCount,
                                             primCount, indices, D3DFMT_INDEX16, verts, stride);
    m_StreamCache.Reset();
    if (FAILED(result))
        FdumpHr("draw_indexed_primitive: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// Retail: 0x06d10c89
Genresult DACOM_API CDirectX9::DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                              unsigned int count, void* /*unused*/)
{
    const Genresult ready = NeedBuffers(
        "draw_primitive_vb() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    if ((int)primCount <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(static_cast<Rp9VB*>(vb), 0);
    FlushDrawState(m_Device);
    result = m_Device->DrawPrimitive((D3DPRIMITIVETYPE)(prim), startVertex, primCount);
    if (FAILED(result))
        FdumpHr("draw_primitive_vb: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// baseVertex is relative to the start of the vertex buffer.
Genresult DACOM_API CDirectX9::DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                                     unsigned int baseVertex, unsigned int numVerts,
                                                     const void* indices, unsigned int indexCount,
                                                     unsigned long unused)
{
    (void)unused;
    const Genresult ready = NeedBuffers(
        "draw_indexed_primitive_vb() called outside of create_buffers/destroy_buffers", __FILE__, __LINE__);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
    if ((int)primCount <= 0)
        return (Genresult)result;

    Rp9IB* scratch = &m_ScratchIB;
    void* lockedBits = nullptr;
    unsigned int lockOffset = 0;
    const HRESULT lockHr = scratch->LockRange(0, indexCount, &lockedBits, &lockOffset,
                                       (m_SwapFlags & SWAP_FLAG_USE_SYSLOCK) != 0);
    if (lockHr >= 0)
    {
        memcpy(lockedBits, indices, indexCount * sizeof(unsigned short));
        scratch->LockedBits = nullptr;
        scratch->GPU->Unlock();
    }
    result = lockHr;
    if (result < 0)
    {
        FdumpHr("copy_indices: %s", result, __LINE__, __FILE__);
        return (Genresult)result;
    }

    m_StreamCache.SelectVertexStream(static_cast<Rp9VB*>(vb), 0);
    m_StreamCache.SelectIndices(&m_ScratchIB, baseVertex);
    FlushDrawState(m_Device);
    result = m_Device->DrawIndexedPrimitive((D3DPRIMITIVETYPE)(prim), m_DeviceBaseVertex, 0,
                                           numVerts, lockOffset, primCount);
    if (result < 0)
        FdumpHr("draw_indexed_primitive_vb: %s", result, __LINE__, __FILE__);
    return (Genresult)result;
}

// Retail: 0x06d1135d
Genresult DACOM_API CDirectX9::VBMgrReleaseAll()
{
    m_StreamCache.Reset();
    std::map<unsigned long, Rp9VB>& pool = m_VBPool;
    for (std::map<unsigned long, Rp9VB>::iterator it = pool.begin(); it != pool.end(); ++it)
        it->second.ReleaseGPU();
    m_VBPoolBytes = 0;
    return GR_OK;
}

Genresult DACOM_API CDirectX9::LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out)
{
    Rp9VB* wrapper = FindOrInsertPoolVB(fvf);
    GrowPoolVB(wrapper, fvf, count);
    m_StreamCache.SelectVertexStream(wrapper, 0);
    unsigned int offset = 0;
    const Genresult result = LockVB(wrapper, &offset, &out->Vertices, count);
    if ((int)result >= 0)
    {
        out->Listing.BaseVertex = offset;
        out->Listing.VertexBuffer = wrapper;
        out->Listing.Fvf = wrapper->Fvf;
    }
    else
        FdumpHr("lock_vertex_memory: %s", result, __LINE__, __FILE__);
    return result;
}

// Retail: 0x06d11877
Genresult DACOM_API CDirectX9::UnlockVertexMemory(VertexMemoryLock* out)
{
    Rp9VB* wrapper = static_cast<Rp9VB*>(out->Listing.VertexBuffer);
    if (wrapper == nullptr)
        return GR_INVALID_PARMS;
    wrapper->Locked = nullptr;
    return (Genresult)(wrapper->GPU->Unlock());
}
