// The zones of the navigation map: the shading, the terrain, the trade lanes and the outlines. The
// first three are built into vertex buffers when the view changes.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NNNavMapInternal.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Core/PlayerReputation.h"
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
#include "Render/RenderPipeline.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // Selects the index buffer that all drawers share.
    constexpr intptr_t SCRATCH_INDEX_BUFFER = -1;

    constexpr int ZONE_RING_POINTS = 16;
    constexpr int QUAD_POINTS = 4;
    // The points of a shaded cylinder: its side, then each ring with its centre.
    constexpr int CYLINDER_TOP_RING = QUAD_POINTS;
    constexpr int CYLINDER_TOP_CENTRE = CYLINDER_TOP_RING + ZONE_RING_POINTS;
    constexpr int CYLINDER_BOTTOM_RING = CYLINDER_TOP_CENTRE + 1;
    constexpr int CYLINDER_BOTTOM_CENTRE = CYLINDER_BOTTOM_RING + ZONE_RING_POINTS;
    constexpr int CYLINDER_POINTS = CYLINDER_BOTTOM_CENTRE + 1;

    // The points of a terrain zone: a ring and its centre.
    constexpr int TERRAIN_RING_POINTS = 32;
    constexpr int TERRAIN_CENTRE = TERRAIN_RING_POINTS;
    constexpr int TERRAIN_ZONE_VERTICES = TERRAIN_RING_POINTS + 1;
    constexpr int TERRAIN_ZONE_INDICES = 3 * TERRAIN_RING_POINTS;
    constexpr unsigned char TERRAIN_ZOOMED_ALPHA = 0x56;

    constexpr unsigned long WHITE_RGB = 0x00ffffff;
    constexpr unsigned long OPAQUE_WHITE = 0xff000000 | WHITE_RGB;
} // namespace

namespace
{
    // Each segment has 8 vertices, whose indices must fit in 16 bits.
    const int NAV_MAP_MAX_TRADE_LANE_SEGMENTS = 0x2000;
    // Half the width of an outline.
    const float NAV_MAP_OUTLINE_WIDTH = 0.0024999999441206455f;
    // The outlines are drawn in parts of this many points.
    const int NAV_MAP_OUTLINE_BATCH_POINTS = 0x100;
    // Half the width of a trade lane depends on the zoom.
    const float NAV_MAP_LANE_WIDTH_PER_ZOOM = 0.1315789520740509f;
    const float NAV_MAP_LANE_WIDTH_SCALE = 0.0020000000949949026f;
    const float NAV_MAP_LANE_WIDTH_BASE = 0.003000000026077032f;
    // Repeats of the terrain texture per unit of zoom.
    const float NAV_MAP_TERRAIN_UV_SCALE = 0.09000000357627869f;
    // The alpha of the terrain during a zoom is SPAN / zoom + BASE.
    const float NAV_MAP_TERRAIN_ALPHA_SPAN = 191.0f;
    const float NAV_MAP_TERRAIN_ALPHA_BASE = 64.0f;
    // The colour of a nebula is brightened by this.
    const float NAV_MAP_ZONE_COLOUR_BOOST = 1.5f;
    // The reputation from which a zone counts as hostile or friendly.
    const float NAV_MAP_HOSTILE_FEEL = -0.6000000238418579f;
    const float NAV_MAP_FRIENDLY_FEEL = 0.6000000238418579f;

    // Render and texture stage states, ended by a state of 0.
    struct NavMapStatePair
    {
        int State;
        int Value;
    };
    const NavMapStatePair NAV_MAP_RS_ON[] = {
        {D3DRS_COLORVERTEX, TRUE}, {D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1}, {0, 0}};
    const NavMapStatePair NAV_MAP_RS_OFF[] = {{D3DRS_COLORVERTEX, FALSE}, {0, 0}};
    const NavMapStatePair NAV_MAP_TSS_TEXTURE[] = {
        {D3DTSS_COLOROP, D3DTOP_MODULATE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_DIFFUSE}, {D3DTSS_ALPHAOP, D3DTOP_MODULATE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_DIFFUSE}, {0, 0}};
    const NavMapStatePair NAV_MAP_TSS_DIFFUSE[] = {
        {D3DTSS_COLOROP, D3DTOP_DISABLE}, {D3DTSS_COLORARG1, D3DTA_TEXTURE},
        {D3DTSS_COLORARG2, D3DTA_CURRENT}, {D3DTSS_ALPHAOP, D3DTOP_DISABLE},
        {D3DTSS_ALPHAARG1, D3DTA_TEXTURE}, {D3DTSS_ALPHAARG2, D3DTA_CURRENT}, {0, 0}};

    void ApplyRenderStates(const NavMapStatePair* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (const NavMapStatePair* pair = table; pair->State != 0; ++pair)
            pipeline->SetRenderState((D3DRENDERSTATETYPE)pair->State, pair->Value);
    }

    void ApplyStageStates(int stage, const NavMapStatePair* table)
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        for (const NavMapStatePair* pair = table; pair->State != 0; ++pair)
            pipeline->SetTextureStageState(stage, pair->State, pair->Value);
    }

    // Adds two triangles for the four points from base on.
    void AppendQuad(std::vector<unsigned short>& indices, int base)
    {
        for (const int point : {0, 1, 2, 0, 2, 3})
            indices.push_back((unsigned short)(base + point));
    }

    // Adds triangles between the points of the ring and its centre.
    void AppendFan(std::vector<unsigned short>& indices, int ring, int ringPoints, int centre)
    {
        for (int fan = 0; fan < ringPoints; ++fan)
        {
            indices.push_back((unsigned short)(ring + fan));
            indices.push_back((unsigned short)(ring + (fan + 1) % ringPoints));
            indices.push_back((unsigned short)centre);
        }
    }

    const unsigned NAV_MAP_COLOR_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE;
    const unsigned NAV_MAP_TEXTURE_FVF = NAV_MAP_COLOR_FVF | D3DFVF_TEX1;

    RpVertexSrcDesc MakeColorDesc(const NavMapColorVertex* source, int count)
    {
        const unsigned char* const vertices = reinterpret_cast<const unsigned char*>(source);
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
    RpVertexSrcDesc MakeTexDesc(const NavMapTexVertex* source, int count)
    {
        const unsigned char* const vertices = reinterpret_cast<const unsigned char*>(source);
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

    // The state of BeginMapLines without its modelview, and the start of a triangle list.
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

    NavMapTexVertex MakeTexVertex(const Vector& point, unsigned long diffuse, float u, float v)
    {
        return {point.x, point.y, point.z, diffuse, u, v};
    }

    // As 0xAARRGGBB.
    unsigned long PackVertexColour(const ColorRGBA8& colour)
    {
        return ((unsigned long)colour.a << 24) | ((unsigned long)colour.r << 16) |
               ((unsigned long)colour.g << 8) | (unsigned long)colour.b;
    }

    unsigned char NebulaColourByte(float channel)
    {
        return (unsigned char)(fminf(channel * NAV_MAP_ZONE_COLOUR_BOOST, 1.0f) *
                               NAV_MAP_COLOR_BYTE_SCALE);
    }

    bool IsZoneVisited(const Universe::IZone* zone, unsigned char bit)
    {
        const unsigned char flags = GetPlayerVisitFlags(zone->GetID());
        const unsigned char own = zone->GetVisit();
        return ((flags | own) & bit) != 0;
    }

    bool ShadeZoneQualifies(const Universe::IZone* zone, int population, NavMapFilterMode filterMode,
                            const std::vector<unsigned>& missionZoneIDs, int missionZoneCount)
    {
        if (filterMode == NAV_MAP_FILTER_POLITICAL)
            return population != 0 && !zone->HasPathLabel();
        if (filterMode == NAV_MAP_FILTER_PATROL)
            return population != 0 && zone->HasPathLabel();
        if (filterMode == NAV_MAP_FILTER_MINEABLE)
            return IsZoneVisited(zone, VISIT_ZONE_MINING);
        if (population == 0)
            return false;
        const unsigned id = zone->GetID();
        for (int index = 0; index < missionZoneCount; ++index)
        {
            if (missionZoneIDs[(size_t)index] == id)
                return true;
        }
        return false;
    }

    // Moves a point of a terrain ring so that its edge looks irregular. The offset depends only on
    // x.
    void JitterTerrainPoint(Vector& point)
    {
        const int whole = (int)point.x;
        const int jitterX = ((whole & 0xff) - 0x80) << 5;
        const int jitterY = ((whole >> 3) & 0x1fe0) - 0x1000;
        point.x += (float)jitterX;
        point.y += (float)jitterY;
    }

    // The transform of a zone on the map: scaled and at height 0.
    Transform ZoneMapTransform(const Universe::IZone* zone, float systemScale)
    {
        Transform xform = zone->GetTransform();
        xform.translation *= systemScale;
        xform.translation.y = 0.0f;
        return xform;
    }

    // Points on the outline of an ellipsoid. JitterTerrainPoint takes single units of x, so radius
    // must not be rounded.
    void EllipsoidRingPoints(const Universe::IZone* zone, float systemScale,
                             const Transform& xform, int pointCount, Vector* outPoints)
    {
        const float step = TWO_PI_FLOAT / (float)pointCount;
        float angle = 0.0f;
        for (int index = 0; index < pointCount; ++index)
        {
            const Vector direction = {sinf(angle), 0.0f, cosf(angle)};
            const double radius = (double)zone->GetRadiusAlong(direction) * systemScale;
            outPoints[index] = {(float)(direction.x * radius + xform.translation.x),
                                xform.translation.y,
                                (float)(direction.z * radius + xform.translation.z)};
            angle += step;
        }
    }

    float PopulationFeel(const Universe::IZone* zone, int population)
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
                if (!GetPlayerGroupFeeling(group, &feel))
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

    // Whether the political and patrol modes show a zone of this reputation. The other modes show
    // every zone. A plugin can turn the filter off with g_NavMapPluginSwitches.ZoneBandFilter.
    bool IsInZoneFilterBand(float feel)
    {
        const NavMapFilterMode mode = g_NavMapChoices.FilterMode;
        if (!g_NavMapPluginSwitches.ZoneBandFilter ||
            (mode != NAV_MAP_FILTER_POLITICAL && mode != NAV_MAP_FILTER_PATROL))
            return true;
        switch (g_NavMapChoices.ZoneFilter)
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

    // Points on the equator of a sphere. JitterTerrainPoint takes single units of x, so the sines
    // and cosines must not be rounded.
    void SphereRingPoints(const Transform& xform, float radius, int pointCount, Vector* outPoints)
    {
        const float step = TWO_PI_FLOAT / (float)pointCount;
        float angle = 0.0f;
        for (int index = 0; index < pointCount; ++index)
        {
            const float localX = (float)(sin((double)angle) * radius);
            const float localZ = (float)(cos((double)angle) * radius);
            outPoints[index] = TransformPoint(xform, {localX, 0.0f, localZ});
            angle += step;
        }
    }

    void BoxTopPoints(const Transform& xform, const Vector& half, Vector* outPoints)
    {
        outPoints[0] = TransformPoint(xform, {half.x, half.y, half.z});
        outPoints[1] = TransformPoint(xform, {-half.x, half.y, half.z});
        outPoints[2] = TransformPoint(xform, {-half.x, half.y, -half.z});
        outPoints[3] = TransformPoint(xform, {half.x, half.y, -half.z});
    }

    // The rectangle through the axis of a cylinder.
    void CylinderSidePoints(const Transform& xform, float radius, float halfLen, Vector* outPoints)
    {
        outPoints[0] = TransformPoint(xform, {radius, halfLen, 0.0f});
        outPoints[1] = TransformPoint(xform, {-radius, halfLen, 0.0f});
        outPoints[2] = TransformPoint(xform, {-radius, -halfLen, 0.0f});
        outPoints[3] = TransformPoint(xform, {radius, -halfLen, 0.0f});
    }

    // The side and both ends of a cylinder. The rings lie flat on the map even when the cylinder is
    // turned.
    void CylinderPoints(const Transform& xform, float radius, float halfLen, Vector* outPoints)
    {
        CylinderSidePoints(xform, radius, halfLen, outPoints);

        const Vector top = TransformPoint(xform, {0.0f, halfLen, 0.0f});
        const Vector bottom = TransformPoint(xform, {0.0f, -halfLen, 0.0f});
        const float step = TWO_PI_FLOAT / (float)ZONE_RING_POINTS;
        for (int index = 0; index < ZONE_RING_POINTS; ++index)
        {
            const float angle = (float)index * step;
            const Vector offset = {sinf(angle) * radius, 0.0f, cosf(angle) * radius};
            outPoints[CYLINDER_TOP_RING + index] = top + offset;
            outPoints[CYLINDER_BOTTOM_RING + index] = bottom + offset;
        }
        outPoints[CYLINDER_TOP_CENTRE] = top;
        outPoints[CYLINDER_BOTTOM_CENTRE] = bottom;
    }

    // Returns the number of points, 0 for a shape without an outline.
    int ZoneOutlinePoints(const Universe::IZone* zone, float systemScale, Vector* outPoints)
    {
        const Vector size = zone->GetSize() * systemScale;
        const Transform xform = ZoneMapTransform(zone, systemScale);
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
            return 0;
        }
    }

    // The first property that matches decides.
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

NavMapBuiltView CNNNavMap::CurrentView() const
{
    NavMapBuiltView view;
    view.Pan = m_PanOffset;
    view.Zoom = m_ZoomScale;
    view.SystemID = m_CurrentSystem->GetID();
    return view;
}

bool CNNNavMap::UploadVertices(MapBuffer buffer, bool rebuilt, unsigned fvf, int count,
                               const RpVertexSrcDesc* desc, unsigned* outOffset)
{
    void*& handle = m_BufferHandles[buffer];
    if (!rebuilt && m_VertexBuffer->SelectVB(handle) == 0)
        return true;
    if (handle != nullptr)
    {
        m_VertexBuffer->DestroyVB(&handle);
        handle = nullptr;
    }
    if (m_VertexBuffer->CreateVB(fvf, (unsigned)count, &handle, 0) != 0)
        return false;
    *outOffset = 0;
    if (m_VertexBuffer->CopyVertices(handle, outOffset, desc, 0, (unsigned int)count) != 0)
        return false;
    return m_VertexBuffer->SelectVB(handle) == 0;
}

bool CNNNavMap::SelectIndices(const std::vector<unsigned short>& indices, unsigned vertexOffset,
                              unsigned* outIndexOffset)
{
    void* const buffer = reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER);
    return m_IndexBuffer->CopyIndices(buffer, outIndexOffset, indices.data(),
                                      (unsigned)indices.size()) == 0 &&
           m_IndexBuffer->SelectIB(buffer, vertexOffset, 0, 0) == 0;
}

// Retail: 0x0049dcc0
void CNNNavMap::DrawZoneShading()
{
    const NavMapFilterMode mode = g_NavMapChoices.FilterMode;
    if (mode != NAV_MAP_FILTER_POLITICAL && mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_MISSION && mode != NAV_MAP_FILTER_MINEABLE)
        return;
    const bool rebuilt = BuildZoneShading();
    const int vertexCount = (int)m_ShadeVertices.size();
    if (vertexCount == 0)
        return;

    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    ApplyRenderStates(NAV_MAP_RS_ON);
    ApplyStageStates(0, NAV_MAP_TSS_DIFFUSE);
    ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
    const SavedRenderState lighting(DALib::g_Pipeline, D3DRS_LIGHTING, FALSE);

    RpVertexSrcDesc desc = MakeColorDesc(m_ShadeVertices.data(), vertexCount);
    if (!UploadVertices(MAP_BUFFER_SHADE, rebuilt, NAV_MAP_COLOR_FVF, vertexCount, &desc,
                        &m_ShadeVBOffset))
        return;

    unsigned indexOffset = 0;
    if (!SelectIndices(m_ShadeIndices, m_ShadeVBOffset, &indexOffset))
        return;
    m_Draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)vertexCount, indexOffset,
                                 (unsigned)m_ShadeIndices.size());

    ApplyRenderStates(NAV_MAP_RS_OFF);
}

bool CNNNavMap::IsZoneShadingCurrent()
{
    if (!(m_ShadeView == CurrentView()) || m_ShadeCacheZoneFilter != g_NavMapChoices.ZoneFilter ||
        m_ShadeCacheFilterMode != g_NavMapChoices.FilterMode ||
        m_ShadeCacheReputation != GetPlayerReputationRevision())
        return false;

    m_ShadeRecheckTimer += (float)GetClientFrameTimeCapped();
    if (m_ShadeRecheckTimer < ZONE_RECHECK_SECONDS)
        return true;
    m_ShadeRecheckTimer -= ZONE_RECHECK_SECONDS;
    const int missionZoneCount = (int)m_MissionZoneIDs.size();
    const std::list<Universe::SystemZone>* const zones = m_CurrentSystem->GetZones();
    int count = 0;
    for (const Universe::SystemZone& systemZone : *zones)
    {
        const Universe::IZone* const zone = systemZone.Zone;
        const int population = zone->GetPopulationCount();
        if (!ShadeZoneQualifies(zone, population, g_NavMapChoices.FilterMode, m_MissionZoneIDs,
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
    const int base = (int)m_ShadeVertices.size();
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

// Retail: 0x0049c740
bool CNNNavMap::BuildZoneShading()
{
    const int missionZoneCount = (int)m_MissionZoneIDs.size();
    const std::list<Universe::SystemZone>* const zones = m_CurrentSystem->GetZones();

    RefreshPlayerReputations();
    if (IsZoneShadingCurrent())
        return false;

    m_ShadeView = CurrentView();
    m_ShadeCacheZoneFilter = g_NavMapChoices.ZoneFilter;
    m_ShadeCacheFilterMode = g_NavMapChoices.FilterMode;
    m_ShadeCacheReputation = GetPlayerReputationRevision();
    m_ShadeVertices.clear();
    m_ShadeIndices.clear();

    for (const Universe::SystemZone& systemZone : *zones)
    {
        const Universe::IZone* const zone = systemZone.Zone;
        const int population = zone->GetPopulationCount();
        if (!ShadeZoneQualifies(zone, population, g_NavMapChoices.FilterMode, m_MissionZoneIDs,
                                missionZoneCount))
            continue;
        if (!m_DebugShowAll && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        const float feel = PopulationFeel(zone, population);
        if (!IsInZoneFilterBand(feel))
            continue;

        const NavMapFilterMode mode = g_NavMapChoices.FilterMode;
        ColorRGBA8 colour = {0, 0, 0, 0};
        NNReputationColor(&colour, feel);
        if (mode == NAV_MAP_FILTER_MINEABLE)
            colour = g_NNPaletteAmber;
        if (mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_POLITICAL)
            colour.a = (unsigned char)(colour.a / 2);

        const Vector size = zone->GetSize() * m_SystemScale;
        const Transform xform = ZoneMapTransform(zone, m_SystemScale);
        const unsigned shape = zone->GetShape();

        Vector points[CYLINDER_POINTS];
        int pointCount = 0;
        if (shape == Universe::ZONE_SHAPE_SPHERE)
        {
            SphereRingPoints(xform, size.x, ZONE_RING_POINTS, points);
            points[ZONE_RING_POINTS] = xform.translation;
            pointCount = ZONE_RING_POINTS + 1;
        }
        else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
        {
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
            // The radius shrinks with the zoom.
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

        for (int index = 0; index < pointCount; ++index)
            points[index] = FramePoint(points[index]);

        const unsigned long argb = PackVertexColour(colour);
        if ((int)m_ShadeVertices.size() + pointCount >= SHADE_VERTEX_CAPACITY)
            return true;
        AppendShadeTriangles(pointCount, shape);
        for (int index = 0; index < pointCount; ++index)
            m_ShadeVertices.push_back({points[index].x, points[index].y, points[index].z, argb});
    }
    return true;
}

// Retail: 0x0049c260
void CNNNavMap::DrawTerrainPatches()
{
    const bool rebuilt = BuildTerrainPatches();
    const int vertexCount = (int)m_TerrainVertices.size();
    if (vertexCount == 0)
        return;

    BindMapModelview(this, NAV_MAP_ZONE_DEPTH);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    ApplyRenderStates(NAV_MAP_RS_ON);
    const SavedRenderState lighting(DALib::g_Pipeline, D3DRS_LIGHTING, FALSE);

    RpVertexSrcDesc desc = MakeTexDesc(m_TerrainVertices.data(), vertexCount);
    if (!UploadVertices(MAP_BUFFER_TERRAIN, rebuilt, NAV_MAP_TEXTURE_FVF, vertexCount, &desc,
                        &m_TerrainVBOffset))
        return;

    unsigned indexOffset = 0;
    if (!SelectIndices(m_TerrainIndices, m_TerrainVBOffset, &indexOffset))
        return;

    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    for (const TerrainPatch& patch : m_TerrainPatches)
    {
        pipeline->SetTextureStageTexture(0, m_TerrainShapes[patch.Shape]->GetGPUHandle(0));
        pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        ApplyStageStates(0, NAV_MAP_TSS_TEXTURE);
        ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
        m_Draw->DrawIndexedPrimitive(
            D3DPT_TRIANGLELIST, (unsigned)patch.FirstVertex, (unsigned)patch.VertexCount,
            (unsigned)patch.FirstIndex + indexOffset, (unsigned)patch.IndexCount);
    }

    pipeline->SetTextureStageTexture(0, nullptr);
    ApplyRenderStates(NAV_MAP_RS_OFF);
}

bool CNNNavMap::IsTerrainCurrent()
{
    if (!(m_TerrainView == CurrentView()))
        return false;

    m_TerrainRecheckTimer += (float)GetClientFrameTimeCapped();
    if (m_TerrainRecheckTimer < ZONE_RECHECK_SECONDS)
        return true;
    m_TerrainRecheckTimer -= ZONE_RECHECK_SECONDS;
    const int zoneCount = (int)m_MapZones.size();
    int count = 0;
    for (int index = 0; index < zoneCount; ++index)
    {
        const Universe::IZone* const zone = m_MapZones[(size_t)index];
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

// Retail: 0x0049b600
bool CNNNavMap::BuildTerrainPatches()
{
    const int zoneCount = (int)m_MapZones.size();

    if (IsTerrainCurrent())
        return false;

    m_TerrainView = CurrentView();
    m_TerrainVertices.clear();
    m_TerrainIndices.clear();
    m_TerrainPatches.clear();

    for (int zoneIndex = 0; zoneIndex < zoneCount; ++zoneIndex)
    {
        const Universe::IZone* const zone = m_MapZones[(size_t)zoneIndex];
        const unsigned long properties = zone->GetProperties();
        if ((properties & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0)
            continue;
        if (!m_DebugShowAll && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        TerrainShape shape = TerrainShapeOf(properties);
        bool noJitter = false;
        ColorRGBA8 colour = {0xff, 0xff, 0xff, 0xff};
        if (shape == TERRAIN_SHAPE_DUST_CLOUD)
        {
            const Vector& fog = zone->GetFogColor();
            colour.r = NebulaColourByte(fog.x);
            colour.g = NebulaColourByte(fog.y);
            colour.b = NebulaColourByte(fog.z);
        }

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

        // The rest of the zones is not drawn.
        const int base = (int)m_TerrainVertices.size();
        const int startIndex = (int)m_TerrainIndices.size();
        const bool newPatch = m_TerrainPatches.empty() || m_TerrainPatches.back().Shape != shape;
        if (base + TERRAIN_ZONE_VERTICES > TERRAIN_VERTEX_CAPACITY ||
            startIndex + TERRAIN_ZONE_INDICES > TERRAIN_INDEX_CAPACITY ||
            (newPatch && m_TerrainPatches.size() == MAX_TERRAIN_PATCHES))
            break;

        if (m_Transition)
            colour.a = (unsigned char)(NAV_MAP_TERRAIN_ALPHA_SPAN / m_ZoomScale +
                                       NAV_MAP_TERRAIN_ALPHA_BASE);
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            colour.a = TERRAIN_ZOOMED_ALPHA;

        if (newPatch)
            m_TerrainPatches.push_back({shape, base, 0, startIndex, 0});

        // Other shapes have no terrain.
        const Vector size = zone->GetSize() * m_SystemScale;
        const Transform xform = ZoneMapTransform(zone, m_SystemScale);
        const unsigned zoneShape = zone->GetShape();
        Vector points[TERRAIN_ZONE_VERTICES];
        if (zoneShape == Universe::ZONE_SHAPE_SPHERE)
            SphereRingPoints(xform, size.x, TERRAIN_RING_POINTS, points);
        else if (zoneShape == Universe::ZONE_SHAPE_ELLIPSOID)
            EllipsoidRingPoints(zone, m_SystemScale, xform, TERRAIN_RING_POINTS, points);
        else
            continue;
        points[TERRAIN_CENTRE] = xform.translation;

        for (Vector& point : points)
        {
            if (!noJitter)
                JitterTerrainPoint(point);
            point = FramePoint(point);
        }

        m_TerrainPatches.back().VertexCount += TERRAIN_ZONE_VERTICES;
        const unsigned long argb = PackVertexColour(colour);
        const float uvScale = 1.0f / (m_ZoomScale * NAV_MAP_TERRAIN_UV_SCALE);
        const Vector& centre = points[TERRAIN_CENTRE];
        for (const Vector& point : points)
            m_TerrainVertices.push_back(MakeTexVertex(point, argb,
                                                      (point.x - centre.x) * uvScale + 0.5f,
                                                      (point.y - centre.y) * uvScale + 0.5f));

        m_TerrainPatches.back().IndexCount += TERRAIN_ZONE_INDICES;
        AppendFan(m_TerrainIndices, base, TERRAIN_RING_POINTS, base + TERRAIN_CENTRE);
    }
    return true;
}

// The texture advances by at most one frame per draw.
// Retail: 0x004992b0
void CNNNavMap::DrawTradeLanes()
{
    if (!g_NavMapSettings.DrawTradeLanes)
        return;

    m_TradeLaneFrameTimer += (float)GetClientFrameTimeCapped();
    if (m_TradeLaneFrameTimer > g_NavMapSettings.TradeLaneFrameSeconds)
    {
        m_TradeLaneFrameTimer -= g_NavMapSettings.TradeLaneFrameSeconds;
        const int frame = m_TradeLaneFrame + 1;
        m_TradeLaneFrame = frame;
        if (frame >= TRADE_LANE_FRAMES)
            m_TradeLaneFrame = 0;
    }

    // NavMapTextures.ini can leave the shape out.
    const TexShape* const shape = m_TradeLaneShapes[m_TradeLaneFrame];
    if (shape == nullptr)
        return;

    const bool rebuilt = BuildTradeLanes();
    const int vertexCount = (int)m_TradeLaneVertices.size();
    if (vertexCount == 0)
        return;

    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    pipeline->SetTextureStageTexture(0, shape->GetGPUHandle(0));
    pipeline->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    ApplyStageStates(0, NAV_MAP_TSS_TEXTURE);
    ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
    ApplyRenderStates(NAV_MAP_RS_ON);
    const SavedRenderState lighting(DALib::g_Pipeline, D3DRS_LIGHTING, FALSE);

    RpVertexSrcDesc desc = MakeTexDesc(m_TradeLaneVertices.data(), vertexCount);
    if (!UploadVertices(MAP_BUFFER_TRADE_LANE, rebuilt, NAV_MAP_TEXTURE_FVF, vertexCount, &desc,
                        &m_TradeLaneVBOffset))
        return;

    unsigned indexOffset = 0;
    if (!SelectIndices(m_TradeLaneIndices, m_TradeLaneVBOffset, &indexOffset))
        return;
    m_Draw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)vertexCount, indexOffset,
                                 (unsigned)m_TradeLaneIndices.size());

    pipeline->SetTextureStageTexture(0, nullptr);
    ApplyRenderStates(NAV_MAP_RS_OFF);
}

// Retail: 0x00498bd0
bool CNNNavMap::BuildTradeLanes()
{
    int segmentCount = (int)m_LaneSegments.size();
    if (segmentCount > NAV_MAP_MAX_TRADE_LANE_SEGMENTS)
        segmentCount = NAV_MAP_MAX_TRADE_LANE_SEGMENTS;
    if (m_TradeLaneView == CurrentView() && m_TradeLaneSegmentCount == segmentCount)
        return false;

    m_TradeLaneView = CurrentView();
    m_TradeLaneSegmentCount = segmentCount;
    m_TradeLaneVertices.clear();
    m_TradeLaneIndices.clear();

    const float halfWidth =
        (m_ZoomScale - 1.0f) * NAV_MAP_LANE_WIDTH_PER_ZOOM * NAV_MAP_LANE_WIDTH_SCALE +
        NAV_MAP_LANE_WIDTH_BASE;
    for (int segment = 0; segment < segmentCount; ++segment)
    {
        const NavMapSegment& lane = m_LaneSegments[(size_t)segment];
        const Vector from = FramePoint(lane.Start);
        const Vector to = FramePoint(lane.End);

        const int base = (int)m_TradeLaneVertices.size();
        for (const int point : {0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5})
            m_TradeLaneIndices.push_back((unsigned short)(base + point));

        const Vector side = NavMapBandSide(from, to, halfWidth);
        const NavMapTexVertex band[] = {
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

// Retail: 0x0049aa30
void CNNNavMap::DrawZoneOutlines()
{
    if (!m_DrawZoneOutlines)
        return;

    const Vector depth = {0.0f, 0.0f, NAV_MAP_ZONE_DEPTH};
    Transform model;
    model.rotation = m_MapRotation;
    model.translation = depth;
    Win3DBindModelview(nullptr, &model);
    BeginOutlineBatch();

    const std::list<Universe::SystemZone>* const zones = m_CurrentSystem->GetZones();
    int batchPoints = 0;
    for (const Universe::SystemZone& systemZone : *zones)
    {
        const Universe::IZone* const zone = systemZone.Zone;

        Vector points[ZONE_RING_POINTS];
        const int pointCount = ZoneOutlinePoints(zone, m_SystemScale, points);
        if (pointCount != 0)
        {
            for (int index = 0; index < pointCount; ++index)
                points[index] = FramePoint(points[index]);
            const ColorRGBA8 centre = {0xff, 0x00, 0x00, 0xff};
            const ColorRGBA8 edge = {0x1f, 0x00, 0x00, 0x00};
            for (int index = 0; index < pointCount; ++index)
                NavMapDrawBand(points[index], points[(index + 1) % pointCount], centre, edge,
                               NAV_MAP_OUTLINE_WIDTH);
            batchPoints += pointCount;
        }

        if (batchPoints >= NAV_MAP_OUTLINE_BATCH_POINTS)
        {
            batchPoints = 0;
            Win3DEnd();
            BeginOutlineBatch();
        }
    }

    Win3DEnd();
}
