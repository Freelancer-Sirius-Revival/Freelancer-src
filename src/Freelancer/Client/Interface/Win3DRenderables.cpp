// Line lists of the interface and the drawing of texts.
//
// Retail: freelancer.exe, Win3D draw helpers.

#include "Win3DRenderables.h"
#include "Win3D.h"
#include "Common/Fuse.h" // std::vector<unsigned short>, which Common.dll exports
#include "Common/Graphics/OpenGL.h"
#include "DACOM/DACOM.h"
#include "Common/Fonts/FontAtlas.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/Cameras/SpaceCamera.h"
#include "DALib/DALib.h"
#include "Render/RenderPipeline.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <windows.h>

namespace
{
    // D3DFVF_XYZ | D3DFVF_DIFFUSE.
    struct ImmedVertex
    {
        float x;
        float y;
        float z;
        unsigned long Color;
    };

    // A list of lines.
    struct ImmedBatcher
    {
    private:
        IRPVertexBuffer* m_VB = nullptr;
        IRPIndexBuffer* m_IB = nullptr;
        IRPDraw* m_Draw = nullptr;
        std::vector<ImmedVertex> m_Vertices;
        std::vector<unsigned short> m_Indices;
        bool m_Dirty = true;   // drawn; the next reset empties the lists
        bool m_Ortho = false;  // drawn in 2D

    public:
        bool IsDirty() const { return m_Dirty; }
        void SetOrtho(bool value) { m_Ortho = value; }
        // Empties the lists.
        void Rewind();

        // A line from a to b in color that fades to edgeColor at the distance width on both sides.
        // Draws both lists first when this one is full.
        void AddLine(Vector const* a, Vector const* b, unsigned long color, unsigned long edgeColor,
                     float width);

        // Draws the lines. The lists stay filled until the reset.
        void Flush();
        void Create();
        void Destroy();
    };

    // Of the wire controls and of the HUD.
    ImmedBatcher s_WireBatch;
    ImmedBatcher s_HUDBatch;
} // namespace

void ImmedBatcher::Rewind()
{
    m_Dirty = false;
    m_Vertices.clear();
    m_Indices.clear();
}

namespace
{
    constexpr int IMMED_VERTEX_CAPACITY = 3072;
    constexpr int IMMED_INDEX_CAPACITY = 6144;
    constexpr int LINE_VERTEX_COUNT = 8;
    constexpr int LINE_INDEX_COUNT = 12;

    IRenderPipeline* GetPipe()
    {
        if (DALib::g_Pipeline == nullptr)
            return nullptr;
        return DALib::g_Pipeline;
    }

    // Ends at state 0. The texture states are for the stages 0 and 1.
    struct ImmedStatePair
    {
        int State;
        int Value;
    };
    ImmedStatePair const IMMED_RS_ON[] = {
        {D3DRS_COLORVERTEX, TRUE}, {D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1}, {0, 0}};
    ImmedStatePair const IMMED_RS_OFF[] = {{D3DRS_COLORVERTEX, FALSE}, {0, 0}};
    ImmedStatePair const IMMED_TSS[] = {
        {D3DTSS_COLOROP, D3DTOP_DISABLE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_CURRENT}, {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_CURRENT}, {0, 0}};

    // For the current buffer of the pipeline.
    void* const IMMED_CURRENT_BUFFER = reinterpret_cast<void*>((intptr_t)(-1));
} // namespace

// Retail: 0x005a2ee0
void ImmedBatcher::Flush()
{
    m_Dirty = true;
    if (m_Vertices.empty())
        return;

    CSpaceCamera* const winCamera = Win3DGetCamera();
    if (!m_Ortho)
    {
        Win3DApplyCamera(AsCamera(winCamera));
        Win3DDisable(WIN3D_LIGHTING_CAP);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    }
    else
    {
        Win3DDisable(WIN3D_LIGHTING_CAP);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_FOG);
        DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        Win3DSetOrtho2DForCamera(winCamera);
        DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, (int)D3DCOLOR_ARGB(0xff, 0xff, 0xff, 0xff));
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    }

    RpVertexSrcDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.Flags = RP_VERTEX_SRC_INTERLEAVED;
    desc.Position.Base = reinterpret_cast<unsigned char const*>(m_Vertices.data());
    desc.Position.ByteSize = 3 * sizeof(float);
    desc.Position.Stride = sizeof(ImmedVertex);
    desc.Diffuse.Base = reinterpret_cast<unsigned char const*>(&m_Vertices.data()->Color);
    desc.Diffuse.ByteSize = sizeof(ImmedVertex::Color);
    desc.Diffuse.Stride = sizeof(ImmedVertex);
    desc.SrcFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE;
    desc.SrcCount = (unsigned int)m_Vertices.size();

    for (ImmedStatePair const* pair = IMMED_RS_ON; pair->State != 0; ++pair)
        DALib::g_Pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value);
    {
        SavedRenderState const lighting(DALib::g_Pipeline, D3DRS_LIGHTING, FALSE);
        for (ImmedStatePair const* pair = IMMED_TSS; pair->State != 0; ++pair)
            DALib::g_Pipeline->SetTextureStageState(0, pair->State, pair->Value);
        for (ImmedStatePair const* pair = IMMED_TSS; pair->State != 0; ++pair)
            DALib::g_Pipeline->SetTextureStageState(1, pair->State, pair->Value);

        unsigned int vbOffset = 0;
        unsigned int ibOffset = 0;
        if (m_VB->CopyVertices(IMMED_CURRENT_BUFFER, &vbOffset, &desc, 0,
                               (unsigned int)m_Vertices.size()) == 0 &&
            m_IB->CopyIndices(IMMED_CURRENT_BUFFER, &ibOffset, m_Indices.data(),
                              (unsigned int)m_Indices.size()) == 0 &&
            m_VB->SelectVB(IMMED_CURRENT_BUFFER) == 0 &&
            m_IB->SelectIB(IMMED_CURRENT_BUFFER, vbOffset, 0, 0) == 0)
        {
            m_Draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0,
                                         (unsigned int)m_Vertices.size(),
                                         ibOffset,
                                         (unsigned int)m_Indices.size());
        }

        for (ImmedStatePair const* pair = IMMED_RS_OFF; pair->State != 0; ++pair)
            DALib::g_Pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value);
        if (m_Ortho)
            Win3DApplyCamera(AsCamera(winCamera));
    }
}

// Retail: 0x005a2df0
void ImmedBatcher::Create()
{
    m_Vertices.clear();
    m_Indices.clear();
    if (m_VB == nullptr)
        DALib::g_Pipeline->QueryInterface(IID_IRPVertexBuffer,
                                        reinterpret_cast<void**>(&m_VB));
    if (m_IB == nullptr)
        DALib::g_Pipeline->QueryInterface(IID_IRPIndexBuffer,
                                        reinterpret_cast<void**>(&m_IB));
    if (m_Draw == nullptr)
        DALib::g_Pipeline->QueryInterface(IID_IRPDraw, reinterpret_cast<void**>(&m_Draw));
}

// Retail: 0x005a2e80
void ImmedBatcher::Destroy()
{
    m_Vertices.clear();
    m_Indices.clear();
    if (m_VB != nullptr)
    {
        m_VB->Release();
        m_VB = nullptr;
    }
    if (m_IB != nullptr)
    {
        m_IB->Release();
        m_IB = nullptr;
    }
    if (m_Draw != nullptr)
    {
        m_Draw->Release();
        m_Draw = nullptr;
    }
}

// Retail: 0x005a29b0
void Win3DImmedBatchReset()
{
    if (s_WireBatch.IsDirty())
        s_WireBatch.Rewind();
    if (!s_HUDBatch.IsDirty())
        return;

    s_HUDBatch.Rewind();
}

// Retail: 0x005a2a20
void Win3DImmedBatchFlushAll()
{
    s_WireBatch.Flush();
    s_HUDBatch.Flush();
}

// Retail: 0x005a2a40
void ImmedBatcher::AddLine(Vector const* a, Vector const* b, unsigned long color,
                            unsigned long edgeColor, float width)
{
    if ((int)m_Indices.size() + LINE_INDEX_COUNT >= IMMED_INDEX_CAPACITY ||
        (int)m_Vertices.size() + LINE_VERTEX_COUNT >= IMMED_VERTEX_CAPACITY)
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
    }

    int const base = (int)m_Vertices.size();
    for (int const point : {0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5})
        m_Indices.push_back((unsigned short)(base + point));

    Vector const side = Normalize({b->y - a->y, a->x - b->x, 0.0f}) * width;
    Vector const edges[4] = {*a + side, *b + side, *a - side, *b - side};

    ImmedVertex vertices[LINE_VERTEX_COUNT];
    vertices[0] = {a->x, a->y, a->z, color};
    vertices[1] = {edges[0].x, edges[0].y, a->z, edgeColor};
    vertices[2] = {b->x, b->y, b->z, color};
    vertices[3] = {edges[1].x, edges[1].y, b->z, edgeColor};
    vertices[4] = {a->x, a->y, a->z, color};
    vertices[5] = {edges[2].x, edges[2].y, a->z, edgeColor};
    vertices[6] = {b->x, b->y, b->z, color};
    vertices[7] = {edges[3].x, edges[3].y, b->z, edgeColor};
    m_Vertices.insert(m_Vertices.end(), std::begin(vertices), std::end(vertices));
}

// Retail: 0x005a2970
void Win3DImmedBatchCreateAll()
{
    s_WireBatch.Create();
    s_HUDBatch.Create();
    s_HUDBatch.SetOrtho(true);
}

// Retail: 0x005a2990
void Win3DImmedBatchDestroyAll()
{
    s_WireBatch.Destroy();
    s_HUDBatch.Destroy();
}

void Win3DImmedDrawWireLine(Vector const* a, Vector const* b, unsigned long color,
                            unsigned long edgeColor, float width)
{
    s_WireBatch.AddLine(a, b, color, edgeColor, width);
}

// Retail: 0x005a2940
void Win3DImmedDrawLine(Vector const* a, Vector const* b, unsigned long color,
                        unsigned long edgeColor, float width)
{
    s_HUDBatch.AddLine(a, b, color, edgeColor, width);
}

// Retail: 0x00417f10
void UIOverlayPrepPipeline()
{
    Win3DPushProjection();
    Win3DSetOrtho2D();

    IRenderPipeline* pipe = GetPipe();
    if (pipe != nullptr)
    {
        int savedMagFilter = 0;
        int savedMinFilter = 0;
        pipe->GetTextureStageState(0, D3DTSS_MAGFILTER, &savedMagFilter);
        pipe->GetTextureStageState(0, D3DTSS_MINFILTER, &savedMinFilter);
        pipe->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
        pipe->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);

        int savedDepthFunc = 0;
        int savedZWrite = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedDepthFunc);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);

        ScreenQuadFlush(pipe, FontAtlasMaterialKey());

        pipe->SetTextureStageState(0, D3DTSS_MAGFILTER, savedMagFilter);
        pipe->SetTextureStageState(0, D3DTSS_MINFILTER, savedMinFilter);
        Win3DPopProjection();
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, savedZWrite);
        pipe->SetRenderState(D3DRS_ZFUNC, savedDepthFunc);
    }
    else
    {
        Win3DPopProjection();
    }
}

// Retail: 0x0045a9f0
void Win3DFlushBeforeOverlayDraw()
{
    Win3DImmedBatchFlushAll();
    Win3DImmedBatchReset();
    NNMontageFlushButtons();
    ButtonMontageEnsure();
    UIOverlayPrepPipeline();
}
