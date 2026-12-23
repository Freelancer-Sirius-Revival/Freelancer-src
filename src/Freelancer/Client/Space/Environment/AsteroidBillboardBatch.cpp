// The vertex batch for the billboards of an asteroid field.
//
// Retail: freelancer.exe, Client\Space\SpaceTerrainRenderComp.cpp.

#include "AsteroidBillboardBatch.h"

#include "Render/FvfSize.h"

#include <string.h>

BillboardVertexCursor::BillboardVertexCursor(int stride)
    : Ptr(nullptr)
    , Stride(stride)
{
}

// Retail: 0x00552b10
void BillboardVertexCursor::Advance()
{
    Ptr += Stride;
}

AsteroidBillboardBatch g_AsteroidBillboardBatch(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);

// Retail: 0x0054daf0
AsteroidBillboardBatch::AsteroidBillboardBatch(unsigned fvf)
    : Prim(D3DPT_FORCE_DWORD)
    , Count(0)
    , Fvf(fvf)
    , Pipeline(nullptr)
    , VBMgr(nullptr)
    , u(0.0f)
    , v(0.0f)
    , Color(0xffffffff)
    , PosCursor(0xc)
    , ColorCursor(4)
    , UVCursor(8)
{
    memset(&Lock, 0, sizeof(Lock));
}

// Retail: 0x0054db70
AsteroidBillboardBatch::~AsteroidBillboardBatch()
{
    if (Pipeline != nullptr)
    {
        Pipeline->Release();
        Pipeline = nullptr;
    }
    if (VBMgr != nullptr)
    {
        VBMgr->Release();
        VBMgr = nullptr;
    }
}

// Retail: 0x0054f960
void AsteroidBillboardBatch::SetInterfaces(IRenderPipeline* pipeline,
                                            IVertexBufferManager* vbMgr)
{
    if (Pipeline != nullptr)
    {
        Pipeline->Release();
        Pipeline = nullptr;
    }
    if (VBMgr != nullptr)
    {
        VBMgr->Release();
        VBMgr = nullptr;
    }
    if (pipeline != nullptr)
    {
        Pipeline = pipeline;
        pipeline->AddRef();
    }
    if (vbMgr != nullptr)
    {
        VBMgr = vbMgr;
        vbMgr->AddRef();
    }
}

bool AsteroidBillboardBatch::Begin(int vertexTotal)
{
    Reset();
    if (vertexTotal == 0)
        return false;
    Prim = D3DPT_TRIANGLELIST;
    if (VBMgr->LockVertexMemory(Fvf, (unsigned int)vertexTotal, &Lock) != 0)
        return false;
    BindCursors(static_cast<unsigned char*>(Lock.Vertices), (unsigned)Lock.Listing.Fvf);
    return true;
}

void AsteroidBillboardBatch::Flush()
{
    VBMgr->UnlockVertexMemory(&Lock);
    if (Count == 0)
        return;
    Pipeline->DrawPrimitiveVB(Prim, Lock.Listing.VertexBuffer, (unsigned int)Lock.Listing.BaseVertex,
                              (unsigned int)Count, nullptr);
}

// Retail: 0x0054f9c0
void AsteroidBillboardBatch::Reset()
{
    Count = 0;
    Color = 0xffffffff;
    v = 0.0f;
    u = 0.0f;
    Prim = D3DPT_FORCE_DWORD;
}

// Retail: 0x0054f830
void AsteroidBillboardBatch::BindCursors(unsigned char* base, unsigned fvf)
{
    int const vertexStride = (int)FvfStride(Lock.Listing.Fvf);
    unsigned const colorOffset = FvfPositionSize(fvf) + FvfNormalSize(fvf);

    PosCursor.Ptr = base;
    PosCursor.Stride = vertexStride;
    ColorCursor.Ptr = base + colorOffset;
    ColorCursor.Stride = vertexStride;
    UVCursor.Ptr = base + colorOffset + FvfColorSize(fvf);
    UVCursor.Stride = vertexStride;
}

// Retail: 0x0054fd30
void AsteroidBillboardBatch::Vertex(float x, float y, float z)
{
    ++Count;
    float* const pos = reinterpret_cast<float*>(PosCursor.Ptr);
    pos[0] = x;
    pos[1] = y;
    pos[2] = z;
    PosCursor.Ptr += PosCursor.Stride;
    *reinterpret_cast<unsigned*>(ColorCursor.Ptr) = Color;
    ColorCursor.Ptr += ColorCursor.Stride;
    float* const uv = reinterpret_cast<float*>(UVCursor.Ptr);
    uv[0] = u;
    uv[1] = v;
    UVCursor.Ptr += UVCursor.Stride;
}

// Retail: 0x0054f800
void BillboardApplyRenderStates(IRenderPipeline* pipeline, unsigned const* table)
{
    unsigned const* entry = table;
    while (entry[0] != 0)
    {
        pipeline->SetRenderState((D3DRENDERSTATETYPE)entry[0], (int)entry[1]);
        entry += 2;
    }
}
