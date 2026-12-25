// The vertices and indices of the effects of one frame, and how they are drawn.

#include "EffectVertexBatch.h"

#include "DALib/DALib.h"
#include "BeamEffect.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Fuse.h" // before any use of std::vector<unsigned short>, which Common.dll exports
#include "Shading/Shading.h"
#include "Common/Graphics/ShapeDB.h"
#include "X86Math/X86Math.h"

#include <cstdint>

EffectVertexBatch g_EffectVertexBatch;

namespace
{
    constexpr unsigned EFFECT_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;

    // Pairs of a type and a value, up to a type of 0.
    int const TSS_STAGE0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE,
        D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE,
        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
        D3DTSS_ALPHAARG2, D3DTA_DIFFUSE,
        0
    };

    int const TSS_STAGE1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE,
        D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT,
        D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
        D3DTSS_ALPHAARG2, D3DTA_CURRENT,
        0
    };

    // Pairs of a state and a value, up to a state of 0.
    int const RS_SETUP[] = {
        D3DRS_COLORVERTEX, 1,
        D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1,
        0
    };

    int const RS_RESTORE[] = {
        D3DRS_COLORVERTEX, 0,
        0
    };

} // namespace

namespace
{
    void ApplyTssTable(IRenderPipeline* pipe, int stage, int const* table)
    {
        int type = table[0];
        int const* p = table;
        while (type != 0)
        {
            int const value = p[1];
            pipe->SetTextureStageState(stage, type, value);
            type = p[2];
            p = p + 2;
        }
    }

    void ApplyRsTable(IRenderPipeline* pipe, int const* table)
    {
        int state = table[0];
        int const* p = table;
        while (state != 0)
        {
            int const value = p[1];
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, value);
            state = p[2];
            p = p + 2;
        }
    }

    // Null without a texture.
    RpTextureHandle* ResolveBeamTextureHandle(TexShape const* shape, int frame)
    {
        return shape->GetGPUHandle(frame);
    }
} // namespace

// Retail: 0x004f9360
EffectVertexBatch::EffectVertexBatch()
    : m_Type(D3DPT_POINTLIST)
    , m_CloseLoop(false)
    , m_StripMode(false)
    , m_StripCounter(0)
    , m_ColorR(0xff)
    , m_ColorG(0xff)
    , m_ColorB(0xff)
    , m_ColorA(0xff)
    , m_U(0.0f)
    , m_V(0.0f)
{
}

// Retail: 0x0046e9c0
EffectVertexBatch::~EffectVertexBatch() = default;

// Retail: 0x0046ebc0
void EffectVertexBatch::Reset()
{
    m_Vertices.clear();
    m_Indices.clear();
    m_StripMode = false;
    m_CloseLoop = false;
    m_StripCounter = 0;
}

// Retail: 0x0046eab0
int EffectVertexBatch::Append(float x, float y, float z)
{
    if (m_StripMode)
    {
        if ((m_StripCounter & 3) == 3)
        {
            size_t const count = m_Vertices.size();
            EffectVertex const first = m_Vertices[count - 3];
            EffectVertex const third = m_Vertices[count - 1];
            m_Vertices.push_back(first);
            m_Vertices.push_back(third);
        }
        ++m_StripCounter;
    }

    m_Vertices.push_back({x, y, z, m_ColorB, m_ColorG, m_ColorR, m_ColorA, m_U, m_V});
    return (int)m_Vertices.size() - 1;
}

// Retail: 0x004fc9a0
void EffectVertexBatch::PushTriangle(unsigned short i0, unsigned short i1, unsigned short i2)
{
    m_Indices.push_back(i0);
    m_Indices.push_back(i1);
    m_Indices.push_back(i2);
}

// Retail: 0x004fca50
void EffectVertexBatch::PushQuad(unsigned short i0, unsigned short i1, unsigned short i2,
                                  unsigned short i3)
{
    PushTriangle(i0, i1, i2);
    PushTriangle(i0, i2, i3);
}

// Retail: 0x004fc950
void EffectVertexBatch::SetColor(float r, float g, float b)
{
    m_ColorR = (unsigned char)(long)(r * 255.0f);
    m_ColorG = (unsigned char)(long)(g * 255.0f);
    m_ColorB = (unsigned char)(long)(b * 255.0f);
    m_ColorA = 0xff;
}

void EffectVertexBatch::SetColorBytes(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    m_ColorR = r;
    m_ColorG = g;
    m_ColorB = b;
    m_ColorA = a;
}

void EffectVertexBatch::DrawPrimitive()
{
    if (m_Vertices.empty())
        return;

    if (m_CloseLoop)
    {
        EffectVertex const first = m_Vertices.front();
        m_Vertices.push_back(first);
    }
    DALib::g_Pipeline->DrawPrimitive(m_Type, EFFECT_FVF, m_Vertices.data(), (unsigned)m_Vertices.size(), nullptr);
}

// Retail: 0x004f9de0
void EffectVertexBatch::Flush(ICamera* cam)
{
    EffectVertexBatch const* const batch = &g_EffectVertexBatch;

    DALib::g_Pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    ApplyTssTable(DALib::g_Pipeline, 0, TSS_STAGE0);
    ApplyTssTable(DALib::g_Pipeline, 1, TSS_STAGE1);
    ApplyRsTable(DALib::g_Pipeline, RS_SETUP);

    DALib::g_Pipeline->SetTextureStageTexture(0, ResolveBeamTextureHandle(g_BeamEffectTexture, 0));

    DALib::g_Pipeline->SetRenderState(D3DRS_CLIPPING, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZENABLE, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    DALib::g_Pipeline->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);

    int savedLighting = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_LIGHTING, &savedLighting);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, 0);

    IRenderPipeline* const modelviewPipe = DALib::g_Pipeline;
    modelviewPipe->SetModelview(cam->GetViewTransform());

    if (!batch->m_Indices.empty())
    {
        DALib::g_Pipeline->DrawIndexedPrimitiveUp(
            D3DPT_TRIANGLELIST, EFFECT_FVF, batch->m_Vertices.data(), (unsigned)batch->m_Vertices.size(),
            batch->m_Indices.data(), (unsigned)batch->m_Indices.size(), 0);
    }

    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, savedLighting);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    DALib::g_Pipeline->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    ApplyRsTable(DALib::g_Pipeline, RS_RESTORE);
}
