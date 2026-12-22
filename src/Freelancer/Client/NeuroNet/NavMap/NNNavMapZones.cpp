// The nav map's zone layers, drawn by Draw (NNNavMapDraw.cpp): the zone shading, the
// terrain patches and the trade lanes (each built into a pipeline vertex buffer when the view
// changes) and the zone outlines. See NNNavMap.h.
//
// Floating point: intermediates are double and are rounded to float at the float stores. Each
// function's comments name the spots where the rounding differs between otherwise identical
// sequences.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NNNavMapInternal.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Fonts/FontAtlas.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Controls/TextWin.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3DRenderables.h"
#include "Interface/Controls/WireControls.h"
#include "X86Math/X86Math.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Reputation.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Common/Fonts/IFont.h"
#include "Render/IRenderPipeline.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    // The index buffer handle that selects the pipeline's own scratch index buffer.
    constexpr intptr_t SCRATCH_INDEX_BUFFER = -1;

    // The points of a zone's ring in the zone shading and the outlines.
    constexpr int ZONE_RING_POINTS = 16;
    // The points of a box's top face or a cylinder's side.
    constexpr int QUAD_POINTS = 4;
    // A shaded cylinder's points: the side, the top ring and its centre, the bottom ring and its
    // centre.
    constexpr int CYLINDER_TOP_RING = QUAD_POINTS;
    constexpr int CYLINDER_TOP_CENTRE = CYLINDER_TOP_RING + ZONE_RING_POINTS;
    constexpr int CYLINDER_BOTTOM_RING = CYLINDER_TOP_CENTRE + 1;
    constexpr int CYLINDER_BOTTOM_CENTRE = CYLINDER_BOTTOM_RING + ZONE_RING_POINTS;
    constexpr int CYLINDER_POINTS = CYLINDER_BOTTOM_CENTRE + 1;

    // A terrain zone's points: a ring and the centre, one fan triangle a ring point.
    constexpr int TERRAIN_RING_POINTS = 32;
    constexpr int TERRAIN_CENTRE = TERRAIN_RING_POINTS;
    constexpr int TERRAIN_ZONE_VERTICES = TERRAIN_RING_POINTS + 1;
    constexpr int TERRAIN_ZONE_INDICES = 3 * TERRAIN_RING_POINTS;
    // The terrain alpha in the zoomed view.
    constexpr unsigned char TERRAIN_ZOOMED_ALPHA = 0x56;

    // A white vertex colour without its alpha byte; a trade lane band is opaque on its line and
    // transparent at its edges.
    constexpr unsigned long WHITE_RGB = 0x00ffffff;
    constexpr unsigned long OPAQUE_WHITE = 0xff000000 | WHITE_RGB;
} // namespace

// Types and helpers local to this file.
namespace
{
    // The most trade lane segments BuildTradeLanes builds: their 8 vertices each fit the 16-bit
    // indices.
    int const NAV_MAP_MAX_TRADE_LANE_SEGMENTS = 0x2000;
    // The zone outlines' band half width (DrawZoneOutlines).
    float const NAV_MAP_OUTLINE_WIDTH = 0.0024999999441206455f;
    // DrawZoneOutlines draws its triangle list and begins a new one once this many outline
    // points are in it.
    int const NAV_MAP_OUTLINE_BATCH_POINTS = 0x100;
    // The trade lane half width from the zoom.
    float const NAV_MAP_LANE_WIDTH_PER_ZOOM = 0.1315789520740509f;
    float const NAV_MAP_LANE_WIDTH_SCALE = 0.0020000000949949026f;
    float const NAV_MAP_LANE_WIDTH_BASE = 0.003000000026077032f;
    // The terrain texture's scale per zoom.
    float const NAV_MAP_TERRAIN_UV_SCALE = 0.09000000357627869f;
    // The terrain alpha during a transition: 191 / zoom + 64.
    float const NAV_MAP_TERRAIN_ALPHA_SPAN = 191.0f;
    float const NAV_MAP_TERRAIN_ALPHA_BASE = 64.0f;
    // The brightening of a nebula zone's colour.
    float const NAV_MAP_ZONE_COLOUR_BOOST = 1.5f;
    // The hostile / friendly bounds of the zone filter.
    float const NAV_MAP_HOSTILE_FEEL = -0.6000000238418579f;
    float const NAV_MAP_FRIENDLY_FEEL = 0.6000000238418579f;

    // The render-state and texture-stage tables ({state, value} pairs up to a zero state).
    struct NavMapStatePair
    {
        int State;
        int Value;
    };
    NavMapStatePair const NAV_MAP_RS_ON[] = {
        {D3DRS_COLORVERTEX, TRUE}, {D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1}, {0, 0}};
    NavMapStatePair const NAV_MAP_RS_OFF[] = {{D3DRS_COLORVERTEX, FALSE}, {0, 0}};
    NavMapStatePair const NAV_MAP_TSS_TEXTURE[] = {
        {D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_DIFFUSE}, {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE}, {0, 0}};
    NavMapStatePair const NAV_MAP_TSS_DIFFUSE[] = {
        {D3DTSS_COLOROP, D3DTOP_DISABLE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_CURRENT}, {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_CURRENT}, {0, 0}};

    void ApplyRenderStates(NavMapStatePair const* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (NavMapStatePair const* pair = table; pair->State != 0; ++pair)
            pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value);
    }

    void ApplyStageStates(int stage, NavMapStatePair const* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (NavMapStatePair const* pair = table; pair->State != 0; ++pair)
            pipeline->SetTextureStageState(stage, pair->State, pair->Value);
    }

    // Append the two triangles of the quad whose points start at base.
    void AppendQuad(std::vector<unsigned short>& indices, int base)
    {
        for (int const point : {0, 1, 2, 0, 2, 3})
            indices.push_back((unsigned short)(base + point));
    }

    // Append a triangle round the point centre for each of the ringPoints points from ring on.
    void AppendFan(std::vector<unsigned short>& indices, int ring, int ringPoints, int centre)
    {
        for (int fan = 0; fan < ringPoints; ++fan)
        {
            indices.push_back((unsigned short)(ring + fan));
            indices.push_back((unsigned short)(ring + (fan + 1) % ringPoints));
            indices.push_back((unsigned short)centre);
        }
    }

    // The lighting (D3DRS_LIGHTING, 0x89) saver the three pipeline drawers hold on the stack:
    // the old value read, lighting off, the old value put back on every way out.
    class NavMapLightingOff
    {
    public:
        NavMapLightingOff() : m_Pipeline(DALib::g_Pipeline), m_State(D3DRS_LIGHTING), m_Saved(0)
        {
            m_Pipeline->GetRenderState((D3DRENDERSTATETYPE)m_State, &m_Saved);
            m_Pipeline->SetRenderState((D3DRENDERSTATETYPE)m_State, 0);
        }
        ~NavMapLightingOff()
        {
            m_Pipeline->SetRenderState((D3DRENDERSTATETYPE)m_State, m_Saved);
        }

    private:
        NavMapLightingOff(NavMapLightingOff const&) = delete;
        NavMapLightingOff& operator=(NavMapLightingOff const&) = delete;

        IRenderPipeline* m_Pipeline;
        int m_State;
        int m_Saved;
    };

    // The vertex-buffer half the three pipeline drawers share (DrawZoneShading,
    // DrawTerrainPatches, DrawTradeLanes):
    // keep the buffer when nothing was rebuilt and SelectVB takes it; otherwise destroy it,
    // create one for count vertices of fvf, copy desc in (*outOffset zeroed first, then the
    // copy's offset) and select it. False on any failure.
    bool NavMapUploadVertices(bool rebuilt, void** handle, unsigned fvf, int count,
                              RpVertexSrcDesc* desc, unsigned* outOffset)
    {
        IRPVertexBuffer* const vb = g_NavMapVertexBuffer;
        if (!rebuilt && vb->SelectVB(*handle) == 0)
            return true;
        if (*handle != nullptr)
        {
            vb->DestroyVB(handle);
            *handle = nullptr;
        }
        if (vb->CreateVB(fvf, (unsigned)count, handle,
                         0) != 0)
            return false;
        *outOffset = 0;
        if (vb->CopyVertices(*handle, outOffset, desc, 0, (unsigned int)count) != 0)
            return false;
        return vb->SelectVB(*handle) == 0;
    }

    unsigned const NAV_MAP_COLOR_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE;
    unsigned const NAV_MAP_TEXTURE_FVF = NAV_MAP_COLOR_FVF | D3DFVF_TEX1;

    // The source descriptors (all dwords zeroed, then the interleaved flag, the streams and the
    // FVF).
    RpVertexSrcDesc MakeColorDesc(NavMapColorVertex const* source, int count)
    {
        unsigned char const* const vertices = reinterpret_cast<unsigned char const*>(source);
        RpVertexSrcDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.Flags = RP_VERTEX_SRC_INTERLEAVED;
        desc.Position.Base = vertices;
        desc.Position.ByteSize = 3 * sizeof(float);
        desc.Position.Stride = sizeof(NavMapColorVertex);
        desc.Diffuse.Base = vertices + offsetof(NavMapColorVertex, Diffuse);
        desc.Diffuse.ByteSize = sizeof(source->Diffuse);
        desc.Diffuse.Stride = sizeof(NavMapColorVertex);
        desc.SrcFvf = NAV_MAP_COLOR_FVF;
        desc.SrcCount = (unsigned)count;
        return desc;
    }
    RpVertexSrcDesc MakeTexDesc(NavMapTexVertex const* source, int count)
    {
        unsigned char const* const vertices = reinterpret_cast<unsigned char const*>(source);
        RpVertexSrcDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.Flags = RP_VERTEX_SRC_INTERLEAVED;
        desc.Position.Base = vertices;
        desc.Position.ByteSize = 3 * sizeof(float);
        desc.Position.Stride = sizeof(NavMapTexVertex);
        desc.Diffuse.Base = vertices + offsetof(NavMapTexVertex, Diffuse);
        desc.Diffuse.ByteSize = sizeof(source->Diffuse);
        desc.Diffuse.Stride = sizeof(NavMapTexVertex);
        desc.Tex[0].Base = vertices + offsetof(NavMapTexVertex, u);
        desc.Tex[0].ByteSize = 2 * sizeof(float);
        desc.Tex[0].Stride = sizeof(NavMapTexVertex);
        desc.SrcFvf = NAV_MAP_TEXTURE_FVF;
        desc.SrcCount = (unsigned)count;
        return desc;
    }

    // BeginMapLines' line state followed by a triangle list, for the zone outlines
    // (DrawZoneOutlines at the start and after each flush), which bind their modelview
    // themselves.
    void BeginOutlineBatch()
    {
        Win3DDisable(WIN3D_LIGHTING_CAP);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DDisable(WIN3D_TEXTURE2D);
        Win3DEnable(WIN3D_BLEND);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        Win3DBegin(WIN3D_TRIANGLES);
    }

    NavMapTexVertex MakeTexVertex(Vector const& point, unsigned long diffuse, float u, float v)
    {
        return {point.x, point.y, point.z, diffuse, u, v};
    }

    // The colour as a vertex colour, 0xAARRGGBB.
    unsigned long PackVertexColour(ColorRGBA8 const& colour)
    {
        return ((unsigned long)colour.a << 24) | ((unsigned long)colour.r << 16) |
               ((unsigned long)colour.g << 8) | (unsigned long)colour.b;
    }

    // A channel of a nebula's fog colour, brightened, as a byte.
    unsigned char NebulaColourByte(float channel)
    {
        return (unsigned char)(fminf(channel * NAV_MAP_ZONE_COLOUR_BOOST, 1.0f) *
                               NAV_MAP_COLOR_BYTE_SCALE);
    }

    bool IsZoneVisited(Universe::IZone const* zone, unsigned char bit)
    {
        unsigned char const flags = GetPlayerVisitFlags(zone->GetID());
        unsigned char const own = zone->GetVisit();
        return ((flags | own) & bit) != 0;
    }

    bool ShadeZoneQualifies(Universe::IZone const* zone, int population, NavMapFilterMode filterMode,
                            std::vector<unsigned> const& missionZoneIDs, int missionZoneCount)
    {
        if (filterMode == NAV_MAP_FILTER_POLITICAL)
            return population != 0 && !zone->HasPathLabel();
        if (filterMode == NAV_MAP_FILTER_PATROL)
            return population != 0 && zone->HasPathLabel();
        if (filterMode == NAV_MAP_FILTER_MINEABLE)
            return IsZoneVisited(zone, VISIT_ZONE_MINING);
        if (population == 0)
            return false;
        unsigned const id = zone->GetID();
        for (int index = 0; index < missionZoneCount; ++index)
        {
            if (missionZoneIDs[(size_t)index] == id)
                return true;
        }
        return false;
    }

    // The jitter BuildTerrainPatches gives a terrain point unless the zone is an exclusion zone:
    // from v = x truncated, x += ((v & 0xff) - 0x80) << 5 and
    // y += ((v >> 3) & 0x1fe0) - 0x1000 (arithmetic shift).
    void JitterTerrainPoint(Vector& point)
    {
        int const whole = (int)point.x;
        int const jitterX = ((whole & 0xff) - 0x80) << 5;
        int const jitterY = ((whole >> 3) & 0x1fe0) - 0x1000;
        point.x += (float)jitterX;
        point.y += (float)jitterY;
    }

    // A zone's transform as BuildTerrainPatches / BuildZoneShading use it: GetTransform with the
    // position's x / z scaled by systemScale and its y zeroed.
    Transform ZoneMapTransform(Universe::IZone const* zone, float systemScale)
    {
        Transform xform = zone->GetTransform();
        xform.translation *= systemScale;
        xform.translation.y = 0.0f;
        return xform;
    }

    // pointCount points round an ellipsoid zone's outline: the surface distance along the
    // direction (sin, 0, cos) of each angle, times systemScale, about the zone's scaled position.
    // JitterTerrainPoint takes single units of x, so radius stays unrounded.
    void EllipsoidRingPoints(Universe::IZone const* zone, float systemScale,
                             Transform const& xform, int pointCount, Vector* outPoints)
    {
        float const step = TWO_PI_FLOAT / (float)pointCount;
        float angle = 0.0f;
        for (int index = 0; index < pointCount; ++index)
        {
            Vector const direction = {sinf(angle), 0.0f, cosf(angle)};
            double const radius = (double)zone->GetRadiusAlong(direction) * systemScale;
            outPoints[index] = {(float)(direction.x * radius + xform.translation.x),
                                xform.translation.y,
                                (float)(direction.z * radius + xform.translation.z)};
            angle += step;
        }
    }

    // The population's feeling towards the player, weighted. 0 without a population.
    float PopulationFeel(Universe::IZone const* zone, int population, int playerVibe)
    {
        float weightedFeel = 0.0f;
        float totalWeight = 0.0f;
        if (population > 0)
        {
            for (int index = 0; index < population; ++index)
            {
                unsigned group = 0;
                float weight = 0.0f;
                if (!zone->GetPopulationEntry(index, group, weight))
                    continue;
                float feel = 0.0f;
                if (Reputation::Vibe::GetGroupFeelingsTowards(playerVibe, group, feel) != VIBE_RESULT_OK)
                    continue;
                weightedFeel += feel * weight;
                totalWeight += weight;
            }
            if (totalWeight == 0.0f)
                totalWeight = 1.0f;
        }
        else
        {
            totalWeight = 1.0f;
        }
        return weightedFeel / totalWeight;
    }

    // Whether the political and patrol modes show a zone with this feeling: they keep only the
    // zone filter's band -- NAV_MAP_ZONE_FILTER_NEUTRAL: neither hostile nor friendly;
    // NAV_MAP_ZONE_FILTER_HOSTILE: at or below -0.6; NAV_MAP_ZONE_FILTER_FRIENDLY: at or above
    // 0.6. The other modes show every zone. Decomp-only: without g_NavMapZoneBandFilter every
    // zone stays.
    bool IsInZoneFilterBand(float feel)
    {
        NavMapFilterMode const mode = g_NavMapFilterMode;
        if (!g_NavMapZoneBandFilter ||
            (mode != NAV_MAP_FILTER_POLITICAL && mode != NAV_MAP_FILTER_PATROL))
            return true;
        switch (g_NavMapZoneFilter)
        {
        case NAV_MAP_ZONE_FILTER_NEUTRAL:
            return feel > NAV_MAP_HOSTILE_FEEL && feel < NAV_MAP_FRIENDLY_FEEL;
        case NAV_MAP_ZONE_FILTER_HOSTILE:
            return feel <= NAV_MAP_HOSTILE_FEEL;
        case NAV_MAP_ZONE_FILTER_FRIENDLY:
            return feel >= NAV_MAP_FRIENDLY_FEEL;
        default:
            return true;
        }
    }

    // pointCount points round a sphere's equator (the local XZ plane). JitterTerrainPoint takes
    // single units of x, so the sines and cosines stay unrounded.
    void SphereRingPoints(Transform const& xform, float radius, int pointCount, Vector* outPoints)
    {
        float const step = TWO_PI_FLOAT / (float)pointCount;
        float angle = 0.0f;
        for (int index = 0; index < pointCount; ++index)
        {
            float const localX = (float)(sin((double)angle) * radius);
            float const localZ = (float)(cos((double)angle) * radius);
            outPoints[index] = TransformPoint(xform, {localX, 0.0f, localZ});
            angle += step;
        }
    }

    // The four top corners of a box with these half extents.
    void BoxTopPoints(Transform const& xform, Vector const& half, Vector* outPoints)
    {
        outPoints[0] = TransformPoint(xform, {half.x, half.y, half.z});
        outPoints[1] = TransformPoint(xform, {-half.x, half.y, half.z});
        outPoints[2] = TransformPoint(xform, {-half.x, half.y, -half.z});
        outPoints[3] = TransformPoint(xform, {half.x, half.y, -half.z});
    }

    // A cylinder's side, the rectangle through its axis.
    void CylinderSidePoints(Transform const& xform, float radius, float halfLen, Vector* outPoints)
    {
        outPoints[0] = TransformPoint(xform, {radius, halfLen, 0.0f});
        outPoints[1] = TransformPoint(xform, {-radius, halfLen, 0.0f});
        outPoints[2] = TransformPoint(xform, {-radius, -halfLen, 0.0f});
        outPoints[3] = TransformPoint(xform, {radius, -halfLen, 0.0f});
    }

    // A cylinder's CYLINDER_POINTS points: its side and both caps as rings with their centres.
    // The rings lie flat on the map, whatever the cylinder's rotation.
    void CylinderPoints(Transform const& xform, float radius, float halfLen, Vector* outPoints)
    {
        CylinderSidePoints(xform, radius, halfLen, outPoints);

        Vector const top = TransformPoint(xform, {0.0f, halfLen, 0.0f});
        Vector const bottom = TransformPoint(xform, {0.0f, -halfLen, 0.0f});
        float const step = TWO_PI_FLOAT / (float)ZONE_RING_POINTS;
        for (int index = 0; index < ZONE_RING_POINTS; ++index)
        {
            float const angle = (float)index * step;
            Vector const offset = {sinf(angle) * radius, 0.0f, cosf(angle) * radius};
            outPoints[CYLINDER_TOP_RING + index] = top + offset;
            outPoints[CYLINDER_BOTTOM_RING + index] = bottom + offset;
        }
        outPoints[CYLINDER_TOP_CENTRE] = top;
        outPoints[CYLINDER_BOTTOM_CENTRE] = bottom;
    }

    // The outline points of a zone in map units. Returns their count, 0 for a shape without an
    // outline.
    int ZoneOutlinePoints(Universe::IZone const* zone, float systemScale, Vector* outPoints)
    {
        Vector const size = zone->GetSize() * systemScale;
        Transform const xform = ZoneMapTransform(zone, systemScale);
        switch (zone->GetShape())
        {
        case Universe::ZONE_SHAPE_SPHERE:
            SphereRingPoints(xform, size.x, ZONE_RING_POINTS, outPoints);
            return ZONE_RING_POINTS;
        case Universe::ZONE_SHAPE_ELLIPSOID:
            EllipsoidRingPoints(zone, systemScale, xform, ZONE_RING_POINTS, outPoints);
            return ZONE_RING_POINTS;
        case Universe::ZONE_SHAPE_BOX:
            BoxTopPoints(xform, size * 0.5f, outPoints);
            return QUAD_POINTS;
        case Universe::ZONE_SHAPE_CYLINDER:
            CylinderSidePoints(xform, size.x, size.y * 0.5f, outPoints);
            return QUAD_POINTS;
        default:
            // Ring, mesh and invalid zones have no outline.
            return 0;
        }
    }

    // The terrain texture by the first property bit, TERRAIN_SHAPE_NONE for a zone without
    // terrain.
    CNNNavMap::TerrainShape TerrainShapeOf(unsigned long properties)
    {
        if ((properties & Universe::ZONE_PROP_ROCK) != 0)
            return CNNNavMap::TERRAIN_SHAPE_ASTEROIDS;
        if ((properties & Universe::ZONE_PROP_DEBRIS) != 0)
            return CNNNavMap::TERRAIN_SHAPE_DEBRIS;
        if ((properties & Universe::ZONE_PROP_ICE) != 0)
            return CNNNavMap::TERRAIN_SHAPE_ICE;
        if ((properties & Universe::ZONE_PROP_LAVA) != 0)
            return CNNNavMap::TERRAIN_SHAPE_LAVA;
        if ((properties & Universe::ZONE_PROP_NOMAD_ASTEROIDS) != 0)
            return CNNNavMap::TERRAIN_SHAPE_NOMAD_ASTEROIDS;
        if ((properties & Universe::ZONE_PROP_CRYSTAL) != 0)
            return CNNNavMap::TERRAIN_SHAPE_ICE_SECOND;
        if ((properties & Universe::ZONE_PROP_MINES) != 0)
            return CNNNavMap::TERRAIN_SHAPE_MINES;
        if ((properties & Universe::ZONE_PROP_BADLANDS) != 0)
            return CNNNavMap::TERRAIN_SHAPE_BADLANDS;
        if ((properties & Universe::ZONE_PROP_NEBULA) != 0)
            return CNNNavMap::TERRAIN_SHAPE_DUST_CLOUD;
        return CNNNavMap::TERRAIN_SHAPE_NONE;
    }
} // namespace

// ----------------------------------------------------------------------------------------
// The zone shading
// ----------------------------------------------------------------------------------------

// Draw the active filter's shading as one untextured triangle list.
// Retail: 0x0049dcc0
void CNNNavMap::DrawZoneShading()
{
    // Only in the political, patrol, mission and mineable modes.
    NavMapFilterMode const mode = g_NavMapFilterMode;
    if (mode != NAV_MAP_FILTER_POLITICAL && mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_MISSION && mode != NAV_MAP_FILTER_MINEABLE)
        return;
    bool const rebuilt = BuildZoneShading();
    int const vertexCount = (int)m_ShadeVertices.size();
    if (vertexCount == 0)
        return;

    // The modelview at the zone depth, the line state.
    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    // The pipeline states, both stages on diffuse.
    ApplyRenderStates(NAV_MAP_RS_ON);
    ApplyStageStates(0, NAV_MAP_TSS_DIFFUSE);
    ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
    NavMapLightingOff lightingOff;

    // The vertices into their buffer.
    RpVertexSrcDesc desc = MakeColorDesc(m_ShadeVertices.data(), vertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[NAV_MAP_BUFFER_SHADE], NAV_MAP_COLOR_FVF, vertexCount, &desc,
                              &m_ShadeVBOffset))
        return;

    // The indices, then the triangle list.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                         &indexOffset, m_ShadeIndices.data(),
                                         (unsigned)m_ShadeIndices.size()) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                      m_ShadeVBOffset, 0, 0) != 0)
        return;
    g_NavMapDraw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)vertexCount, indexOffset,
                                       (unsigned)m_ShadeIndices.size());

    // The off state table, twice.
    ApplyRenderStates(NAV_MAP_RS_OFF);
    ApplyRenderStates(NAV_MAP_RS_OFF);
}

bool CNNNavMap::IsZoneShadingCurrent()
{
    if (!(m_PanOffset.x == m_ShadeCachePan.x && m_PanOffset.y == m_ShadeCachePan.y &&
          m_PanOffset.z == m_ShadeCachePan.z && m_ShadeCacheZoom == m_ZoomScale &&
          m_ShadeCacheSystem == m_CurrentSystem->GetID() &&
          m_ShadeCacheZoneFilter == g_NavMapZoneFilter && m_ShadeCacheFilterMode == g_NavMapFilterMode))
        return false;

    m_ShadeRecheckTimer += (float)GetClientFrameTimeCapped();
    if (m_ShadeRecheckTimer < ZONE_RECHECK_SECONDS)
        return true;
    m_ShadeRecheckTimer -= ZONE_RECHECK_SECONDS;
    int const missionZoneCount = (int)m_MissionZoneIDs.size();
    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones();
    int count = 0;
    for (Universe::SystemZone const& systemZone : *zones)
    {
        Universe::IZone const* const zone = systemZone.Zone;
        int const population = zone->GetPopulationCount();
        if (!ShadeZoneQualifies(zone, population, g_NavMapFilterMode, m_MissionZoneIDs,
                                missionZoneCount))
            continue;
        if (m_DebugShowAll || IsZoneVisited(zone, VISIT_SHOWN))
            ++count;
    }
    if (count == m_ShadeZoneCount)
        return true;
    m_ShadeZoneCount = count;
    return false;
}

void CNNNavMap::AppendShadeTriangles(int pointCount, unsigned shape)
{
    int const base = (int)m_ShadeVertices.size();
    if (pointCount == QUAD_POINTS)
    {
        AppendQuad(m_ShadeIndices, base);
    }
    else if (shape == Universe::ZONE_SHAPE_CYLINDER)
    {
        AppendQuad(m_ShadeIndices, base);
        AppendFan(m_ShadeIndices, base + CYLINDER_TOP_RING, ZONE_RING_POINTS,
                  base + CYLINDER_TOP_CENTRE);
        AppendFan(m_ShadeIndices, base + CYLINDER_BOTTOM_RING, ZONE_RING_POINTS,
                  base + CYLINDER_BOTTOM_CENTRE);
    }
    else
    {
        AppendFan(m_ShadeIndices, base, pointCount - 1, base + pointCount - 1);
    }
}

// Cache the projected shapes by view and filter, checking the qualifying zone count once a second.
// Retail: 0x0049c740
bool CNNNavMap::BuildZoneShading()
{
    int const missionZoneCount = (int)m_MissionZoneIDs.size();
    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones();

    if (IsZoneShadingCurrent())
        return false;

    // The view it is built for.
    m_ShadeCachePan = m_PanOffset;
    m_ShadeCacheZoom = m_ZoomScale;
    m_ShadeCacheSystem = m_CurrentSystem->GetID();
    m_ShadeCacheZoneFilter = g_NavMapZoneFilter;
    m_ShadeCacheFilterMode = g_NavMapFilterMode;
    m_ShadeVertices.clear();
    m_ShadeIndices.clear();
    int const playerVibe = GetPlayerRepVibe();

    for (Universe::SystemZone const& systemZone : *zones)
    {
        Universe::IZone const* const zone = systemZone.Zone;
        int const population = zone->GetPopulationCount();
        if (!ShadeZoneQualifies(zone, population, g_NavMapFilterMode, m_MissionZoneIDs,
                                missionZoneCount))
            continue;
        if (!m_DebugShowAll && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        float const feel = PopulationFeel(zone, population, playerVibe);
        if (!IsInZoneFilterBand(feel))
            continue;

        // The colour by feeling (amber in the mineable mode), at half alpha outside
        // the political and patrol modes.
        NavMapFilterMode const mode = g_NavMapFilterMode;
        ColorRGBA8 colour = {0, 0, 0, 0};
        NNReputationColor(&colour, feel);
        if (mode == NAV_MAP_FILTER_MINEABLE)
            colour = g_NNPaletteAmber;
        if (mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_POLITICAL)
            colour.a = (unsigned char)(colour.a / 2);

        // The zone's size and transform in map units, its shape.
        Vector const size = zone->GetSize() * m_SystemScale;
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        unsigned const shape = zone->GetShape();

        Vector points[CYLINDER_POINTS];
        int pointCount = 0;
        if (shape == Universe::ZONE_SHAPE_SPHERE)
        {
            // Sphere: the points round its equator, the centre.
            SphereRingPoints(xform, size.x, ZONE_RING_POINTS, points);
            points[ZONE_RING_POINTS] = xform.translation;
            pointCount = ZONE_RING_POINTS + 1;
        }
        else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
        {
            // Ellipsoid: 16 points of the ellipsoid's outline, the centre.
            EllipsoidRingPoints(zone, m_SystemScale, xform, ZONE_RING_POINTS, points);
            points[ZONE_RING_POINTS] = xform.translation;
            pointCount = ZONE_RING_POINTS + 1;
        }
        else if (shape == Universe::ZONE_SHAPE_BOX)
        {
            BoxTopPoints(xform, size * 0.5f, points);
            pointCount = QUAD_POINTS;
        }
        else if (shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            // Cylinder: its side and both caps. In the zoomed view (or a transition) the radius
            // shrinks with the zoom.
            float radius = size.x;
            if (m_Transition || m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
                radius /= 2.0f * (m_ZoomScale - 1.0f) * NAV_MAP_LANE_WIDTH_PER_ZOOM + 1.0f;
            CylinderPoints(xform, radius, size.y * 0.5f, points);
            pointCount = CYLINDER_POINTS;
        }
        else
        {
            continue;
        }

        // To the map frame.
        for (int index = 0; index < pointCount; ++index)
            points[index] = FramePoint(points[index]);

        // A full vertex buffer ends the build.
        unsigned long const argb = PackVertexColour(colour);
        if ((int)m_ShadeVertices.size() + pointCount >= SHADE_VERTEX_CAPACITY)
            return true;
        AppendShadeTriangles(pointCount, shape);
        for (int index = 0; index < pointCount; ++index)
            m_ShadeVertices.push_back({points[index].x, points[index].y, points[index].z, argb});
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The terrain patches
// ----------------------------------------------------------------------------------------

// Draw one indexed triangle list per terrain patch with its own texture.
// Retail: 0x0049c260
void CNNNavMap::DrawTerrainPatches()
{
    bool const rebuilt = BuildTerrainPatches();
    int const vertexCount = (int)m_TerrainVertices.size();
    if (vertexCount == 0)
        return;

    // The modelview at the zone depth; depth test and culling off,
    // blending on (lighting and texturing are left as they are).
    BindMapModelview(this, NAV_MAP_ZONE_DEPTH);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    ApplyRenderStates(NAV_MAP_RS_ON);
    NavMapLightingOff lightingOff;

    // The vertices into their buffer.
    RpVertexSrcDesc desc = MakeTexDesc(m_TerrainVertices.data(), vertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[NAV_MAP_BUFFER_TERRAIN], NAV_MAP_TEXTURE_FVF, vertexCount, &desc,
                              &m_TerrainVBOffset))
        return;

    // The indices.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                         &indexOffset, m_TerrainIndices.data(),
                                         (unsigned)m_TerrainIndices.size()) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                      m_TerrainVBOffset, 0, 0) != 0)
        return;

    // One draw per patch with its terrain texture on stage 0.
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    for (int patch = 0; patch < m_TerrainPatchCount; ++patch)
    {
        pipeline->SetTextureStageTexture(
            0, (m_TerrainShapes[m_TerrainPatchShape[patch]])->GetGPUHandle(0));
        pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        ApplyStageStates(0, NAV_MAP_TSS_TEXTURE);
        ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
        g_NavMapDraw->DrawIndexedPrimitive(
            D3DPT_TRIANGLELIST, (unsigned)m_TerrainMinIndex[patch],
            (unsigned)m_TerrainNumVertices[patch],
            (unsigned)m_TerrainStartIndex[patch] + indexOffset,
            (unsigned)m_TerrainPatchIndexCount[patch]);
    }

    // The texture off, the off state table.
    pipeline->SetTextureStageTexture(0, nullptr);
    ApplyRenderStates(NAV_MAP_RS_OFF);
}

bool CNNNavMap::IsTerrainCurrent()
{
    if (!(m_PanOffset.x == m_TerrainCachePan.x && m_PanOffset.y == m_TerrainCachePan.y &&
          m_PanOffset.z == m_TerrainCachePan.z && m_TerrainCacheZoom == m_ZoomScale &&
          m_TerrainCacheSystem == m_CurrentSystem->GetID()))
        return false;

    m_TerrainRecheckTimer += (float)GetClientFrameTimeCapped();
    if (m_TerrainRecheckTimer < ZONE_RECHECK_SECONDS)
        return true;
    m_TerrainRecheckTimer -= ZONE_RECHECK_SECONDS;
    int const zoneCount = (int)m_MapZones.size();
    int count = 0;
    for (int index = 0; index < zoneCount; ++index)
    {
        Universe::IZone const* const zone = m_MapZones[(size_t)index];
        if ((zone->GetProperties() & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0)
            continue;
        if (m_DebugShowAll || IsZoneVisited(zone, VISIT_SHOWN))
            ++count;
    }
    if (count == m_TerrainZoneCount)
        return true;
    m_TerrainZoneCount = count;
    return false;
}

// Group consecutive zones by texture and keep exclusion zones black with smooth edges.
// Retail: 0x0049b600
bool CNNNavMap::BuildTerrainPatches()
{
    int const zoneCount = (int)m_MapZones.size();

    if (IsTerrainCurrent())
        return false;

    // The view it is built for, everything emptied.
    m_TerrainCachePan = m_PanOffset;
    m_TerrainCacheZoom = m_ZoomScale;
    m_TerrainCacheSystem = m_CurrentSystem->GetID();
    m_TerrainVertices.clear();
    m_TerrainIndices.clear();
    m_TerrainPatchCount = 0;
    TerrainShape previousShape = TERRAIN_SHAPE_NONE;

    for (int zoneIndex = 0; zoneIndex < zoneCount; ++zoneIndex)
    {
        Universe::IZone const* const zone = m_MapZones[(size_t)zoneIndex];
        unsigned long const properties = zone->GetProperties();
        if ((properties & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0)
            continue;
        if (!m_DebugShowAll && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        // White, a nebula zone in its fog colour, brightened by 1.5.
        TerrainShape shape = TerrainShapeOf(properties);
        bool noJitter = false;
        ColorRGBA8 colour = {0xff, 0xff, 0xff, 0xff};
        if (shape == TERRAIN_SHAPE_DUST_CLOUD)
        {
            Vector const& fog = zone->GetFogColor();
            colour.r = NebulaColourByte(fog.x);
            colour.g = NebulaColourByte(fog.y);
            colour.b = NebulaColourByte(fog.z);
        }

        // Exclusion zones are black dust clouds, unjittered; no texture
        // at all (or a missing shape) is no patch.
        if ((properties & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0)
        {
            colour = {0x00, 0x00, 0x00, 0xff};
            shape = TERRAIN_SHAPE_DUST_CLOUD;
            noJitter = true;
        }
        else if (shape == TERRAIN_SHAPE_NONE)
        {
            continue;
        }
        if (m_TerrainShapes[shape] == nullptr)
            continue;

        // Zones past the vertex, index or patch limit are not drawn.
        int const base = (int)m_TerrainVertices.size();
        int const startIndex = (int)m_TerrainIndices.size();
        if (base + TERRAIN_ZONE_VERTICES > TERRAIN_VERTEX_CAPACITY ||
            startIndex + TERRAIN_ZONE_INDICES > TERRAIN_INDEX_CAPACITY ||
            (shape != previousShape && m_TerrainPatchCount == TERRAIN_PATCHES))
            break;

        // Opaque, fading with the zoom during a transition, faint in
        // the zoomed view.
        if (m_Transition)
            colour.a = (unsigned char)(NAV_MAP_TERRAIN_ALPHA_SPAN / m_ZoomScale +
                                       NAV_MAP_TERRAIN_ALPHA_BASE);
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            colour.a = TERRAIN_ZOOMED_ALPHA;

        // A texture change opens a new patch.
        if (shape != previousShape)
        {
            int const patch = m_TerrainPatchCount;
            m_TerrainMinIndex[patch] = base;
            m_TerrainPatchShape[patch] = shape;
            m_TerrainNumVertices[patch] = 0;
            m_TerrainStartIndex[patch] = startIndex;
            m_TerrainPatchIndexCount[patch] = 0;
            previousShape = shape;
            m_TerrainPatchCount = patch + 1;
        }

        // The zone in map units, a ring of 32 points and the centre; spheres and ellipsoids
        // only.
        Vector const size = zone->GetSize() * m_SystemScale;
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        unsigned const zoneShape = zone->GetShape();
        Vector points[TERRAIN_ZONE_VERTICES];
        if (zoneShape == Universe::ZONE_SHAPE_SPHERE)
            SphereRingPoints(xform, size.x, TERRAIN_RING_POINTS, points);
        else if (zoneShape == Universe::ZONE_SHAPE_ELLIPSOID)
            EllipsoidRingPoints(zone, m_SystemScale, xform, TERRAIN_RING_POINTS, points);
        else
            continue;
        points[TERRAIN_CENTRE] = xform.translation;

        // Jittered, then to the map frame.
        for (Vector& point : points)
        {
            if (!noJitter)
                JitterTerrainPoint(point);
            point = FramePoint(point);
        }

        // The vertices -- the texture spans 1 / (zoom * 0.09) map
        // units round the centre.
        m_TerrainNumVertices[m_TerrainPatchCount - 1] += TERRAIN_ZONE_VERTICES;
        unsigned long const argb = PackVertexColour(colour);
        float const uvScale = 1.0f / (m_ZoomScale * NAV_MAP_TERRAIN_UV_SCALE);
        Vector const& centre = points[TERRAIN_CENTRE];
        for (Vector const& point : points)
            m_TerrainVertices.push_back(MakeTexVertex(point, argb,
                                                      (point.x - centre.x) * uvScale + 0.5f,
                                                      (point.y - centre.y) * uvScale + 0.5f));

        // A triangle per ring point round the centre.
        m_TerrainPatchIndexCount[m_TerrainPatchCount - 1] += TERRAIN_ZONE_INDICES;
        AppendFan(m_TerrainIndices, base, TERRAIN_RING_POINTS, base + TERRAIN_CENTRE);
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The trade lanes
// ----------------------------------------------------------------------------------------

// Advance at most one texture frame per draw, independently of the lane geometry cache.
// Retail: 0x004992b0
void CNNNavMap::DrawTradeLanes()
{
    if (!g_NavMapDrawTradeLanes)
        return;

    // The animation frame, one step per g_NavMapTradeLaneFrameSeconds (1/15 s).
    m_TradeLaneFrameTimer += (float)GetClientFrameTimeCapped();
    if (m_TradeLaneFrameTimer > g_NavMapTradeLaneFrameSeconds)
    {
        m_TradeLaneFrameTimer -= g_NavMapTradeLaneFrameSeconds;
        int const frame = m_TradeLaneFrame + 1;
        m_TradeLaneFrame = frame;
        if (frame >= TRADE_LANE_FRAMES)
            m_TradeLaneFrame = 0;
    }

    bool const rebuilt = BuildTradeLanes();
    int const vertexCount = (int)m_TradeLaneVertices.size();
    if (vertexCount == 0)
        return;

    // The modelview at the zone depth, the line state.
    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    // The frame's texture on stage 0, the stage and render tables.
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    pipeline->SetTextureStageTexture(0, m_TradeLaneShapes[m_TradeLaneFrame]->GetGPUHandle(0));
    pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    ApplyStageStates(0, NAV_MAP_TSS_TEXTURE);
    ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
    ApplyRenderStates(NAV_MAP_RS_ON);
    NavMapLightingOff lightingOff;

    // The vertices into their buffer.
    RpVertexSrcDesc desc = MakeTexDesc(m_TradeLaneVertices.data(), vertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[NAV_MAP_BUFFER_TRADE_LANE], NAV_MAP_TEXTURE_FVF, vertexCount,
                              &desc, &m_TradeLaneVBOffset))
        return;

    // The indices, the triangle list.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                         &indexOffset, m_TradeLaneIndices.data(),
                                         (unsigned)m_TradeLaneIndices.size()) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                      m_TradeLaneVBOffset, 0, 0) != 0)
        return;
    g_NavMapDraw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)vertexCount, indexOffset,
                                       (unsigned)m_TradeLaneIndices.size());

    // The texture off, the off state table.
    pipeline->SetTextureStageTexture(0, nullptr);
    ApplyRenderStates(NAV_MAP_RS_OFF);
}

// Rebuild the lane bands only when the view, system or segment count changes.
// Retail: 0x00498bd0
bool CNNNavMap::BuildTradeLanes()
{
    // Rebuilt only when the pan, zoom, system or segment count changed. The 16-bit indices
    // reach 8192 segments.
    int segmentCount = (int)m_LaneSegments.size();
    if (segmentCount > NAV_MAP_MAX_TRADE_LANE_SEGMENTS)
        segmentCount = NAV_MAP_MAX_TRADE_LANE_SEGMENTS;
    if (m_PanOffset.x == m_TradeLaneCachePan.x && m_PanOffset.y == m_TradeLaneCachePan.y &&
        m_PanOffset.z == m_TradeLaneCachePan.z && m_TradeLaneCacheZoom == m_ZoomScale &&
        m_TradeLaneCacheSystem == m_CurrentSystem->GetID() && m_TradeLaneCacheSegments == segmentCount)
        return false;

    // The view it is built for, everything emptied.
    m_TradeLaneCachePan = m_PanOffset;
    m_TradeLaneCacheZoom = m_ZoomScale;
    m_TradeLaneCacheSystem = m_CurrentSystem->GetID();
    m_TradeLaneCacheSegments = segmentCount;
    m_TradeLaneVertices.clear();
    m_TradeLaneIndices.clear();

    // The band's half width from the zoom.
    float const halfWidth =
        (m_ZoomScale - 1.0f) * NAV_MAP_LANE_WIDTH_PER_ZOOM * NAV_MAP_LANE_WIDTH_SCALE +
        NAV_MAP_LANE_WIDTH_BASE;
    for (int segment = 0; segment < segmentCount; ++segment)
    {
        // Both ends to the map frame.
        NavMapSegment const& lane = m_LaneSegments[(size_t)segment];
        Vector const from = FramePoint(lane.Start);
        Vector const to = FramePoint(lane.End);

        // Four triangles form a quad on each side of the line.
        int const base = (int)m_TradeLaneVertices.size();
        for (int const point : {0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5})
            m_TradeLaneIndices.push_back((unsigned short)(base + point));

        // The eight vertices -- on the line opaque at u 0.5, at the
        // edges transparent at u 1; v 0 at From, 1 at To.
        Vector const side = NavMapBandSide(from, to, halfWidth);
        NavMapTexVertex const band[] = {
            MakeTexVertex(from, OPAQUE_WHITE, 0.5f, 0.0f),
            MakeTexVertex(from + side, WHITE_RGB, 1.0f, 0.0f),
            MakeTexVertex(to, OPAQUE_WHITE, 0.5f, 1.0f),
            MakeTexVertex(to + side, WHITE_RGB, 1.0f, 1.0f),
            MakeTexVertex(from, OPAQUE_WHITE, 0.5f, 0.0f),
            MakeTexVertex(from - side, WHITE_RGB, 1.0f, 0.0f),
            MakeTexVertex(to, OPAQUE_WHITE, 0.5f, 1.0f),
            MakeTexVertex(to - side, WHITE_RGB, 1.0f, 1.0f)};
        m_TradeLaneVertices.insert(m_TradeLaneVertices.end(), std::begin(band), std::end(band));
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The zone outlines
// ----------------------------------------------------------------------------------------

// Draw the developer overlay as red outlines, flushing after at least 256 points.
// Retail: 0x0049aa30
void CNNNavMap::DrawZoneOutlines()
{
    // Nothing unless m_DrawZoneOutlines, which the constructor takes from the freelancer.ini
    // [Developer] switch nav_map_zone_outlines. The original only ever stores zero to it.
    if (!m_DrawZoneOutlines)
        return;

    // Model-view transform with the map rotation moved to the zone depth and bound as it is (no
    // TransformPoint, unlike BindMapModelview), the line state, one triangle list.
    Vector const depth = {0.0f, 0.0f, NAV_MAP_ZONE_DEPTH};
    Transform model;
    model.rotation = m_MapRotation;
    model.translation = depth;
    Win3DBindModelview(nullptr, &model);
    BeginOutlineBatch();

    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones();
    int batchPoints = 0;
    for (Universe::SystemZone const& systemZone : *zones)
    {
        Universe::IZone const* const zone = systemZone.Zone;

        Vector points[ZONE_RING_POINTS];
        int const pointCount = ZoneOutlinePoints(zone, m_SystemScale, points);
        if (pointCount != 0)
        {
            // To the map frame, then a closed loop of red bands (opaque on the line, fading
            // to transparent at the edges).
            for (int index = 0; index < pointCount; ++index)
                points[index] = FramePoint(points[index]);
            ColorRGBA8 const centre = {0xff, 0x00, 0x00, 0xff};
            ColorRGBA8 const edge = {0x1f, 0x00, 0x00, 0x00};
            for (int index = 0; index < pointCount; ++index)
                NavMapDrawBand(points[index], points[(index + 1) % pointCount], centre, edge,
                               NAV_MAP_OUTLINE_WIDTH);
            batchPoints += pointCount;
        }

        // Every 256 points the list is drawn and a new one begun under the same state (the
        // modelview stays bound).
        if (batchPoints >= NAV_MAP_OUTLINE_BATCH_POINTS)
        {
            batchPoints = 0;
            Win3DEnd();
            BeginOutlineBatch();
        }
    }

    Win3DEnd();
}
