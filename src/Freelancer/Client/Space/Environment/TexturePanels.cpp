// Planetary rings named by the ring key of a solar. Each ring file supplies the texture
// panels, exterior mesh settings and cloud layers.
//
// The classes are described in TexturePanels.h. The cloud objects it links are declared in
// Space/Environment/NebulaEffect.h and defined in NebulaClouds.cpp.
//
// Retail: freelancer.exe, Client\Space\PlanetRing.cpp (PlanetRing).

#include "TexturePanels.h"
#include "NebulaEffectInternal.h"
#include "Decomp/BitCast.h"

#include "DALib/DALib.h"
#include "AsteroidBillboardBatch.h"
#include "Common/Csys.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
// EffectVertexBatch::Destroy runs on the panel batch at exit.
#include "Space/Effects/EffectVertexBatch.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/ClientMath.h"
#include "Common/Graphics/PartCache.h"
#include "Core/PerfOptions.h"
#include "Render/PixelFormat.h"
#include "Render/RenderPipeline.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Space/Cameras/SpaceCamera.h"
#include "StarSys.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <new>

// Types and helpers local to this file.
namespace
{
    float const COLOR_SCALE = 1.0f / 255.0f;
    float const ZERO = 0.0f;

    // Global TexturePanels instance list (TexturePanelsCreate).
    TexturePanelsGlobalNode s_PanelsListSentinel = {&s_PanelsListSentinel, &s_PanelsListSentinel,
                                                     nullptr};
    int s_PanelsListCount = 0;

    // The panels detail level TexturePanelsApplyDetailAll stores.
    float s_PanelsDetail = 1.0f;

    // StarSys active-system id.
    unsigned QueryActiveSystemIDStarSys()
    {
        return StarSysGetActiveSystemID();
    }

    // The {state, value} tables below are the original's, terminator included.
    // Render states of both texture paths.
    unsigned long const RS_PANEL_BOTH[] = {D3DRS_LIGHTING, 0, D3DRS_SPECULARENABLE, 0,
                                          D3DRS_ALPHABLENDENABLE, 1,
                                          D3DRS_SRCBLEND, D3DBLEND_SRCALPHA,
                                          D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    // Texture stages 0, 1 and 2: COLOROP, COLORARG1, COLORARG2, ALPHAOP, ALPHAARG1, ALPHAARG2.
    unsigned long const TSS_STAGE0[] = {D3DTSS_COLOROP, D3DTOP_MODULATE,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_DIFFUSE,
                                        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    unsigned long const TSS_STAGE1[] = {D3DTSS_COLOROP, D3DTOP_MODULATE2X,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_CURRENT,
                                        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    unsigned long const TSS_STAGE2[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_CURRENT,
                                        D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // A vertex of the piece batcher: position, diffuse colour and two UV pairs.
    struct PanelVertex
    {
        float x, y, z;           // +0
        unsigned char b, g, r, a; // +0xc
        float u, v;              // +0x10
        float u1, v1;            // +0x18
    };
    static_assert(sizeof(PanelVertex) == 0x20, "panel batcher vert 0x20");

    // A render-state saver: the constructor reads the state, the destructor puts Old back.
    struct RenderStateRestorer
    {
        explicit RenderStateRestorer(int inState);
        ~RenderStateRestorer() noexcept(false);

        IRenderPipeline* Pipeline;
        int State;
        int Old;
    };

    RenderStateRestorer::RenderStateRestorer(int inState)
    {
        Pipeline = DALib::g_Pipeline;
        State = inState;
        Pipeline->GetRenderState((D3DRENDERSTATETYPE)inState, &Old);
    }

    // Retail: 0x00405840
    RenderStateRestorer::~RenderStateRestorer() noexcept(false)
    {
        Pipeline->SetRenderState((D3DRENDERSTATETYPE)State, Old);
    }

    struct PanelVertexBatcher
    {
        unsigned long PrimitiveType; // +0x00  ctor 1, DrawPiece writes 5 (triangle strip)
        PanelVertex* Verts;       // +0x04
        int VertCount;             // +0x08
        unsigned long Fvf;         // +0x0c  ctor 0x242 (XYZ|DIFFUSE|TEX2, 0x20-byte vertex)
        unsigned short* Indices;   // +0x10
        int IndexCount;            // +0x14
        // +0x18: the pipeline the batch draws through, AddRef'd while held
        // (DrawPiece swaps it in and releases it).
        IRenderPipeline* Pipeline;
        int VertGrow;              // +0x1c
        unsigned VertCap;          // +0x20
        unsigned IndexCap;         // +0x24
        unsigned char CloseLoop;  // +0x28  the flush repeats vertex 0 at the end
        unsigned char StripMode;  // +0x29  quads as one strip (PushVert's joining copies)
        int QuadCounter;           // +0x2c
        // DrawPiece stores the ring colour * 255 here; PushVert writes it as a D3DCOLOR (BGRA).
        unsigned char ColorR;      // +0x30
        unsigned char ColorG;      // +0x31
        unsigned char ColorB;      // +0x32
        unsigned char ColorA;      // +0x33
        float StageU;              // +0x34
        float StageV;              // +0x38
        float StageU1;             // +0x3c
        float StageV1;             // +0x40

        // Reset counters and ensure index capacity for one more slot.
        void Reset();
        // Push one XYZ vertex from staging color/UV.
        void PushVert(float x, float y, float z);

    private:
        // Grow vertex buffer when vertCount >= vertCap.
        void GrowVerts();
    };

    // The static initializer sets the batch up with a vertex growth of 0x80; the original then
    // registers its exit cleanup with atexit (s_PanelBatcherAtExit below).
    PanelVertexBatcher s_PanelBatcher = {
        D3DPT_POINTLIST, nullptr, 0, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2,
        nullptr, 0, nullptr, 128, 0u, 0u, 0, 0, 0,
        0xffu, 0xffu, 0xffu, 0xffu, 0.0f, 0.0f, 0.0f, 0.0f};

    // The destructor the original runs on this batch is the effect batch's
    // EffectVertexBatch::Destroy (the linker folded both into one body): it touches only +0x04,
    // +0x10 and +0x18, which sit at the same offsets in both types.
    // EffectVertexBatch::LayoutCheck asserts the same offsets on the effect batch.
    static_assert(offsetof(PanelVertexBatcher, Verts) == 0x04,
                  "EffectVertexBatch::Destroy frees the vertex array");
    static_assert(offsetof(PanelVertexBatcher, Indices) == 0x10,
                  "EffectVertexBatch::Destroy frees the index array");
    static_assert(offsetof(PanelVertexBatcher, Pipeline) == 0x18,
                  "EffectVertexBatch::Destroy releases the pipeline");

    // Once-flag of the batch's exit cleanup.
    unsigned char s_PanelBatcherDtorOnce = 0;

    // The exit cleanup, once-guarded by s_PanelBatcherDtorOnce. A file-scope object's destructor
    // stands in for the original's atexit registration, as for the effect batch.
    struct PanelBatcherAtExit
    {
        // Retail: 0x0050a020
        ~PanelBatcherAtExit()
        {
            if ((s_PanelBatcherDtorOnce & 1) != 0)
                return;
            s_PanelBatcherDtorOnce = (unsigned char)(s_PanelBatcherDtorOnce | 1u);
            (reinterpret_cast<EffectVertexBatch*>(&s_PanelBatcher))->Destroy();
        }
    };

    PanelBatcherAtExit s_PanelBatcherAtExit;

    // Grow vertex buffer when vertCount >= vertCap.
    // Retail: 0x0050c120
    void PanelVertexBatcher::GrowVerts()
    {
        if (VertCap > (unsigned)VertCount)
            return;
        int const grow = VertGrow;
        unsigned const newCap = VertCap + (unsigned)grow;
        PanelVertex* const neu =
            static_cast<PanelVertex*>(operator new(newCap * sizeof(PanelVertex)));
        if (neu == nullptr)
            return;
        if (Verts != nullptr)
        {
            memcpy(neu, Verts, VertCap * sizeof(PanelVertex));
            operator delete(Verts);
        }
        Verts = neu;
        VertCap = newCap;
    }

    // Reset counters and ensure index capacity for one more slot.
    // Retail: 0x0050c190
    void PanelVertexBatcher::Reset()
    {
        VertCount = 0;
        StripMode = 0;
        CloseLoop = 0;
        QuadCounter = 0;
        IndexCount = 0;
        GrowVerts();
        if (IndexCap >= (unsigned)IndexCount + 1)
            return;

        int const grow = VertGrow * 3;
        unsigned const newCap = IndexCap + (unsigned)grow;
        unsigned short* const neu =
            static_cast<unsigned short*>(operator new(newCap * sizeof(unsigned short)));
        if (neu == nullptr)
            return;

        if (Indices != nullptr)
        {
            memcpy(neu, Indices, IndexCap * sizeof(unsigned short));
            operator delete(Indices);
        }
        Indices = neu;
        IndexCap = newCap;
    }

    // Push one XYZ vertex from staging color/UV.
    // Retail: 0x0050bb60
    void PanelVertexBatcher::PushVert(float x, float y, float z)
    {
        if (StripMode != 0)
        {
            if ((QuadCounter & 3) == 3)
            {
                VertCount += 2;
                GrowVerts();
                int const c = VertCount;
                Verts[c - 2] = Verts[c - 5];
                Verts[c - 1] = Verts[c - 3];
            }
            QuadCounter += 1;
        }
        PanelVertex* const v = &Verts[VertCount];
        v->b = ColorB;
        v->g = ColorG;
        v->r = ColorR;
        v->a = ColorA;
        v->u = StageU;
        v->v = StageV;
        v->u1 = StageU1;
        v->v1 = StageV1;
        v->x = x;
        v->y = y;
        v->z = z;
        VertCount += 1;
        GrowVerts();
    }

    // Apply texture stage state and value pairs up to the zero state.
    // Retail: 0x0050bb20
    void PipelineApplyTssPairTable(IRenderPipeline* pipe, unsigned long stage,
                                   unsigned long const* table)
    {
        unsigned long const* cursor = table;
        unsigned long state = cursor[0];
        while (state != 0)
        {
            pipe->SetTextureStageState((int)stage, (int)state,
                                       (int)cursor[1]);
            state = cursor[2];
            cursor += 2;
        }
    }

} // namespace

// The colour sum the original computes with Vector::operator+= on a colour it holds as a
// Vector; here the colour is a float[3]. The operand order is the original's.
float* Vec3AddInPlace(float* color, float const* other)
{
    color[0] = other[0] + color[0];
    color[1] = other[1] + color[1];
    color[2] = other[2] + color[2];
    return color;
}

// Bind the ring's textures and states. Only the two-texture path runs VerifyState (result
// dropped). GetGPUHandle returns null for a reference that holds no record, so the handles
// need no separate test.
// Retail: 0x0050b2d0
int CTexturePanels::SetupPipeline()
{
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (m_DetailShape != nullptr && m_Shape != nullptr)
    {
        pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
        pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        pipe->SetTextureStageTexture(1, m_DetailShape->GetGPUHandle(0));
        pipe->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
        PipelineApplyTssTable(pipe, 0, TSS_STAGE0);
        PipelineApplyTssTable(pipe, 1, TSS_STAGE1);
        PipelineApplyTssTable(pipe, 2, TSS_STAGE2);
        PipelineApplyRsTable(pipe, RS_PANEL_BOTH);
        pipe->VerifyState();
        return 1;
    }
    if (m_Shape == nullptr)
        return 0;

    pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    PipelineApplyTssTable(pipe, 0, TSS_STAGE0);
    PipelineApplyTssTable(pipe, 1, TSS_STAGE2);
    PipelineApplyRsTable(pipe, RS_PANEL_BOTH);
    return 1;
}

// Only unlink and free the nodes. Clear releases the cloud layers first.
void CTexturePanels::UnlinkAndDeleteList(TexturePanelsListNode* sentinel)
{
    TexturePanelsListNode* node = sentinel->Next;
    while (node != sentinel)
    {
        TexturePanelsListNode* const next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        operator delete(node);
        m_ListCount -= 1;
        node = next;
    }
}

void CTexturePanels::PushCloudsNode(NebulaClouds* clouds)
{
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    TexturePanelsListNode* const node =
        static_cast<TexturePanelsListNode*>(operator new(sizeof(TexturePanelsListNode)));
    node->Clouds = clouds;
    node->Next = sentinel;
    node->Prev = sentinel->Prev;
    sentinel->Prev->Next = node;
    sentinel->Prev = node;
    m_ListCount += 1;
}

// Helpers local to this file.
namespace
{

    // The camera's world position.
    void CameraReadPos(ICamera* camera, Vector* out3)
    {
        const Vector* const pos = camera->GetPosition();
        *out3 = *pos;
    }
} // namespace


// Retail: 0x0050a040
CTexturePanels::CTexturePanels()
{
    // No test of `this` (TexturePanelsCreate constructs only a non-null block). The shape
    // padding and the allocator byte are zeroed here; the original leaves them as they were (it
    // copies the allocator byte from an uninitialised stack byte). Every other field is stored
    // below as the original stores it. The padding after the allocator byte and after m_Loaded
    // is left as operator new returns it, as in the original.
    memset(m_ShapePadding, 0, sizeof(m_ShapePadding));
    m_TreeFlag = 0;
    // List sentinel (Next/Prev self).
    TexturePanelsListNode* const sentinel =
        static_cast<TexturePanelsListNode*>(operator new(sizeof(TexturePanelsListNode)));
    sentinel->Next = sentinel;
    sentinel->Prev = sentinel;
    sentinel->Clouds = nullptr;
    m_ListSentinel = sentinel;
    m_ListCount = 0;
    m_ThicknessEdge = 0.1f;
    m_InnerEdge = 0.1f;
    m_OuterEdge = 0.1f;
    m_Loaded = 0;
    m_Zone = nullptr;
    m_Visibility = 0.0f;
    m_MeshBuffer = nullptr;
    m_PieceCount = 0;
    m_Pieces = nullptr;
    m_MeshVertexCount = 0;
    m_NumSegments = 32;
    m_TransitionDist = 150.0f;
    m_DetailTileU = 10.0f;
    m_DetailTileV = 2;
    m_ColorR = 1.0f;
    m_ColorG = 1.0f;
    m_ColorB = 1.0f;
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
}


IPlanetRing::~IPlanetRing()
{
}


// Release the ring resources but retain the list sentinel for a reload.
void CTexturePanels::Clear()
{
    if (m_Loaded == 0)
        return;

    // ReleaseBits and delete per clouds object; the node keeps its (now dangling) pointer until
    // the erase below.
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->Next; n != sentinel; n = n->Next)
    {
        if (n->Clouds != nullptr)
        {
            n->Clouds->ReleaseBits();
            operator delete(n->Clouds);
        }
    }
    UnlinkAndDeleteList(sentinel);

    // As in the original, the ring mesh and the pieces are freed but neither pointer is cleared, and
    // their counts keep their values. Clear runs from Load (which reassigns all four unless
    // the zone is missing) and from the destructor.
    operator delete(m_MeshBuffer);
    operator delete(m_Pieces);

    m_Shapes.Clear();

    m_Zone = nullptr;
    m_Loaded = 0;
}


// Retail: 0x0050a170
CTexturePanels::~CTexturePanels()
{
    // No test of `this` or of the sentinel.
    Clear();
    UnlinkAndDeleteList(m_ListSentinel);
    operator delete(m_ListSentinel);
    m_ListSentinel = nullptr;
    m_ListCount = 0;
}


// Append the new ring to the system list for updates, drawing and cleanup.
// Retail: 0x0050bfa0
CTexturePanels* TexturePanelsCreate()
{
    // The node is appended even when the allocation failed.
    CTexturePanels* panels = new CTexturePanels;

    TexturePanelsGlobalNode* const node =
        static_cast<TexturePanelsGlobalNode*>(operator new(sizeof(TexturePanelsGlobalNode)));
    node->Panels = panels;
    node->Next = &s_PanelsListSentinel;
    node->Prev = s_PanelsListSentinel.Prev;
    s_PanelsListSentinel.Prev->Next = node;
    s_PanelsListSentinel.Prev = node;
    s_PanelsListCount += 1;
    return panels;
}

// The walk inlined in the StarSys tick. Update forwards dt as the second argument of
// NebulaClouds::Update.
void TexturePanelsUpdateAll(ICamera* camera, float dt)
{
    for (TexturePanelsGlobalNode* n = s_PanelsListSentinel.Next; n != &s_PanelsListSentinel;
         n = n->Next)
        n->Panels->Update(camera, dt);
}

// Store the panels detail and hand it to ApplyDetail of every live TexturePanels. Caller: the
// Nebula perf option.
// Retail: 0x00509f60
void TexturePanelsApplyDetailAll(float detail)
{
    s_PanelsDetail = detail;
    for (TexturePanelsGlobalNode* n = s_PanelsListSentinel.Next; n != &s_PanelsListSentinel;
         n = n->Next)
        n->Panels->ApplyDetail(s_PanelsDetail);
}

// DrawPanels with the camera on every live TexturePanels. Caller: the space draw pass, after
// bucket 0.
// Retail: 0x00509f30
void TexturePanelsDrawAll(CSpaceCamera* camera)
{
    for (TexturePanelsGlobalNode* n = s_PanelsListSentinel.Next; n != &s_PanelsListSentinel;
         n = n->Next)
        n->Panels->DrawPanels(camera);
}

// The original hands out the list root and its callers read the sentinel from it.
// Retail: 0x00509f20
TexturePanelsGlobalNode* TexturePanelsListSentinel()
{
    return &s_PanelsListSentinel;
}

// Destroy all rings before unlinking the global list nodes.
// Retail: 0x0050c040
void TexturePanelsDestroyAll()
{
    for (TexturePanelsGlobalNode* n = s_PanelsListSentinel.Next; n != &s_PanelsListSentinel;
         n = n->Next)
    {
        delete n->Panels;
    }
    TexturePanelsGlobalNode* n = s_PanelsListSentinel.Next;
    while (n != &s_PanelsListSentinel)
    {
        TexturePanelsGlobalNode* const next = n->Next;
        n->Prev->Next = n->Next;
        n->Next->Prev = n->Prev;
        operator delete(n);
        s_PanelsListCount -= 1;
        n = next;
    }
}


Universe::IZone const* CTexturePanels::GetZone()
{
    return m_Zone;
}


float CTexturePanels::GetVisibility()
{
    return m_Visibility;
}


int CTexturePanels::GetPieceCount()
{
    return m_PieceCount;
}

// Constants local to this file.
namespace
{
    char const PLANET_RING_CPP_PATH[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\PlanetRing.cpp";
    char const PIECE_OUT_OF_RANGE[] = "piece num specified in plantary ring is out of range";
    char const SHAPE_NOT_FOUND_FOR_RINGS[] =
        "%s(%d) : *** ERROR: shape \"%s\" not found for planet rings";
} // namespace


// Return the world-space centre of the bounding sphere used by the scene draw.
Vector const* CTexturePanels::GetPieceCenter(int index)
{
    // Signed compare: a negative index is not caught.
    if (index < m_PieceCount)
        return &m_Pieces[index].Center;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", PLANET_RING_CPP_PATH, 0x279, PIECE_OUT_OF_RANGE);
    return nullptr;
}


// Return the bounding radius for the centre reported by GetPieceCenter.
float CTexturePanels::GetPieceRadius(int index)
{
    // Same bounds test.
    if (index < m_PieceCount)
        return m_Pieces[index].Radius;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", PLANET_RING_CPP_PATH, 0x284, PIECE_OUT_OF_RANGE);
    return ZERO;
}


// Copy the zone centre and return its radius.
// Retail: 0x0050bf40
double CTexturePanels::GetZonePos(float* out3)
{
    Vector const& pos = m_Zone->GetPos();
    out3[0] = pos.x;
    out3[1] = pos.y;
    out3[2] = pos.z;
    return (double)m_Zone->GetRadius();
}


// Rebuild the cloud layers at the new detail. The ring mesh stays in place.
// Retail: 0x0050bf70
void CTexturePanels::ApplyDetail(float detail)
{
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->Next; n != sentinel; n = n->Next)
        n->Clouds->ApplyDetail(detail);
}

// Helpers local to this file.
namespace
{
    CI3DMathEngine* AcquirePanelsMath()
    {
        // The same lazy 3DMathEngine as the nebula's.
        static CI3DMathEngine* s_PanelsMath = nullptr;
        return MathEngineCached(s_PanelsMath);
    }

    // The zone's transform (orientation, then position), as the original reads it.
    void ZoneToTransform(Universe::IZone const& zone, Transform& out)
    {
        out = zone.GetTransform();
    }
} // namespace


// Combine the height fade with the radial fade at the inner and outer edges of the ring.
// Retail: 0x0050bd70
double CTexturePanels::GetImmersion(Vector const& point) const
{
    // The point can be the camera or a cloud puff. The zone size is fetched three
    // times, once per component.
    float const outerRadius = m_Zone->GetSize().x;
    float const innerRadius = m_Zone->GetSize().y;
    float const halfHeight = m_Zone->GetSize().z;
    // The squares are stored as floats.
    float const outerSq = (float)((double)outerRadius * outerRadius);
    float const innerSq = (float)((double)innerRadius * innerRadius);
    double const outerPlus = (double)outerRadius + m_TransitionDist;
    float const softOuterSq = (float)(outerPlus * outerPlus);
    double const innerMinus = (double)innerRadius - m_TransitionDist;
    float const softInnerSq = (float)(innerMinus * innerMinus);

    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);
    Vector local;
    AcquirePanelsMath()->InverseTransform(local, zoneXf,
                                          point);

    // The height factor (against a double 1.0); unordered compares take the ramp and the
    // early 0.
    double const absY = std::fabs((double)local.y);
    float factor = 1.0f;
    if (!(absY < (double)halfHeight))
    {
        // The stored factor is rounded, but the unrounded x87 value is the one tested.
        double const factorExt =
            1.0 - (absY - halfHeight) / (double)m_TransitionDist;
        factor = (float)factorExt;
        if (!(factorExt > 0.0))
            return 0.0 * (double)factor;
    }

    // r^2 is compared unrounded against the soft outer square, then as the stored float.
    double const radialSq = (double)local.x * local.x +
                            (double)local.z * local.z;
    double const radialSqF = (double)(float)radialSq;
    if (radialSq > (double)softOuterSq)
        return 0.0 * (double)factor;

    if (radialSqF > (double)outerSq)
        return ((double)softOuterSq - radialSqF) /
               ((double)softOuterSq - outerSq) * factor;

    if (radialSqF > (double)innerSq)
        return 1.0 * (double)factor;

    if (radialSqF > (double)softInnerSq)
        return (radialSqF - softInnerSq) /
               ((double)innerSq - softInnerSq) * factor;
    return 0.0 * (double)factor;
}


// Camera immersion controls visibility and the active puff budget of every ring cloud layer.
// Retail: 0x0050b210
void CTexturePanels::Update(ICamera* camera, float dt)
{
    Vector camPos;
    CameraReadPos(camera, &camPos);

    // The original computes the zone-local camera position and, outside the zone, the surface
    // point -- both into the same local, which nothing reads afterwards. GetImmersion below gets
    // the camera's world position.
    {
        Vector camV = camPos;
        Transform zoneXf;
        ZoneToTransform(*m_Zone, zoneXf);
        Vector local;
        AcquirePanelsMath()->InverseTransform(local, zoneXf, camV);
        if (!m_Zone->InZone(camV, 0.0f))
        {
            Vector const surface = m_Zone->GetSurfacePoint(camV);
            (void)surface;
        }
    }

    m_Visibility = (float)GetImmersion(camPos);

    // Update per clouds object.
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->Next; n != sentinel; n = n->Next)
        n->Clouds->Update(camera, dt, m_Visibility, nullptr);
}


// Draw the piece as a triangle strip including the boundary shared with the next piece.
// Retail: 0x0050b510
void CTexturePanels::DrawPiece(ICamera* camera, int pieceIndex)
{
    if (m_Loaded == 0)
        return;
    if (pieceIndex < 0)
        return;
    if (pieceIndex >= m_PieceCount)
        return;

    // Three render-state savers.
    RenderStateRestorer saveCullMode(D3DRS_CULLMODE);
    saveCullMode.Pipeline->SetRenderState((D3DRENDERSTATETYPE)saveCullMode.State, D3DCULL_NONE);
    RenderStateRestorer saveZWrite(D3DRS_ZWRITEENABLE);
    saveZWrite.Pipeline->SetRenderState((D3DRENDERSTATETYPE)saveZWrite.State, 0);
    RenderStateRestorer saveZFunc(D3DRS_ZFUNC);
    saveZFunc.Pipeline->SetRenderState((D3DRENDERSTATETYPE)saveZFunc.State, D3DCMP_LESSEQUAL);

    // The original restores wrapping immediately after clamping both axes.
    Win3DClampTextureCoordinates(nullptr);
    Win3DWrapTextureCoordinates();

    // The zone-local camera position goes into a scratch the loop overwrites before anything
    // reads it.
    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);
    Vector const camPos = *camera->GetPosition();
    Vector scratch;
    AcquirePanelsMath()->InverseTransform(scratch, zoneXf, camPos);

    // An identity world transform bound with the camera.
    Transform world;
    TransformSetIdentity(world);
    Win3DBindModelview(camera, &world);

    // Zero skips straight to the restorers.
    if (SetupPipeline() == 0)
        return;

    TexturePanelPiece const* const piece = &m_Pieces[pieceIndex];
    int const first = piece->FirstSegment;
    int const last = piece->LastSegment;

    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (s_PanelBatcher.Pipeline != nullptr)
    {
        s_PanelBatcher.Pipeline->Release();
        s_PanelBatcher.Pipeline = nullptr;
    }
    if (pipe != nullptr)
    {
        s_PanelBatcher.Pipeline = pipe;
        pipe->AddRef();
    }

    s_PanelBatcher.Reset();
    s_PanelBatcher.PrimitiveType = D3DPT_TRIANGLESTRIP;
    s_PanelBatcher.CloseLoop = 0;
    s_PanelBatcher.StripMode = 0;
    // Scaled by the double 255.0, truncated, low byte kept. No clamp.
    double const BYTE_SCALE = 255.0;
    s_PanelBatcher.ColorR = (unsigned char)(int)(m_ColorR * BYTE_SCALE);
    s_PanelBatcher.ColorG = (unsigned char)(int)(m_ColorG * BYTE_SCALE);
    s_PanelBatcher.ColorB = (unsigned char)(int)(m_ColorB * BYTE_SCALE);
    s_PanelBatcher.ColorA = (unsigned char)(int)(m_Opacity * BYTE_SCALE);

    // 2*i indexes the ring mesh, wrapped by one subtraction each.
    int twice = first * 2;
    for (int i = first; i <= last; ++i)
    {
        int const meshCount = m_MeshVertexCount;
        int indexA = twice;
        if (indexA >= meshCount)
            indexA -= meshCount;
        int indexB = twice + 1;
        if (indexB >= meshCount)
            indexB -= meshCount;
        Vector const* const a = &m_MeshBuffer[indexA];
        Vector const* const b = &m_MeshBuffer[indexB];
        float const ax = a->x;
        float const ay = a->y;
        float const az = a->z;
        float const bx = b->x;
        float const by = b->y;
        float const bz = b->z;

        // Odd segments take the shape's right edge and the integer detail_tile V, even
        // ones the left edge and 0.
        TexShape const* const shape = this->m_Shape;
        float const u = ((i & 1) != 0) ? shape->u1 : shape->u0;
        int const detailUInt = ((i & 1) != 0) ? m_DetailTileV : 0;
        float const detailU = (float)detailUInt;

        // Vertex a (the original inlines PushVert here).
        s_PanelBatcher.StageV = shape->v0;
        s_PanelBatcher.StageU = u;
        s_PanelBatcher.StageV1 = 0.0f;
        s_PanelBatcher.StageU1 = detailU;
        s_PanelBatcher.PushVert(ax, ay, az);

        // Vertex b: detail V = detail_tile U.
        s_PanelBatcher.StageV = shape->v1;
        s_PanelBatcher.StageU = u;
        s_PanelBatcher.StageV1 = m_DetailTileU;
        s_PanelBatcher.StageU1 = detailU;
        s_PanelBatcher.PushVert(bx, by, bz);

        twice += 2;
    }

    // Flush. With CloseLoop set vertex 0 is copied past the end (no grow). The held pipeline
    // is released either way.
    int count = s_PanelBatcher.VertCount;
    if (count != 0)
    {
        if (s_PanelBatcher.CloseLoop != 0)
        {
            s_PanelBatcher.Verts[count] = s_PanelBatcher.Verts[0];
            count += 1;
            s_PanelBatcher.VertCount = count;
        }
        if (s_PanelBatcher.Pipeline != nullptr)
        {
            s_PanelBatcher.Pipeline->DrawPrimitive(s_PanelBatcher.PrimitiveType,
                                                   (unsigned int)s_PanelBatcher.Fvf,
                                                   s_PanelBatcher.Verts,
                                                   (unsigned int)count, nullptr);
        }
    }
    if (s_PanelBatcher.Pipeline != nullptr)
    {
        s_PanelBatcher.Pipeline->Release();
        s_PanelBatcher.Pipeline = nullptr;
    }

    // With a detail shape, stage 1 goes back to TSS_STAGE2.
    if (m_DetailShape != nullptr)
        PipelineApplyTssPairTable(DALib::g_Pipeline, 1, TSS_STAGE2);

    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, 0);
}


// Draw the cloud layers only while the camera has positive ring immersion.
// Retail: 0x0050bc90
void CTexturePanels::DrawPanels(CSpaceCamera* camera)
{
    if (m_Loaded == 0)
        return;
    if (!(m_Visibility > ZERO))
        return;
    TexturePanelsListNode* const sentinel = m_ListSentinel;
    for (TexturePanelsListNode* n = sentinel->Next; n != sentinel; n = n->Next)
        n->Clouds->DrawClouds(camera, nullptr);
}


// Load cloud layers and textures, split the ring into eight pieces and check texture support.
// Retail: 0x0050a240
void CTexturePanels::Load(char const* iniPath,
                                       char const* nickname)
{
    if (m_Loaded != 0)
        Clear();

    // GetShape's result is dropped. Retail dereferences the zone here with no null test.
    m_Zone = Universe::GetZone(QueryActiveSystemIDStarSys(), nickname);
    m_Zone->GetShape();

    // Colour and detail_tile keep whatever they held.
    m_OuterEdge = 0.1f;
    m_InnerEdge = 0.1f;
    m_ThicknessEdge = 0.1f;
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
    m_NumSegments = 32;
    m_TransitionDist = 150.0f;

    // A failed open or an empty file skips the parse but NOT the rest.
    INIReader reader;
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, iniPath, DALib::g_DataFileSystem);
    if (reader.Open(fullPath, false) && reader.ReadHeader())
    {
        do
        {
            if (reader.IsHeader("TexturePanels"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                    {
                        // The full filename with no base filesystem.
                        char const* full = GetFullFilename(reader.GetValueString());
                        m_Shapes.Load(full, nullptr);
                    }
                }
            }
            else if (reader.IsHeader("Exterior"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("color"))
                    {
                        m_ColorR = reader.GetValueFloat(0) * COLOR_SCALE;
                        m_ColorG = reader.GetValueFloat(1) * COLOR_SCALE;
                        m_ColorB = reader.GetValueFloat(2) * COLOR_SCALE;
                    }
                    else if (reader.IsValue("shape"))
                    {
                        // The inlined ShapeDB.h find warns on a miss too.
                        m_Shape = m_Shapes.Find(reader.GetValueString());
                        if (m_Shape == nullptr)
                            g_Fdump(FDUMP_ERROR, SHAPE_NOT_FOUND_FOR_RINGS, PLANET_RING_CPP_PATH, 0x108,
                                  reader.GetValueString());
                    }
                    else if (reader.IsValue("detail_shape"))
                    {
                        // Zeroed before the find.
                        m_DetailShape = nullptr;
                        m_DetailShape =
                            m_Shapes.Find(reader.GetValueString());
                        if (m_DetailShape == nullptr)
                            g_Fdump(FDUMP_ERROR, SHAPE_NOT_FOUND_FOR_RINGS, PLANET_RING_CPP_PATH, 0x10f,
                                  reader.GetValueString());
                    }
                    else if (reader.IsValue("detail_tile"))
                    {
                        m_DetailTileU = reader.GetValueFloat(0);
                        m_DetailTileV = (int)reader.GetValueFloat(1); // ftol
                    }
                    else if (reader.IsValue("opacity"))
                        m_Opacity = reader.GetValueFloat(0);
                    else if (reader.IsValue("thickness_edge"))
                        m_ThicknessEdge = reader.GetValueFloat(0);
                    else if (reader.IsValue("inner_edge"))
                        m_InnerEdge = reader.GetValueFloat(0);
                    else if (reader.IsValue("outer_edge"))
                        m_OuterEdge = reader.GetValueFloat(0);
                    else if (reader.IsValue("num_segments"))
                        m_NumSegments = (int)reader.GetValueFloat(0); // ftol
                    else if (reader.IsValue("transition_dist"))
                        m_TransitionDist = reader.GetValueFloat(0);
                }
            }
            else if (reader.IsHeader("Clouds"))
            {
                // Construct and ParseINI against the ring's own ShapeDB; the ring is the owner.
                NebulaClouds* const clouds =
                    static_cast<NebulaClouds*>(operator new(sizeof(NebulaClouds)));
                clouds->Construct();
                clouds->ParseINI(reader, &m_Shapes);
                clouds->SetOwner(this);
                clouds->SetFullVisibility(0.5f);
                clouds->SetBudgetVisibility(0.9f);
                clouds->SetAcceptVisibility(1.1f);
                PushCloudsNode(clouds);
            }
        } while (reader.ReadHeader());
    }

    // The ring counts as loaded from here on, zone or not.
    m_Loaded = 1;
    if (m_Zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", PLANET_RING_CPP_PATH, 0x135,
              "planet ring must have zone");
        return;
    }

    // GetSize three times -- x and y kept, the third result dropped.
    float const outerRadius = m_Zone->GetSize().x;
    float const innerRadius = m_Zone->GetSize().y;
    m_Zone->GetSize();

    // TWO_PI is the float 2pi widened to double. Neither buffer is cleared.
    double const TWO_PI = TWO_PI_FLOAT;
    float const angleStep = (float)(TWO_PI / (double)m_NumSegments);
    m_MeshVertexCount = m_NumSegments * 2;
    m_MeshBuffer = static_cast<Vector*>(operator new((size_t)(m_NumSegments * 2) * sizeof(Vector)));
    m_PieceCount = 8;
    m_Pieces = static_cast<TexturePanelPiece*>(operator new(8 * sizeof(TexturePanelPiece)));

    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);

    // Segment i puts the ring's two edges at mesh vertices 2i and 2i+1 (the wrap is never taken
    // for i < m_NumSegments). The products are taken in extended precision off the x87 sine and
    // cosine and stored as floats; the angle accumulates in a float.
    Vector* const mesh = m_MeshBuffer;
    float angle = 0.0f;
    int twice = 0;
    for (int segment = 0; segment < m_NumSegments; ++segment)
    {
        double const sinValue = sin((double)angle);
        double const cosValue = cos((double)angle);
        int outerIndex = twice;
        if (outerIndex >= m_MeshVertexCount)
            outerIndex -= m_MeshVertexCount;
        int innerIndex = twice + 1;
        if (innerIndex >= m_MeshVertexCount)
            innerIndex -= m_MeshVertexCount;

        // Retail's operand order.
        Vector innerPoint;
        innerPoint.x = (float)(sinValue * innerRadius);
        innerPoint.y = 0.0f;
        innerPoint.z = (float)(innerRadius * cosValue);
        Vector outerPoint;
        outerPoint.x = (float)(sinValue * outerRadius);
        outerPoint.y = 0.0f;
        outerPoint.z = (float)(cosValue * outerRadius);

        Vector world;
        AcquirePanelsMath()->TransformXform(world, zoneXf, outerPoint);
        mesh[outerIndex].x = world.x;
        mesh[outerIndex].y = world.y;
        mesh[outerIndex].z = world.z;
        AcquirePanelsMath()->TransformXform(world, zoneXf, innerPoint);
        mesh[innerIndex].x = world.x;
        mesh[innerIndex].y = world.y;
        mesh[innerIndex].z = world.z;

        angle = (float)((double)angle + angleStep);
        twice += 2;
    }

    // Keep the running end offset in double precision. Each piece gets the bounding box of mesh
    // vertices 2*FirstSegment .. 2*LastSegment+1.
    float const span = (float)((double)m_NumSegments /
                                          (double)m_PieceCount);
    float const LAST_BIAS = 9.99999975e-05f; // float 1e-4
    double end = 0.0;
    int prevLast = 0;
    // The box lives across pieces: a piece with FirstSegment > LastSegment reuses the previous
    // one.
    float minX = 0.0f;
    float minY = 0.0f;
    float minZ = 0.0f;
    float maxX = 0.0f;
    float maxY = 0.0f;
    float maxZ = 0.0f;
    for (int pieceIndex = 0; pieceIndex < m_PieceCount; ++pieceIndex)
    {
        TexturePanelPiece* const piece = &m_Pieces[pieceIndex];
        end += span;
        piece->FirstSegment = prevLast;
        piece->LastSegment = (int)((double)LAST_BIAS + end); // ftol
        prevLast = piece->LastSegment;

        int const firstVertex = piece->FirstSegment * 2;
        int const lastVertex = piece->LastSegment * 2 + 1;
        for (int vertex = firstVertex; vertex <= lastVertex; ++vertex)
        {
            int meshIndex = vertex;
            if (vertex >= m_MeshVertexCount)
                meshIndex = vertex - m_MeshVertexCount;
            float const x = mesh[meshIndex].x;
            float const y = mesh[meshIndex].y;
            float const z = mesh[meshIndex].z;
            if (vertex == firstVertex)
            {
                maxX = x;
                minX = x;
                maxY = y;
                minY = y;
                maxZ = z;
                minZ = z;
            }
            // Per axis: a new minimum is not also tested as a maximum.
            if (x < minX)
                minX = x;
            else if (x > maxX)
                maxX = x;
            if (y < minY)
                minY = y;
            else if (y > maxY)
                maxY = y;
            if (z < minZ)
                minZ = z;
            else if (z > maxZ)
                maxZ = z;
        }

        piece->Center.x = (float)(((double)maxX + minX) * 0.5);
        piece->Center.y = (float)(((double)maxY + minY) * 0.5);
        piece->Center.z = (float)(((double)maxZ + minZ) * 0.5);
        double const dx = (double)maxX - piece->Center.x;
        double const dy = (double)maxY - piece->Center.y;
        double const dz = (double)maxZ - piece->Center.z;
        piece->Radius = (float)sqrt(dx * dx + dy * dy + dz * dz);
    }

    // The perf option with IDS 0x658 (high_detail_textures) drops the detail shape when its
    // applied value is below 0.4f or unordered.
    PerfOption const* const highDetail = FindPerfOptionByIDs(IDS_TEXTURE_DETAIL);
    if (highDetail != nullptr && !(highDetail->Applied >= 0.4f))
        m_DetailShape = nullptr;

    // A shape whose frame-0 handle the pipeline rejects is dropped.
    if (m_Shape != nullptr &&
        DALib::g_Pipeline->IsTexture(m_Shape->GetGPUHandle(0)) != 0)
        m_Shape = nullptr;
    if (m_DetailShape != nullptr &&
        DALib::g_Pipeline->IsTexture(m_DetailShape->GetGPUHandle(0)) != 0)
        m_DetailShape = nullptr;

    // A VerifyState failure drops the detail shape and tries again, a second failure drops the
    // shape. Without a detail shape (from the start or dropped) the opacity is halved.
    if (m_Shape == nullptr && m_DetailShape == nullptr)
        return;

    SetupPipeline();
    if (DALib::g_Pipeline->VerifyState() < 0 && m_DetailShape != nullptr)
    {
        m_DetailShape = nullptr;
        SetupPipeline();
        if (DALib::g_Pipeline->VerifyState() < 0)
            m_Shape = nullptr;
    }
    if (m_DetailShape == nullptr)
        m_Opacity = (float)((double)m_Opacity * 0.5);
}
