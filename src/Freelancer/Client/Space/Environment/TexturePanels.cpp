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
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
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
    float const ZERO = 0.0f;

    // [Exterior] defaults of a planet ring: num_segments and transition_dist.
    constexpr int DEFAULT_RING_SEGMENTS = 32;
    constexpr float DEFAULT_RING_TRANSITION_DIST = 150.0f;

    // The ring is drawn in this many pieces, each culled on its own.
    constexpr int RING_PIECE_COUNT = 8;
    // A piece's last segment is rounded down from its end offset plus this.
    constexpr float PIECE_END_BIAS = 9.99999975e-05f; // float 1e-4

    // DrawPiece scales the ring colour and opacity by this into a byte, with no clamp.
    constexpr double BYTE_SCALE = 255.0;

    // The ring's detail_shape is dropped while the texture-detail option is below this.
    constexpr float MIN_DETAIL_TEXTURE_OPTION = 0.4f;

    // The live rings (TexturePanelsCreate appends).
    std::list<CTexturePanels*> s_PanelsList;

    // The panels detail level TexturePanelsApplyDetailAll stores.
    float s_PanelsDetail = 1.0f;

    // StarSys active-system id.
    unsigned QueryActiveSystemIDStarSys()
    {
        return StarSysGetActiveSystemID();
    }

    // Render states of both texture paths.
    unsigned long const RS_PANEL_BOTH[] = {D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE,
                                          D3DRS_ALPHABLENDENABLE, TRUE,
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
        explicit RenderStateRestorer(int state);
        ~RenderStateRestorer() noexcept(false);

        IRenderPipeline* Pipeline;
        int State;
        int Old;
    };

    RenderStateRestorer::RenderStateRestorer(int state)
    {
        Pipeline = DALib::g_Pipeline;
        State = state;
        Pipeline->GetRenderState((D3DRENDERSTATETYPE)state, &Old);
    }

    // Retail: 0x00405840
    RenderStateRestorer::~RenderStateRestorer() noexcept(false)
    {
        Pipeline->SetRenderState((D3DRENDERSTATETYPE)State, Old);
    }

    // The vertices of the piece being drawn.
    struct PanelVertexBatcher
    {
        std::vector<PanelVertex> Vertices;
        // DrawPiece stores the ring colour * 255 here; PushVert writes it as a D3DCOLOR (BGRA).
        unsigned char ColorR = 0xff;
        unsigned char ColorG = 0xff;
        unsigned char ColorB = 0xff;
        unsigned char ColorA = 0xff;
        float StageU = 0.0f;
        float StageV = 0.0f;
        float StageU1 = 0.0f;
        float StageV1 = 0.0f;

        // Push one XYZ vertex from staging color/UV.
        void PushVert(float x, float y, float z);
    };

    PanelVertexBatcher s_PanelBatcher;

    // Push one XYZ vertex from staging color/UV.
    // Retail: 0x0050bb60
    void PanelVertexBatcher::PushVert(float x, float y, float z)
    {
        PanelVertex vertex;
        vertex.b = ColorB;
        vertex.g = ColorG;
        vertex.r = ColorR;
        vertex.a = ColorA;
        vertex.u = StageU;
        vertex.v = StageV;
        vertex.u1 = StageU1;
        vertex.v1 = StageV1;
        vertex.x = x;
        vertex.y = y;
        vertex.z = z;
        Vertices.push_back(vertex);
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

// color += other per channel, summed as other + color; returns color.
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
bool CTexturePanels::SetupPipeline()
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
        return true;
    }
    if (m_Shape == nullptr)
        return false;

    pipe->SetTextureStageTexture(0, m_Shape->GetGPUHandle(0));
    pipe->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    PipelineApplyTssTable(pipe, 0, TSS_STAGE0);
    PipelineApplyTssTable(pipe, 1, TSS_STAGE2);
    PipelineApplyRsTable(pipe, RS_PANEL_BOTH);
    return true;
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
    m_Loaded = false;
    m_Zone = nullptr;
    m_Visibility = 0.0f;
    m_NumSegments = DEFAULT_RING_SEGMENTS;
    m_TransitionDist = DEFAULT_RING_TRANSITION_DIST;
    m_DetailTileU = 10.0f;
    m_DetailTileV = 2;
    m_Color = {1.0f, 1.0f, 1.0f};
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
}


IPlanetRing::~IPlanetRing()
{
}


// Release what Load read and built.
void CTexturePanels::Clear()
{
    if (!m_Loaded)
        return;

    m_Clouds.clear();
    m_MeshVertices.clear();
    m_Pieces.clear();
    m_Shapes.Clear();

    m_Zone = nullptr;
    m_Loaded = false;
}


// Retail: 0x0050a170
CTexturePanels::~CTexturePanels()
{
    Clear();
}


// Append the new ring to the system list for updates, drawing and cleanup.
// Retail: 0x0050bfa0
CTexturePanels* TexturePanelsCreate()
{
    CTexturePanels* const panels = new CTexturePanels;
    s_PanelsList.push_back(panels);
    return panels;
}

// The walk inlined in the StarSys tick. Update forwards dt as the second argument of
// NebulaClouds::Update.
void TexturePanelsUpdateAll(ICamera* camera, float dt)
{
    for (CTexturePanels* const panels : s_PanelsList)
        panels->Update(camera, dt);
}

// Store the panels detail and hand it to ApplyDetail of every live TexturePanels.
// Retail: 0x00509f60
void TexturePanelsApplyDetailAll(float detail)
{
    s_PanelsDetail = detail;
    for (CTexturePanels* const panels : s_PanelsList)
        panels->ApplyDetail(s_PanelsDetail);
}

// DrawPanels with the camera on every live TexturePanels.
// Retail: 0x00509f30
void TexturePanelsDrawAll(CSpaceCamera* camera)
{
    for (CTexturePanels* const panels : s_PanelsList)
        panels->DrawPanels(camera);
}

// Retail: 0x00509f20
std::list<CTexturePanels*> const& TexturePanelsList()
{
    return s_PanelsList;
}

// Retail: 0x0050c040
void TexturePanelsDestroyAll()
{
    for (CTexturePanels* const panels : s_PanelsList)
        delete panels;
    s_PanelsList.clear();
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
    return (int)m_Pieces.size();
}

// Constants local to this file.
namespace
{
    char const PIECE_OUT_OF_RANGE[] = "piece num specified in plantary ring is out of range";
    char const SHAPE_NOT_FOUND_FOR_RINGS[] =
        "%s(%d) : *** ERROR: shape \"%s\" not found for planet rings";
} // namespace


// Return the world-space centre of the bounding sphere used by the scene draw.
Vector const* CTexturePanels::GetPieceCenter(int index)
{
    // Signed compare: a negative index is not caught.
    if (index < (int)m_Pieces.size())
        return &m_Pieces[index].Center;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, PIECE_OUT_OF_RANGE);
    return nullptr;
}


// Return the bounding radius for the centre reported by GetPieceCenter.
float CTexturePanels::GetPieceRadius(int index)
{
    // Same bounds test.
    if (index < (int)m_Pieces.size())
        return m_Pieces[index].Radius;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, PIECE_OUT_OF_RANGE);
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
    for (NebulaClouds& clouds : m_Clouds)
        clouds.ApplyDetail(detail);
}

// Helpers local to this file.
namespace
{
    // The zone's transform (orientation, then position).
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
    Vector const local = InverseTransformPoint(zoneXf, point);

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
    // A ring whose zone is missing (see Load) stays invisible.
    if (m_Zone == nullptr)
        return;

    Vector camPos;
    CameraReadPos(camera, &camPos);

    m_Visibility = (float)GetImmersion(camPos);

    for (NebulaClouds& clouds : m_Clouds)
        clouds.Update(camera, dt, m_Visibility, nullptr);
}


// Draw the piece as a triangle strip including the boundary shared with the next piece.
// Retail: 0x0050b510
void CTexturePanels::DrawPiece(ICamera* camera, int pieceIndex)
{
    if (!m_Loaded)
        return;
    if (pieceIndex < 0)
        return;
    if (pieceIndex >= (int)m_Pieces.size())
        return;

    // Three render-state savers.
    RenderStateRestorer saveCullMode(D3DRS_CULLMODE);
    saveCullMode.Pipeline->SetRenderState((D3DRENDERSTATETYPE)saveCullMode.State, D3DCULL_NONE);
    RenderStateRestorer saveZWrite(D3DRS_ZWRITEENABLE);
    saveZWrite.Pipeline->SetRenderState((D3DRENDERSTATETYPE)saveZWrite.State, FALSE);
    RenderStateRestorer saveZFunc(D3DRS_ZFUNC);
    saveZFunc.Pipeline->SetRenderState((D3DRENDERSTATETYPE)saveZFunc.State, D3DCMP_LESSEQUAL);

    // Wrapping is restored immediately after clamping both axes.
    Win3DClampTextureCoordinates(nullptr);
    Win3DWrapTextureCoordinates();

    // An identity world transform bound with the camera.
    Transform world;
    TransformSetIdentity(world);
    Win3DBindModelview(camera, &world);

    // false skips straight to the restorers.
    if (!SetupPipeline())
        return;

    TexturePanelPiece const* const piece = &m_Pieces[pieceIndex];
    int const first = piece->FirstSegment;
    int const last = piece->LastSegment;

    s_PanelBatcher.Vertices.clear();
    // Truncated, low byte kept.
    s_PanelBatcher.ColorR = (unsigned char)(int)(m_Color.r * BYTE_SCALE);
    s_PanelBatcher.ColorG = (unsigned char)(int)(m_Color.g * BYTE_SCALE);
    s_PanelBatcher.ColorB = (unsigned char)(int)(m_Color.b * BYTE_SCALE);
    s_PanelBatcher.ColorA = (unsigned char)(int)(m_Opacity * BYTE_SCALE);

    // 2*i indexes the ring mesh, wrapped by one subtraction each.
    int twice = first * 2;
    for (int i = first; i <= last; ++i)
    {
        int const meshCount = (int)m_MeshVertices.size();
        int indexA = twice;
        if (indexA >= meshCount)
            indexA -= meshCount;
        int indexB = twice + 1;
        if (indexB >= meshCount)
            indexB -= meshCount;
        Vector const* const a = &m_MeshVertices[indexA];
        Vector const* const b = &m_MeshVertices[indexB];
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

        // Vertex a.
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

    if (!s_PanelBatcher.Vertices.empty())
    {
        DALib::g_Pipeline->DrawPrimitive(D3DPT_TRIANGLESTRIP, D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2,
                                         s_PanelBatcher.Vertices.data(),
                                         (unsigned int)s_PanelBatcher.Vertices.size(), nullptr);
    }

    // With a detail shape, stage 1 goes back to TSS_STAGE2.
    if (m_DetailShape != nullptr)
        PipelineApplyTssPairTable(DALib::g_Pipeline, 1, TSS_STAGE2);

    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
}


// Draw the cloud layers only while the camera has positive ring immersion.
// Retail: 0x0050bc90
void CTexturePanels::DrawPanels(CSpaceCamera* camera)
{
    if (!m_Loaded)
        return;
    if (!(m_Visibility > ZERO))
        return;
    for (NebulaClouds& clouds : m_Clouds)
        clouds.DrawClouds(camera, nullptr);
}


// The [Exterior] section: colour, shapes, edges and segments of the ring.
void CTexturePanels::ParseExteriorSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("color"))
        {
            m_Color = ReadColor255(reader);
        }
        else if (reader.IsValue("shape"))
        {
            // The inlined ShapeDB.h find warns on a miss too.
            m_Shape = m_Shapes.Find(reader.GetValueString());
            if (m_Shape == nullptr)
                g_Fdump(FDUMP_ERROR, SHAPE_NOT_FOUND_FOR_RINGS, __FILE__, __LINE__,
                      reader.GetValueString());
        }
        else if (reader.IsValue("detail_shape"))
        {
            m_DetailShape =
                m_Shapes.Find(reader.GetValueString());
            if (m_DetailShape == nullptr)
                g_Fdump(FDUMP_ERROR, SHAPE_NOT_FOUND_FOR_RINGS, __FILE__, __LINE__,
                      reader.GetValueString());
        }
        else if (reader.IsValue("detail_tile"))
        {
            m_DetailTileU = reader.GetValueFloat(0);
            m_DetailTileV = (int)reader.GetValueFloat(1); // ftol
        }
        else if (reader.IsValue("opacity"))
            m_Opacity = reader.GetValueFloat(0);
        else if (reader.IsValue("num_segments"))
            m_NumSegments = (int)reader.GetValueFloat(0); // ftol
        else if (reader.IsValue("transition_dist"))
            m_TransitionDist = reader.GetValueFloat(0);
        // Keys without effect: thickness_edge, inner_edge and outer_edge.
    }
}

// The two edges of the ring around the zone, in world space.
void CTexturePanels::BuildMesh(float outerRadius, float innerRadius)
{
    float const angleStep = (float)((double)TWO_PI_FLOAT / (double)m_NumSegments);

    Transform zoneXf;
    ZoneToTransform(*m_Zone, zoneXf);

    // Segment i puts the ring's two edges at mesh vertices 2i and 2i+1 (the wrap is never taken
    // for i < m_NumSegments). The products are taken in extended precision off the x87 sine and
    // cosine and stored as floats; the angle accumulates in a float.
    Vector* const mesh = m_MeshVertices.data();
    int const meshCount = (int)m_MeshVertices.size();
    float angle = 0.0f;
    int twice = 0;
    for (int segment = 0; segment < m_NumSegments; ++segment)
    {
        double const sinValue = sin((double)angle);
        double const cosValue = cos((double)angle);
        int outerIndex = twice;
        if (outerIndex >= meshCount)
            outerIndex -= meshCount;
        int innerIndex = twice + 1;
        if (innerIndex >= meshCount)
            innerIndex -= meshCount;

        Vector innerPoint;
        innerPoint.x = (float)(sinValue * innerRadius);
        innerPoint.y = 0.0f;
        innerPoint.z = (float)(innerRadius * cosValue);
        Vector outerPoint;
        outerPoint.x = (float)(sinValue * outerRadius);
        outerPoint.y = 0.0f;
        outerPoint.z = (float)(cosValue * outerRadius);

        Vector world = TransformPoint(zoneXf, outerPoint);
        mesh[outerIndex].x = world.x;
        mesh[outerIndex].y = world.y;
        mesh[outerIndex].z = world.z;
        world = TransformPoint(zoneXf, innerPoint);
        mesh[innerIndex].x = world.x;
        mesh[innerIndex].y = world.y;
        mesh[innerIndex].z = world.z;

        angle = (float)((double)angle + angleStep);
        twice += 2;
    }
}

// Divide the segments between the pieces and give each piece its centre and radius.
void CTexturePanels::BuildPieces()
{
    // Keep the running end offset in double precision. Each piece gets the bounding box of mesh
    // vertices 2*FirstSegment .. 2*LastSegment+1.
    float const span = (float)((double)m_NumSegments /
                                          (double)m_Pieces.size());
    Vector const* const mesh = m_MeshVertices.data();
    int const meshCount = (int)m_MeshVertices.size();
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
    for (TexturePanelPiece& piece : m_Pieces)
    {
        end += span;
        piece.FirstSegment = prevLast;
        piece.LastSegment = (int)((double)PIECE_END_BIAS + end); // ftol
        prevLast = piece.LastSegment;

        int const firstVertex = piece.FirstSegment * 2;
        int const lastVertex = piece.LastSegment * 2 + 1;
        for (int vertex = firstVertex; vertex <= lastVertex; ++vertex)
        {
            int meshIndex = vertex;
            if (vertex >= meshCount)
                meshIndex = vertex - meshCount;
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

        piece.Center.x = (float)(((double)maxX + minX) * 0.5);
        piece.Center.y = (float)(((double)maxY + minY) * 0.5);
        piece.Center.z = (float)(((double)maxZ + minZ) * 0.5);
        double const dx = (double)maxX - piece.Center.x;
        double const dy = (double)maxY - piece.Center.y;
        double const dz = (double)maxZ - piece.Center.z;
        piece.Radius = (float)sqrt(dx * dx + dy * dy + dz * dz);
    }
}

// Drop the shapes the device cannot draw; without a detail shape the ring is half as opaque.
void CTexturePanels::DropUnsupportedShapes()
{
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

// Load cloud layers and textures, split the ring into eight pieces and check texture support.
// Retail: 0x0050a240
void CTexturePanels::Load(char const* iniPath,
                                       char const* nickname)
{
    if (m_Loaded)
        Clear();

    // A missing zone is reported after the parse. The original faults here first, calling
    // GetShape on the null zone and dropping the result.
    m_Zone = Universe::GetZone(nickname);

    // Colour and detail_tile keep whatever they held.
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
    m_NumSegments = DEFAULT_RING_SEGMENTS;
    m_TransitionDist = DEFAULT_RING_TRANSITION_DIST;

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
                ParseExteriorSection(reader);
            }
            else if (reader.IsHeader("Clouds"))
            {
                // The shapes are the ring's own; the ring is the owner.
                NebulaClouds& clouds = m_Clouds.emplace_back();
                clouds.ParseINI(reader, &m_Shapes);
                clouds.SetOwner(this);
                clouds.SetFullVisibility(0.5f);
                clouds.SetBudgetVisibility(0.9f);
                clouds.SetAcceptVisibility(1.1f);
            }
        } while (reader.ReadHeader());
    }

    // The ring counts as loaded from here on, zone or not.
    m_Loaded = true;
    if (m_Zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "planet ring must have zone");
        return;
    }

    float const outerRadius = m_Zone->GetSize().x;
    float const innerRadius = m_Zone->GetSize().y;

    // A ring with no segments has no pieces and is not drawn.
    if (m_NumSegments > 0)
    {
        m_MeshVertices.resize((size_t)m_NumSegments * 2);
        m_Pieces.resize(RING_PIECE_COUNT);
        BuildMesh(outerRadius, innerRadius);
        BuildPieces();
    }

    // The perf option with IDS 0x658 (high_detail_textures) drops the detail shape when its
    // applied value is below MIN_DETAIL_TEXTURE_OPTION or unordered.
    PerfOption const* const highDetail = FindPerfOptionByIDs(IDS_TEXTURE_DETAIL);
    if (highDetail != nullptr && !(highDetail->Applied >= MIN_DETAIL_TEXTURE_OPTION))
        m_DetailShape = nullptr;

    DropUnsupportedShapes();
}
