// Planetary rings: the ring itself and its clouds.
//
// Retail: freelancer.exe, Client\Space\PlanetRing.cpp (PlanetRing).

#include "PlanetRing.h"
#include "NebulaEffectInternal.h"

#include "DALib/DALib.h"
#include "AsteroidBillboardBatch.h"
#include "Common/Csys.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/PartCache.h"
#include "Core/PerfOptions.h"
#include "Render/PixelFormat.h"
#include "Render/RenderPipeline.h"
#include "Shading/Shading.h"
#include "Space/Cameras/SpaceCamera.h"
#include "StarSys.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace
{
    const float ZERO = 0.0f;

    // [Exterior] num_segments and transition_dist.
    constexpr int DEFAULT_RING_SEGMENTS = 32;
    constexpr float DEFAULT_RING_TRANSITION_DIST = 150.0f;

    constexpr int RING_PIECE_COUNT = 8;
    // Against rounding errors when the segments are divided.
    constexpr float PIECE_END_BIAS = 9.99999975e-05f; // float 1e-4

    // No limit: a value above 1 wraps around.
    constexpr double BYTE_SCALE = 255.0;

    // At a lower option for texture detail the ring has no detail_shape.
    constexpr float MIN_DETAIL_TEXTURE_OPTION = 0.4f;

    std::list<CPlanetRing*> s_PlanetRings;

    // 0 to 1.
    float s_PlanetRingDetail = 1.0f;

    // Pairs of a state and a value up to a state of 0.
    const unsigned long RS_PANEL_BOTH[] = {D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE,
                                          D3DRS_ALPHABLENDENABLE, TRUE,
                                          D3DRS_SRCBLEND, D3DBLEND_SRCALPHA,
                                          D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long TSS_STAGE0[] = {D3DTSS_COLOROP, D3DTOP_MODULATE,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_DIFFUSE,
                                        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    const unsigned long TSS_STAGE1[] = {D3DTSS_COLOROP, D3DTOP_MODULATE2X,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_CURRENT,
                                        D3DTSS_ALPHAOP, D3DTOP_MODULATE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long TSS_STAGE2[] = {D3DTSS_COLOROP, D3DTOP_DISABLE,
                                        D3DTSS_COLORARG1, D3DTA_TEXTURE,
                                        D3DTSS_COLORARG2, D3DTA_CURRENT,
                                        D3DTSS_ALPHAOP, D3DTOP_DISABLE,
                                        D3DTSS_ALPHAARG1, D3DTA_TEXTURE,
                                        D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // D3DFVF_XYZ
    // D3DFVF_DIFFUSE
    // D3DFVF_TEX2
    struct PanelVertex
    {
        float x, y, z;
        unsigned char b, g, r, a;
        float u, v;
        float u1, v1;
    };
    static_assert(sizeof(PanelVertex) == 0x20, "panel batcher vert 0x20");

    struct PanelVertexBatcher
    {
        std::vector<PanelVertex> Vertices;
        // The colour and texture coordinates of the next vertex.
        unsigned char ColorR = 0xff;
        unsigned char ColorG = 0xff;
        unsigned char ColorB = 0xff;
        unsigned char ColorA = 0xff;
        float StageU = 0.0f;
        float StageV = 0.0f;
        float StageU1 = 0.0f;
        float StageV1 = 0.0f;

        // Uses the colour and the texture coordinates above.
        void PushVert(float x, float y, float z);
    };

    PanelVertexBatcher s_PanelBatcher;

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

    // table: pairs of a state and a value up to a state of 0.
    // Retail: 0x0050bb20
    void PipelineApplyTssPairTable(IRenderPipeline* pipe, unsigned long stage,
                                   const unsigned long* table)
    {
        const unsigned long* cursor = table;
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

// With detail_shape both textures are drawn in one pass.
// Retail: 0x0050b2d0
bool CPlanetRing::SetupPipeline()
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

namespace
{
    void CameraReadPos(const ICamera* camera, Vector* out3)
    {
        const Vector* const pos = camera->GetPosition();
        *out3 = *pos;
    }
} // namespace

// Retail: 0x0050a040
CPlanetRing::CPlanetRing()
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

void CPlanetRing::Clear()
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
CPlanetRing::~CPlanetRing()
{
    Clear();
}

// The ring joins the list for update, draw and cleanup.
// Retail: 0x0050bfa0
CPlanetRing* PlanetRingCreate()
{
    CPlanetRing* const ring = new CPlanetRing;
    s_PlanetRings.push_back(ring);
    return ring;
}

void PlanetRingsUpdateAll(const ICamera* camera, float dt)
{
    for (CPlanetRing* const ring : s_PlanetRings)
        ring->Update(camera, dt);
}

// 0 to 1.
// Retail: 0x00509f60
void PlanetRingsApplyDetailAll(float detail)
{
    s_PlanetRingDetail = detail;
    for (CPlanetRing* const ring : s_PlanetRings)
        ring->ApplyDetail(s_PlanetRingDetail);
}

// Retail: 0x00509f30
void PlanetRingsDrawClouds(const CSpaceCamera* camera)
{
    for (CPlanetRing* const ring : s_PlanetRings)
        ring->DrawClouds(camera);
}

// Retail: 0x00509f20
const std::list<CPlanetRing*>& PlanetRingList()
{
    return s_PlanetRings;
}

// Retail: 0x0050c040
void PlanetRingsDestroyAll()
{
    for (CPlanetRing* const ring : s_PlanetRings)
        delete ring;
    s_PlanetRings.clear();
}

const Universe::IZone* CPlanetRing::GetZone() const
{
    return m_Zone;
}

float CPlanetRing::GetVisibility() const
{
    return m_Visibility;
}

int CPlanetRing::GetPieceCount() const
{
    return (int)m_Pieces.size();
}

namespace
{
    const char PIECE_OUT_OF_RANGE[] = "piece num specified in plantary ring is out of range";
    const char SHAPE_NOT_FOUND_FOR_RINGS[] =
        "%s(%d) : *** ERROR: shape \"%s\" not found for planet rings";
} // namespace

// In the world.
const Vector* CPlanetRing::GetPieceCenter(int index) const
{
    // A negative index is not tested.
    if (index < (int)m_Pieces.size())
        return &m_Pieces[index].Center;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, PIECE_OUT_OF_RANGE);
    return nullptr;
}

// Metres.
float CPlanetRing::GetPieceRadius(int index) const
{
    if (index < (int)m_Pieces.size())
        return m_Pieces[index].Radius;
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__, PIECE_OUT_OF_RANGE);
    return ZERO;
}

// Returns the radius.
// Retail: 0x0050bf40
double CPlanetRing::GetZonePos(float* out3)
{
    const Vector& pos = m_Zone->GetPos();
    out3[0] = pos.x;
    out3[1] = pos.y;
    out3[2] = pos.z;
    return m_Zone->GetRadius();
}

// 0 to 1. The clouds get new puffs.
// Retail: 0x0050bf70
void CPlanetRing::ApplyDetail(float detail)
{
    for (NebulaClouds& clouds : m_Clouds)
        clouds.ApplyDetail(detail);
}

// 1 inside the ring; above, below and beside it falls to 0 over transition_dist.
// Retail: 0x0050bd70
double CPlanetRing::GetImmersion(const Vector& point) const
{
    const Vector size = m_Zone->GetSize();
    const float outerRadius = size.x;
    const float innerRadius = size.y;
    const float halfHeight = size.z;
    const Vector local = InverseTransformPoint(m_Zone->GetTransform(), point);

    // The height.
    const float heightFade =
        std::min<float>(1.0f, 1.0f - (fabsf(local.y) - halfHeight) / m_TransitionDist);
    if (heightFade <= 0.0f)
        return 0.0;

    // The inner and the outer edge, with squared distances.
    const float softOuterRadius = outerRadius + m_TransitionDist;
    const float softInnerRadius = innerRadius - m_TransitionDist;
    const float outerSq = outerRadius * outerRadius;
    const float innerSq = innerRadius * innerRadius;
    const float softOuterSq = softOuterRadius * softOuterRadius;
    const float softInnerSq = softInnerRadius * softInnerRadius;
    const float distSq = local.x * local.x + local.z * local.z;
    if (distSq > softOuterSq)
        return 0.0;
    if (distSq > outerSq)
        return (softOuterSq - distSq) / (softOuterSq - outerSq) * heightFade;
    if (distSq > innerSq)
        return heightFade;
    if (distSq > softInnerSq)
        return (distSq - softInnerSq) / (innerSq - softInnerSq) * heightFade;
    return 0.0;
}

// The immersion of the camera decides how visible the clouds are.
// Retail: 0x0050b210
void CPlanetRing::Update(const ICamera* camera, float dt)
{
    // Its zone is missing (see Load).
    if (m_Zone == nullptr)
        return;

    Vector camPos;
    CameraReadPos(camera, &camPos);

    m_Visibility = (float)GetImmersion(camPos);

    for (NebulaClouds& clouds : m_Clouds)
        clouds.Update(camera, dt, m_Visibility, nullptr);
}

// One strip. The last segment is the first of the next piece.
// Retail: 0x0050b510
void CPlanetRing::DrawPiece(ICamera* camera, int pieceIndex)
{
    if (!m_Loaded)
        return;
    if (pieceIndex < 0)
        return;
    if (pieceIndex >= (int)m_Pieces.size())
        return;

    const SavedRenderState cullMode(DALib::g_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);
    const SavedRenderState depthWrite(DALib::g_Pipeline, D3DRS_ZWRITEENABLE, FALSE);
    const SavedRenderState depthFunc(DALib::g_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);

    // The draws that follow expect wrapping.
    Win3DClampTextureCoordinates(nullptr);
    Win3DWrapTextureCoordinates();

    // The vertices are in the world.
    Transform world;
    TransformSetIdentity(world);
    Win3DBindModelview(camera, &world);

    if (!SetupPipeline())
        return;

    const PlanetRingPiece* const piece = &m_Pieces[pieceIndex];
    const int first = piece->FirstSegment;
    const int last = piece->LastSegment;

    s_PanelBatcher.Vertices.clear();
    s_PanelBatcher.ColorR = (unsigned char)(int)(m_Color.r * BYTE_SCALE);
    s_PanelBatcher.ColorG = (unsigned char)(int)(m_Color.g * BYTE_SCALE);
    s_PanelBatcher.ColorB = (unsigned char)(int)(m_Color.b * BYTE_SCALE);
    s_PanelBatcher.ColorA = (unsigned char)(int)(m_Opacity * BYTE_SCALE);

    // The ring is closed, so the index wraps around.
    int twice = first * 2;
    for (int i = first; i <= last; ++i)
    {
        const int meshCount = (int)m_MeshVertices.size();
        int indexA = twice;
        if (indexA >= meshCount)
            indexA -= meshCount;
        int indexB = twice + 1;
        if (indexB >= meshCount)
            indexB -= meshCount;
        const Vector* const a = &m_MeshVertices[indexA];
        const Vector* const b = &m_MeshVertices[indexB];
        const float ax = a->x;
        const float ay = a->y;
        const float az = a->z;
        const float bx = b->x;
        const float by = b->y;
        const float bz = b->z;

        // Along the ring the textures alternate between their two edges.
        const TexShape* const shape = this->m_Shape;
        const float u = ((i & 1) != 0) ? shape->u1 : shape->u0;
        const int detailUInt = ((i & 1) != 0) ? m_DetailTileV : 0;
        const float detailU = (float)detailUInt;

        s_PanelBatcher.StageV = shape->v0;
        s_PanelBatcher.StageU = u;
        s_PanelBatcher.StageV1 = 0.0f;
        s_PanelBatcher.StageU1 = detailU;
        s_PanelBatcher.PushVert(ax, ay, az);

        // The first value of detail_tile is for the direction across the ring.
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

    // The second texture is switched off again.
    if (m_DetailShape != nullptr)
        PipelineApplyTssPairTable(DALib::g_Pipeline, 1, TSS_STAGE2);

    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
}

// Seen from inside the ring.
// Retail: 0x0050bc90
void CPlanetRing::DrawClouds(const CSpaceCamera* camera)
{
    if (!m_Loaded)
        return;
    if (m_Visibility <= ZERO)
        return;
    for (NebulaClouds& clouds : m_Clouds)
        clouds.DrawClouds(camera, nullptr);
}

// [Exterior]
void CPlanetRing::ParseExteriorSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("color"))
        {
            m_Color = ReadColor255(reader);
        }
        else if (reader.IsValue("shape"))
        {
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
            m_DetailTileV = (int)reader.GetValueFloat(1);
        }
        else if (reader.IsValue("opacity"))
            m_Opacity = reader.GetValueFloat(0);
        else if (reader.IsValue("num_segments"))
            m_NumSegments = (int)reader.GetValueFloat(0);
        else if (reader.IsValue("transition_dist"))
            m_TransitionDist = reader.GetValueFloat(0);
        // No effect: thickness_edge, inner_edge, outer_edge.
    }
}

// In the world.
void CPlanetRing::BuildMesh(float outerRadius, float innerRadius)
{
    const Transform& zoneXf = m_Zone->GetTransform();
    for (int segment = 0; segment < m_NumSegments; ++segment)
    {
        const float angle = TWO_PI_FLOAT * (float)segment / (float)m_NumSegments;
        const Vector direction = {sinf(angle), 0.0f, cosf(angle)};
        m_MeshVertices[segment * 2] = TransformPoint(zoneXf, direction * outerRadius);
        m_MeshVertices[segment * 2 + 1] = TransformPoint(zoneXf, direction * innerRadius);
    }
}

void CPlanetRing::BuildPieces()
{
    // The end of a piece is summed in double, so that the last piece ends exactly at the last
    // segment.
    const float span = (float)m_NumSegments / (float)m_Pieces.size();
    const Vector* const mesh = m_MeshVertices.data();
    const int meshCount = (int)m_MeshVertices.size();
    double end = 0.0;
    int prevLast = 0;
    // A piece without a segment takes the box of the piece before.
    Vector lowest = {0.0f, 0.0f, 0.0f};
    Vector highest = {0.0f, 0.0f, 0.0f};
    for (PlanetRingPiece& piece : m_Pieces)
    {
        end += span;
        piece.FirstSegment = prevLast;
        piece.LastSegment = (int)(end + PIECE_END_BIAS);
        prevLast = piece.LastSegment;

        const int firstVertex = piece.FirstSegment * 2;
        const int lastVertex = piece.LastSegment * 2 + 1;
        for (int vertex = firstVertex; vertex <= lastVertex; ++vertex)
        {
            int meshIndex = vertex;
            if (vertex >= meshCount)
                meshIndex = vertex - meshCount;
            const Vector& position = mesh[meshIndex];
            if (vertex == firstVertex)
            {
                lowest = position;
                highest = position;
            }
            lowest = {std::min<float>(lowest.x, position.x), std::min<float>(lowest.y, position.y),
                      std::min<float>(lowest.z, position.z)};
            highest = {std::max<float>(highest.x, position.x), std::max<float>(highest.y, position.y),
                       std::max<float>(highest.z, position.z)};
        }

        piece.Center = (lowest + highest) * 0.5f;
        piece.Radius = Length(highest - piece.Center);
    }
}

// Shapes that the device cannot draw.
void CPlanetRing::DropUnsupportedShapes()
{
    // The texture is not loaded.
    if (m_Shape != nullptr &&
        DALib::g_Pipeline->IsTexture(m_Shape->GetGPUHandle(0)) != 0)
        m_Shape = nullptr;
    if (m_DetailShape != nullptr &&
        DALib::g_Pipeline->IsTexture(m_DetailShape->GetGPUHandle(0)) != 0)
        m_DetailShape = nullptr;

    // The device refuses both textures together first; then the ring is drawn without detail_shape,
    // or not at all. Without detail_shape the opacity is halved.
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
        m_Opacity *= 0.5f;
}

// nickname: the zone of the ring.
// Retail: 0x0050a240
void CPlanetRing::Load(const char* iniPath,
                                       const char* nickname)
{
    if (m_Loaded)
        Clear();

    // A missing zone is reported below. Freelancer 1.1 crashes here.
    m_Zone = Universe::GetZone(nickname);

    // color and detail_tile have no default.
    m_Opacity = 1.0f;
    m_Shape = nullptr;
    m_DetailShape = nullptr;
    m_NumSegments = DEFAULT_RING_SEGMENTS;
    m_TransitionDist = DEFAULT_RING_TRANSITION_DIST;

    // A ring without its file keeps the default values.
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
                        // The file name is relative to DATA.
                        const char* full = GetFullFilename(reader.GetValueString());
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
                NebulaClouds& clouds = m_Clouds.emplace_back();
                clouds.ParseINI(reader, &m_Shapes);
                clouds.SetOwner(this);
                clouds.SetFullVisibility(0.5f);
                clouds.SetBudgetVisibility(0.9f);
                clouds.SetAcceptVisibility(1.1f);
            }
        } while (reader.ReadHeader());
    }

    // Also without the zone.
    m_Loaded = true;
    if (m_Zone == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", __FILE__, __LINE__,
              "planet ring must have zone");
        return;
    }

    const float outerRadius = m_Zone->GetSize().x;
    const float innerRadius = m_Zone->GetSize().y;

    // Without segments nothing is drawn.
    if (m_NumSegments > 0)
    {
        m_MeshVertices.resize((size_t)m_NumSegments * 2);
        m_Pieces.resize(RING_PIECE_COUNT);
        BuildMesh(outerRadius, innerRadius);
        BuildPieces();
    }

    // The option for texture detail is low.
    const PerfOption* const highDetail = FindPerfOptionByIDs(IDS_TEXTURE_DETAIL);
    if (highDetail != nullptr && highDetail->Applied < MIN_DETAIL_TEXTURE_OPTION)
        m_DetailShape = nullptr;

    DropUnsupportedShapes();
}
