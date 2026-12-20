// The helpers Win3DDrawAll calls around its draw loop: the batched immediate lines and the UI
// overlay pipeline state. Declared in Win3DRenderables.h.
//
// Retail: freelancer.exe, Win3D draw helpers.

#include "Win3DRenderables.h"
#include "Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "DACOM/DACOM.h"
#include "Common/Fonts/FontAtlas.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/Cameras/SpaceCamera.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

int g_DrawCallCount = 0;

static_assert(sizeof(ImmedVertex) == 0x10, "FImmedVertex is 0x10 bytes");

ImmedBatcher g_ImmedBatchA;
ImmedBatcher g_ImmedBatchB;

void ImmedBatcher::Rewind()
{
    m_Dirty = 0;
    m_VertCount = 0;
    m_IndexCount = 0;
    m_VertCursor = m_VertBase;
    m_IndexCursor = m_IndexBase;
}

// Types and helpers local to this file.
namespace
{
    constexpr int IMMED_VERTEX_CAPACITY = 3072;
    constexpr int IMMED_INDEX_CAPACITY = 6144;
    constexpr int LINE_VERTEX_COUNT = 8;
    constexpr int LINE_INDEX_COUNT = 12;
    // The quarter turn added to a line's direction for its width offset; not the nearest
    // double of pi/2.
    constexpr double LINE_QUARTER_TURN = 1.57079632675;

    // Default 1; forces point filtering (D3DTSS_MAGFILTER / D3DTSS_MINFILTER) in the overlay
    // prep.
    unsigned char s_UIOverlayForceTss = 1;

    IRenderPipeline* GetPipe()
    {
        if (DALib::g_Pipeline == nullptr)
            return nullptr;
        return DALib::g_Pipeline;
    }

    // {state, value} tables the flush walks until a zero state: render states on, render
    // states off, and texture stage states (applied to stage 0 and then stage 1).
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

    // The handle the flush passes for "the pipeline's current buffer".
    void* const IMMED_CURRENT_BUFFER = reinterpret_cast<void*>((intptr_t)(-1));

    // Reads a render state and sets it to 0; writes it back when it goes out of scope.
    struct ImmedStateSaver
    {
        IRenderPipeline* Pipe;
        int State;
        int Saved;

        explicit ImmedStateSaver(int state) : Pipe(DALib::g_Pipeline), State(state), Saved(0)
        {
            Pipe->GetRenderState((D3DRENDERSTATETYPE)State, &Saved);
            Pipe->SetRenderState((D3DRENDERSTATETYPE)State, 0);
        }

        ~ImmedStateSaver()
        {
            Pipe->SetRenderState((D3DRENDERSTATETYPE)State, Saved);
        }
    };
} // namespace

// Mark even an empty batch dirty. Reset rewinds the cursors separately.
// Retail: 0x005a2ee0
void ImmedBatcher::Flush()
{
    m_Dirty = 1;
    if (m_VertCount == 0)
        return;

    CSpaceCamera* const winCamera = Win3DGetCamera();
    if (m_Ortho == 0)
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
    desc.Position.Base = reinterpret_cast<unsigned char const*>(m_VertBase);
    desc.Position.ByteSize = 3 * sizeof(float);
    desc.Position.Stride = sizeof(ImmedVertex);
    desc.Diffuse.Base = reinterpret_cast<unsigned char const*>(&m_VertBase->Color);
    desc.Diffuse.ByteSize = sizeof(ImmedVertex::Color);
    desc.Diffuse.Stride = sizeof(ImmedVertex);
    desc.SrcFvf = D3DFVF_XYZ | D3DFVF_DIFFUSE;
    desc.SrcCount = (unsigned int)m_VertCount;

    for (ImmedStatePair const* pair = IMMED_RS_ON; pair->State != 0; ++pair)
        DALib::g_Pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value);
    {
        ImmedStateSaver lightingSaver(D3DRS_LIGHTING);
        for (ImmedStatePair const* pair = IMMED_TSS; pair->State != 0; ++pair)
            DALib::g_Pipeline->SetTextureStageState(0, pair->State, pair->Value);
        for (ImmedStatePair const* pair = IMMED_TSS; pair->State != 0; ++pair)
            DALib::g_Pipeline->SetTextureStageState(1, pair->State, pair->Value);

        // The first non-zero result skips the rest; the draw's own result is not read.
        unsigned int vbOffset = 0;
        unsigned int ibOffset = 0;
        if (m_VB->CopyVertices(IMMED_CURRENT_BUFFER, &vbOffset, &desc, 0,
                               (unsigned int)m_VertCount) == 0 &&
            m_IB->CopyIndices(IMMED_CURRENT_BUFFER, &ibOffset, m_IndexBase,
                              (unsigned int)m_IndexCount) == 0 &&
            m_VB->SelectVB(IMMED_CURRENT_BUFFER) == 0 &&
            m_IB->SelectIB(IMMED_CURRENT_BUFFER, vbOffset, 0, 0) == 0)
        {
            m_Draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0,
                                         (unsigned int)m_VertCount,
                                         ibOffset,
                                         (unsigned int)m_IndexCount);
        }

        // The perspective again after an ortho flush; the saver restores D3DRS_LIGHTING last.
        for (ImmedStatePair const* pair = IMMED_RS_OFF; pair->State != 0; ++pair)
            DALib::g_Pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value);
        if (m_Ortho != 0)
            Win3DApplyCamera(AsCamera(winCamera));
    }
}

// The cursors are left to the reset; the query results are not
// read.
// Retail: 0x005a2df0
void ImmedBatcher::Create()
{
    m_VertBase = static_cast<ImmedVertex*>(operator new(IMMED_VERTEX_CAPACITY * sizeof(ImmedVertex)));
    m_IndexBase = static_cast<unsigned short*>(operator new(IMMED_INDEX_CAPACITY * sizeof(unsigned short)));
    m_VertCount = 0;
    m_IndexCount = 0;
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
    if (m_VertBase != nullptr)
    {
        operator delete(m_VertBase);
        m_VertBase = nullptr;
    }
    if (m_IndexBase != nullptr)
    {
        operator delete(m_IndexBase);
        m_IndexBase = nullptr;
    }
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
    if (g_ImmedBatchA.IsDirty())
        g_ImmedBatchA.Rewind();
    if (!g_ImmedBatchB.IsDirty())
        return;

    g_ImmedBatchB.Rewind();
}

// Retail: 0x005a2a20
void Win3DImmedBatchFlushAll()
{
    g_ImmedBatchA.Flush();
    g_ImmedBatchB.Flush();
}

// One quad on each side of the line. An exact fit also flushes both batches first.
// Retail: 0x005a2a40
void ImmedBatcher::AddLine(Vector const* a, Vector const* b, unsigned long color,
                            unsigned long edgeColor, float width)
{
    if (m_IndexCount + LINE_INDEX_COUNT >= IMMED_INDEX_CAPACITY ||
        m_VertCount + LINE_VERTEX_COUNT >= IMMED_VERTEX_CAPACITY)
    {
        Win3DImmedBatchFlushAll();
        Win3DImmedBatchReset();
    }

    // The index count first, then twelve indices on the current vertex count (16-bit adds),
    // then the vertex count.
    m_IndexCount += LINE_INDEX_COUNT;
    static unsigned short const LINE_INDEX_OFFSETS[LINE_INDEX_COUNT] = {
        0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5};
    for (int index = 0; index < LINE_INDEX_COUNT; ++index)
    {
        *m_IndexCursor = (unsigned short)(
            (unsigned short)m_VertCount + LINE_INDEX_OFFSETS[index]);
        ++m_IndexCursor;
    }
    m_VertCount += LINE_VERTEX_COUNT;

    // atan2(dx, dy) -- the arguments in that order -- plus pi/2. x87: the cosine is rounded to
    // float before the multiply; the sine * width stays double.
    double const dx = (double)b->x - (double)a->x;
    double const dy = (double)b->y - (double)a->y;
    double const angle = atan2(dx, dy) + LINE_QUARTER_TURN;
    float const cosAngle = (float)cos(angle);
    double const sinW = sin(angle) * (double)width;
    double const cosW = (double)cosAngle * (double)width;

    // A, A + off, B, B + off, A, A - off, B, B - off with off = (sinW, cosW, 0).
    ImmedVertex vertices[LINE_VERTEX_COUNT];
    vertices[0] = {a->x, a->y, a->z, color};
    vertices[1] = {(float)((double)a->x + sinW),
                   (float)((double)a->y + cosW), a->z, edgeColor};
    vertices[2] = {b->x, b->y, b->z, color};
    vertices[3] = {(float)((double)b->x + sinW),
                   (float)((double)b->y + cosW), b->z, edgeColor};
    vertices[4] = {a->x, a->y, a->z, color};
    vertices[5] = {(float)((double)a->x - sinW),
                   (float)((double)a->y - cosW), a->z, edgeColor};
    vertices[6] = {b->x, b->y, b->z, color};
    vertices[7] = {(float)((double)b->x - sinW),
                   (float)((double)b->y - cosW), b->z, edgeColor};
    for (int index = 0; index < LINE_VERTEX_COUNT; ++index)
    {
        *m_VertCursor = vertices[index];
        ++m_VertCursor;
    }
}

// Retail: 0x005a2970
void Win3DImmedBatchCreateAll()
{
    g_ImmedBatchA.Create();
    g_ImmedBatchB.Create();
    g_ImmedBatchB.SetOrtho(1);
}

// Retail: 0x005a2990
void Win3DImmedBatchDestroyAll()
{
    g_ImmedBatchA.Destroy();
    g_ImmedBatchB.Destroy();
}

// Retail: 0x005a2940
void Win3DImmedDrawLine(Vector const* a, Vector const* b, unsigned long color,
                        unsigned long edgeColor, float width)
{
    g_ImmedBatchB.AddLine(a, b, color, edgeColor, width);
}

// Flush the font atlas over the scene without writing depth, then restore the saved states.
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
        if (s_UIOverlayForceTss != 0)
        {
            pipe->SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
            pipe->SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
        }

        int savedDepthFunc = 0;
        int savedZWrite = 0;
        pipe->GetRenderState(D3DRS_ZFUNC, &savedDepthFunc);
        pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
        pipe->GetRenderState(D3DRS_ZWRITEENABLE, &savedZWrite);
        pipe->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);

        // The font atlas list, found by its key with no material-key call
        // before it.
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

// Submit lines, button montages and the font atlas in that order.
// Retail: 0x0045a9f0
void Win3DFlushBeforeOverlayDraw()
{
    Win3DImmedBatchFlushAll();
    Win3DImmedBatchReset();
    NNMontageFlushButtons();
    ButtonMontageEnsure();
    UIOverlayPrepPipeline();
}
