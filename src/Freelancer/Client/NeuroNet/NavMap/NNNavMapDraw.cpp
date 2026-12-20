// The nav map's drawing: Draw and the helpers only it reaches (the map meshes, the jump
// links and routes, the labels and the group markers). The zone shading, the terrain
// patches, the trade lanes and the zone outlines are in NNNavMapZones.cpp. See NNNavMap.h.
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
#include "Common/Archetype.h"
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
#include "RendComp/RendComp.h"
#include "Common/DecompExtended.h"

#include <math.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

// Constants local to this file.
namespace
{
    // The render flags of the map meshes, and of the item meshes, which pick their LOD by
    // distance. 0x200 has no name: nothing in RendComp reads it.
    constexpr unsigned long NAV_MAP_MESH_DRAW_FLAGS = DRAW_NO_CULL | 0x200;
    constexpr unsigned long NAV_MAP_ITEM_DRAW_FLAGS = NAV_MAP_MESH_DRAW_FLAGS | DRAW_PICK_SWITCH;
    // PlaceLabel nudges a label by up to this many pixels less one.
    constexpr int LABEL_NUDGE_STEPS = 15;
} // namespace

// Types and helpers local to this file.
namespace
{
    char const NAV_MAP_LEGEND_MESH[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_legend.3db";
    char const NAV_MAP_GROUP_MARKER_MESH[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\NAV_playership.3db";

    // 1/255 rounded to float.
    float const NAV_MAP_INV255 = 0.003921568859368563f;
    // A system-view item is drawn only from this size on (Size * m_SystemScale).
    float const NAV_MAP_MIN_DRAW_SIZE = 550.0f;
    // The zoomed view draws an item only within this (squared) of the pan.
    float const NAV_MAP_ZOOM_DRAW_DIST2 = 0.30000001192092896f;
    // The half gap between a two-digit waypoint number's digits.
    float const NAV_MAP_DIGIT_HALF_GAP = 0.00800000037997961f;
    // A numberless waypoint marker is drawn at 0.4 of its size.
    float const NAV_MAP_PLAIN_MARKER_SCALE = 0.4000000059604645f;
    // The flat map's depth in the info-card / legend / base-list modes.
    float const NAV_MAP_FLAT_DEPTH = -0.7099999785423279f;
    // The colour of a plain jump link band at its centre line and at its edges, bytes R, G, B, A
    // ([NavMap] jump_link_colour, jump_link_edge_colour).
    ColorRGBA8 s_JumpLinkColour = {0x00, 0x40, 0x80, 0xff};
    ColorRGBA8 s_JumpLinkEdgeColour = {0x00, 0x10, 0x20, 0x00};

    const DecompExtended::Key NAV_MAP_DRAW_KEYS[] = {
        DecompExtended::Colour("NavMap", "jump_link_colour", &s_JumpLinkColour,
                             DecompExtended::Rgba(0, 64, 128, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of a jump connection on the universe map along its centre "
                             "line; the band fades to jump_link_edge_colour at its sides."),
        DecompExtended::Colour("NavMap", "jump_link_edge_colour", &s_JumpLinkEdgeColour,
                             DecompExtended::Rgba(0, 16, 32, 0), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of a jump connection on the universe map at the sides of "
                             "its band."),
    };

    DecompExtended::Registration s_NavMapDrawKeysRegistration(NAV_MAP_DRAW_KEYS);

    // The route bands' half-width (a plain jump link's is g_NavMapJumpLinkWidth).
    float const NAV_MAP_LINK_WIDTH = 0.004999999888241291f;
    float const NAV_MAP_ROUTE_WIDTH = 0.003500000108033419f;
    // 255 in double.
    double const NAV_MAP_BYTE_MAX = 255.0;
    // The group markers' size factor.
    float const NAV_MAP_GROUP_MARKER_FACTOR = 60.0f;
    // A label's height from the font's fixed height.
    float const NAV_MAP_LABEL_HEIGHT_SCALE = 33.333335876464844f;
    float const NAV_MAP_LABEL_HEIGHT_FACTOR = 0.017999999225139618f;
    // The label frame's half extents.
    float const NAV_MAP_LABEL_FRAME_X = 0.20000000298023224f;
    float const NAV_MAP_LABEL_FRAME_Y = 0.18000000715255737f;
    // The label's lift, the second projection's depth offset and the projected box's height.
    float const NAV_MAP_LABEL_LIFT = 0.05000000074505806f;
    float const NAV_MAP_LABEL_BACK = 0.10000000149011612f;
    float const NAV_MAP_LABEL_BOX_H = 0.029999999329447746f;
    // The rect test shrinks X by 0.9 and widens W by 1.2 (doubles).
    double const NAV_MAP_LABEL_RECT_X = 0.9;
    double const NAV_MAP_LABEL_RECT_W = 1.2;
    // A placed label reserves 1.4 times its size.
    float const NAV_MAP_LABEL_RESERVE = 1.399999976158142f;
    // The label frame's bounds.
    float const NAV_MAP_LABEL_MAX_RIGHT = 0.20999999344348907f;
    float const NAV_MAP_LABEL_MIN_LEFT = -0.20999999344348907f;

    // Win3DColor4Ub with the four bytes of an RGBA quad (every colour call of the band drawers
    // loads them from memory as R, G, B, A).
    void BandColor(ColorRGBA8 const& colour)
    {
        Win3DColor4Ub(colour.r, colour.g, colour.b, colour.a);
    }

    // The corners NavMapDrawBand / NavMapDrawTexturedBand compute from the segment From -> To
    // and the half width: the side offset from the angle atan2(dx, dy) + a quarter turn, with
    // mixed rounding (the x offset is used unrounded once, the y offset is
    // float(float(cos) * W)).
    struct NavMapBand
    {
        float FromPlus[2]; // From + side (x unrounded side, y rounded)
        float ToPlus[2];  // To + side (both rounded)
        float FromMinus[2]; // From - side
        float ToMinus[2];  // To - side
    };

    NavMapBand MakeBand(float const* from, float const* to, float width)
    {
        // atan2 of (To.x - From.x, To.y - From.y) plus the constant, sin / cos of it; cos is
        // rounded to float before its multiply, sin is not.
        double const dx = (double)to[0] - (double)from[0];
        double const dy = (double)to[1] - (double)from[1];
        double const angle = atan2(dx, dy) + NAV_MAP_QUARTER_TURN;
        float const cosF = (float)cos(angle);
        double const sideX = sin(angle) * (double)width;
        float const sideXF = (float)sideX;
        float const sideYF =
            (float)((double)cosF * (double)width);
        NavMapBand band;
        band.FromPlus[0] = (float)(sideX + (double)from[0]);
        band.FromPlus[1] = (float)((double)sideYF + (double)from[1]);
        band.ToPlus[0] = (float)((double)sideXF + (double)to[0]);
        band.ToPlus[1] = (float)((double)sideYF + (double)to[1]);
        // The other side, from the rounded
        // offsets.
        band.FromMinus[0] = (float)((double)from[0] - (double)sideXF);
        band.FromMinus[1] = (float)((double)from[1] - (double)sideYF);
        band.ToMinus[0] = (float)((double)to[0] - (double)sideXF);
        band.ToMinus[1] = (float)((double)to[1] - (double)sideYF);
        return band;
    }

    // NavMapDrawBand with texture coordinates: u 0.5 on the line, 1 at the edges; v 0 at From,
    // 1 at To.
    // Retail: 0x00498730
    void NavMapDrawTexturedBand(float const* from, float const* to,
                                ColorRGBA8 const& centerColour, ColorRGBA8 const& edgeColour,
                                float width)
    {
        NavMapBand const band = MakeBand(from, to, width);
        BandColor(centerColour);
        Win3DTexCoord2f(NAV_MAP_HALF, 0.0f);
        Win3DVertex3f(from[0], from[1], from[2]);
        BandColor(edgeColour);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.FromPlus[0], band.FromPlus[1], from[2]);
        BandColor(centerColour);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        BandColor(edgeColour);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(band.ToPlus[0], band.ToPlus[1], to[2]);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.FromPlus[0], band.FromPlus[1], from[2]);

        BandColor(centerColour);
        Win3DTexCoord2f(NAV_MAP_HALF, 0.0f);
        Win3DVertex3f(from[0], from[1], from[2]);
        BandColor(edgeColour);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.FromMinus[0], band.FromMinus[1], from[2]);
        BandColor(centerColour);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        Win3DTexCoord2f(NAV_MAP_HALF, 1.0f);
        Win3DVertex3f(to[0], to[1], to[2]);
        BandColor(edgeColour);
        Win3DTexCoord2f(1.0f, 1.0f);
        Win3DVertex3f(band.ToMinus[0], band.ToMinus[1], to[2]);
        Win3DTexCoord2f(1.0f, 0.0f);
        Win3DVertex3f(band.FromMinus[0], band.FromMinus[1], from[2]);
    }

    // The mesh draw every map piece goes through: the renderer's draw of (Camera, instance,
    // 1.0f, flags, 0, 0).
    void DrawHolder(CMeshHolder* holder, CSpaceCamera* camera, unsigned long flags)
    {
        holder->Render(camera, flags);
    }
} // namespace

CI3DMathEngine* NavMapMath()
{
    return MathEngineCached(g_NavMapMath);
}

void BindMapModelview(CNNNavMap const* map, float depth)
{
    Transform offset;
    offset.rotation = map->GetMapRotation();
    offset.translation = {0.0f, 0.0f, depth};
    Transform model;
    model.rotation = map->GetMapRotation();
    Vector zero = {0.0f, 0.0f, 0.0f};
    CI3DMathEngine* const math = NavMapMath();
    math->TransformXform(model.translation, offset, zero);
    Win3DBindModelview(nullptr, &model);
}

void BeginMapLines(CNNNavMap const* map, float depth)
{
    BindMapModelview(map, depth);
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
}

// Append a strip on each side of the segment, fading from the centre colour to the edges.
// Retail: 0x00498470
void NavMapDrawBand(float const* from, float const* to, ColorRGBA8 const& centerColour,
                    ColorRGBA8 const& edgeColour, float width)
{
    NavMapBand const band = MakeBand(from, to, width);
    BandColor(centerColour);
    Win3DVertex3f(from[0], from[1], from[2]);
    BandColor(edgeColour);
    Win3DVertex3f(band.FromPlus[0], band.FromPlus[1], from[2]);
    BandColor(centerColour);
    Win3DVertex3f(to[0], to[1], to[2]);
    Win3DVertex3f(to[0], to[1], to[2]);
    BandColor(edgeColour);
    Win3DVertex3f(band.ToPlus[0], band.ToPlus[1], to[2]);
    Win3DVertex3f(band.FromPlus[0], band.FromPlus[1], from[2]);

    BandColor(centerColour);
    Win3DVertex3f(from[0], from[1], from[2]);
    BandColor(edgeColour);
    Win3DVertex3f(band.FromMinus[0], band.FromMinus[1], from[2]);
    BandColor(centerColour);
    Win3DVertex3f(to[0], to[1], to[2]);
    Win3DVertex3f(to[0], to[1], to[2]);
    BandColor(edgeColour);
    Win3DVertex3f(band.ToMinus[0], band.ToMinus[1], to[2]);
    Win3DVertex3f(band.FromMinus[0], band.FromMinus[1], from[2]);
}

// ----------------------------------------------------------------------------------------
// Draw
// ----------------------------------------------------------------------------------------

// Draw the map in its own viewport and restore the window camera before labels and tools.
// Retail: 0x004926d0
void CNNNavMap::Draw()
{
    // The frame's controls as two null-terminated lists on the stack, taken at entry.
    CWinControl* const panels[14] = {m_RightWindow,
                                    m_LeftWindow,
                                    m_InfoTitle,
                                    m_InfoText,
                                    m_ClearAllWaypointsButton,
                                    m_ClearAllWaypointsText,
                                    m_AbortMissionButton,
                                    m_AbortMissionText,
                                    m_AbortYesButton,
                                    m_AbortYesText,
                                    m_AbortNoButton,
                                    m_AbortNoText,
                                    m_ObjectiveScroll,
                                    nullptr};
    CWinControl* const tools[36] = {m_UniverseButton,   m_LabelButton,       m_ShipButton,
                                   m_CloseButton,      m_DebugText,         m_TeleportButton,
                                   m_TeleportText,     m_NoBestPathText,
                                   m_PhysicalFilter,   m_LegendFilter,      m_BaseListFilter,
                                   m_PoliticalFilter,  m_FactionLabels[0],  m_FactionLabels[1],
                                   m_FactionLabels[2], m_FactionLabels[3],  m_PatrolFilter,
                                   m_MissionFilter,    m_MineableFilter,    m_FilterTitle,
                                   m_NeutralFilter,    m_HostileFilter,     m_FriendlyFilter,
                                   m_InZoomButton,     m_OutZoomButton,     m_InfoButton,
                                   m_ClearWaypointButton, m_OptionBridge,   m_SetWaypointButton,
                                   m_BestPathButton,   m_JumpGateButton,    m_SelectObjectButton,
                                   m_InfoCard,
                                   m_CloseInfocardButton, m_CloseInfocardText, nullptr};

    // The side panels' controls first (Draw on the visible ones).
    for (int index = 0; panels[index] != nullptr; ++index)
    {
        if (panels[index]->HasFlag(WIN3D_VISIBLE))
            panels[index]->Draw();
    }

    // The briefing's three.
    if (m_Briefing != 0)
    {
        m_MissionBriefingText->Draw();
        m_ContinueButton->Draw();
        m_ContinueText->Draw();
    }

    // The objective rows (the hovered one, m_HoveredObjective, last, over
    // the rest), then their wire joins.
    for (int index = 0; index < OBJECTIVE_ROWS; ++index)
    {
        CWinControl* const objective = m_MissionObjective[index];
        if (objective != nullptr && objective->HasFlag(WIN3D_VISIBLE) && index != m_HoveredObjective)
            objective->Draw();
        CWinControl* const text = m_ObjectiveText[index];
        if (text != nullptr && text->HasFlag(WIN3D_VISIBLE))
            text->Draw();
    }
    for (int index = 0; index < OBJECTIVE_ROWS; ++index)
    {
        CWinControl* const objective = m_MissionObjective[index];
        if (objective != nullptr && objective->HasFlag(WIN3D_VISIBLE) && index == m_HoveredObjective)
            objective->Draw();
    }
    CWireStaticControl::JoinColumn(m_MissionObjective, OBJECTIVE_ROWS);

    // Flush the overlay batches while the panels slide, or while they
    // are shut with the clear-all button up.
    if (CButtonMover::IsActive() ||
        (m_SidePanelsOpen == 0 && m_ClearAllWaypointsButton->HasFlag(WIN3D_VISIBLE)))
        Win3DFlushBeforeOverlayDraw();

    CWinControl::DrawStaticMesh();

    // The viewport cut to the map frame (clipped to the surface), the
    // map camera in; the old viewport kept.
    int savedViewport[4];
    Win3DGetViewport(WIN3D_QUERY_VIEWPORT, savedViewport);
    int width = (int)m_ScreenRectSize.x;
    int height = (int)m_ScreenRectSize.y;
    int top = (int)m_ScreenRectMin.y;
    int left = (int)m_ScreenRectMin.x;
    int const surfaceHeight = (int)g_RenderSurfaceHeight;
    if (top + height > surfaceHeight)
        height = surfaceHeight - top;
    if (left + width > (int)g_RenderSurfaceWidth)
        width = (int)g_RenderSurfaceWidth - left;
    if (top < 0)
        top = 0;
    if (left < 0)
        left = 0;
    Win3DSetViewportRect(left, surfaceHeight - top - height, width, height, __FILE__, __LINE__);
    Win3DApplyCamera(AsCamera(&m_Camera));

    int const filterMode = g_NavMapFilterMode;
    if (filterMode != NAV_MAP_FILTER_INFO_CARD && filterMode != NAV_MAP_FILTER_BASE_LIST && filterMode != NAV_MAP_FILTER_LEGEND)
    {
        // The map meshes by view -- the flat one on the universe view,
        // the zoomed ones in a system (and while a transition heads for them).
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
            DrawHolder(&m_PrettyMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM || (m_TransitionView == NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE))
            DrawHolder(&m_ZoomedMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED || m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            DrawHolder(&m_ZoomedViewMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);

        // The lines under the markers.
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            DrawJumpLinks();
        }
        else
        {
            DrawZoneShading();
            DrawTerrainPatches();
            DrawTradeLanes();
            DrawZoneOutlines();
        }
        DrawRouteLines();
        BestPathFirstIncompleteWaypoint(); // its answer is not used

        // The player ship's target (its id), unless docked.
        unsigned targetID = 0;
        if (!IsPlayerDocked())
        {
            IObjRW* const player = GetPlayerObjRW();
            if (player != nullptr)
            {
                IObjRW* const target = HUDShipOfObjRw(player)->GetTarget();
                if (target != nullptr)
                    targetID = target->GetID();
            }
        }

        // The markers, with the map-marker option on.
        if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
        {
            IEngine* const engine = DALib::g_Engine;
            for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
            {
                NavMapItem* const item = *it;
                if (item->Shown == 0)
                    continue;

                // Out of a transition, the system view drops the small
                // ones and the zoomed view the ones away from the pan.
                if (m_Transition == 0)
                {
                    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
                    {
                        // Skipped when less (unordered is drawn).
                        if ((double)item->Size * (double)m_SystemScale <
                            (double)NAV_MAP_MIN_DRAW_SIZE)
                            continue;
                    }
                    else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
                    {
                        Vector const* const pos = engine->GetInstancePosition(
                            item->Mesh.EngineInstance);
                        double const dx = (double)pos->x -
                                          (double)m_PanOffset.x;
                        double const dy = (double)pos->y -
                                          (double)m_PanOffset.y;
                        // Skipped when greater.
                        if (dy * dy + dx * dx > (double)NAV_MAP_ZOOM_DRAW_DIST2)
                            continue;
                    }
                }

                // Once drawn, the blink hides the player marker and the targeted star (a
                // NAV_MAP_ITEM_SOLAR with the target's id).
                if (m_DrawnOnce != 0)
                {
                    if (item->Kind == NAV_MAP_ITEM_PLAYER && m_Blink != 0)
                        continue;
                    if (item->Kind == NAV_MAP_ITEM_SOLAR && m_Blink != 0 && item->ID == targetID)
                        continue;
                }

                // The waypoint and best-path markers are drawn with
                // their numbers once drawn; an unlisted best-path stop not at all.
                int const number = item->Variant;
                if (m_DrawnOnce != 0 && item->Kind == NAV_MAP_ITEM_BEST_PATH && number == NavMapItem::UNLISTED_STOP)
                    continue;
                if (m_DrawnOnce == 0 || (item->Kind != NAV_MAP_ITEM_WAYPOINT && item->Kind != NAV_MAP_ITEM_BEST_PATH))
                {
                    // The transform is read (unused), then the draw.
                    engine->GetInstanceTransform(item->Mesh.EngineInstance);
                    DrawHolder(&item->Mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
                    continue;
                }

                if (number == 0)
                {
                    // No number -- drawn at 0.4 of its size, the
                    // transform put back after.
                    Transform saved = *engine->GetInstanceTransform(item->Mesh.EngineInstance);
                    Transform scaled = saved;
                    NavMapMath()->Scale(scaled.rotation, scaled.rotation,
                                        NAV_MAP_PLAIN_MARKER_SCALE);
                    engine->SetInstanceMatrix(item->Mesh.EngineInstance, &scaled);
                    engine->UpdateInstance(item->Mesh.EngineInstance, 0, nullptr);
                    DrawHolder(&item->Mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
                    engine->SetInstanceMatrix(item->Mesh.EngineInstance, &saved);
                    engine->UpdateInstance(item->Mesh.EngineInstance, 0, nullptr);
                    continue;
                }

                // The marker, then its number from the digit meshes
                // at the marker's position -- one digit, or two either side.
                DrawHolder(&item->Mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
                Vector pos = *engine->GetInstancePosition(item->Mesh.EngineInstance);
                if (number < DIGIT_MESHES)
                {
                    CClientMeshHolder* const digit = &m_DigitMeshes[number];
                    engine->SetInstancePosition(digit->EngineInstance, &pos);
                    engine->UpdateInstance(digit->EngineInstance, 0, nullptr);
                    DrawHolder(digit, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
                    continue;
                }
                int const tens = number / 10;
                int const ones = number % 10;
                Vector tensPosition;
                tensPosition.x = (float)((double)pos.x -
                                              (double)NAV_MAP_DIGIT_HALF_GAP);
                tensPosition.y = pos.y;
                tensPosition.z = pos.z;
                CClientMeshHolder* const tensDigit = &m_DigitMeshes[tens];
                engine->SetInstancePosition(tensDigit->EngineInstance, &tensPosition);
                engine->UpdateInstance(tensDigit->EngineInstance, 0, nullptr);
                DrawHolder(tensDigit, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
                Vector onesPosition;
                onesPosition.x = (float)((double)pos.x +
                                               (double)NAV_MAP_DIGIT_HALF_GAP);
                onesPosition.y = pos.y;
                onesPosition.z = pos.z;
                CClientMeshHolder* const onesDigit = &m_DigitMeshes[ones];
                engine->SetInstancePosition(onesDigit->EngineInstance, &onesPosition);
                engine->UpdateInstance(onesDigit->EngineInstance, 0, nullptr);
                DrawHolder(onesDigit, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
            }
        }
        DrawGroupMarkers();
    }
    else
    {
        // The info-card / legend / base-list modes -- the zoomed map
        // flat at depth -0.71 (identity rotation), its transform put back after.
        IEngine* const engine = DALib::g_Engine;
        Transform saved = *engine->GetInstanceTransform(m_ZoomedMapMesh.EngineInstance);
        Transform flat;
        MatrixSetIdentity(flat.rotation);
        flat.translation = {0.0f, 0.0f, NAV_MAP_FLAT_DEPTH};
        engine->SetInstanceMatrix(m_ZoomedMapMesh.EngineInstance, &flat);
        engine->UpdateInstance(m_ZoomedMapMesh.EngineInstance, 0, nullptr);
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        engine->SetInstanceMatrix(m_ZoomedMapMesh.EngineInstance, &saved);
        engine->UpdateInstance(m_ZoomedMapMesh.EngineInstance, 0, nullptr);

        // The legend, loaded on first use and stretched.
        if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND)
        {
            if (m_LegendMesh.EngineInstance == INVALID_INSTANCE_INDEX)
            {
                m_LegendMesh.LoadFromPath(NAV_MAP_LEGEND_MESH, 0, false);
                engine->SetInstancePosition(m_LegendMesh.EngineInstance, &m_MeshPosition);
                Transform legend = *engine->GetInstanceTransform(m_LegendMesh.EngineInstance);
                legend.rotation.e[0][0] = (float)(
                    (double)legend.rotation.e[0][0] * g_NavMapUniverseStretchX);
                legend.rotation.e[1][1] = (float)(
                    (double)legend.rotation.e[1][1] * g_NavMapUniverseStretchY);
                engine->SetInstanceMatrix(m_LegendMesh.EngineInstance, &legend);
                engine->UpdateInstance(m_LegendMesh.EngineInstance, 0, nullptr);
            }
            DrawHolder(&m_LegendMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        }
    }

    // A view switch fades the zoomed map in (its alpha from the
    // transition's ease), the tint put back to white after.
    if (m_ViewSwitch != 0)
    {
        int const whole = (int)((double)m_TransitionEase *
                                           (double)NAV_MAP_COLOR_BYTE_SCALE);
        unsigned char const alpha = (unsigned char)whole;
        m_ZoomedMapMesh.SetUserFloat(0, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(1, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(2, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(4, (float)((double)alpha *
                                                         (double)NAV_MAP_INV255));
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        m_ZoomedMapMesh.SetUserFloat(0, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(1, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(2, 1.0f);
        m_ZoomedMapMesh.SetUserFloat(4, 1.0f);
    }

    // The old viewport and the Win3D camera back.
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3],
                         __FILE__, __LINE__);
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));

    // The labels (not on the universe view, with the label toggle on),
    // then a flush when the option bridge shows.
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && g_NavMapShowLabels != 0)
        DrawLabels();
    if (m_OptionBridge->HasFlag(WIN3D_VISIBLE))
        Win3DFlushBeforeOverlayDraw();

    // The first drawn frame -- Update may now build the pending system view.
    m_DrawnOnce = 1;

    // The tool controls, then the grid letters and numbers.
    for (int index = 0; tools[index] != nullptr; ++index)
    {
        if (tools[index]->HasFlag(WIN3D_VISIBLE))
            tools[index]->Draw();
    }
    for (int index = 0; index < GRID_LABELS; ++index)
    {
        CWinControl* const letter = m_GridLetters[index];
        if (letter != nullptr && letter->HasFlag(WIN3D_VISIBLE))
            letter->Draw();
    }
    for (int index = 0; index < GRID_LABELS; ++index)
    {
        CWinControl* const number = m_GridNumbers[index];
        if (number != nullptr && number->HasFlag(WIN3D_VISIBLE))
            number->Draw();
    }

    // The base list -- each row lit by the cursor ray.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
    {
        // The cursor's ray through the Win3D camera.
        Vector ray;
        Win3DCursorRayThroughEngine(&ray, g_NavMapMath);

        // The fifteen base rows -- both halves shown, pulsed when the
        // ray hits either, coloured through WIN_PROP_COLOUR, drawn.
        for (int index = 0; index < BASE_LIST_ROWS; ++index)
        {
            CWinControl* const baseText = m_BaseTexts[index];
            if (baseText == nullptr || !baseText->HasFlag(WIN3D_VISIBLE))
                continue;
            CWinControl* const systemText = m_BaseSystemTexts[index];
            if (systemText == nullptr || !systemText->HasFlag(WIN3D_VISIBLE))
                continue;
            ColorRGBA8 colour = g_NNPaletteCyan;
            if (baseText->HitTest(&ray) || systemText->HitTest(&ray))
            {
                ColorRGBA8 pulsed = {0, 0, 0, 0};
                NNUIPulseBlend(&pulsed);
                colour = pulsed;
            }
            baseText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            systemText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            baseText->Draw();
            systemText->Draw();
        }

        // The list's scroll bar.
        CWinControl* const scroll = m_BaseListScroll;
        if (scroll != nullptr && scroll->HasFlag(WIN3D_VISIBLE))
            scroll->Draw();

        // The two column titles -- the sorted one amber (m_BaseListByBase
        // 1: bases), the other pulsed under the ray.
        if (m_BaseTitleText != nullptr && m_BaseTitleText->HasFlag(WIN3D_VISIBLE))
        {
            ColorRGBA8 colour = g_NNPaletteCyan;
            if (m_BaseListByBase != 0)
            {
                colour = g_NNPaletteAmber;
            }
            else if (m_BaseTitleText->HitTest(&ray))
            {
                ColorRGBA8 pulsed = {0, 0, 0, 0};
                NNUIPulseBlend(&pulsed);
                colour = pulsed;
            }
            m_BaseTitleText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_BaseTitleText->Draw();
        }
        if (m_SystemTitleText != nullptr && m_SystemTitleText->HasFlag(WIN3D_VISIBLE))
        {
            ColorRGBA8 colour = g_NNPaletteCyan;
            if (m_BaseListByBase == 0)
            {
                colour = g_NNPaletteAmber;
            }
            else if (m_SystemTitleText->HitTest(&ray))
            {
                ColorRGBA8 pulsed = {0, 0, 0, 0};
                NNUIPulseBlend(&pulsed);
                colour = pulsed;
            }
            m_SystemTitleText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_SystemTitleText->Draw();
        }
    }

    // The legend's five labels, else the system's name outside the info-card / base-list modes.
    int const modeNow = g_NavMapFilterMode;
    if (modeNow == NAV_MAP_FILTER_LEGEND)
    {
        for (int index = 0; index < LEGEND_LABELS; ++index)
            m_LegendLabels[index]->Draw();
    }
    else if (modeNow != NAV_MAP_FILTER_INFO_CARD && modeNow != NAV_MAP_FILTER_BASE_LIST && m_SystemNameText != nullptr && m_SystemNameText->HasFlag(WIN3D_VISIBLE))
    {
        m_SystemNameText->Draw();
    }

    // WinControl's no-op PostDraw.
    PostDraw();
}

// ----------------------------------------------------------------------------------------
// Jump links and route lines
// ----------------------------------------------------------------------------------------

// Route links use the same violet band for player waypoints and the best path.
// Retail: 0x00497360
void CNNNavMap::DrawJumpLinks()
{
    // The modelview at depth 0 and the line state, one triangle list.
    BeginMapLines(this, 0.0f);
    Win3DBegin(WIN3D_TRIANGLES);

    for (std::list<NavMapJumpLink*>::iterator it = m_JumpLinks.begin(); it != m_JumpLinks.end(); ++it)
    {
        NavMapJumpLink* const link = *it;
        // Both ends' instance positions, From copied
        // before To is read.
        Vector from = *link->From->Mesh.GetPosition();
        Vector to = *link->To->Mesh.GetPosition();
        if (link->Kind == NAV_MAP_LINK_PLAIN)
        {
            // A plain link, s_JumpLinkColour fading to s_JumpLinkEdgeColour.
            NavMapDrawBand(&from.x, &to.x, s_JumpLinkColour, s_JumpLinkEdgeColour,
                           g_NavMapJumpLinkWidth);
        }
        else if (link->Kind == NAV_MAP_LINK_BEST_PATH || link->Kind == NAV_MAP_LINK_WAYPOINT)
        {
            // A route link in the palette colour g_NNPaletteViolet, its
            // alpha byte cleared for the edges.
            ColorRGBA8 edge = g_NNPaletteViolet;
            edge.a = 0;
            NavMapDrawBand(&from.x, &to.x, g_NNPaletteViolet, edge, NAV_MAP_LINK_WIDTH);
        }
    }

    Win3DEnd();
}

// Only the player's waypoint route checks the current system before drawing its first leg.
// Retail: 0x0049fe70
void CNNNavMap::DrawRouteLines()
{
    // Only once Draw has run and not on the universe view.
    if (m_DrawnOnce == 0 || m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        return;

    // The line state, the waypath texture bound, white, one list.
    BeginMapLines(this, 0.0f);
    Win3DBindTexture(m_WaypathShape->GetGPUHandle(0));
    Win3DColor3Ub(0xff, 0xff, 0xff);
    Win3DBegin(WIN3D_TRIANGLES);

    ColorRGBA8 edge;

    // The player's waypoints, from the player's marker to the first
    // (index -1, only when the first is shown and the map shows the player's system), then
    // between neighbours when both exist and are shown.
    int const waypointLast = GetPlayerWaypointCount() - 1;
    for (int index = -1; index < waypointLast; ++index)
    {
        NavMapItem* from = nullptr;
        NavMapItem* to = nullptr;
        if (index == -1)
        {
            if (m_WaypointItems[0] == nullptr || m_WaypointItems[0]->Shown == 0)
                continue;
            unsigned const systemID = m_CurrentSystem->GetID();
            if (GetPlayerStarSystemID() != systemID)
                continue;
            from = m_PlayerItem;
            to = m_WaypointItems[0];
        }
        else
        {
            from = m_WaypointItems[index];
            if (from == nullptr)
                continue;
            to = m_WaypointItems[index + 1];
            if (to == nullptr || from->Shown == 0 || to->Shown == 0)
                continue;
        }
        Vector fromPos = *from->Mesh.GetPosition();
        Vector toPos = *to->Mesh.GetPosition();
        edge = g_NNPaletteViolet;
        edge.a = 0;
        NavMapDrawTexturedBand(&fromPos.x, &toPos.x, g_NNPaletteViolet, edge, NAV_MAP_ROUTE_WIDTH);
    }

    // The best path the same way over m_BestPathItems, the first leg
    // from the player's marker without the system test, at the link width.
    int const bestPathLast = BestPathGetWaypointCount() - 1;
    for (int index = -1; index < bestPathLast; ++index)
    {
        NavMapItem* from = nullptr;
        NavMapItem* to = nullptr;
        if (index == -1)
        {
            if (m_BestPathItems[0] == nullptr || m_BestPathItems[0]->Shown == 0)
                continue;
            from = m_PlayerItem;
            to = m_BestPathItems[0];
        }
        else
        {
            from = m_BestPathItems[index];
            if (from == nullptr)
                continue;
            to = m_BestPathItems[index + 1];
            if (to == nullptr || from->Shown == 0 || to->Shown == 0)
                continue;
        }
        Vector fromPos = *from->Mesh.GetPosition();
        Vector toPos = *to->Mesh.GetPosition();
        edge = g_NNPaletteViolet;
        edge.a = 0;
        NavMapDrawTexturedBand(&fromPos.x, &toPos.x, g_NNPaletteViolet, edge, NAV_MAP_LINK_WIDTH);
    }

    Win3DEnd();
}

// ----------------------------------------------------------------------------------------
// The labels
// ----------------------------------------------------------------------------------------

// Reserve label space in object type order so planets get first choice.
// Retail: 0x004999d0
void CNNNavMap::DrawLabels()
{
    // Not in the info-card / legend / base-list modes.
    int const mode = g_NavMapFilterMode;
    if (mode == NAV_MAP_FILTER_LEGEND || mode == NAV_MAP_FILTER_INFO_CARD || mode == NAV_MAP_FILTER_BASE_LIST)
        return;

    // Last frame's rects dropped, lighting and
    // the depth test off.
    m_LabelRects.clear();
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_DEPTH_TEST);

    // The label font by the surface width (compared signed).
    // Widescreen Hor+: the map is interface, so the font follows the width of a 4:3 surface of
    // this height, by range rather than exact match. The original picks by the surface width
    // itself: >= 1600 "NavMap1600", == 1024 "NavMap1024", == 1280 or 1152 "NavMap1280",
    // otherwise "NavMap800".
    int const surfaceWidth = (int)(WidescreenEquivalentSurfaceWidth() + 0.5);
    char const* fontName = "NavMap800";
    if (surfaceWidth >= 1600)
        fontName = "NavMap1600";
    else if (surfaceWidth >= 1152)
        fontName = "NavMap1280";
    else if (surfaceWidth >= 1024)
        fontName = "NavMap1024";
    IFont* const font = FindMenuFontImp(fontName);

    // The idle colour; while a transition runs into this view (or into
    // the universe view) its alpha byte fades out with the ease.
    ColorRGBA8 colour = g_NNPaletteCyan;
    if (m_Transition != 0 && (m_TransitionView == NAV_MAP_VIEW_UNIVERSE || m_ViewMode == m_TransitionView))
    {
        double const fade = (NAV_MAP_ONE - (double)m_TransitionEase) * NAV_MAP_BYTE_MAX;
        colour.a = (unsigned char)(int)fade; // truncated, low byte
    }
    FontAtlasSetDrawColor((unsigned)PackRGBA(colour));

    // The zoomed view (or a transition into it) starts every label
    // uncrowded.
    if ((m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE) || (m_Transition != 0 && m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED))
    {
        for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
            (*it)->LabelCrowded = 0;
    }

    // Three passes over the named, shown objects (NAV_MAP_ITEM_SOLAR) by type --
    // earlier passes claim their spots first.
    unsigned const passMasks[3] = {OBJ_PLANET, OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE,
                                   OBJ_MOON | OBJ_STATION | OBJ_CAPITAL};
    for (int pass = 0; pass < 3; ++pass)
    {
        for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
        {
            NavMapItem* const item = *it;
            if (item->StridName == 0 || item->Shown == 0 || item->Kind != NAV_MAP_ITEM_SOLAR ||
                ((unsigned)item->Type & passMasks[pass]) == 0)
                continue;
            EnsureItemLabel(font, item);
            DrawItemLabel(font, item);
        }
    }
}

// Cache the measured width with the label and measure again when the crowding star changes.
// Retail: 0x004997d0
void CNNNavMap::EnsureItemLabel(IFont* font, NavMapItem* item)
{
    wchar_t name[0x80];
    if (item->Label == nullptr)
    {
        // A new FontString in Font, scaled (1, the label depth).
        FontString* const label = new FontString;
        item->Label = label;
        label->SetFont(font);
        label->SetScale(1.0f, m_MapLabelOrigin.z);

        // The name (empty when the ids is missing), its width cached.
        if (GetIDsStringWWithRawFallback((unsigned)item->StridName, name, (int)_countof(name)) == 0)
            name[0] = 0;
        label->SetText(name);
        int extent[2] = {0, 0};
        font->MeasureString(extent, name, -1);
        item->LabelWidth = (float)(unsigned)extent[0];
        return;
    }

    // The crowded flag changed -- the name again, with a "*" in front
    // while crowded (built in g_NNTextScratchB), and its width.
    if (item->LabelCrowded == item->LabelStarred)
        return;
    item->LabelStarred = item->LabelCrowded;
    if (GetIDsStringWWithRawFallback((unsigned)item->StridName, name, (int)_countof(name)) == 0)
        name[0] = 0;
    if (item->LabelStarred != 0)
    {
        wcscpy(g_NNTextScratchB, L"*");
        wcscat(g_NNTextScratchB, name);
    }
    else
    {
        wcscpy(g_NNTextScratchB, name);
    }
    item->Label->SetText(g_NNTextScratchB);
    int extent[2] = {0, 0};
    font->MeasureString(extent, g_NNTextScratchB, -1);
    item->LabelWidth = (float)(unsigned)extent[0];
}

// When a label cannot fit, mark overlapping labels as crowded in the unzoomed view.
// Retail: 0x00499c20
void CNNNavMap::DrawItemLabel(IFont* font, NavMapItem* item)
{
    // The label's height from the font's fixed height.
    float const height = static_cast<float>((double)font->GetFixedHeight() *
                                            (double)NAV_MAP_LABEL_HEIGHT_SCALE *
                                            (double)NAV_MAP_LABEL_HEIGHT_FACTOR);
    // Widescreen Hor+: pixels to map units through the width of a 4:3 surface of this height
    // (the original uses the surface width).
    double const widthExt = (double)item->LabelWidth / WidescreenEquivalentSurfaceWidth();
    float const width = (float)widthExt;
    float const depth = m_MapLabelOrigin.z;

    bool const zoomed = (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE) ||
                         (m_Transition != 0 && m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED);
    float x = 0.0f;
    float y = 0.0f;
    if (zoomed)
    {
        // The map's origin at the current pan / zoom. Here the x term
        // multiplies the unrounded Zoom - 1 (the y / z terms use it rounded), and the pan
        // products are rounded before they are added.
        double const zoom = (double)m_ZoomScale;
        float const halfX = m_MapSize.x * 0.5f;
        float const halfY = m_MapSize.y * 0.5f;
        float const halfZ = m_MapSize.z * 0.5f;
        double const zoomM1 = zoom - 1.0;
        float const zoomM1F = (float)zoomM1;
        float const growX = static_cast<float>(zoomM1 * (double)halfX);
        double const growY = (double)zoomM1F * (double)halfY;
        double const growZ = (double)halfZ * (double)zoomM1F;
        float const baseX = static_cast<float>(static_cast<double>(-halfX) - (double)growX);
        float const baseY = static_cast<float>(static_cast<double>(-halfY) - growY);
        double const baseZ = static_cast<double>(-halfZ) - growZ;
        float const panX = static_cast<float>((double)m_PanOffset.x * zoom);
        float const panY = static_cast<float>((double)m_PanOffset.y * zoom);
        float const originX = static_cast<float>((double)panX + (double)baseX);
        float const originY = static_cast<float>((double)panY + (double)baseY);
        // OriginZ (Zoom * Pan.z + baseZ) is built too and not read.
        static_cast<void>(baseZ);

        // The item's point in the frame (2EX / 2EZ unrounded here).
        float const sizeX = static_cast<float>((double)m_MapSize.x * zoom);
        float const sizeY = static_cast<float>((double)m_MapSize.y * zoom);
        double const extentX = (double)m_MapExtentX;
        double const extentZ = (double)m_MapExtentZ;
        double const frameX = ((double)item->Position.x + extentX) / (extentX + extentX) *
                              (double)sizeX;
        double const frameY =
            (NAV_MAP_ONE - ((double)item->Position.z + extentZ) / (extentZ + extentZ)) *
            (double)sizeY;
        float const pointX = static_cast<float>((double)originX + frameX);
        double const pointY = (double)originY + frameY;

        // To the label frame (+-0.2 wide, +-0.18 high), centred.
        double const screenX = (double)pointX / (double)(m_MapSize.x * 0.5f);
        float const frameHalfHeight = m_MapSize.y * 0.5f;
        float const frameYF = static_cast<float>(-(pointY / (double)frameHalfHeight));
        x = static_cast<float>(screenX * (double)NAV_MAP_LABEL_FRAME_X - widthExt * 0.5);
        y = static_cast<float>(-((double)frameYF * (double)NAV_MAP_LABEL_FRAME_Y));
    }
    else
    {
        // The system view -- straight from the extents.
        float const x0 = static_cast<float>((double)item->Position.x /
                                            (double)m_MapExtentX *
                                            (double)NAV_MAP_LABEL_FRAME_X);
        double const y0 = (double)item->Position.z / (double)m_MapExtentZ *
                          (double)NAV_MAP_LABEL_FRAME_Y;
        x = static_cast<float>((double)x0 - widthExt * 0.5);
        y = static_cast<float>(-y0);
    }

    if (!PlaceLabel(&x, &y, width, height, item))
    {
        if (zoomed)
            return;
        // The system view marks every placed label this one would
        // have overlapped (X * 0.9, W * 1.2) as crowded.
        float const rectX = static_cast<float>((double)x * NAV_MAP_LABEL_RECT_X);
        float const rectW = static_cast<float>((double)width * NAV_MAP_LABEL_RECT_W);
        int const count = (int)m_LabelRects.size();
        for (int index = 0; index < count; ++index)
        {
            NavMapLabelRect const& rect = m_LabelRects[(size_t)index];
            if ((double)rect.w + (double)rect.x < (double)rectX)
                continue;
            if ((double)rectX + (double)rectW < (double)rect.x)
                continue;
            if ((double)rect.h + (double)rect.y < (double)y)
                continue;
            if ((double)y + (double)height < (double)rect.y)
                continue;
            if (rect.Item != nullptr)
                rect.Item->LabelCrowded = 1;
        }
        return;
    }

    // The box (1 x 0.03 at the label depth)
    // and its corner projected through the Win3D camera; the zoomed view takes x from a point
    // just in front and y from one behind.
    FontStringDrawOrigin origin;
    origin.HorizontalAlign = FONT_ALIGN_START;
    origin.VerticalAlign = FONT_ALIGN_START;
    TextWinProjectExtent(1.0f, NAV_MAP_LABEL_BOX_H, depth, &origin.Scale, &origin.Height);
    float const liftedY = static_cast<float>((double)y + (double)NAV_MAP_LABEL_LIFT);
    if (zoomed)
    {
        Vector front;
        front.x = x;
        front.y = liftedY;
        front.z = static_cast<float>((double)depth - (double)NAV_MAP_LABEL_LIFT);
        float frontX = 0.0f;
        float frontY = 0.0f;
        TextWinProjectPoint(&front, &frontX, &frontY);
        Vector back;
        back.x = x;
        back.y = liftedY;
        back.z = static_cast<float>((double)depth + (double)NAV_MAP_LABEL_BACK);
        float backX = 0.0f;
        float backY = 0.0f;
        TextWinProjectPoint(&back, &backX, &backY);
        origin.x = frontX;
        origin.y = backY;
    }
    else
    {
        Vector point;
        point = {x, liftedY, depth};
        float pointX = 0.0f;
        float pointY = 0.0f;
        TextWinProjectPoint(&point, &pointX, &pointY);
        origin.x = pointX;
        origin.y = pointY;
    }
    origin.DrawChildren(item->Label, 0.0f, 0.0f);
}

// Reserve space around the first position that fits, trying offsets up to fourteen pixels.
// Retail: 0x0049a2f0
bool CNNNavMap::PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item)
{
    // Where it is, or nudged by Step pixels (Step 0 to LABEL_NUDGE_STEPS - 1) up, down, right, left
    // and along the four diagonals, the first spot LabelRectFits takes.
    bool placed = LabelRectFits(*x, *y, w, h);
    if (!placed)
    {
        // Widescreen Hor+: as the label width above.
        float const invWidth = static_cast<float>(NAV_MAP_ONE / WidescreenEquivalentSurfaceWidth());
        float const invHeight = static_cast<float>(
            NAV_MAP_ONE / (double)(int)g_RenderSurfaceHeight);
        for (int step = 0; step < LABEL_NUDGE_STEPS && !placed; ++step)
        {
            float const dy = static_cast<float>((double)invHeight * (double)step);
            float const dx = static_cast<float>((double)step * (double)invWidth);
            float const up = static_cast<float>((double)dy + (double)(*y));
            float const down = static_cast<float>((double)(*y) - (double)dy);
            float const right = static_cast<float>((double)dx + (double)(*x));
            float const leftX = static_cast<float>((double)(*x) - (double)dx);
            if (LabelRectFits(*x, up, w, h))
            {
                *y = up;
                placed = true;
            }
            else if (LabelRectFits(*x, down, w, h))
            {
                *y = down;
                placed = true;
            }
            else if (LabelRectFits(right, *y, w, h))
            {
                *x = right;
                placed = true;
            }
            else if (LabelRectFits(leftX, *y, w, h))
            {
                *x = leftX;
                placed = true;
            }
            else if (LabelRectFits(right, up, w, h))
            {
                *x = right;
                *y = up;
                placed = true;
            }
            else if (LabelRectFits(leftX, down, w, h))
            {
                *x = leftX;
                *y = down;
                placed = true;
            }
            else if (LabelRectFits(right, down, w, h))
            {
                *x = right;
                *y = down;
                placed = true;
            }
            else if (LabelRectFits(leftX, up, w, h))
            {
                *x = leftX;
                *y = up;
                placed = true;
            }
        }
        if (!placed)
            return false;
    }

    // The spot reserved at 1.4 times the size, appended.
    NavMapLabelRect rect;
    rect.x = *x;
    rect.y = *y;
    rect.w = static_cast<float>((double)w * (double)NAV_MAP_LABEL_RESERVE);
    rect.h = static_cast<float>((double)h * (double)NAV_MAP_LABEL_RESERVE);
    rect.Item = item;
    m_LabelRects.push_back(rect);
    return true;
}

// Test the widened label against the frame and every reserved rectangle.
// Retail: 0x0049a1e0
bool CNNNavMap::LabelRectFits(float x, float y, float w, float h)
{
    // The rect (X * 0.9 .. + W * 1.2, Y, H) inside the frame...
    float const left = (float)((double)x * NAV_MAP_LABEL_RECT_X);
    float const right = (float)((double)left +
                                           (double)w * NAV_MAP_LABEL_RECT_W);
    if (right > NAV_MAP_LABEL_MAX_RIGHT)
        return false;
    if (left < NAV_MAP_LABEL_MIN_LEFT)
        return false;
    if ((double)h - (double)y > (double)g_NavMapLabelBottomLimit)
        return false;
    if (-(double)y < (double)g_NavMapLabelTopLimit)
        return false;

    // ...and clear of every recorded one. A rect left of it, right of
    // it or above it is skipped; one it does not end above (Y + H not less than its Y) fails.
    int const count = (int)m_LabelRects.size();
    for (int index = 0; index < count; ++index)
    {
        NavMapLabelRect const& rect = m_LabelRects[(size_t)index];
        if ((double)rect.w + (double)rect.x < (double)left)
            continue;
        if (rect.x > right)
            continue;
        if ((double)rect.y + (double)rect.h < (double)y)
            continue;
        // x87: fails unless Y + H is less than the rect's Y (unordered fails too).
        if (!((double)y + (double)h < (double)rect.y))
            return false;
    }
    return true;
}

// ----------------------------------------------------------------------------------------
// The group markers
// ----------------------------------------------------------------------------------------

// Reuse one tinted mesh for all group members in the displayed system.
// Retail: 0x004a1ce0
void CNNNavMap::DrawGroupMarkers()
{
    // Not on the universe view, not in single player, not without members.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || SinglePlayer() || g_NavMapGroupPositions.empty())
        return;

    // The marker mesh on first use, tinted with the palette's
    // g_NNPaletteGreen bytes / 255.
    if (m_GroupMarkerMesh.EngineInstance == INVALID_INSTANCE_INDEX)
    {
        m_GroupMarkerMesh.LoadFromPath(NAV_MAP_GROUP_MARKER_MESH, 0, false);
        ColorRGBA8 const tint = g_NNPaletteGreen;
        m_GroupMarkerMesh.SetUserFloat(0, (float)((double)tint.r * (double)NAV_MAP_INV255));
        m_GroupMarkerMesh.SetUserFloat(1, (float)((double)tint.g * (double)NAV_MAP_INV255));
        m_GroupMarkerMesh.SetUserFloat(2, (float)((double)tint.b * (double)NAV_MAP_INV255));
        m_GroupMarkerMesh.SetUserFloat(4, (float)((double)tint.a * (double)NAV_MAP_INV255));
    }

    // The map's origin -- every Zoom - 1 term with the rounded value,
    // the x / y pan products rounded before they are added, the z one not.
    double const zoom = (double)m_ZoomScale;
    float const halfX = m_MapSize.x * 0.5f;
    float const halfY = m_MapSize.y * 0.5f;
    float const halfZ = m_MapSize.z * 0.5f;
    float const zoomM1 = (float)(zoom - 1.0);
    float const growX = (float)((double)halfX * (double)zoomM1);
    double const growY = (double)halfY * (double)zoomM1;
    double const growZ = (double)halfZ * (double)zoomM1;
    float const baseX = (float)((double)(-halfX) - (double)growX);
    float const baseY = (float)((double)(-halfY) - growY);
    double const baseZ = (double)(-halfZ) - growZ;
    float const panX = (float)((double)m_PanOffset.x * zoom);
    float const panY = (float)((double)m_PanOffset.y * zoom);
    float const originX = (float)((double)panX + (double)baseX);
    float const originY = (float)((double)panY + (double)baseY);
    // OriginZ is built and only feeds the z the loop overwrites.
    float const originZ = (float)(zoom * (double)m_PanOffset.z + baseZ);
    float const sizeX = (float)((double)m_MapSize.x * zoom);
    float const sizeY = (float)((double)m_MapSize.y * zoom);
    float const sizeZ = (float)((double)m_MapSize.z * zoom);

    // The marker size -- m_ShipMarkerSize over max(zoom / 2, 1), or during
    // a transition the ease between the start and end distances' values.
    double const ship = (double)m_ShipMarkerSize;
    double size = 0.0;
    if (m_Transition != 0)
    {
        double startDiv = (double)m_MapExtentX / (double)m_ZoomDistance * 0.5;
        if (startDiv < 1.0)
            startDiv = 1.0;
        double const startSize = ship / startDiv;
        double endDiv = (double)m_MapExtentX /
                        ((double)m_TransitionDelta.z + (double)m_ZoomDistance) * 0.5;
        if (endDiv < 1.0)
            endDiv = 1.0;
        size = (ship / endDiv - startSize) * (double)m_TransitionEase + startSize;
    }
    else
    {
        double div = zoom * 0.5;
        if (div < 1.0)
            div = 1.0;
        size = ship / div;
    }
    // To the frame (2EZ unrounded), times 60.
    double const extentX = (double)m_MapExtentX;
    double const extentZ = (double)m_MapExtentZ;
    float const markerScale = (float)(size / (extentZ + extentZ) *
                                                 (double)sizeX *
                                                 (double)NAV_MAP_GROUP_MARKER_FACTOR);

    // Each member in the current system -- the marker at its point,
    // unrotated (cos / sin of 0), scaled, at the zone depth.
    IEngine* const engine = DALib::g_Engine;
    for (size_t index = 0; index < g_NavMapGroupPositions.size(); ++index)
    {
        NavMapGroupMember const& member = g_NavMapGroupPositions[index];
        if (member.SystemID != m_CurrentSystem->GetID())
            continue;
        double const scale = (double)m_SystemScale;
        double const memberX = scale * (double)member.Pos.x;
        float const memberZ = (float)(scale * (double)member.Pos.z);
        double const frameX = (memberX + extentX) / (extentX + extentX) * (double)sizeX;
        double const frameY = (NAV_MAP_ONE - ((double)memberZ + extentZ) / (extentZ + extentZ)) *
                              (double)sizeY;
        float const pointX = (float)((double)originX + frameX);
        float const pointY = (float)((double)originY + frameY);
        // Pz = OriginZ + SizeZ is computed and replaced by the depth.
        (void)(float)((double)originZ + (double)sizeZ);

        double const angle = 0.0;
        float const cosValue = (float)cos(angle);
        float const sinValue = (float)sin(angle);
        Transform marker;
        marker.rotation.e[0][0] = cosValue;
        marker.rotation.e[0][1] = -sinValue;
        marker.rotation.e[0][2] = 0.0f;
        marker.rotation.e[1][0] = sinValue;
        marker.rotation.e[1][1] = cosValue;
        marker.rotation.e[1][2] = 0.0f;
        marker.rotation.e[2][0] = 0.0f;
        marker.rotation.e[2][1] = 0.0f;
        marker.rotation.e[2][2] = 1.0f;
        NavMapMath()->Scale(marker.rotation, marker.rotation, markerScale);
        marker.translation = {pointX, pointY, NAV_MAP_ZONE_DEPTH};
        engine->SetInstanceMatrix(m_GroupMarkerMesh.EngineInstance, &marker);
        engine->UpdateInstance(m_GroupMarkerMesh.EngineInstance, 0, nullptr);
        DrawHolder(&m_GroupMarkerMesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
    }
}
