// The side panels of the navigation map with the objectives and the mission text, the filters, and
// the jump links of the universe view.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NNNavMapInternal.h"
#include "NeuroNet/TextPane.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/MiscUtil.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"
#include "Common/DecompExtended.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

namespace
{
    // The title for each NavMapFilterMode ([NavMap] filter_title_ids).
    int s_NavMapFilterTitleIds[NAV_MAP_FILTER_BASE_LIST + 1] = {
        IDS_PHYSICAL_MAP, IDS_POLITICAL_MAP, IDS_PATROL_PATH_MAP, IDS_MISSION_MAP, IDS_MAP_LEGEND,
        IDS_MINEABLE_ZONES_MAP, IDS_BLANK, IDS_BASE_LIST};

    const DecompExtended::Key NAV_MAP_PANEL_KEYS[] = {
        DecompExtended::IntList("NavMap", "filter_title_ids", s_NavMapFilterTitleIds, nullptr,
                              "1338, 1339, 1340, 1341, 1360, 1361, 1, 968",
                              DecompExtended::SIDE_CLIENT, "string id",
                              "Title of the nav map per filter, 8 values: physical, political, "
                              "patrol paths, missions, legend, mineable zones, infocard, known "
                              "bases.")
            .Range(0.0, 1048575.0),
    };

    DecompExtended::Registration s_NavMapPanelKeysRegistration(NAV_MAP_PANEL_KEYS);

    bool IsSystemOnPlayerRoute(Universe::ISystem const* system)
    {
        if (GetPlayerStarSystemID() == system->GetID())
            return true;
        int const count = GetPlayerWaypointCount();
        for (int index = 0; index < count; ++index)
        {
            PlayerWaypointRecord const* const record = GetPlayerWaypoint(index);
            if (record->SystemID == system->GetID())
                return true;
        }
        return false;
    }

    // "Waypoint %d", the system and the sector.
    std::wstring PlayerWaypointText(PlayerWaypointRecord const* record)
    {
        std::wstring text =
            FormatText(GetIDsText(IDS_NAVMAP_PLAYER_WAYPOINT_N).c_str(), record->AutoID);
        Universe::ISystem const* const system = Universe::GetSystem(record->SystemID);
        if (system != nullptr)
        {
            std::wstring const systemName = GetIDsText((unsigned)system->GetStridName());
            text += L'\n';
            text += FormatText(GetIDsText(IDS_SYSTEM_NAME_FORMAT).c_str(), systemName.c_str());
        }
        return text + L'\n' + NavMapSectorName(&record->Pos);
    }
} // namespace

// The player must have seen both systems and the connection.
// Retail: 0x004975a0
void CNNNavMap::BuildJumpLinks()
{
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
        return;

    m_JumpLinks.clear();

    for (NavMapItem* const from : m_Items)
    {
        if (!from->Shown || (from->Type & OBJ_SUN) == 0)
            continue;

        Universe::ISystem const* const system = from->System;
        int const connectionCount = system->GetConnectionCount();
        for (int index = 0; index < connectionCount; ++index)
        {
            Universe::SystemConnection connection;
            system->GetConnection((unsigned)index, &connection);
            unsigned char const visitFlags = GetPlayerVisitFlags((unsigned)connection.ObjectID);
            unsigned char const flags = (unsigned char)(visitFlags | connection.Visit);
            if ((flags & VISIT_SHOWN) == 0)
                continue;

            for (NavMapItem* const to : m_Items)
            {
                if (!to->Shown || (to->Type & OBJ_SUN) == 0)
                    continue;
                if (to->System->GetID() == connection.GotoSystemID)
                    AddJumpLink(from, to);
            }
        }
    }
}

bool CNNNavMap::IsSystemOnBestPath(Universe::ISystem const* system)
{
    if (GetPlayerStarSystemID() == system->GetID())
        return true;
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        if (BestPathWaypointSystem(index) == system)
            return true;
    }
    return false;
}

// The best path has priority over the route of the waypoints.
// Retail: 0x004976e0
void CNNNavMap::AddJumpLink(NavMapItem* from, NavMapItem* to)
{
    for (NavMapJumpLink const& existing : m_JumpLinks)
    {
        if ((existing.From == from && existing.To == to) ||
            (existing.From == to && existing.To == from))
        {
            return;
        }
    }

    NavMapJumpLink link = {from, to, NAV_MAP_LINK_PLAIN};
    if (IsSystemOnBestPath(from->System) && IsSystemOnBestPath(to->System))
        link.Kind = NAV_MAP_LINK_BEST_PATH;
    else if (IsSystemOnPlayerRoute(from->System) && IsSystemOnPlayerRoute(to->System))
        link.Kind = NAV_MAP_LINK_WAYPOINT;

    m_JumpLinks.push_back(link);
}

// Retail: 0x0049a8f0
Universe::ISystem const* CNNNavMap::BestPathWaypointSystem(int index)
{
    FmtStr::Val const* token = BestPathGetWaypoint(index)->Marker.GetHead();
    while (token != nullptr)
    {
        unsigned short const tag = token->TypeTag;
        if (tag == FmtStr::TAG_BASE)
        {
            // The system with an object that docks with the base.
            UniverseBaseID const baseID = (UniverseBaseID)token->Value;
            for (Universe::ISystem const* system = Universe::GetFirstSystem(); system != nullptr;
                 system = Universe::GetNextSystem())
            {
                Vector position;
                if (NavMapFindDockingObject(*system, baseID, &position))
                    return system;
            }
        }
        else if (tag == FmtStr::TAG_NAV_MARKER)
        {
            return Universe::GetSystem(token->Marker->SystemID);
        }
        else if (tag == FmtStr::TAG_SYSTEM)
        {
            return Universe::GetSystem((StarSystemID)token->Value);
        }
        token = token->Next;
    }
    return nullptr;
}

bool CNNNavMap::CanAbortMission()
{
    BestPath const* const first = BestPathGetFirst();
    return first != nullptr && first->MissionType != RM_MISSION_TYPE_SCRIPTED &&
           first->MissionType != RM_MISSION_TYPE_UNKNOWN_8;
}

// Retail: 0x0049a580
void CNNNavMap::RefreshMissionInfo()
{
    BestPath const* const path = BestPathGetFirst();
    if (path == nullptr)
    {
        m_AbortMissionButton->Hide();
        m_AbortMissionText->Hide();
        m_InfoTitle->SetText(L" ");
        m_InfoText->Flags &= ~WIN3D_VISIBLE;
        SetPaneText(m_InfoText, L" ");
        return;
    }

    m_InfoTitle->SetText(FmtStrText(path->Title).c_str());
    m_InfoText->Flags |= WIN3D_VISIBLE;
    SetPaneText(m_InfoText, FmtStrText(path->Text).c_str());

    bool const canAbort = CanAbortMission();
    m_AbortMissionButton->SetVisible(canAbort);
    m_AbortMissionText->SetVisible(canAbort);
}

// Retail: 0x0049f0e0
void CNNNavMap::HideObjectTools()
{
    m_InZoomButton->Hide();
    m_OutZoomButton->Hide();
    m_InfoButton->Hide();
    m_SetWaypointButton->Hide();
    m_BestPathButton->Hide();
    m_JumpGateButton->Hide();
    m_SelectObjectButton->Hide();
    m_ClearWaypointButton->Hide();
    m_OptionBridge->Hide();
    m_ObjectToolsShown = false;
}

void CNNNavMap::UpdateObjectiveScroll(int count)
{
    int firstScroll = count - OBJECTIVE_ROWS;
    if (firstScroll < 0)
        firstScroll = 0;
    m_ObjectiveScroll->SetScrollRange(0, count - 1);
    if (firstScroll == 0)
        m_ObjectiveScroll->Disable();
    else
        m_ObjectiveScroll->Enable();
    if (m_ObjectiveFirstRow >= count)
        m_ObjectiveFirstRow = 0;
}

void CNNNavMap::HideObjectiveRows(int firstRow)
{
    for (int row = firstRow; row < OBJECTIVE_ROWS; ++row)
    {
        m_ObjectiveText[row]->Hide();
        m_MissionObjective[row]->Hide();
    }
}

// Retail: 0x0049f7a0
void CNNNavMap::RefreshObjectives()
{
    g_NavMapEvents.RouteChanged = false;
    int row = 0;

    if (!m_BestPathObjectives)
    {
        int const count = GetPlayerWaypointCount();
        UpdateObjectiveScroll(count);

        for (int index = m_ObjectiveFirstRow; index < count; ++index)
        {
            std::wstring text;
            PlayerWaypointRecord const* const record = GetPlayerWaypoint(index);
            if (record != nullptr)
                text = PlayerWaypointText(record);

            m_ObjectiveText[row]->SetText(text.c_str());
            m_ObjectiveText[row]->SetColourOverride(g_NNPaletteCyan, true);
            m_ObjectiveText[row]->Show();
            m_MissionObjective[row]->Show();
            m_ObjectiveWaypoints[row] = index;
            ++row;
            if (row >= OBJECTIVE_ROWS)
                return;
        }

        HideObjectiveRows(row);
        return;
    }

    // Stops without a number are not listed.
    int const total = BestPathGetWaypointCount();
    int listed = 0;
    int stopNumber = 1;
    for (int index = 0; index < total; ++index)
    {
        BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
        if (waypoint == nullptr)
            continue;
        unsigned const kind = waypoint->ObjectiveState & OBJECTIVE_STATE_MASK;
        if (kind == OBJECTIVE_STATE_NO_NUMBER)
            continue;
        int const number = stopNumber;
        if (kind == OBJECTIVE_STATE_NUMBERED)
            ++stopNumber;
        ++listed;
        if (listed <= m_ObjectiveFirstRow || row >= OBJECTIVE_ROWS)
            continue;

        std::wstring text;
        if (kind == OBJECTIVE_STATE_NUMBERED)
            text = FormatText(GetIDsText(IDS_OBJECTIVE_N).c_str(), number);
        else
            text = GetIDsText(IDS_OBJECTIVE_UNNUMBERED);
        text += FmtStrText(waypoint->Marker);
        m_ObjectiveText[row]->SetText(text.c_str());
        m_ObjectiveText[row]->Show();
        m_MissionObjective[row]->Show();
        m_ObjectiveWaypoints[row] = index;
        ++row;
    }

    HideObjectiveRows(row);

    UpdateObjectiveScroll(listed);
}

bool CNNNavMap::IsMapCovered()
{
    return g_NavMapChoices.FilterMode == NAV_MAP_FILTER_LEGEND ||
           g_NavMapChoices.FilterMode == NAV_MAP_FILTER_INFO_CARD ||
           g_NavMapChoices.FilterMode == NAV_MAP_FILTER_BASE_LIST;
}

// Retail: 0x004a0220
void CNNNavMap::SetFilterMode(NavMapFilterMode mode)
{
    bool const baseList = mode == NAV_MAP_FILTER_BASE_LIST;
    for (int index = 0; index < BASE_LIST_ROWS; ++index)
    {
        m_BaseTexts[index]->SetClickable(baseList);
        m_BaseSystemTexts[index]->SetClickable(baseList);
    }
    m_BaseTitleText->SetClickable(baseList);
    m_SystemTitleText->SetClickable(baseList);

    // The info card and the base list had covered the other controls.
    if (g_NavMapChoices.FilterMode == NAV_MAP_FILTER_INFO_CARD ||
        g_NavMapChoices.FilterMode == NAV_MAP_FILTER_BASE_LIST)
    {
        m_InfoCard->HideAndDeactivate();
        m_CloseInfocardButton->HideAndDeactivate();
        m_CloseInfocardText->HideAndDeactivate();
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            for (int index = 0; index < FACTION_LABELS; ++index)
                m_FactionLabels[index]->SetVisible(g_NavMapPluginSwitches.HouseLabels);
        }
        else
        {
            m_PhysicalFilter->ShowAndActivate();
            m_PoliticalFilter->ShowAndActivate();
            m_PatrolFilter->ShowAndActivate();
            m_LegendFilter->ShowAndActivate();
            m_BaseListFilter->ShowAndActivate();
            m_MineableFilter->ShowAndActivate();
            m_LabelButton->ShowAndActivate();
            if (!m_MissionZoneIDs.empty())
                m_MissionFilter->ShowAndActivate();
        }
    }

    g_NavMapChoices.FilterMode = mode;
    m_PhysicalFilter->SetLit(mode == NAV_MAP_FILTER_PHYSICAL);
    m_PoliticalFilter->SetLit(mode == NAV_MAP_FILTER_POLITICAL);
    m_PatrolFilter->SetLit(mode == NAV_MAP_FILTER_PATROL);
    m_MissionFilter->SetLit(mode == NAV_MAP_FILTER_MISSION);
    m_LegendFilter->SetLit(mode == NAV_MAP_FILTER_LEGEND);
    m_BaseListFilter->SetLit(mode == NAV_MAP_FILTER_BASE_LIST);
    m_MineableFilter->SetLit(mode == NAV_MAP_FILTER_MINEABLE);

    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE &&
        (mode == NAV_MAP_FILTER_POLITICAL || mode == NAV_MAP_FILTER_PATROL))
    {
        m_NeutralFilter->Show();
        m_HostileFilter->Show();
        m_FriendlyFilter->Show();
    }
    else
    {
        m_NeutralFilter->Hide();
        m_HostileFilter->Hide();
        m_FriendlyFilter->Hide();
    }

    if (mode == NAV_MAP_FILTER_INFO_CARD)
    {
        m_PhysicalFilter->HideAndDeactivate();
        m_PoliticalFilter->HideAndDeactivate();
        m_PatrolFilter->HideAndDeactivate();
        m_MissionFilter->HideAndDeactivate();
        m_LegendFilter->HideAndDeactivate();
        m_BaseListFilter->HideAndDeactivate();
        m_MineableFilter->HideAndDeactivate();
        m_LabelButton->HideAndDeactivate();
    }

    m_FilterTitle->SetTextIDs(s_NavMapFilterTitleIds[mode]);
}

// Retail: 0x004a0580
void CNNNavMap::RefreshMissionZones()
{
    m_ShadeRecheckTimer = ZONE_RECHECK_SECONDS;

    m_MissionZoneIDs.clear();

    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        for (FmtStr::Val const* token = BestPathGetWaypoint(index)->Marker.GetHead();
             token != nullptr; token = token->Next)
        {
            if (token->TypeTag == FmtStr::TAG_ZONE_ID)
                m_MissionZoneIDs.push_back((SpaceZoneID)token->Value);
        }
    }

    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || m_Transition)
        return;

    bool const hasZones = !m_MissionZoneIDs.empty();
    m_MissionFilter->SetVisible(hasZones);
    if (!hasZones && g_NavMapChoices.FilterMode == NAV_MAP_FILTER_MISSION)
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
}
