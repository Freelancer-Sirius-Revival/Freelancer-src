// The vertices and indices of the effects of one frame, and how they are drawn.

#include "EffectVertexBatch.h"

#include "DALib/DALib.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Fuse.h" // before any use of std::vector<unsigned short>, which Common.dll exports
#include "Common/ColorRGB.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/Shading.h"
#include "Common/Graphics/ShapeDB.h"
#include "X86Math/X86Math.h"

// Retail: 0x004f9360
EffectVertexBatch::EffectVertexBatch()
    : m_Type(D3DPT_POINTLIST)
    , m_CloseLoop(false)
    , m_StripMode(false)
    , m_StripCounter(0)
    , m_Color(0xffffffff)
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

    m_Vertices.push_back({{x, y, z}, m_Color, m_U, m_V});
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
    m_Color = PackD3DColor({r, g, b}, 1.0f);
}

void EffectVertexBatch::SetColorBytes(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    m_Color = D3DCOLOR_ARGB(a, r, g, b);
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
    DALib::g_Pipeline->DrawPrimitive(m_Type, EFFECT_VERTEX_FVF, m_Vertices.data(), (unsigned)m_Vertices.size(), nullptr);
}

// Retail: 0x004f9de0
void EffectVertexBatch::Flush(ICamera* cam, TexShape const& shape) const
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    PipelineApplyTssTable(pipe, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(pipe, 1, TSS_DISABLE);
    PipelineApplyRsTable(pipe, RS_VERTEX_COLOR);

    pipe->SetTextureStageTexture(0, shape.GetGPUHandle());

    pipe->SetRenderState(D3DRS_CLIPPING, 1);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    pipe->SetRenderState(D3DRS_ZENABLE, 1);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 0);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 1);
    pipe->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    pipe->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);

    int savedLighting = 0;
    pipe->GetRenderState(D3DRS_LIGHTING, &savedLighting);
    pipe->SetRenderState(D3DRS_LIGHTING, 0);

    pipe->SetModelview(cam->GetViewTransform());

    if (!m_Indices.empty())
    {
        pipe->DrawIndexedPrimitiveUp(
            D3DPT_TRIANGLELIST, EFFECT_VERTEX_FVF, m_Vertices.data(), (unsigned)m_Vertices.size(),
            m_Indices.data(), (unsigned)m_Indices.size(), 0);
    }

    pipe->SetRenderState(D3DRS_LIGHTING, savedLighting);
    pipe->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
    pipe->SetRenderState(D3DRS_ZWRITEENABLE, 1);
    pipe->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    PipelineApplyRsTable(pipe, RS_NO_VERTEX_COLOR);
}
