// The drawing of the navigation map except for its zones and trade lanes, which are in
// NNNavMapZones.cpp.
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

namespace
{
    // 0x200 has no name because nothing in RendComp reads it.
    constexpr unsigned long NAV_MAP_MESH_DRAW_FLAGS = DRAW_NO_CULL | 0x200;
    constexpr unsigned long NAV_MAP_ITEM_DRAW_FLAGS = NAV_MAP_MESH_DRAW_FLAGS | DRAW_PICK_SWITCH;
    // PlaceLabel moves a label by fewer pixels than this.
    constexpr int LABEL_NUDGE_STEPS = 15;
} // namespace

namespace
{
    char const NAV_MAP_LEGEND_MESH[] = "Interface\\NeuroNet\\NavMap\\NewNavMap\\NAV_legend.3db";
    char const NAV_MAP_GROUP_MARKER_MESH[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\NAV_playership.3db";

    // The system view leaves out smaller items (Size * m_SystemScale).
    float const NAV_MAP_MIN_DRAW_SIZE = 550.0f;
    // The zoomed view leaves out items farther from the pan than this (squared).
    float const NAV_MAP_ZOOM_DRAW_DIST2 = 0.30000001192092896f;
    // Half the distance between the digits of a number with two digits.
    float const NAV_MAP_DIGIT_HALF_GAP = 0.00800000037997961f;
    // The scale of a waypoint marker without a number.
    float const NAV_MAP_PLAIN_MARKER_SCALE = 0.4000000059604645f;
    // The depth of the background of the info card, legend and base list.
    float const NAV_MAP_FLAT_DEPTH = -0.7099999785423279f;
    // A jump link at its centre line and at its edges ([NavMap] jump_link_colour,
    // jump_link_edge_colour).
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

    // Half the width of the links and routes. Jump links off the route use g_NavMapJumpLinkWidth.
    float const NAV_MAP_LINK_WIDTH = 0.004999999888241291f;
    float const NAV_MAP_ROUTE_WIDTH = 0.003500000108033419f;
    float const NAV_MAP_GROUP_MARKER_FACTOR = 60.0f;
    // The two factors turn the height of the font into the height of a label.
    float const NAV_MAP_LABEL_HEIGHT_SCALE = 33.333335876464844f;
    float const NAV_MAP_LABEL_HEIGHT_FACTOR = 0.017999999225139618f;
    // Half the size of the part of the window that takes labels.
    float const NAV_MAP_LABEL_FRAME_X = 0.20000000298023224f;
    float const NAV_MAP_LABEL_FRAME_Y = 0.18000000715255737f;
    float const NAV_MAP_LABEL_LIFT = 0.05000000074505806f;
    float const NAV_MAP_LABEL_BACK = 0.10000000149011612f;
    float const NAV_MAP_LABEL_BOX_H = 0.029999999329447746f;
    // LabelRectFits moves a label towards the centre and widens it by these factors.
    double const NAV_MAP_LABEL_RECT_X = 0.9;
    double const NAV_MAP_LABEL_RECT_W = 1.2;
    // The space that a placed label keeps free, as a multiple of its size.
    float const NAV_MAP_LABEL_RESERVE = 1.399999976158142f;
    float const NAV_MAP_LABEL_MAX_RIGHT = 0.20999999344348907f;
    float const NAV_MAP_LABEL_MIN_LEFT = -0.20999999344348907f;

    void BandColor(ColorRGBA8 const& colour)
    {
        Win3DColor4Ub(colour.r, colour.g, colour.b, colour.a);
    }

    void BandVertex(Vector const& point, ColorRGBA8 const& colour)
    {
        BandColor(colour);
        Win3DVertex3f(point.x, point.y, point.z);
    }

    void BandVertex(Vector const& point, ColorRGBA8 const& colour, float u, float v)
    {
        BandColor(colour);
        Win3DTexCoord2f(u, v);
        Win3DVertex3f(point.x, point.y, point.z);
    }

    // The texture goes from u 0.5 on the line to 1 at the edges, and from v 0 at from to 1 at to.
    // Retail: 0x00498730
    void NavMapDrawTexturedBand(Vector const& from, Vector const& to,
                                ColorRGBA8 const& centerColour, ColorRGBA8 const& edgeColour,
                                float width)
    {
        Vector const side = NavMapBandSide(from, to, width);
        for (Vector const& offset : {side, -side})
        {
            BandVertex(from, centerColour, 0.5f, 0.0f);
            BandVertex(from + offset, edgeColour, 1.0f, 0.0f);
            BandVertex(to, centerColour, 0.5f, 1.0f);
            BandVertex(to, centerColour, 0.5f, 1.0f);
            BandVertex(to + offset, edgeColour, 1.0f, 1.0f);
            BandVertex(from + offset, edgeColour, 1.0f, 0.0f);
        }
    }

    void DrawHolder(CMeshHolder* holder, CSpaceCamera* camera, unsigned long flags)
    {
        holder->Render(camera, flags);
    }

    // 0 without a target or while docked.
    unsigned PlayerTargetID()
    {
        if (IsPlayerDocked())
            return 0;
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return 0;
        IObjRW* const target = HUDShipOfObjRw(player)->GetTarget();
        return target != nullptr ? target->GetID() : 0;
    }

    void DrawBaseListTitle(CWinControl* title, bool sorted, Vector const& ray)
    {
        if (title == nullptr || !title->HasFlag(WIN3D_VISIBLE))
            return;
        ColorRGBA8 colour = g_NNPaletteCyan;
        if (sorted)
        {
            colour = g_NNPaletteAmber;
        }
        else if (title->HitTest(&ray))
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlend(&pulsed);
            colour = pulsed;
        }
        title->SetColourOverride(colour, true);
        title->Draw();
    }
} // namespace

void BindMapModelview(CNNNavMap const* map, float depth)
{
    Transform offset;
    offset.rotation = map->GetMapRotation();
    offset.translation = {0.0f, 0.0f, depth};
    Transform model;
    model.rotation = map->GetMapRotation();
    Vector zero = {0.0f, 0.0f, 0.0f};
    model.translation = TransformPoint(offset, zero);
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

Vector NavMapBandSide(Vector const& from, Vector const& to, float width)
{
    Vector const along = to - from;
    return Normalize({along.y, -along.x, 0.0f}) * width;
}

// Retail: 0x00498470
void NavMapDrawBand(Vector const& from, Vector const& to, ColorRGBA8 const& centerColour,
                    ColorRGBA8 const& edgeColour, float width)
{
    Vector const side = NavMapBandSide(from, to, width);
    for (Vector const& offset : {side, -side})
    {
        BandVertex(from, centerColour);
        BandVertex(from + offset, edgeColour);
        BandVertex(to, centerColour);
        BandVertex(to, centerColour);
        BandVertex(to + offset, edgeColour);
        BandVertex(from + offset, edgeColour);
    }
}

void CNNNavMap::DrawObjectiveRows()
{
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
}

bool CNNNavMap::IsItemOutOfView(NavMapItem const* item) const
{
    if (m_Transition)
        return false;
    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
        return item->Size * m_SystemScale < NAV_MAP_MIN_DRAW_SIZE;
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        return false;
    Vector const* const pos = DALib::g_Engine->GetInstancePosition(item->Mesh.EngineInstance);
    float const dx = pos->x - m_PanOffset.x;
    float const dy = pos->y - m_PanOffset.y;
    return dx * dx + dy * dy > NAV_MAP_ZOOM_DRAW_DIST2;
}

void CNNNavMap::DrawDigit(int digit, Vector const& position)
{
    IEngine* const engine = DALib::g_Engine;
    CClientMeshHolder* const mesh = &m_DigitMeshes[digit];
    engine->SetInstancePosition(mesh->EngineInstance, &position);
    engine->UpdateInstance(mesh->EngineInstance, 0, 0.0f);
    DrawHolder(mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
}

void CNNNavMap::DrawRouteMarker(NavMapItem* item)
{
    IEngine* const engine = DALib::g_Engine;
    int const number = item->Variant;
    if (number == 0)
    {
        Transform saved = *engine->GetInstanceTransform(item->Mesh.EngineInstance);
        Transform scaled = saved;
        scaled.rotation = ScaleMatrix(scaled.rotation, NAV_MAP_PLAIN_MARKER_SCALE);
        engine->SetInstanceMatrix(item->Mesh.EngineInstance, &scaled);
        engine->UpdateInstance(item->Mesh.EngineInstance, 0, 0.0f);
        DrawHolder(&item->Mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
        engine->SetInstanceMatrix(item->Mesh.EngineInstance, &saved);
        engine->UpdateInstance(item->Mesh.EngineInstance, 0, 0.0f);
        return;
    }

    DrawHolder(&item->Mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
    Vector const pos = *engine->GetInstancePosition(item->Mesh.EngineInstance);
    if (number < DIGIT_MESHES)
    {
        DrawDigit(number, pos);
        return;
    }
    Vector const halfGap = {NAV_MAP_DIGIT_HALF_GAP, 0.0f, 0.0f};
    DrawDigit(number / 10, pos - halfGap);
    DrawDigit(number % 10, pos + halfGap);
}

void CNNNavMap::DrawMapItems(unsigned targetID)
{
    for (NavMapItem* const item : m_Items)
    {
        if (!item->Shown || IsItemOutOfView(item))
            continue;

        if (m_DrawnOnce)
        {
            if (item->Kind == NAV_MAP_ITEM_PLAYER && m_Blink)
                continue;
            if (item->Kind == NAV_MAP_ITEM_SOLAR && m_Blink && item->ID == targetID)
                continue;
        }

        if (m_DrawnOnce && item->Kind == NAV_MAP_ITEM_BEST_PATH &&
            item->Variant == NavMapItem::UNLISTED_STOP)
            continue;
        if (m_DrawnOnce &&
            (item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH))
        {
            DrawRouteMarker(item);
            continue;
        }

        DALib::g_Engine->GetInstanceTransform(item->Mesh.EngineInstance);
        DrawHolder(&item->Mesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
    }
}

void CNNNavMap::DrawFlatMap()
{
    IEngine* const engine = DALib::g_Engine;
    Transform saved = *engine->GetInstanceTransform(m_ZoomedMapMesh.EngineInstance);
    Transform flat;
    MatrixSetIdentity(flat.rotation);
    flat.translation = {0.0f, 0.0f, NAV_MAP_FLAT_DEPTH};
    engine->SetInstanceMatrix(m_ZoomedMapMesh.EngineInstance, &flat);
    engine->UpdateInstance(m_ZoomedMapMesh.EngineInstance, 0, 0.0f);
    DrawHolder(&m_ZoomedMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
    engine->SetInstanceMatrix(m_ZoomedMapMesh.EngineInstance, &saved);
    engine->UpdateInstance(m_ZoomedMapMesh.EngineInstance, 0, 0.0f);

    if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND)
        DrawLegend();
}

void CNNNavMap::DrawLegend()
{
    IEngine* const engine = DALib::g_Engine;
    if (m_LegendMesh.EngineInstance == INVALID_INSTANCE_INDEX)
    {
        m_LegendMesh.LoadFromPath(NAV_MAP_LEGEND_MESH, 0, false);
        engine->SetInstancePosition(m_LegendMesh.EngineInstance, &m_MeshPosition);
        Transform legend = *engine->GetInstanceTransform(m_LegendMesh.EngineInstance);
        legend.rotation.e[0][0] =
            (float)(legend.rotation.e[0][0] * g_NavMapUniverseStretchX);
        legend.rotation.e[1][1] =
            (float)(legend.rotation.e[1][1] * g_NavMapUniverseStretchY);
        engine->SetInstanceMatrix(m_LegendMesh.EngineInstance, &legend);
        engine->UpdateInstance(m_LegendMesh.EngineInstance, 0, 0.0f);
    }
    DrawHolder(&m_LegendMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
}

void CNNNavMap::DrawBaseList()
{
    Vector ray;
    Win3DCursorRay(&ray);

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
        baseText->SetColourOverride(colour, true);
        systemText->SetColourOverride(colour, true);
        baseText->Draw();
        systemText->Draw();
    }

    CWinControl* const scroll = m_BaseListScroll;
    if (scroll != nullptr && scroll->HasFlag(WIN3D_VISIBLE))
        scroll->Draw();

    DrawBaseListTitle(m_BaseTitleText, m_BaseListByBase, ray);
    DrawBaseListTitle(m_SystemTitleText, !m_BaseListByBase, ray);
}

// The map has its own viewport and camera. Labels and tools use those of the window.
// Retail: 0x004926d0
void CNNNavMap::Draw()
{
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

    for (int index = 0; panels[index] != nullptr; ++index)
    {
        if (panels[index]->HasFlag(WIN3D_VISIBLE))
            panels[index]->Draw();
    }

    if (m_Briefing)
    {
        m_MissionBriefingText->Draw();
        m_ContinueButton->Draw();
        m_ContinueText->Draw();
    }

    DrawObjectiveRows();

    // Lines and text are collected and drawn later. While the panels slide or are closed, those of
    // the panels must appear under the map.
    if (CButtonMover::IsActive() ||
        (!m_SidePanelsOpen && m_ClearAllWaypointsButton->HasFlag(WIN3D_VISIBLE)))
        Win3DFlushBeforeOverlayDraw();

    CWinControl::DrawStaticMesh();

    // The viewport covers the map and ends at the edges of the screen.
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

    NavMapFilterMode const filterMode = g_NavMapFilterMode;
    if (filterMode != NAV_MAP_FILTER_INFO_CARD && filterMode != NAV_MAP_FILTER_BASE_LIST && filterMode != NAV_MAP_FILTER_LEGEND)
    {
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
            DrawHolder(&m_PrettyMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM || (m_TransitionView == NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE))
            DrawHolder(&m_ZoomedMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED || m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            DrawHolder(&m_ZoomedViewMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);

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

        unsigned const targetID = PlayerTargetID();
        if (GetGameOption(GAME_OPT_OBJECTS_GROUP) != 0)
            DrawMapItems(targetID);
        DrawGroupMarkers();
    }
    else
    {
        DrawFlatMap();
    }

    // A switch between universe and system fades the background of the system in.
    if (m_ViewSwitch)
    {
        unsigned char const alpha = (unsigned char)(m_TransitionEase * NAV_MAP_COLOR_BYTE_SCALE);
        m_ZoomedMapMesh.SetColor({0xff, 0xff, 0xff, alpha});
        DrawHolder(&m_ZoomedMapMesh, &m_Camera, NAV_MAP_MESH_DRAW_FLAGS);
        m_ZoomedMapMesh.SetColor({0xff, 0xff, 0xff, 0xff});
    }

    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3],
                         __FILE__, __LINE__);
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));

    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && g_NavMapShowLabels)
        DrawLabels();
    if (m_OptionBridge->HasFlag(WIN3D_VISIBLE))
        Win3DFlushBeforeOverlayDraw();

    // Update can now build the system view.
    m_DrawnOnce = true;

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

    if (g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        DrawBaseList();

    NavMapFilterMode const modeNow = g_NavMapFilterMode;
    if (modeNow == NAV_MAP_FILTER_LEGEND)
    {
        for (int index = 0; index < LEGEND_LABELS; ++index)
            m_LegendLabels[index]->Draw();
    }
    else if (modeNow != NAV_MAP_FILTER_INFO_CARD && modeNow != NAV_MAP_FILTER_BASE_LIST && m_SystemNameText != nullptr && m_SystemNameText->HasFlag(WIN3D_VISIBLE))
    {
        m_SystemNameText->Draw();
    }
}

// Retail: 0x00497360
void CNNNavMap::DrawJumpLinks()
{
    BeginMapLines(this, 0.0f);
    Win3DBegin(WIN3D_TRIANGLES);

    for (NavMapJumpLink const& link : m_JumpLinks)
    {
        Vector from = *link.From->Mesh.GetPosition();
        Vector to = *link.To->Mesh.GetPosition();
        if (link.Kind == NAV_MAP_LINK_PLAIN)
        {
            NavMapDrawBand(from, to, s_JumpLinkColour, s_JumpLinkEdgeColour,
                           g_NavMapJumpLinkWidth);
        }
        else if (link.Kind == NAV_MAP_LINK_BEST_PATH || link.Kind == NAV_MAP_LINK_WAYPOINT)
        {
            ColorRGBA8 edge = g_NNPaletteViolet;
            edge.a = 0;
            NavMapDrawBand(from, to, g_NNPaletteViolet, edge, NAV_MAP_LINK_WIDTH);
        }
    }

    Win3DEnd();
}

// The leg from the player to the first waypoint is only drawn in the player's system.
// Retail: 0x0049fe70
void CNNNavMap::DrawRouteLines()
{
    // NavMapTextures.ini can leave the shape out.
    if (!m_DrawnOnce || m_ViewMode == NAV_MAP_VIEW_UNIVERSE || m_WaypathShape == nullptr)
        return;

    BeginMapLines(this, 0.0f);
    Win3DBindTexture(m_WaypathShape->GetGPUHandle(0));
    Win3DColor3Ub(0xff, 0xff, 0xff);
    Win3DBegin(WIN3D_TRIANGLES);

    ColorRGBA8 edge;

    int const waypointLast = GetPlayerWaypointCount() - 1;
    for (int index = -1; index < waypointLast; ++index)
    {
        NavMapItem* from = nullptr;
        NavMapItem* to = nullptr;
        if (index == -1)
        {
            if (m_WaypointItems[0] == nullptr || !m_WaypointItems[0]->Shown)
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
            if (to == nullptr || !from->Shown || !to->Shown)
                continue;
        }
        Vector fromPos = *from->Mesh.GetPosition();
        Vector toPos = *to->Mesh.GetPosition();
        edge = g_NNPaletteViolet;
        edge.a = 0;
        NavMapDrawTexturedBand(fromPos, toPos, g_NNPaletteViolet, edge, NAV_MAP_ROUTE_WIDTH);
    }

    // The best path. Its first leg has no test of the system.
    int const bestPathLast = BestPathGetWaypointCount() - 1;
    for (int index = -1; index < bestPathLast; ++index)
    {
        NavMapItem* from = nullptr;
        NavMapItem* to = nullptr;
        if (index == -1)
        {
            if (m_BestPathItems[0] == nullptr || !m_BestPathItems[0]->Shown)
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
            if (to == nullptr || !from->Shown || !to->Shown)
                continue;
        }
        Vector fromPos = *from->Mesh.GetPosition();
        Vector toPos = *to->Mesh.GetPosition();
        edge = g_NNPaletteViolet;
        edge.a = 0;
        NavMapDrawTexturedBand(fromPos, toPos, g_NNPaletteViolet, edge, NAV_MAP_LINK_WIDTH);
    }

    Win3DEnd();
}

// Planets come first, because a label takes its place from those after it.
// Retail: 0x004999d0
void CNNNavMap::DrawLabels()
{
    NavMapFilterMode const mode = g_NavMapFilterMode;
    if (mode == NAV_MAP_FILTER_LEGEND || mode == NAV_MAP_FILTER_INFO_CARD || mode == NAV_MAP_FILTER_BASE_LIST)
        return;

    m_LabelRects.clear();
    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_DEPTH_TEST);

    // The font follows the width of a 4:3 screen of the same height. Freelancer 1.1 takes the width
    // of the screen itself and falls back to "NavMap800" for widths that it does not know.
    int const surfaceWidth = (int)(WidescreenEquivalentSurfaceWidth() + 0.5);
    char const* fontName = "NavMap800";
    if (surfaceWidth >= 1600)
        fontName = "NavMap1600";
    else if (surfaceWidth >= 1152)
        fontName = "NavMap1280";
    else if (surfaceWidth >= 1024)
        fontName = "NavMap1024";
    IFont* const font = FindMenuFontImp(fontName);

    // During a switch of the view the labels fade out.
    ColorRGBA8 colour = g_NNPaletteCyan;
    if (m_Transition && (m_TransitionView == NAV_MAP_VIEW_UNIVERSE || m_ViewMode == m_TransitionView))
    {
        colour.a = (unsigned char)((1.0f - m_TransitionEase) * NAV_MAP_COLOR_BYTE_SCALE);
    }
    FontAtlasSetDrawColor((unsigned)PackRGBA(colour));

    if ((m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE) || (m_Transition && m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED))
    {
        for (NavMapItem* const item : m_Items)
            item->LabelCrowded = false;
    }

    unsigned const passMasks[3] = {OBJ_PLANET, OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE,
                                   OBJ_MOON | OBJ_STATION | OBJ_CAPITAL};
    for (int pass = 0; pass < 3; ++pass)
    {
        for (NavMapItem* const item : m_Items)
        {
            if (item->StridName == 0 || !item->Shown || item->Kind != NAV_MAP_ITEM_SOLAR ||
                ((unsigned)item->Type & passMasks[pass]) == 0)
                continue;
            EnsureItemLabel(font, item);
            DrawItemLabel(font, item);
        }
    }
}

// Retail: 0x004997d0
void CNNNavMap::EnsureItemLabel(IFont* font, NavMapItem* item)
{
    wchar_t name[0x80];
    if (item->Label == nullptr)
    {
        FontString* const label = new FontString;
        item->Label = label;
        label->SetFont(font);
        label->SetScale(1.0f, m_MapLabelOrigin.z);

        if (GetIDsStringWWithRawFallback((unsigned)item->StridName, name, (int)_countof(name)) == 0)
            name[0] = 0;
        label->SetText(name);
        int extent[2] = {0, 0};
        font->MeasureString(extent, name, -1);
        item->LabelWidth = (float)(unsigned)extent[0];
        return;
    }

    // A crowded label starts with "*".
    if (item->LabelCrowded == item->LabelStarred)
        return;
    item->LabelStarred = item->LabelCrowded;
    if (GetIDsStringWWithRawFallback((unsigned)item->StridName, name, (int)_countof(name)) == 0)
        name[0] = 0;
    if (item->LabelStarred)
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

// Retail: 0x00499c20
void CNNNavMap::DrawItemLabel(IFont* font, NavMapItem* item)
{
    float const height =
        font->GetFixedHeight() * NAV_MAP_LABEL_HEIGHT_SCALE * NAV_MAP_LABEL_HEIGHT_FACTOR;
    // Pixels to screen units, through the width of a 4:3 screen of the same height.
    double const widthExt = item->LabelWidth / WidescreenEquivalentSurfaceWidth();
    float const width = (float)widthExt;
    float const depth = m_MapLabelOrigin.z;

    bool const zoomed = (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_UNIVERSE) ||
                         (m_Transition && m_TransitionView == NAV_MAP_VIEW_SYSTEM_ZOOMED);
    float x = 0.0f;
    float y = 0.0f;
    if (zoomed)
    {
        // A label is drawn at whole pixels, so the order and the rounding of these steps decide
        // where it appears.
        double const zoom = m_ZoomScale;
        float const halfX = m_MapSize.x * 0.5f;
        float const halfY = m_MapSize.y * 0.5f;
        double const zoomM1 = zoom - 1.0;
        float const zoomM1F = (float)zoomM1;
        float const growX = (float)(zoomM1 * halfX);
        double const growY = (double)zoomM1F * halfY;
        float const baseX = -halfX - growX;
        float const baseY = (float)(-halfY - growY);
        float const panX = m_PanOffset.x * m_ZoomScale;
        float const panY = m_PanOffset.y * m_ZoomScale;
        float const originX = panX + baseX;
        float const originY = panY + baseY;

        float const sizeX = m_MapSize.x * m_ZoomScale;
        float const sizeY = m_MapSize.y * m_ZoomScale;
        double const extentX = m_MapExtentX;
        double const extentZ = m_MapExtentZ;
        double const frameX = (item->Position.x + extentX) / (extentX + extentX) * sizeX;
        double const frameY =
            (1.0 - (item->Position.z + extentZ) / (extentZ + extentZ)) * sizeY;
        float const pointX = (float)(originX + frameX);
        double const pointY = originY + frameY;

        // From the map to the part of the window that takes labels.
        double const screenX = (double)pointX / halfX;
        float const frameYF = (float)(-(pointY / halfY));
        x = (float)(screenX * NAV_MAP_LABEL_FRAME_X - widthExt * 0.5);
        y = -(frameYF * NAV_MAP_LABEL_FRAME_Y);
    }
    else
    {
        float const x0 = item->Position.x / m_MapExtentX * NAV_MAP_LABEL_FRAME_X;
        x = (float)(x0 - widthExt * 0.5);
        y = -(item->Position.z / m_MapExtentZ * NAV_MAP_LABEL_FRAME_Y);
    }

    if (!PlaceLabel(&x, &y, width, height, item))
    {
        if (zoomed)
            return;
        // The labels in the way are marked as crowded.
        float const rectX = (float)(x * NAV_MAP_LABEL_RECT_X);
        float const rectW = (float)(width * NAV_MAP_LABEL_RECT_W);
        int const count = (int)m_LabelRects.size();
        for (int index = 0; index < count; ++index)
        {
            NavMapLabelRect const& rect = m_LabelRects[(size_t)index];
            if (rect.x + rect.w < rectX)
                continue;
            if (rectX + rectW < rect.x)
                continue;
            if (rect.y + rect.h < y)
                continue;
            if (y + height < rect.y)
                continue;
            if (rect.Item != nullptr)
                rect.Item->LabelCrowded = true;
        }
        return;
    }

    // The zoomed view takes x from a point in front of the label and y from one behind it.
    FontStringDrawOrigin origin;
    origin.HorizontalAlign = FONT_ALIGN_START;
    origin.VerticalAlign = FONT_ALIGN_START;
    TextWinProjectExtent(1.0f, NAV_MAP_LABEL_BOX_H, depth, &origin.Scale, &origin.Height);
    float const liftedY = y + NAV_MAP_LABEL_LIFT;
    if (zoomed)
    {
        Vector const front = {x, liftedY, depth - NAV_MAP_LABEL_LIFT};
        float frontX = 0.0f;
        float frontY = 0.0f;
        TextWinProjectPoint(&front, &frontX, &frontY);
        Vector const back = {x, liftedY, depth + NAV_MAP_LABEL_BACK};
        float backX = 0.0f;
        float backY = 0.0f;
        TextWinProjectPoint(&back, &backX, &backY);
        origin.x = frontX;
        origin.y = backY;
    }
    else
    {
        Vector const point = {x, liftedY, depth};
        float pointX = 0.0f;
        float pointY = 0.0f;
        TextWinProjectPoint(&point, &pointX, &pointY);
        origin.x = pointX;
        origin.y = pointY;
    }
    origin.DrawChildren(item->Label, 0.0f, 0.0f);
}

// Retail: 0x0049a2f0
bool CNNNavMap::PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item)
{
    // The distance grows by a pixel per step, in eight directions.
    bool placed = LabelRectFits(*x, *y, w, h);
    if (!placed)
    {
        float const invWidth = (float)(1.0 / WidescreenEquivalentSurfaceWidth());
        float const invHeight = 1.0f / (float)g_RenderSurfaceHeight;
        for (int step = 0; step < LABEL_NUDGE_STEPS && !placed; ++step)
        {
            float const dx = (float)step * invWidth;
            float const dy = (float)step * invHeight;
            float const up = *y + dy;
            float const down = *y - dy;
            float const right = *x + dx;
            float const leftX = *x - dx;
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

    NavMapLabelRect rect;
    rect.x = *x;
    rect.y = *y;
    rect.w = w * NAV_MAP_LABEL_RESERVE;
    rect.h = h * NAV_MAP_LABEL_RESERVE;
    rect.Item = item;
    m_LabelRects.push_back(rect);
    return true;
}

// Retail: 0x0049a1e0
bool CNNNavMap::LabelRectFits(float x, float y, float w, float h)
{
    float const left = (float)(x * NAV_MAP_LABEL_RECT_X);
    float const right = (float)(left + w * NAV_MAP_LABEL_RECT_W);
    if (right > NAV_MAP_LABEL_MAX_RIGHT)
        return false;
    if (left < NAV_MAP_LABEL_MIN_LEFT)
        return false;
    if (h - y > g_NavMapLabelBottomLimit)
        return false;
    if (-y < g_NavMapLabelTopLimit)
        return false;

    int const count = (int)m_LabelRects.size();
    for (int index = 0; index < count; ++index)
    {
        NavMapLabelRect const& rect = m_LabelRects[(size_t)index];
        if (rect.x + rect.w < left)
            continue;
        if (rect.x > right)
            continue;
        if (rect.y + rect.h < y)
            continue;
        if (y + h >= rect.y)
            return false;
    }
    return true;
}

// Retail: 0x004a1ce0
void CNNNavMap::DrawGroupMarkers()
{
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || SinglePlayer() || g_NavMapGroupPositions.empty())
        return;

    if (m_GroupMarkerMesh.EngineInstance == INVALID_INSTANCE_INDEX)
    {
        m_GroupMarkerMesh.LoadFromPath(NAV_MAP_GROUP_MARKER_MESH, 0, false);
        m_GroupMarkerMesh.SetColor(g_NNPaletteGreen);
    }

    float const markerScale = MarkerSize(m_ShipMarkerSize, m_Transition) /
                              (2.0f * m_MapExtentZ) * m_MapSize.x * m_ZoomScale *
                              NAV_MAP_GROUP_MARKER_FACTOR;

    IEngine* const engine = DALib::g_Engine;
    for (NavMapGroupMember const& member : g_NavMapGroupPositions)
    {
        if (member.SystemID != m_CurrentSystem->GetID())
            continue;
        Transform marker;
        MatrixSetIdentity(marker.rotation);
        marker.rotation = ScaleMatrix(marker.rotation, markerScale);
        marker.translation = FramePoint(member.Pos * m_SystemScale);
        marker.translation.z = NAV_MAP_ZONE_DEPTH;
        engine->SetInstanceMatrix(m_GroupMarkerMesh.EngineInstance, &marker);
        engine->UpdateInstance(m_GroupMarkerMesh.EngineInstance, 0, 0.0f);
        DrawHolder(&m_GroupMarkerMesh, &m_Camera, NAV_MAP_ITEM_DRAW_FLAGS);
    }
}
