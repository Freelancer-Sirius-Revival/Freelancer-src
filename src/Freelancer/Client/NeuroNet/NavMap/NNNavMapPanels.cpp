// The nav map's side panels (objectives, mission info, filters) and the universe view's jump
// links. See NNNavMap.h.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Space/HUD/HUDTarget.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/MiscUtil.h"
#include "Interface/Controls/TextScratch.h"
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

// Variables and helpers local to this file.
namespace
{
    // The filter title per mode (SetFilterMode), indexed by NavMapFilterMode ([NavMap]
    // filter_title_ids).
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

    // Whether the player is in the system or has a waypoint there.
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

    // The objective text of a player waypoint in the second scratch buffer: "Waypoint %d", the
    // system line (IDS_SYSTEM_NAME_FORMAT with the system name) and the sector.
    void FormatPlayerWaypoint(PlayerWaypointRecord const* record)
    {
        GetIDsStringWWithRawFallback(IDS_NAVMAP_PLAYER_WAYPOINT_N, g_NNTextScratchA, g_NNTextScratchCapacity);
        _swprintf(g_NNTextScratchB, g_NNTextScratchA, record->AutoID);
        wchar_t sector[0x100];
        NavMapSectorName(&record->Pos, sector);
        Universe::ISystem const* const system = Universe::GetSystem(record->SystemID);
        if (system != nullptr)
        {
            GetIDsStringWWithRawFallback(IDS_SYSTEM_NAME_FORMAT, g_NNTextScratchA,
                                         g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, L"\n");
            wchar_t systemName[0x100];
            GetIDsStringWWithRawFallback((unsigned)system->GetStridName(), systemName,
                                         (int)_countof(systemName));
            _swprintf(g_NNTextScratchB + wcslen(g_NNTextScratchB), g_NNTextScratchA,
                      systemName);
        }
        wcscat(g_NNTextScratchB, L"\n");
        wcscat(g_NNTextScratchB, sector);
    }
} // namespace

// ----------------------------------------------------------------------------------------
// Jump links (universe view)
// ----------------------------------------------------------------------------------------

// Link shown systems only through connections that the player can see.
// Retail: 0x004975a0
void CNNNavMap::BuildJumpLinks()
{
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
        return;

    // The old links, their records freed.
    while (!m_JumpLinks.empty())
    {
        NavMapJumpLink* const link = m_JumpLinks.front();
        operator delete(link);
        m_JumpLinks.pop_front();
    }

    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it)
    {
        NavMapItem* const from = *it;
        if (!from->Shown || (from->Type & OBJ_SUN) == 0)
            continue;

        Universe::ISystem const* const system = from->System;
        int const connectionCount = system->GetConnectionCount();
        for (int index = 0; index < connectionCount; ++index)
        {
            // The connection, its object's visit flags OR'd with its own.
            Universe::SystemConnection connection;
            system->GetConnection((unsigned)index, &connection);
            unsigned char const visitFlags = GetPlayerVisitFlags(connection.ObjectID);
            unsigned char const flags = (unsigned char)(visitFlags | connection.Visit);
            if ((flags & VISIT_SHOWN) == 0)
                continue;

            // Every shown system item the connection leads to.
            for (std::list<NavMapItem*>::iterator toIt = m_Items.begin(); toIt != m_Items.end();
                 ++toIt)
            {
                NavMapItem* const to = *toIt;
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

// Merge reverse links and give the best path priority over the player's waypoint route.
// Retail: 0x004976e0
void CNNNavMap::AddJumpLink(NavMapItem* from, NavMapItem* to)
{
    // The same pair is ignored; the reverse pair becomes two-way.
    for (std::list<NavMapJumpLink*>::iterator it = m_JumpLinks.begin(); it != m_JumpLinks.end();
         ++it)
    {
        NavMapJumpLink* const existing = *it;
        if (existing->From == from && existing->To == to)
            return;
        if (existing->From == to && existing->To == from)
        {
            existing->BothWays = true;
            return;
        }
    }

    NavMapJumpLink* const link = static_cast<NavMapJumpLink*>(operator new(sizeof(NavMapJumpLink)));
    link->From = from;
    link->To = to;
    link->BothWays = false;
    link->Kind = NAV_MAP_LINK_PLAIN;

    if (IsSystemOnBestPath(from->System) && IsSystemOnBestPath(to->System))
        link->Kind = NAV_MAP_LINK_BEST_PATH;
    else if (IsSystemOnPlayerRoute(from->System) && IsSystemOnPlayerRoute(to->System))
        link->Kind = NAV_MAP_LINK_WAYPOINT;

    m_JumpLinks.push_back(link);
}

// Resolve the waypoint's system from a base, navigation marker or system token.
// Retail: 0x0049a8f0
Universe::ISystem const* CNNNavMap::BestPathWaypointSystem(int index)
{
    // index must be below BestPathGetWaypointCount.
    FmtStr::Val const* token = BestPathGetWaypoint(index)->Marker.GetHead();
    while (token != nullptr)
    {
        unsigned short const tag = token->TypeTag;
        if (tag == FmtStr::TAG_BASE)
        {
            // 'B' -- the system one of whose objects docks with the base.
            unsigned const baseID = token->Value;
            for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
                 system = Universe::GetNextSystem())
            {
                Universe::SystemObject object;
                unsigned const count = (unsigned)system->GetObjectCount();
                for (unsigned objectIndex = 0; objectIndex < count; ++objectIndex)
                {
                    if (system->GetSystemObject(objectIndex, &object) && object.DockWith == baseID)
                        return system;
                }
            }
        }
        else if (tag == FmtStr::TAG_NAV_MARKER)
        {
            // 'N' -- the data block's system.
            return Universe::GetSystem(token->Marker->SystemID);
        }
        else if (tag == FmtStr::TAG_SYSTEM)
        {
            // 'S' -- the id itself.
            return Universe::GetSystem(token->Value);
        }
        token = token->Next;
    }
    return nullptr;
}

// ----------------------------------------------------------------------------------------
// Panels
// ----------------------------------------------------------------------------------------

// Use the first route for both the mission description and the abort button.
// Retail: 0x0049a580
void CNNNavMap::RefreshMissionInfo()
{
    BestPath* const path = g_BestPaths.empty() ? nullptr : &g_BestPaths.begin()->second;
    if (path == nullptr)
    {
        // No route -- no abort button, a blank title and text.
        m_AbortMissionButton->Hide();
        m_AbortMissionText->Hide();
        wcscpy(g_NNTextScratchB, L" ");
        m_InfoTitle->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        m_InfoText->Flags &= ~WIN3D_VISIBLE;

        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(g_NNTextScratchB,
                              (unsigned)wcslen(g_NNTextScratchB), text, false);
        m_InfoText->ClearContent();
        m_InfoText->AppendContent(text);
        m_InfoText->SetScrollOrigin(0, 0);
        return;
    }

    // The route's title and text.
    path->Title.Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    m_InfoTitle->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    path->Text.Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    m_InfoText->Flags |= WIN3D_VISIBLE;

    {
        RenderDisplayList text;
        {
            CStyleNode style(TEXT_STYLE_BODY);
            RdlAppendNode(text, style.Clone());
        }
        AppendTextMaybeXMLRdl(g_NNTextScratchB,
                              (unsigned)wcslen(g_NNTextScratchB), text, false);
        m_InfoText->ClearContent();
        m_InfoText->AppendContent(text);
        m_InfoText->SetScrollOrigin(0, 0);
    }

    // The abort button is hidden for routes of kind 7 and 8.
    bool hideAbort = true;
    BestPath const* const first = BestPathGetFirst();
    if (first != nullptr && first->MissionType != RM_MISSION_TYPE_SCRIPTED &&
        first->MissionType != RM_MISSION_TYPE_UNKNOWN_8)
        hideAbort = false;
    m_AbortMissionButton->SetProperty(WIN_PROP_HIDE, hideAbort, 0);
    m_AbortMissionText->SetProperty(WIN_PROP_HIDE, hideAbort, 0);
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
    m_ObjectiveScroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(count - 1));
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

// Refresh the visible rows and scroll range from player waypoints or listed best-path stops.
// Retail: 0x0049f7a0
void CNNNavMap::RefreshObjectives()
{
    g_NavMapRouteChanged = false;
    int row = 0;

    if (!m_BestPathObjectives)
    {
        int const count = GetPlayerWaypointCount();
        UpdateObjectiveScroll(count);

        // Up to three rows from m_ObjectiveFirstRow.
        for (int index = m_ObjectiveFirstRow; index < count; ++index)
        {
            g_NNTextScratchB[0] = L'\0';
            PlayerWaypointRecord const* const record = GetPlayerWaypoint(index);
            if (record != nullptr)
                FormatPlayerWaypoint(record);

            // The row's text in the idle colour, both shown.
            m_ObjectiveText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB),
                                            0);
            m_ObjectiveText[row]->SetProperty(WIN_PROP_COLOUR,
                                            reinterpret_cast<uintptr_t>(&g_NNPaletteCyan),
                                            1);
            m_ObjectiveText[row]->Show();
            m_MissionObjective[row]->Show();
            ++row;
            if (row >= OBJECTIVE_ROWS)
                return;
        }

        HideObjectiveRows(row);
        return;
    }

    // The best path. OBJECTIVE_STATE_NO_NUMBER records are not listed and not counted; the
    // rows before m_ObjectiveFirstRow only advance the stop number.
    int const total = BestPathGetWaypointCount();
    int listed = 0;
    int stopNumber = 1;
    for (int index = 0; index < total; ++index)
    {
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        if (waypoint == nullptr)
            continue;
        unsigned const kind = waypoint->ObjectiveState & OBJECTIVE_STATE_MASK;
        if (kind != OBJECTIVE_STATE_NO_NUMBER)
            ++listed;
        if (index < m_ObjectiveFirstRow)
        {
            if (kind == OBJECTIVE_STATE_NUMBERED)
                ++stopNumber;
            continue;
        }
        if (kind == OBJECTIVE_STATE_NO_NUMBER || row >= OBJECTIVE_ROWS)
            continue;

        if (kind == OBJECTIVE_STATE_NUMBERED)
        {
            GetIDsStringWWithRawFallback(IDS_OBJECTIVE_N, g_NNTextScratchA, g_NNTextScratchCapacity);
            _swprintf(g_NNTextScratchB, g_NNTextScratchA, stopNumber);
            ++stopNumber;
        }
        else
        {
            GetIDsStringWWithRawFallback(IDS_OBJECTIVE_UNNUMBERED, g_NNTextScratchB, g_NNTextScratchCapacity);
        }
        waypoint->Marker.Sprintf(g_NNTextScratchA, g_NNTextScratchCapacity);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
        m_ObjectiveText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        m_ObjectiveText[row]->Show();
        m_MissionObjective[row]->Show();
        ++row;
    }

    HideObjectiveRows(row);

    UpdateObjectiveScroll(listed);
}

// Restore controls hidden by the previous mode before applying the new filter.
// Retail: 0x004a0220
void CNNNavMap::SetFilterMode(NavMapFilterMode mode)
{
    // The known-base rows (and their titles) are clickable only in the base-list mode.
    bool const baseList = mode == NAV_MAP_FILTER_BASE_LIST;
    for (int index = 0; index < BASE_LIST_ROWS; ++index)
    {
        m_BaseTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);
        m_BaseSystemTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);
    }
    m_BaseTitleText->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);
    m_SystemTitleText->SetProperty(TEXT_PROP_CLICKABLE, baseList, 0);

    // Leaving the info-card or base-list mode closes the card and brings back
    // what it covered.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
    {
        m_InfoCard->HideAndDeactivate();
        m_CloseInfocardButton->HideAndDeactivate();
        m_CloseInfocardText->HideAndDeactivate();
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            for (int index = 0; index < FACTION_LABELS; ++index)
                m_FactionLabels[index]->Show();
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

    // The new mode and the toggles' pressed state.
    g_NavMapFilterMode = mode;
    m_PhysicalFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_PHYSICAL ? 1 : 0, 0);
    m_PoliticalFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL ? 1 : 0, 0);
    m_PatrolFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_PATROL ? 1 : 0, 0);
    m_MissionFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_MISSION ? 1 : 0, 0);
    m_LegendFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND ? 1 : 0, 0);
    m_BaseListFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST ? 1 : 0, 0);
    m_MineableFilter->SetProperty(WIN_PROP_LIT, g_NavMapFilterMode == NAV_MAP_FILTER_MINEABLE ? 1 : 0, 0);

    // The zone filters only in the political / patrol modes.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL)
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

    // The info-card mode hides the filter row.
    if (g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD)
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

    // The title (the mode indexes s_NavMapFilterTitleIds unchecked).
    m_FilterTitle->SetProperty(TEXT_PROP_SET_IDS, (unsigned)s_NavMapFilterTitleIds[g_NavMapFilterMode], 0);
}

// Collect zone IDs from the best path and fall back to the physical map if none remain.
// Retail: 0x004a0580
void CNNNavMap::RefreshMissionZones()
{
    m_ShadeRecheckTimer = ZONE_RECHECK_SECONDS;

    m_MissionZoneIDs.clear();

    // Every 'Z' token of every best-path waypoint, appended.
    int const count = BestPathGetWaypointCount();
    for (int index = 0; index < count; ++index)
    {
        for (FmtStr::Val const* token = BestPathGetWaypoint(index)->Marker.GetHead();
             token != nullptr; token = token->Next)
        {
            if (token->TypeTag == FmtStr::TAG_ZONE_ID)
                m_MissionZoneIDs.push_back(token->Value);
        }
    }

    // In the system view (and with no transition running) the mission
    // filter shows only with zones; the mission mode falls back to physical without them.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || m_Transition)
        return;

    bool const noZones = m_MissionZoneIDs.empty();
    m_MissionFilter->SetProperty(WIN_PROP_HIDE, noZones, 0);
    if (noZones && g_NavMapFilterMode == NAV_MAP_FILTER_MISSION)
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
}
