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

// The pipeline interfaces and the three buffer handles (NNNavMap.cpp).
extern IRPVertexBuffer* g_NavMapVertexBuffer;
extern IRPIndexBuffer* g_NavMapIndexBuffer;
extern IRPDraw* g_NavMapDraw;
extern void* g_NavMapBufferHandles[NAV_MAP_BUFFERS];

// Constants local to this file.
namespace
{
    // The index buffer handle that selects the pipeline's own scratch index buffer.
    constexpr intptr_t SCRATCH_INDEX_BUFFER = -1;

    // The points of a zone's ring in the zone shading and the outlines, NAV_MAP_STEP16 apart.
    constexpr int ZONE_RING_POINTS = 16;
    // The points of a box's top face or a cylinder's side, and the indices of its two
    // triangles.
    constexpr int QUAD_POINTS = 4;
    constexpr int QUAD_INDICES = 6;
    // A shaded cylinder's points: the side, the top ring and its centre, the bottom ring and its
    // centre.
    constexpr int CYLINDER_TOP_RING = QUAD_POINTS;
    constexpr int CYLINDER_TOP_CENTRE = CYLINDER_TOP_RING + ZONE_RING_POINTS;
    constexpr int CYLINDER_BOTTOM_RING = CYLINDER_TOP_CENTRE + 1;
    constexpr int CYLINDER_BOTTOM_CENTRE = CYLINDER_BOTTOM_RING + ZONE_RING_POINTS;
    constexpr int CYLINDER_POINTS = CYLINDER_BOTTOM_CENTRE + 1;

    // A terrain zone's points: a ring NAV_MAP_STEP32 apart and the centre, one fan triangle a
    // ring point.
    constexpr int TERRAIN_RING_POINTS = 32;
    constexpr int TERRAIN_CENTRE = TERRAIN_RING_POINTS;
    constexpr int TERRAIN_ZONE_VERTICES = TERRAIN_RING_POINTS + 1;
    constexpr int TERRAIN_ZONE_INDICES = 3 * TERRAIN_RING_POINTS;
    // The terrain alpha in the zoomed view.
    constexpr int TERRAIN_ZOOMED_ALPHA = 0x56;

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
    // 0.5 in double.
    double const NAV_MAP_HALF_D = 0.5;
    // The trade lane half width from the zoom.
    float const NAV_MAP_LANE_WIDTH_PER_ZOOM = 0.1315789520740509f;
    float const NAV_MAP_LANE_WIDTH_SCALE = 0.0020000000949949026f;
    float const NAV_MAP_LANE_WIDTH_BASE = 0.003000000026077032f;
    // Pi/16 and pi/8 rounded to float (the zone outlines' steps).
    float const NAV_MAP_STEP32 = 0.19634954631328583f;
    float const NAV_MAP_STEP16 = 0.39269909262657166f;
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

    // The map frame the zone / lane builders share (BuildTradeLanes, BuildTerrainPatches,
    // BuildZoneShading): the origin of
    // the map in map-frame units at the current pan / zoom, and m_MapSize scaled by the zoom. The
    // rounding of these three is the same and differs from DrawGroupMarkers / DrawItemLabel:
    // Origin.x adds the unrounded Pan.x * Zoom, Origin.y / .z the rounded ones, and the z term
    // HalfZ * (Zoom - 1) stays unrounded.
    struct NavMapFrame
    {
        Vector Origin;
        Vector Size;
    };

    NavMapFrame MakeZoneFrame(CNNNavMap const* map)
    {
        double const zoom = (double)map->GetZoomScale();
        float const halfX = map->GetMapSize().x * 0.5f; // exact
        float const halfY = map->GetMapSize().y * 0.5f;
        float const halfZ = map->GetMapSize().z * 0.5f;
        float const zoomM1 = (float)(zoom - 1.0);
        float const growX =
            (float)((double)halfX * (double)zoomM1);
        double const growY = (double)halfY * (double)zoomM1;
        double const growZ = (double)halfZ * (double)zoomM1;
        float const baseX =
            (float)((double)(-halfX) - (double)growX);
        float const baseY = (float)((double)(-halfY) - growY);
        double const baseZ = (double)(-halfZ) - growZ;
        double const panX = (double)map->GetPanOffset().x * zoom;
        float const panY = (float)((double)map->GetPanOffset().y * zoom);
        float const panZ = (float)((double)map->GetPanOffset().z * zoom);
        NavMapFrame frame;
        frame.Origin.x = (float)(panX + (double)baseX);
        frame.Origin.y = (float)((double)panY + (double)baseY);
        frame.Origin.z = (float)((double)panZ + baseZ);
        frame.Size.x = (float)((double)map->GetMapSize().x * zoom);
        frame.Size.y = (float)((double)map->GetMapSize().y * zoom);
        frame.Size.z = (float)((double)map->GetMapSize().z * zoom);
        return frame;
    }

    // A point in map units to the map frame, in place (the builders' projection loops, e.g.
    // BuildTradeLanes): x from (EX + x) / 2EX, y from 1 - (EZ + z) / 2EZ,
    // z the frame's depth. 2EX / 2EZ are rounded to float here (they are not in
    // DrawGroupMarkers).
    void ProjectToFrame(CNNNavMap const* map, NavMapFrame const& frame, Vector& point)
    {
        float const extentX = map->GetMapExtentX();
        float const extentZ = map->GetMapExtentZ();
        float const twoX = static_cast<float>((double)extentX + (double)extentX);
        float const twoZ = static_cast<float>((double)extentZ + (double)extentZ);
        double const x = ((double)extentX + (double)point.x) / (double)twoX * (double)frame.Size.x;
        double const y = (NAV_MAP_ONE - ((double)extentZ + (double)point.z) /
                                          (double)twoZ) *
                        (double)frame.Size.y;
        point.x = static_cast<float>((double)frame.Origin.x + x);
        point.y = static_cast<float>((double)frame.Origin.y + y);
        point.z = static_cast<float>((double)frame.Size.z + (double)frame.Origin.z);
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
        point.x = static_cast<float>((double)jitterX + (double)point.x);
        int const jitterY = ((whole >> 3) & 0x1fe0) - 0x1000;
        point.y = static_cast<float>((double)jitterY + (double)point.y);
    }

    // A zone's transform as BuildTerrainPatches / BuildZoneShading use it: GetTransform with the
    // position's x / z scaled by systemScale and its y zeroed.
    Transform ZoneMapTransform(Universe::IZone const* zone, float systemScale)
    {
        Transform xform = zone->GetTransform();
        xform.translation.x = static_cast<float>((double)xform.translation.x * (double)systemScale);
        xform.translation.z = static_cast<float>((double)xform.translation.z * (double)systemScale);
        xform.translation.y = 0.0f;
        return xform;
    }

    // IZone::GetSize scaled by systemScale (each component rounded).
    Vector ZoneMapSize(Universe::IZone const* zone, float systemScale)
    {
        Vector size = zone->GetSize();
        size.x = static_cast<float>((double)size.x * (double)systemScale);
        size.y = static_cast<float>((double)size.y * (double)systemScale);
        size.z = static_cast<float>((double)size.z * (double)systemScale);
        return size;
    }

    // The ellipse point of the zone outlines (BuildTerrainPatches, BuildZoneShading): the
    // direction (sin, 0, cos) of angle through GetRadiusAlong, times systemScale, about the
    // zone's scaled position.
    void ZoneEllipsePoint(Universe::IZone const* zone, float angle, float systemScale,
                          Transform const& xform, Vector& outPoint)
    {
        Vector dir;
        dir.x = (float)sin((double)angle);
        dir.y = 0.0f;
        dir.z = (float)cos((double)angle);
        double const radius = (double)zone->GetRadiusAlong(dir) * (double)systemScale;
        float const mid = static_cast<float>((double)dir.y * radius);
        float const farValue = static_cast<float>((double)dir.z * radius);
        outPoint.x = static_cast<float>((double)dir.x * radius + (double)xform.translation.x);
        outPoint.y = static_cast<float>((double)mid + (double)xform.translation.y);
        outPoint.z = static_cast<float>((double)farValue + (double)xform.translation.z);
    }

    // TransformXform of a local point through xform into outPoint.
    void TransformPoint(Transform const& xform, float x, float y, float z, Vector& outPoint)
    {
        Vector local;
        local = {x, y, z};
        Vector world;
        NavMapMath()->TransformXform(world, xform, local);
        outPoint = world;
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
    if (m_ShadeVertexCount == 0)
        return;

    // The modelview at the zone depth, the line state.
    BeginMapLines(this, NAV_MAP_ZONE_DEPTH);
    // The pipeline states, both stages on diffuse.
    ApplyRenderStates(NAV_MAP_RS_ON);
    ApplyStageStates(0, NAV_MAP_TSS_DIFFUSE);
    ApplyStageStates(1, NAV_MAP_TSS_DIFFUSE);
    NavMapLightingOff lightingOff;

    // The vertices into their buffer.
    RpVertexSrcDesc desc = MakeColorDesc(m_ShadeVertices, m_ShadeVertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[NAV_MAP_BUFFER_SHADE], NAV_MAP_COLOR_FVF, m_ShadeVertexCount, &desc,
                              &m_ShadeVBOffset))
        return;

    // The indices, then the triangle list.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                         &indexOffset, m_ShadeIndices,
                                         (unsigned)m_ShadeIndexCount) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                      m_ShadeVBOffset, 0, 0) != 0)
        return;
    g_NavMapDraw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)m_ShadeVertexCount, indexOffset,
                                       (unsigned)m_ShadeIndexCount);

    // The off state table, twice.
    ApplyRenderStates(NAV_MAP_RS_OFF);
    ApplyRenderStates(NAV_MAP_RS_OFF);
}

// Cache the projected shapes by view and filter, checking the qualifying zone count once a second.
// Retail: 0x0049c740
bool CNNNavMap::BuildZoneShading()
{
    int const missionZoneCount = (int)m_MissionZoneIDs.size();
    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones();

    // Nothing moved -- once a second count the
    // qualifying zones, and rebuild only when that count changed.
    if (m_PanOffset.x == m_ShadeCachePan[0] && m_PanOffset.y == m_ShadeCachePan[1] &&
        m_PanOffset.z == m_ShadeCachePan[2] && m_ShadeCacheZoom == m_ZoomScale &&
        m_ShadeCacheSystem == m_CurrentSystem->GetID() &&
        m_ShadeCacheZoneFilter == g_NavMapZoneFilter && m_ShadeCacheFilterMode == g_NavMapFilterMode)
    {
        double const sum = GetClientFrameTimeCapped() + (double)m_ShadeRecheckTimer;
        m_ShadeRecheckTimer = (float)sum;
        if (sum < ZONE_RECHECK_SECONDS) // x87: unordered goes on
            return false;
        m_ShadeRecheckTimer = static_cast<float>(sum - ZONE_RECHECK_SECONDS);
        int count = 0;
        for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end();
             ++it)
        {
            Universe::IZone const* const zone = it->Zone;
            int const population = zone->GetPopulationCount();
            if (!ShadeZoneQualifies(zone, population, g_NavMapFilterMode, m_MissionZoneIDs,
                                    missionZoneCount))
                continue;
            if (m_DebugShowAll || IsZoneVisited(zone, VISIT_SHOWN))
                ++count;
        }
        if (count == m_ShadeZoneCount)
            return false;
        m_ShadeZoneCount = count;
    }

    // The view it is built for.
    m_ShadeCachePan[0] = m_PanOffset.x;
    m_ShadeCachePan[1] = m_PanOffset.y;
    m_ShadeCachePan[2] = m_PanOffset.z;
    m_ShadeCacheZoom = m_ZoomScale;
    m_ShadeCacheSystem = m_CurrentSystem->GetID();
    m_ShadeCacheZoneFilter = g_NavMapZoneFilter;
    m_ShadeCacheFilterMode = g_NavMapFilterMode;
    NavMapColorVertex* vertex = m_ShadeVertices;
    m_ShadeVertexCount = 0;
    m_ShadeIndexCount = 0;
    NavMapFrame const frame = MakeZoneFrame(this);
    int const playerVibe = GetPlayerRepVibe();

    for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end(); ++it)
    {
        Universe::IZone const* const zone = it->Zone;
        int const population = zone->GetPopulationCount();
        if (!ShadeZoneQualifies(zone, population, g_NavMapFilterMode, m_MissionZoneIDs,
                                missionZoneCount))
            continue;
        if (!m_DebugShowAll && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        // The population's feeling towards the player, weighted.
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
                weightedFeel = static_cast<float>((double)feel * (double)weight +
                                                  (double)weightedFeel);
                totalWeight = static_cast<float>((double)weight + (double)totalWeight);
            }
            if (totalWeight == 0.0f) // x87: kept unless equal
                totalWeight = 1.0f;
        }
        else
        {
            totalWeight = 1.0f;
        }
        float const feel = static_cast<float>((double)weightedFeel / (double)totalWeight);

        // The political and patrol modes keep only the zone filter's band --
        // NAV_MAP_ZONE_FILTER_NEUTRAL: neither hostile nor friendly; NAV_MAP_ZONE_FILTER_HOSTILE: at
        // or below -0.6; NAV_MAP_ZONE_FILTER_FRIENDLY: at or above 0.6. Decomp-only: without
        // g_NavMapZoneBandFilter every zone stays.
        NavMapFilterMode const mode = g_NavMapFilterMode;
        if (g_NavMapZoneBandFilter && (mode == NAV_MAP_FILTER_POLITICAL || mode == NAV_MAP_FILTER_PATROL))
        {
            NavMapZoneFilter const zoneFilter = g_NavMapZoneFilter;
            if (zoneFilter == NAV_MAP_ZONE_FILTER_NEUTRAL)
            {
                if (!(feel > NAV_MAP_HOSTILE_FEEL))
                    continue;
                if (!(feel < NAV_MAP_FRIENDLY_FEEL))
                    continue;
            }
            else if (zoneFilter == NAV_MAP_ZONE_FILTER_HOSTILE)
            {
                if (feel > NAV_MAP_HOSTILE_FEEL)
                    continue;
            }
            else if (zoneFilter == NAV_MAP_ZONE_FILTER_FRIENDLY)
            {
                if (feel < NAV_MAP_FRIENDLY_FEEL)
                    continue;
            }
        }

        // The colour by feeling (amber in the mineable mode), at half alpha outside
        // the political and patrol modes.
        ColorRGBA8 colour = {0, 0, 0, 0};
        NNReputationColor(&colour, feel);
        if (mode == NAV_MAP_FILTER_MINEABLE)
            colour = g_NNPaletteAmber;
        if (mode != NAV_MAP_FILTER_PATROL && mode != NAV_MAP_FILTER_POLITICAL)
            colour.a = (unsigned char)((int)((double)colour.a * (double)NAV_MAP_HALF));

        // The zone's size and transform in map units, its shape.
        Vector size = ZoneMapSize(zone, m_SystemScale);
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        unsigned const shape = zone->GetShape();

        Vector points[CYLINDER_POINTS];
        int pointCount = 0;
        if (shape == Universe::ZONE_SHAPE_SPHERE)
        {
            // Sphere: 16 points round the sphere's equator, the centre.
            float angle = 0.0f;
            for (int index = 0; index < ZONE_RING_POINTS; ++index)
            {
                float const localX = static_cast<float>(sin((double)angle) * (double)size.x);
                float const localZ = static_cast<float>(cos((double)angle) * (double)size.x);
                TransformPoint(xform, localX, 0.0f, localZ, points[index]);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP16);
            }
            points[ZONE_RING_POINTS] = xform.translation;
            pointCount = ZONE_RING_POINTS + 1;
        }
        else if (shape == Universe::ZONE_SHAPE_ELLIPSOID)
        {
            // Ellipsoid: 16 points of the ellipsoid's outline, the centre.
            float angle = 0.0f;
            for (int index = 0; index < ZONE_RING_POINTS; ++index)
            {
                ZoneEllipsePoint(zone, angle, m_SystemScale, xform, points[index]);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP16);
            }
            points[ZONE_RING_POINTS] = xform.translation;
            pointCount = ZONE_RING_POINTS + 1;
        }
        else if (shape == Universe::ZONE_SHAPE_BOX)
        {
            // Box: the box's four top corners.
            float const halfX = static_cast<float>((double)size.x * 0.5);
            float const halfY = static_cast<float>((double)size.y * 0.5);
            float const halfZ = static_cast<float>((double)size.z * 0.5);
            TransformPoint(xform, halfX, halfY, halfZ, points[0]);
            TransformPoint(xform, -halfX, halfY, halfZ, points[1]);
            TransformPoint(xform, -halfX, halfY, -halfZ, points[2]);
            TransformPoint(xform, halfX, halfY, -halfZ, points[3]);
            pointCount = QUAD_POINTS;
        }
        else if (shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            // The cylinder -- its side as a rectangle and both
            // caps as 16-point rings with their centres (38 points). In the zoomed view (or a
            // transition) the radius shrinks with the zoom.
            size.y = static_cast<float>((double)size.y * 0.5);
            if (m_Transition || m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            {
                double const shrink = ((double)m_ZoomScale - 1.0) *
                                      (double)NAV_MAP_LANE_WIDTH_PER_ZOOM;
                size.x = static_cast<float>((double)size.x / (shrink + shrink + 1.0));
            }
            float const radius = size.x;
            float const halfLen = size.y;
            TransformPoint(xform, radius, halfLen, 0.0f, points[0]);
            TransformPoint(xform, -radius, halfLen, 0.0f, points[1]);
            TransformPoint(xform, -radius, -halfLen, 0.0f, points[2]);
            TransformPoint(xform, radius, -halfLen, 0.0f, points[3]);

            // The caps' centres along the local y axis (column 1 of
            // the rotation) -- the x offset rounded, the y / z ones not -- with identity
            // rotations.
            float const offsetX = static_cast<float>((double)xform.rotation.e[0][1] *
                                                     (double)halfLen);
            double const offsetY = (double)xform.rotation.e[1][1] * (double)halfLen;
            double const offsetZ = (double)xform.rotation.e[2][1] * (double)halfLen;
            Transform top;
            Transform bottom;
            TransformSetIdentity(top);
            bottom = top;
            top.translation.x = static_cast<float>((double)offsetX + (double)xform.translation.x);
            top.translation.y = static_cast<float>(offsetY + (double)xform.translation.y);
            top.translation.z = static_cast<float>((double)xform.translation.z + offsetZ);
            bottom.translation.x = static_cast<float>((double)xform.translation.x -
                                                      (double)offsetX);
            bottom.translation.y = static_cast<float>((double)xform.translation.y - offsetY);
            bottom.translation.z = static_cast<float>((double)xform.translation.z - offsetZ);

            // Both rings (sin / cos kept as doubles for the second).
            float angle = 0.0f;
            for (int index = 0; index < ZONE_RING_POINTS; ++index)
            {
                double const sinA = sin((double)angle);
                double const cosA = cos((double)angle);
                TransformPoint(top, static_cast<float>(sinA * (double)radius), 0.0f,
                               static_cast<float>(cosA * (double)radius), points[CYLINDER_TOP_RING + index]);
                TransformPoint(bottom, static_cast<float>((double)radius * sinA), 0.0f,
                               static_cast<float>((double)radius * cosA), points[CYLINDER_BOTTOM_RING + index]);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP16);
            }
            points[CYLINDER_TOP_CENTRE] = top.translation;
            points[CYLINDER_BOTTOM_CENTRE] = bottom.translation;
            pointCount = CYLINDER_POINTS;
        }
        else
        {
            continue;
        }

        // To the map frame.
        for (int index = 0; index < pointCount; ++index)
            ProjectToFrame(this, frame, points[index]);

        // The ARGB dword; a full vertex buffer ends the build.
        unsigned long const argb = ((unsigned long)colour.a << 24) |
                                   ((unsigned long)colour.r << 16) |
                                   ((unsigned long)colour.g << 8) |
                                   (unsigned long)colour.b;
        if (m_ShadeVertexCount + pointCount >= SHADE_VERTEX_CAPACITY)
            return true;
        for (int index = 0; index < pointCount; ++index)
        {
            vertex->x = points[index].x;
            vertex->y = points[index].y;
            vertex->z = points[index].z;
            vertex->Diffuse = argb;
            ++vertex;
        }

        // The triangles -- a box as two, the cylinder as its side and
        // two fans, the rest as one fan round the last point.
        int const base = m_ShadeVertexCount;
        unsigned short* const index16 = m_ShadeIndices;
        if (pointCount == QUAD_POINTS)
        {
            m_ShadeIndexCount += QUAD_INDICES;
            int at = m_ShadeIndexCount - QUAD_INDICES;
            index16[at++] = (unsigned short)base;
            index16[at++] = (unsigned short)(base + 1);
            index16[at++] = (unsigned short)(base + 2);
            index16[at++] = (unsigned short)base;
            index16[at++] = (unsigned short)(base + 2);
            index16[at++] = (unsigned short)(base + 3);
        }
        else if (shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            int at = m_ShadeIndexCount;
            m_ShadeIndexCount += QUAD_INDICES;
            index16[at++] = (unsigned short)base;
            index16[at++] = (unsigned short)(base + 1);
            index16[at++] = (unsigned short)(base + 2);
            index16[at++] = (unsigned short)base;
            index16[at++] = (unsigned short)(base + 2);
            index16[at++] = (unsigned short)(base + 3);
            m_ShadeIndexCount += 3 * ZONE_RING_POINTS;
            for (int ring = CYLINDER_TOP_RING; ring < CYLINDER_TOP_CENTRE - 1; ++ring)
            {
                index16[at++] = (unsigned short)(base + ring);
                index16[at++] = (unsigned short)(base + ring + 1);
                index16[at++] = (unsigned short)(base + CYLINDER_TOP_CENTRE);
            }
            index16[at++] = (unsigned short)(base + CYLINDER_TOP_CENTRE - 1);
            index16[at++] = (unsigned short)(base + CYLINDER_TOP_RING);
            index16[at++] = (unsigned short)(base + CYLINDER_TOP_CENTRE);
            m_ShadeIndexCount += 3 * ZONE_RING_POINTS;
            for (int ring = CYLINDER_BOTTOM_RING; ring < CYLINDER_BOTTOM_CENTRE - 1; ++ring)
            {
                index16[at++] = (unsigned short)(base + ring);
                index16[at++] = (unsigned short)(base + ring + 1);
                index16[at++] = (unsigned short)(base + CYLINDER_BOTTOM_CENTRE);
            }
            index16[at++] = (unsigned short)(base + CYLINDER_BOTTOM_CENTRE - 1);
            index16[at++] = (unsigned short)(base + CYLINDER_BOTTOM_RING);
            index16[at++] = (unsigned short)(base + CYLINDER_BOTTOM_CENTRE);
        }
        else
        {
            int at = m_ShadeIndexCount;
            m_ShadeIndexCount += pointCount * 3 - 3;
            for (int fan = 0; fan < pointCount - 2; ++fan)
            {
                index16[at++] = (unsigned short)(base + fan);
                index16[at++] = (unsigned short)(base + fan + 1);
                index16[at++] = (unsigned short)(base + pointCount - 1);
            }
            index16[at++] = (unsigned short)(base + pointCount - 2);
            index16[at++] = (unsigned short)base;
            index16[at++] = (unsigned short)(base + pointCount - 1);
        }
        m_ShadeVertexCount += pointCount;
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
    if (m_TerrainVertexCount == 0)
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
    RpVertexSrcDesc desc = MakeTexDesc(m_TerrainVertices, m_TerrainVertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[NAV_MAP_BUFFER_TERRAIN], NAV_MAP_TEXTURE_FVF, m_TerrainVertexCount, &desc,
                              &m_TerrainVBOffset))
        return;

    // The indices.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                         &indexOffset, m_TerrainIndices,
                                         (unsigned)m_TerrainIndexCount) != 0)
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

// Group consecutive zones by texture and keep exclusion zones black with smooth edges.
// Retail: 0x0049b600
bool CNNNavMap::BuildTerrainPatches()
{
    int const zoneCount = (int)m_MapZones.size();

    // Nothing moved -- once a second count the visited
    // terrain zones, and rebuild only when that count changed.
    if (m_PanOffset.x == m_TerrainCachePan[0] && m_PanOffset.y == m_TerrainCachePan[1] &&
        m_PanOffset.z == m_TerrainCachePan[2] && m_TerrainCacheZoom == m_ZoomScale &&
        m_TerrainCacheSystem == m_CurrentSystem->GetID())
    {
        double const sum = GetClientFrameTimeCapped() + (double)m_TerrainRecheckTimer;
        m_TerrainRecheckTimer = (float)sum;
        if (sum < ZONE_RECHECK_SECONDS) // x87: unordered goes on
            return false;
        m_TerrainRecheckTimer = static_cast<float>(sum - ZONE_RECHECK_SECONDS);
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
            return false;
        m_TerrainZoneCount = count;
    }

    // The view it is built for, the frame, everything emptied.
    m_TerrainCachePan[0] = m_PanOffset.x;
    m_TerrainCachePan[1] = m_PanOffset.y;
    m_TerrainCachePan[2] = m_PanOffset.z;
    m_TerrainCacheZoom = m_ZoomScale;
    m_TerrainCacheSystem = m_CurrentSystem->GetID();
    NavMapFrame const frame = MakeZoneFrame(this);
    m_TerrainVertexCount = 0;
    m_TerrainIndexCount = 0;
    m_TerrainPatchCount = 0;
    TerrainShape previousShape = TERRAIN_SHAPE_NONE;
    NavMapTexVertex* vertex = m_TerrainVertices;

    for (int zoneIndex = 0; zoneIndex < zoneCount; ++zoneIndex)
    {
        Universe::IZone const* const zone = m_MapZones[(size_t)zoneIndex];
        unsigned long const properties = zone->GetProperties();
        if ((properties & (Universe::ZONE_PROP_OBJECT_ZONE | Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0)
            continue;
        if (!m_DebugShowAll && !IsZoneVisited(zone, VISIT_SHOWN))
            continue;

        // The terrain texture by the first property bit; a nebula
        // zone takes its fog colour, brightened by 1.5 and clamped to 1.
        TerrainShape shape = TERRAIN_SHAPE_NONE;
        bool noJitter = false;
        float colour[3] = {0.0f, 0.0f, 0.0f};
        if ((properties & 0x40) != 0)
            shape = TERRAIN_SHAPE_ASTEROIDS;
        else if ((properties & 0x80) != 0)
            shape = TERRAIN_SHAPE_DEBRIS;
        else if ((properties & 0x100) != 0)
            shape = TERRAIN_SHAPE_ICE;
        else if ((properties & 0x200) != 0)
            shape = TERRAIN_SHAPE_LAVA;
        else if ((properties & 0x400) != 0)
            shape = TERRAIN_SHAPE_NOMAD_ASTEROIDS;
        else if ((properties & 0x800) != 0)
            shape = TERRAIN_SHAPE_ICE_SECOND;
        else if ((properties & 0x1000) != 0)
            shape = TERRAIN_SHAPE_MINES;
        else if ((properties & 0x2000) != 0)
            shape = TERRAIN_SHAPE_BADLANDS;
        else if ((properties & Universe::ZONE_PROP_NEBULA) != 0)
        {
            shape = TERRAIN_SHAPE_DUST_CLOUD;
            Vector const& tint = zone->GetFogColor();
            colour[0] = static_cast<float>((double)tint.x * (double)NAV_MAP_ZONE_COLOUR_BOOST);
            colour[1] = static_cast<float>((double)tint.y * (double)NAV_MAP_ZONE_COLOUR_BOOST);
            colour[2] = static_cast<float>((double)tint.z * (double)NAV_MAP_ZONE_COLOUR_BOOST);
            for (int channel = 0; channel < 3; ++channel)
            {
                if (colour[channel] > 1.0f) // x87: kept unless greater
                    colour[channel] = 1.0f;
            }
        }

        // Exclusion zones are black dust clouds, unjittered; no texture
        // at all (or a missing shape) is no patch.
        if ((properties & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0)
        {
            colour[0] = 0.0f;
            colour[1] = 0.0f;
            colour[2] = 0.0f;
            shape = TERRAIN_SHAPE_DUST_CLOUD;
            noJitter = true;
        }
        else if (shape == TERRAIN_SHAPE_NONE)
        {
            continue;
        }
        if (m_TerrainShapes[shape] == nullptr)
            continue;

        // Zones past the room of the vertex and index buffers or of the patch arrays are not
        // drawn (the original writes past them).
        if (m_TerrainVertexCount + TERRAIN_ZONE_VERTICES > TERRAIN_VERTEX_CAPACITY ||
            m_TerrainIndexCount + TERRAIN_ZONE_INDICES > TERRAIN_INDEX_CAPACITY ||
            (shape != previousShape && m_TerrainPatchCount == TERRAIN_PATCHES))
            break;

        // Opaque, fading with the zoom during a transition, faint in
        // the zoomed view.
        int alpha = 0xff;
        if (m_Transition)
            alpha = (int)((double)NAV_MAP_TERRAIN_ALPHA_SPAN /
                                         (double)m_ZoomScale +
                                     (double)NAV_MAP_TERRAIN_ALPHA_BASE);
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            alpha = TERRAIN_ZOOMED_ALPHA;

        // A texture change opens a new patch.
        if (shape != previousShape)
        {
            int const patch = m_TerrainPatchCount;
            m_TerrainMinIndex[patch] = m_TerrainVertexCount;
            m_TerrainPatchShape[patch] = shape;
            m_TerrainNumVertices[patch] = 0;
            m_TerrainStartIndex[patch] = m_TerrainIndexCount;
            m_TerrainPatchIndexCount[patch] = 0;
            previousShape = shape;
            m_TerrainPatchCount = patch + 1;
        }

        // White at that alpha, or the dust cloud's colour.
        unsigned long argb = ((unsigned long)alpha << 24) | WHITE_RGB;
        if (shape == TERRAIN_SHAPE_DUST_CLOUD)
        {
            int const red = (int)((double)colour[0] * (double)NAV_MAP_COLOR_BYTE_SCALE);
            int const green = (int)((double)colour[1] * (double)NAV_MAP_COLOR_BYTE_SCALE);
            int const blue = (int)((double)colour[2] * (double)NAV_MAP_COLOR_BYTE_SCALE);
            unsigned long packed = ((unsigned long)red & 0xff) | ((unsigned long)alpha << 8);
            packed = (packed << 8) | ((unsigned long)green & 0xff);
            packed = (packed << 8) | ((unsigned long)blue & 0xff);
            argb = packed;
        }

        // The zone in map units; spheres and ellipsoids only.
        Vector const size = ZoneMapSize(zone, m_SystemScale);
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        unsigned const zoneShape = zone->GetShape();
        Vector points[TERRAIN_ZONE_VERTICES];
        if (zoneShape == Universe::ZONE_SHAPE_SPHERE)
        {
            // 32 points round the sphere's equator.
            float angle = 0.0f;
            for (int index = 0; index < TERRAIN_RING_POINTS; ++index)
            {
                float const localX = static_cast<float>(sin((double)angle) * (double)size.x);
                float const localZ = static_cast<float>(cos((double)angle) * (double)size.x);
                TransformPoint(xform, localX, 0.0f, localZ, points[index]);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP32);
                if (!noJitter)
                    JitterTerrainPoint(points[index]);
            }
        }
        else if (zoneShape == Universe::ZONE_SHAPE_ELLIPSOID)
        {
            // 32 points of the ellipsoid's outline.
            float angle = 0.0f;
            for (int index = 0; index < TERRAIN_RING_POINTS; ++index)
            {
                ZoneEllipsePoint(zone, angle, m_SystemScale, xform, points[index]);
                if (!noJitter)
                    JitterTerrainPoint(points[index]);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP32);
            }
        }
        else
        {
            continue;
        }
        // The centre, jittered the same way.
        points[TERRAIN_CENTRE] = xform.translation;
        if (!noJitter)
            JitterTerrainPoint(points[TERRAIN_CENTRE]);

        // To the map frame.
        for (int index = 0; index < TERRAIN_ZONE_VERTICES; ++index)
            ProjectToFrame(this, frame, points[index]);

        // The vertices -- the texture spans 1 / (zoom * 0.09) map
        // units round the centre.
        int const base = m_TerrainVertexCount;
        m_TerrainVertexCount = base + TERRAIN_ZONE_VERTICES;
        m_TerrainNumVertices[m_TerrainPatchCount - 1] += TERRAIN_ZONE_VERTICES;
        double const uvScale = NAV_MAP_ONE / ((double)m_ZoomScale *
                                             (double)NAV_MAP_TERRAIN_UV_SCALE);
        for (int index = 0; index < TERRAIN_RING_POINTS; ++index)
        {
            vertex->x = points[index].x;
            vertex->y = points[index].y;
            vertex->z = points[index].z;
            vertex->Diffuse = argb;
            vertex->u = static_cast<float>(((double)points[index].x -
                                            (double)points[TERRAIN_CENTRE].x) * uvScale + NAV_MAP_HALF_D);
            vertex->v = static_cast<float>(((double)points[index].y -
                                            (double)points[TERRAIN_CENTRE].y) * uvScale + NAV_MAP_HALF_D);
            ++vertex;
        }
        vertex->x = points[TERRAIN_CENTRE].x;
        vertex->y = points[TERRAIN_CENTRE].y;
        vertex->z = points[TERRAIN_CENTRE].z;
        vertex->Diffuse = argb;
        vertex->u = 0.5f;
        vertex->v = 0.5f;
        ++vertex;

        // A triangle per ring point round the centre.
        m_TerrainPatchIndexCount[m_TerrainPatchCount - 1] += TERRAIN_ZONE_INDICES;
        unsigned short* const index16 = m_TerrainIndices;
        for (int fan = 0; fan < TERRAIN_RING_POINTS - 1; ++fan)
        {
            index16[m_TerrainIndexCount++] = (unsigned short)(base + fan);
            index16[m_TerrainIndexCount++] = (unsigned short)(base + fan + 1);
            index16[m_TerrainIndexCount++] = (unsigned short)(base + TERRAIN_CENTRE);
        }
        index16[m_TerrainIndexCount++] = (unsigned short)(base + TERRAIN_RING_POINTS - 1);
        index16[m_TerrainIndexCount++] = (unsigned short)base;
        index16[m_TerrainIndexCount++] = (unsigned short)(base + TERRAIN_CENTRE);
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
    double const sum = GetClientFrameTimeCapped() + (double)m_TradeLaneFrameTimer;
    m_TradeLaneFrameTimer = (float)sum;
    if (sum > (double)g_NavMapTradeLaneFrameSeconds) // x87: on only when greater
    {
        m_TradeLaneFrameTimer = (float)(sum - (double)g_NavMapTradeLaneFrameSeconds);
        int const frame = m_TradeLaneFrame + 1;
        m_TradeLaneFrame = frame;
        if (frame >= TRADE_LANE_FRAMES)
            m_TradeLaneFrame = 0;
    }

    bool const rebuilt = BuildTradeLanes();
    if (m_TradeLaneVertexCount == 0)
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
    RpVertexSrcDesc desc = MakeTexDesc(m_TradeLaneVertices, m_TradeLaneVertexCount);
    if (!NavMapUploadVertices(rebuilt, &g_NavMapBufferHandles[NAV_MAP_BUFFER_TRADE_LANE], NAV_MAP_TEXTURE_FVF, m_TradeLaneVertexCount,
                              &desc, &m_TradeLaneVBOffset))
        return;

    // The indices, the triangle list.
    unsigned indexOffset = 0;
    if (g_NavMapIndexBuffer->CopyIndices(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                         &indexOffset, m_TradeLaneIndices,
                                         (unsigned)m_TradeLaneIndexCount) != 0)
        return;
    if (g_NavMapIndexBuffer->SelectIB(reinterpret_cast<void*>(SCRATCH_INDEX_BUFFER),
                                      m_TradeLaneVBOffset, 0, 0) != 0)
        return;
    g_NavMapDraw->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, (unsigned)m_TradeLaneVertexCount, indexOffset,
                                       (unsigned)m_TradeLaneIndexCount);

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
    m_TradeLaneVertexCount = 0;
    m_TradeLaneIndexCount = 0;

    // The frame and the band's half width from the zoom.
    NavMapFrame const frame = MakeZoneFrame(this);
    float const zoomM1 = static_cast<float>((double)m_ZoomScale - 1.0);
    float const halfWidth = static_cast<float>((double)zoomM1 *
                                                   (double)NAV_MAP_LANE_WIDTH_PER_ZOOM *
                                                   (double)NAV_MAP_LANE_WIDTH_SCALE +
                                               (double)NAV_MAP_LANE_WIDTH_BASE);
    if (segmentCount <= 0)
        return true;

    // Both buffers grown to the segment count.
    if (segmentCount > m_TradeLaneCapacity)
    {
        operator delete(m_TradeLaneVertices);
        operator delete(m_TradeLaneIndices);
        m_TradeLaneVertices =
            static_cast<NavMapTexVertex*>(operator new(
                segmentCount * TRADE_LANE_VERTICES_PER_SEGMENT * sizeof(NavMapTexVertex)));
        m_TradeLaneIndices =
            static_cast<unsigned short*>(operator new(
                segmentCount * TRADE_LANE_INDICES_PER_SEGMENT * sizeof(unsigned short)));
        m_TradeLaneCapacity = segmentCount;
    }

    NavMapTexVertex* vertex = m_TradeLaneVertices;
    unsigned short* const index16 = m_TradeLaneIndices;
    for (int segment = 0; segment < segmentCount; ++segment)
    {
        // Both ends to the map frame.
        NavMapSegment const& lane = m_LaneSegments[(size_t)segment];
        Vector from;
        Vector to;
        from = lane.Start;
        to = lane.End;
        ProjectToFrame(this, frame, from);
        ProjectToFrame(this, frame, to);

        // Four triangles form a quad on each side of the line.
        int const base = m_TradeLaneVertexCount;
        int at = m_TradeLaneIndexCount;
        m_TradeLaneIndexCount += TRADE_LANE_INDICES_PER_SEGMENT;
        int const offsets[TRADE_LANE_INDICES_PER_SEGMENT] = {0, 1, 2, 2, 3, 1, 4, 5, 6, 6, 7, 5};
        for (int corner = 0; corner < TRADE_LANE_INDICES_PER_SEGMENT; ++corner)
            index16[at++] = (unsigned short)(base + offsets[corner]);
        m_TradeLaneVertexCount = base + TRADE_LANE_VERTICES_PER_SEGMENT;

        // The side offset from atan2(dx, dy) + a quarter turn -- sin
        // times the half width unrounded; cos rounded, times the half width, used unrounded on
        // this side and rounded on the other.
        double const dx = (double)to.x - (double)from.x;
        double const dy = (double)to.y - (double)from.y;
        double const angle = atan2(dx, dy) + NAV_MAP_QUARTER_TURN;
        double const sideX = sin(angle) * (double)halfWidth;
        float const cosF = (float)cos(angle);
        double const sideY = (double)cosF * (double)halfWidth;
        float const sideYF = (float)sideY;
        float const nearPlusX = static_cast<float>(sideX + (double)from.x);
        float const nearPlusY = static_cast<float>((double)from.y + sideY);
        float const farPlusX = static_cast<float>(sideX + (double)to.x);
        float const farPlusY = static_cast<float>((double)to.y + sideY);
        float const nearMinusX = static_cast<float>(-sideX + (double)from.x);
        float const nearMinusY = static_cast<float>((double)from.y + static_cast<double>(-sideYF));
        float const farMinusX = static_cast<float>(-sideX + (double)to.x);
        float const farMinusY = static_cast<float>((double)to.y + static_cast<double>(-sideYF));

        // The eight vertices -- on the line opaque at u 0.5, at the
        // edges transparent at u 1; v 0 at From, 1 at To.
        NavMapTexVertex const band[TRADE_LANE_VERTICES_PER_SEGMENT] = {
            {from.x, from.y, from.z, OPAQUE_WHITE, 0.5f, 0.0f},
            {nearPlusX, nearPlusY, from.z, WHITE_RGB, 1.0f, 0.0f},
            {to.x, to.y, to.z, OPAQUE_WHITE, 0.5f, 1.0f},
            {farPlusX, farPlusY, to.z, WHITE_RGB, 1.0f, 1.0f},
            {from.x, from.y, from.z, OPAQUE_WHITE, 0.5f, 0.0f},
            {nearMinusX, nearMinusY, from.z, WHITE_RGB, 1.0f, 0.0f},
            {to.x, to.y, to.z, OPAQUE_WHITE, 0.5f, 1.0f},
            {farMinusX, farMinusY, to.z, WHITE_RGB, 1.0f, 1.0f}};
        for (int corner = 0; corner < TRADE_LANE_VERTICES_PER_SEGMENT; ++corner)
        {
            *vertex = band[corner];
            ++vertex;
        }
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
    // TransformXform, unlike BindMapModelview), the line state, one triangle list.
    Vector const depth = {0.0f, 0.0f, NAV_MAP_ZONE_DEPTH};
    Transform model;
    model.rotation = m_MapRotation;
    model.translation = depth;
    Win3DBindModelview(nullptr, &model);
    BeginOutlineBatch();

    // The map frame at the current pan / zoom. MakeZoneFrame's sums, except that the pan term
    // is rounded per component and added by Win3DVec3Add: the corner -m_MapSize / 2
    // (Win3DVec3Sub from zero), moved out by half the size times (zoom - 1) (the x product
    // rounded, y / z not), plus the pan times the zoom; the size times the zoom.
    Vector half;
    half.x = m_MapSize.x * NAV_MAP_HALF;
    half.y = m_MapSize.y * NAV_MAP_HALF;
    half.z = m_MapSize.z * NAV_MAP_HALF;
    Vector const zero = {0.0f, 0.0f, 0.0f};
    Vector corner;
    Win3DVec3Sub(&corner, &zero, &half);
    float const zoomM1 = static_cast<float>((double)m_ZoomScale - 1.0);
    float const growX = static_cast<float>((double)(m_MapSize.x * NAV_MAP_HALF) * (double)zoomM1);
    Vector shifted;
    shifted.x = static_cast<float>((double)corner.x - (double)growX);
    shifted.y = static_cast<float>((double)corner.y -
                                   (double)(m_MapSize.y * NAV_MAP_HALF) *
                                       (double)zoomM1);
    shifted.z = static_cast<float>((double)corner.z -
                                   (double)(m_MapSize.z * NAV_MAP_HALF) *
                                       (double)zoomM1);
    Vector panZoom;
    panZoom.x = static_cast<float>((double)m_PanOffset.x * (double)m_ZoomScale);
    panZoom.y = static_cast<float>((double)m_PanOffset.y * (double)m_ZoomScale);
    panZoom.z = static_cast<float>((double)m_PanOffset.z * (double)m_ZoomScale);
    Vector origin;
    Win3DVec3Add(&origin, &shifted, &panZoom);
    NavMapFrame frame;
    frame.Origin = origin;
    frame.Size.x = static_cast<float>((double)m_MapSize.x * (double)m_ZoomScale);
    frame.Size.y = static_cast<float>((double)m_MapSize.y * (double)m_ZoomScale);
    frame.Size.z = static_cast<float>((double)m_MapSize.z * (double)m_ZoomScale);

    std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones();
    int batchPoints = 0;
    for (std::list<Universe::SystemZone>::const_iterator it = zones->begin(); it != zones->end(); ++it)
    {
        Universe::IZone const* const zone = it->Zone;

        // The zone's size and transform in map units, then its outline points by shape.
        Vector size = ZoneMapSize(zone, m_SystemScale);
        Transform const xform = ZoneMapTransform(zone, m_SystemScale);
        Vector points[ZONE_RING_POINTS];
        int pointCount = 0;
        switch (zone->GetShape())
        {
        case Universe::ZONE_SHAPE_SPHERE:
        {
            // 16 points round the equator (the local XZ plane).
            pointCount = ZONE_RING_POINTS;
            float angle = 0.0f;
            for (int index = 0; index < ZONE_RING_POINTS; ++index)
            {
                float const localX = static_cast<float>(sin((double)angle) * (double)size.x);
                float const localZ = static_cast<float>(cos((double)angle) * (double)size.x);
                TransformPoint(xform, localX, 0.0f, localZ, points[index]);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP16);
            }
            break;
        }
        case Universe::ZONE_SHAPE_ELLIPSOID:
        {
            // 16 points of the outline in the world XZ plane: the surface distance along
            // (sin, 0, cos) through GetRadiusAlong, times m_SystemScale, about the centre (the
            // products unrounded, each sum rounded to float).
            pointCount = ZONE_RING_POINTS;
            float angle = 0.0f;
            for (int index = 0; index < ZONE_RING_POINTS; ++index)
            {
                Vector dir;
                dir.y = 0.0f;
                dir.x = (float)sin((double)angle);
                dir.z = (float)cos((double)angle);
                double const radius = zone->GetRadiusAlong(dir) * (double)m_SystemScale;
                points[index].x = static_cast<float>((double)dir.x * radius +
                                                     (double)xform.translation.x);
                points[index].y = static_cast<float>((double)dir.y * radius +
                                                     (double)xform.translation.y);
                points[index].z = static_cast<float>((double)dir.z * radius +
                                                     (double)xform.translation.z);
                angle = static_cast<float>((double)angle + (double)NAV_MAP_STEP16);
            }
            break;
        }
        case Universe::ZONE_SHAPE_BOX:
        {
            // The four top corners.
            size.x = size.x * NAV_MAP_HALF;
            pointCount = QUAD_POINTS;
            size.y = size.y * NAV_MAP_HALF;
            size.z = size.z * NAV_MAP_HALF;
            TransformPoint(xform, size.x, size.y, size.z, points[0]);
            TransformPoint(xform, -size.x, size.y, size.z, points[1]);
            TransformPoint(xform, -size.x, size.y, -size.z, points[2]);
            TransformPoint(xform, size.x, size.y, -size.z, points[3]);
            break;
        }
        case Universe::ZONE_SHAPE_CYLINDER:
        {
            // The side through the axis: radius Size.x, half length Size.y / 2.
            size.y = size.y * NAV_MAP_HALF;
            pointCount = QUAD_POINTS;
            TransformPoint(xform, size.x, size.y, 0.0f, points[0]);
            TransformPoint(xform, -size.x, size.y, 0.0f, points[1]);
            TransformPoint(xform, -size.x, -size.y, 0.0f, points[2]);
            TransformPoint(xform, size.x, -size.y, 0.0f, points[3]);
            break;
        }
        default:
            // Ring, mesh and invalid zones have no outline.
            break;
        }

        if (pointCount != 0)
        {
            // To the map frame, then a closed loop of red bands (opaque on the line, fading
            // to transparent at the edges).
            for (int index = 0; index < pointCount; ++index)
                ProjectToFrame(this, frame, points[index]);
            ColorRGBA8 const centre = {0xff, 0x00, 0x00, 0xff};
            ColorRGBA8 const edge = {0x1f, 0x00, 0x00, 0x00};
            for (int index = 0; index < pointCount - 1; ++index)
            {
                Vector from = points[index];
                Vector to = points[index + 1];
                NavMapDrawBand(&from.x, &to.x, centre, edge, NAV_MAP_OUTLINE_WIDTH);
            }
            Vector last = points[pointCount - 1];
            Vector first = points[0];
            NavMapDrawBand(&last.x, &first.x, centre, edge, NAV_MAP_OUTLINE_WIDTH);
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
