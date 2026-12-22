// How the navigation map switches between the universe, a system and the zoomed view, and what
// depends on the view: the backgrounds, the grid labels and the side panels.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "Resources/StringIDs.h"
#include "Core/Player.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Common/Universe.h"
#include "X86Math/X86Math.h"

#include <math.h>
#include <string.h>

namespace
{
    constexpr float SIDE_PANEL_SLIDE_SECONDS = 0.4f;
} // namespace

namespace
{
    ColorRGBA8 NavMapWhite(float alpha)
    {
        return {0xff, 0xff, 0xff, (unsigned char)(alpha * 255.0f)};
    }

    float const NAV_MAP_FLAT_MESH_SCALE = 1.5f;

    // The offset of the grid from the pan.
    float const NAV_MAP_GRID_OFFSET_X = 0.027000000700354576f;
    float const NAV_MAP_GRID_OFFSET_Y = 0.011500000022351742f;

    // Where the two side panels are while closed, as in NNNavMap.cpp.
    float const NAV_MAP_INFO_PANEL_X = -0.434f;
    float const NAV_MAP_OBJECTIVE_PANEL_X = 0.421f;

    // A control and its x while the side panels are closed and open.
    struct NavMapSlide
    {
        CWinControl* Control;
        float OffX;
        float OnX;
        float y;
    };
} // namespace

Vector CNNNavMap::FramePoint(Vector const& mapPoint) const
{
    Vector const half = m_MapSize * 0.5f;
    return {(m_PanOffset.x + mapPoint.x / m_MapExtentX * half.x) * m_ZoomScale,
            (m_PanOffset.y - mapPoint.z / m_MapExtentZ * half.y) * m_ZoomScale,
            (m_PanOffset.z + half.z) * m_ZoomScale};
}

float CNNNavMap::MarkerSize(float size, bool zooming) const
{
    if (!zooming)
        return size / fmaxf(m_ZoomScale * 0.5f, 1.0f);

    float const zoomFrom = m_MapExtentX / m_ZoomDistance;
    float const zoomTo = m_MapExtentX / (m_ZoomDistance + m_TransitionDelta.z);
    float const sizeFrom = size / fmaxf(zoomFrom * 0.5f, 1.0f);
    float const sizeTo = size / fmaxf(zoomTo * 0.5f, 1.0f);
    return sizeFrom + (sizeTo - sizeFrom) * m_TransitionEase;
}

// Retail: 0x004963d0
void CNNNavMap::SetMapMeshTransform(NavMapView view, float alpha)
{
    bool const zoomed = view == NAV_MAP_VIEW_SYSTEM_ZOOMED;
    CClientMeshHolder& mesh = zoomed ? m_ZoomedViewMapMesh : m_ZoomedMapMesh;
    Vector const& position = zoomed ? m_ZoomedMeshPosition : m_MeshPosition;
    float const scale =
        m_ZoomScale * (zoomed ? g_NavMapZoomedMeshScale : NAV_MAP_FLAT_MESH_SCALE);

    IEngine* const engine = DALib::g_Engine;
    Transform xform = *engine->GetInstanceTransform(mesh.EngineInstance);
    xform.rotation.e[0][0] = scale;
    xform.rotation.e[1][1] = scale;
    xform.translation = {position.x + m_PanOffset.x * m_ZoomScale,
                         position.y + m_PanOffset.y * m_ZoomScale, position.z};
    engine->SetInstanceMatrix(mesh.EngineInstance, &xform);
    mesh.SetColor(NavMapWhite(alpha));
}

// Retail: 0x0049fbf0
void CNNNavMap::PlaceGridLabels()
{
    // During a zoom a label moves from its place in one view to that in the other.
    float scaleFrom = 1.0f;
    float scaleTo = 1.0f;
    float ease = 0.0f;
    float fromX = 0.0f;
    float fromY = 0.0f;
    float toX = 0.0f;
    float toY = 0.0f;

    if (m_Transition)
    {
        ease = m_TransitionEase;
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
        {
            // Zooming out.
            fromX = NAV_MAP_GRID_OFFSET_X - m_TransitionDelta.x;
            fromY = -NAV_MAP_GRID_OFFSET_Y - m_TransitionDelta.y;
            scaleFrom = g_NavMapZoomedScale;
        }
        else
        {
            // Zooming in.
            scaleTo = g_NavMapZoomedScale;
            toX = m_TransitionDelta.x + NAV_MAP_GRID_OFFSET_X;
            fromX = NAV_MAP_GRID_OFFSET_X;
            fromY = -NAV_MAP_GRID_OFFSET_Y;
            toY = m_TransitionDelta.y - NAV_MAP_GRID_OFFSET_Y;
        }
    }
    else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        scaleTo = g_NavMapZoomedScale;
        fromX = m_PanOffset.x + NAV_MAP_GRID_OFFSET_X;
        fromY = m_PanOffset.y - NAV_MAP_GRID_OFFSET_Y;
        scaleFrom = g_NavMapZoomedScale;
    }

    // Labels are drawn at whole pixels, so the order and the rounding of these steps decide where
    // they appear.
    for (int index = 0; index < GRID_LABELS; ++index)
    {
        double const step = (double)index * g_NavMapGridSpacing;
        double const a = (fromX + step + g_NavMapGridLetterStartX) * scaleFrom;
        double const b = (toX + step + g_NavMapGridLetterStartX) * scaleTo;
        float const x = (float)((b - a) * ease + a);
        CWinControl* const label = m_GridLetters[index];
        if (x > g_NavMapGridLetterMaxX || x < g_NavMapGridLetterMinX)
        {
            label->Hide();
            continue;
        }
        label->Show();
        Vector const pos = {x, g_NavMapGridLetterY, 0.0f};
        label->SetOwnOffset(pos);
    }

    for (int index = 0; index < GRID_LABELS; ++index)
    {
        double const step = g_NavMapGridNumberStartY - (double)index * g_NavMapGridSpacing;
        double const a = (fromY + step) * scaleFrom;
        double const b = (toY + step) * scaleTo;
        float const y = (float)((b - a) * ease + a);
        CWinControl* const label = m_GridNumbers[index];
        if (y > g_NavMapGridNumberMaxY || y < g_NavMapGridNumberMinY)
        {
            label->Hide();
            continue;
        }
        label->Show();
        Vector const pos = {g_NavMapGridNumberX, y, 0.0f};
        label->SetOwnOffset(pos);
    }
}

// Retail: 0x0049f1a0
void CNNNavMap::ZoomToClick()
{
    HideObjectTools();

    m_TransitionDelta.x = m_MapSize.x * 0.5f - m_ClickU * m_MapSize.x;
    m_TransitionDelta.y = m_MapSize.y * 0.5f - (1.0f - m_ClickV) * m_MapSize.y;
    m_TransitionDelta.x -= m_PanOffset.x;
    m_TransitionDelta.y -= m_PanOffset.y;

    m_TransitionTime = 0.0f;
    m_TransitionStart.x = m_PanOffset.x;
    m_TransitionStart.y = m_PanOffset.y;
    m_Transition = true;
    m_TransitionView = NAV_MAP_VIEW_SYSTEM_ZOOMED;
    m_TransitionDuration = g_NavMapZoomInSeconds;
    m_TransitionStart.z = m_PanOffset.z;
    double const distance = (double)m_MapExtentX / m_ZoomScale;
    m_TransitionDelta.z = (float)(m_MapExtentX * g_NavMapZoomedDistance - distance);
    m_ZoomDistance = (float)distance;

    PlayOrRewindUISoundSlot(UI_SOUND_HUD_ZOOM_IN);
}

// Retail: 0x0049e1d0
void CNNNavMap::EnterSystemView()
{
    if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD)
        SetFilterMode(m_FilterModeBeforeInfoCard);
    m_ViewMode = NAV_MAP_VIEW_SYSTEM;
    m_CachedBaseID = NO_CACHED_BASE;

    m_JumpLinks.clear();

    while (!m_Items.empty())
    {
        NavMapItem* const item = m_Items.front();
        delete item;
        m_Items.pop_front();
    }

    for (int index = 0; index < WAYPOINT_SLOTS; ++index)
        m_WaypointItems[index] = nullptr;
    for (int index = 0; index < WAYPOINT_SLOTS; ++index)
        m_BestPathItems[index] = nullptr;

    BuildSystemItems();
    AddPlayerMarker();
    m_UniverseButton->Show();

    bool showRow = false;
    if (m_CurrentSystem != nullptr)
    {
        unsigned const id = m_CurrentSystem->GetID();
        showRow = true;
        for (int index = 0; index < SKIPPED_SYSTEMS; ++index)
        {
            if (m_SkipSystemIDs[index] == id)
            {
                showRow = false;
                break;
            }
        }
    }

    m_LabelButton->SetVisible(showRow);
    m_PhysicalFilter->SetVisible(showRow);
    m_PoliticalFilter->SetVisible(showRow);
    m_PatrolFilter->SetVisible(showRow);
    m_MineableFilter->SetVisible(showRow);

    m_MissionFilter->SetVisible(showRow && !m_MissionZoneIDs.empty());

    if (g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL)
    {
        m_NeutralFilter->SetVisible(showRow);
        m_HostileFilter->SetVisible(showRow);
        m_FriendlyFilter->SetVisible(showRow);
    }
    else
    {
        m_NeutralFilter->Hide();
        m_HostileFilter->Hide();
        m_FriendlyFilter->Hide();
    }

    m_FilterTitle->SetVisible(showRow);
    m_LegendFilter->SetVisible(showRow);
    m_BaseListFilter->SetVisible(showRow);
    for (int index = 0; index < FACTION_LABELS; ++index)
        m_FactionLabels[index]->Hide();

    m_PanOffset = {0.0f, 0.0f, 0.0f};
    SetMapMeshTransform(m_ViewMode, 1.0f);
    PlaceItems();
    PlaceGridLabels();
    for (int index = 0; index < GRID_LABELS; ++index)
        m_GridLetters[index]->Show();
    for (int index = 0; index < GRID_LABELS; ++index)
        m_GridNumbers[index]->Show();
}

// Retail: 0x0049e550
void CNNNavMap::EnterUniverseView()
{
    m_ViewMode = NAV_MAP_VIEW_UNIVERSE;
    if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
    else if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD)
        SetFilterMode(m_FilterModeBeforeInfoCard);

    m_JumpLinks.clear();
    while (!m_Items.empty())
    {
        NavMapItem* const item = m_Items.front();
        delete item;
        m_Items.pop_front();
    }
    for (int index = 0; index < WAYPOINT_SLOTS; ++index)
        m_WaypointItems[index] = nullptr;
    for (int index = 0; index < WAYPOINT_SLOTS; ++index)
        m_BestPathItems[index] = nullptr;

    BuildUniverseItems();
    AddPlayerMarker();

    unsigned const playerSystem = GetPlayerStarSystemID();
    for (NavMapItem* const item : m_Items)
    {
        if (item->Kind != NAV_MAP_ITEM_SOLAR)
            continue;
        if (item->System->GetID() != playerSystem)
            continue;
        m_PlayerItem->Position = item->Position;
        break;
    }

    m_LabelButton->Hide();
    m_UniverseButton->Hide();
    m_PhysicalFilter->Hide();
    m_PoliticalFilter->Hide();
    m_PatrolFilter->Hide();
    m_MissionFilter->Hide();
    m_MineableFilter->Hide();
    m_LegendFilter->Hide();
    m_BaseListFilter->Hide();
    m_NeutralFilter->Hide();
    m_HostileFilter->Hide();
    m_FriendlyFilter->Hide();
    m_FilterTitle->Hide();
    for (int index = 0; index < FACTION_LABELS; ++index)
    {
        // A plugin can hide the labels of the houses.
        if (g_NavMapHouseLabels)
            m_FactionLabels[index]->Show();
        else
            m_FactionLabels[index]->Hide();
    }

    m_PanOffset = {0.0f, 0.0f, 0.0f};
    PlaceItems();
    for (int index = 0; index < GRID_LABELS; ++index)
        m_GridLetters[index]->Hide();
    for (int index = 0; index < GRID_LABELS; ++index)
        m_GridNumbers[index]->Hide();
    m_SystemNameText->SetTextIDs(IDS_SIRIUS_SECTOR);
}

// The side panels are open while one of them has something to show.
// Retail: 0x004a1620
void CNNNavMap::SyncSidePanels()
{
    if (CButtonMover::IsActive())
        return;

    CWinControl* const controls[9] = {m_ClearAllWaypointsButton, m_ClearAllWaypointsText,
                                     m_AbortMissionButton,      m_AbortMissionText,
                                     m_AbortYesButton,          m_AbortYesText,
                                     m_AbortNoButton,           m_AbortNoText,
                                     nullptr};
    bool anyShown = false;
    for (int index = 0; controls[index] != nullptr; ++index)
    {
        if (controls[index]->HasFlag(WIN3D_VISIBLE))
        {
            anyShown = true;
            break;
        }
    }

    if (!anyShown)
    {
        for (int index = 0; index < OBJECTIVE_ROWS; ++index)
        {
            CWinControl* const objective = m_MissionObjective[index];
            if (objective != nullptr && objective->HasFlag(WIN3D_VISIBLE))
            {
                anyShown = true;
                break;
            }
            CWinControl* const text = m_ObjectiveText[index];
            if (text != nullptr && text->HasFlag(WIN3D_VISIBLE))
            {
                anyShown = true;
                break;
            }
        }
    }
    if (!anyShown && m_InfoText->HasFlag(WIN3D_VISIBLE))
        anyShown = true;

    if (anyShown != m_SidePanelsOpen)
        SlideSidePanels(anyShown);
}

// Retail: 0x004a0a70
void CNNNavMap::SlideSidePanels(bool open)
{
    if (open == m_SidePanelsOpen)
        return;
    PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_EXPAND);
    CButtonMover::Start(SIDE_PANEL_SLIDE_SECONDS);
    m_SidePanelsOpen = open;

    Vector const leftOut = {1.045f, -0.23f, -0.22f};
    Vector const leftIn = {0.657f, -0.23f, -0.22f};
    Vector const rightIn = {0.19f, -0.23f, -0.22f};
    Vector const rightOut = {0.585f, -0.23f, -0.22f};
    if (open)
    {
        CButtonMover::AddButton(m_LeftWindow, &leftOut, &leftIn);
        CButtonMover::AddButton(m_RightWindow, &rightIn, &rightOut);
    }
    else
    {
        CButtonMover::AddButton(m_LeftWindow, &leftIn, &leftOut);
        CButtonMover::AddButton(m_RightWindow, &rightOut, &rightIn);
    }

    NavMapSlide const slides[17] = {
        {m_ClearAllWaypointsButton, NAV_MAP_OBJECTIVE_PANEL_X - 0.516f,
         -0.516f, -0.237f},
        {m_ClearAllWaypointsText, NAV_MAP_OBJECTIVE_PANEL_X - 0.659f,
         -0.659f, -0.209f},
        {m_InfoText, NAV_MAP_INFO_PANEL_X + 0.93f, 0.897f, -0.06f},
        {m_InfoTitle, NAV_MAP_INFO_PANEL_X + 0.36f,
         0.3270000219345093f, 0.256f},
        {m_AbortMissionButton, NAV_MAP_INFO_PANEL_X + 0.53f,
         0.49699997901916504f, -0.23f},
        {m_AbortMissionText, NAV_MAP_INFO_PANEL_X + 0.397f,
         0.36400002241134644f, -0.206f},
        {m_AbortYesButton, NAV_MAP_INFO_PANEL_X + 0.447f, 0.414f,
         -0.23f},
        {m_AbortYesText, NAV_MAP_INFO_PANEL_X + 0.381f,
         0.34800001978874207f, -0.206f},
        {m_AbortNoButton, NAV_MAP_INFO_PANEL_X + 0.617f, 0.584f,
         -0.23f},
        {m_AbortNoText, NAV_MAP_INFO_PANEL_X + 0.55f, 0.517f,
         -0.206f},
        {m_MissionObjective[0], NAV_MAP_OBJECTIVE_PANEL_X - 0.547f,
         -0.517f, 0.181f},
        {m_MissionObjective[1], NAV_MAP_OBJECTIVE_PANEL_X - 0.547f,
         -0.517f, 0.046f},
        {m_MissionObjective[2], NAV_MAP_OBJECTIVE_PANEL_X - 0.547f,
         -0.517f, -0.089f},
        {m_ObjectiveScroll, NAV_MAP_OBJECTIVE_PANEL_X + 0.3261f, 0.3261f,
         -0.058f},
        {m_ObjectiveText[0], NAV_MAP_OBJECTIVE_PANEL_X - 0.686f,
         -0.656f, 0.2510000169277191f},
        {m_ObjectiveText[1], NAV_MAP_OBJECTIVE_PANEL_X - 0.686f,
         -0.656f, 0.116f},
        {m_ObjectiveText[2], NAV_MAP_OBJECTIVE_PANEL_X - 0.686f,
         -0.656f, -0.01900000125169754f},
    };

    for (int index = 0; index < (int)_countof(slides); ++index)
    {
        NavMapSlide const& slide = slides[index];
        Vector const off = {slide.OffX, slide.y, 0.0f};
        Vector const on = {slide.OnX, slide.y, 0.0f};
        if (open)
            CButtonMover::AddButton(slide.Control, &off, &on);
        else
            CButtonMover::AddButton(slide.Control, &on, &off);
    }
}
