// Mouse and button input of the navigation map, with the object tools, the info card, the abort
// prompt and the list of known bases.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "Resources/StringIDs.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "NeuroNet/Economy/NNCommodityByBase.h"
#include "GameFlow/GF.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/NNHelp.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/NNModal.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Controls/RichDisplay.h"
#include "Interface/UIPage/UIScroll.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/FLIDMaker.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Core/DeveloperSwitches.h"
#include "Common/RenderDisplayList.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

namespace
{
    // The depth of the map in front of the camera, as in MapPointUnderCursor.
    double const NAV_MAP_PLANE_DEPTH = -0.55;
    float const NAV_MAP_TOOL_SPACING = 0.038f;
    // The corner of the zone filters, just above the map.
    float const NAV_MAP_TOOLS_LEGEND_U = 0.81f;
    float const NAV_MAP_TOOLS_LEGEND_V = -0.0133f;
    // The smallest marker (Size * m_SystemScale) that can be selected.
    float const NAV_MAP_SELECT_MIN_SIZE = 700.0f;

    Vector MapToWorld(Vector const& point, float scale)
    {
        double const inverse = 1.0 / scale;
        return {(float)(point.x * inverse), (float)(point.y * inverse),
                (float)(point.z * inverse)};
    }

    bool IsRouteEnd(int number)
    {
        int const count = GetPlayerWaypointCount();
        int maxID = -1;
        int minID = INT_MAX;
        for (int index = 0; index < count; ++index)
        {
            int const id = GetPlayerWaypoint(index)->AutoID;
            if (id > maxID)
                maxID = id;
            if (id < minID)
                minID = id;
        }
        return number == maxID || number == minID;
    }

    bool IsSystemMarker(NavMapItemKind kind)
    {
        return kind == NAV_MAP_ITEM_SOLAR || kind == NAV_MAP_ITEM_UNUSED;
    }

    // The server of the decomp runs the command for an admin. Another server sends the line back to
    // the player as chat. %.9g keeps every bit of a float.
    void SendTeleportCommand(Vector const& pos)
    {
        IChatServer* const chatServer = g_ChatServer;
        if (chatServer == nullptr)
            return;
        wchar_t line[128];
        swprintf(line, sizeof(line) / sizeof(line[0]), L"/teleport %.9g %.9g %.9g", (double)pos.x,
                 (double)pos.y, (double)pos.z);
        RenderDisplayList rdl;
        CTextNode text(line, -1);
        RdlAppendNode(rdl, text.Clone());
        CBinaryRDLWriter writer;
        char buffer[0x200];
        unsigned size = 0;
        if (!writer.WriteBuffer(rdl, buffer, sizeof(buffer), size))
            return;
        chatServer->SubmitChat(ChatIDForPlayer(GetPlayerConnectionID()), size, buffer, CHAT_ID_NONE,
                               NO_CHAT_SYSTEM_ID);
    }
} // namespace

void CNNNavMap::SetTeleportArmed(bool armed)
{
    m_TeleportArmed = armed;
    m_TeleportButton->SetLit(armed);
    m_DebugText->SetVisible(armed);
}

void CNNNavMap::RefreshTeleportButton()
{
    bool show = g_DevNavMapTeleport;
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        show = false;
    if (m_CurrentSystem == nullptr || m_CurrentSystem->GetID() != GetPlayerStarSystemID())
        show = false;
    if (IsPlayerDocked() || GetPlayerObjRW() == nullptr)
        show = false;
    if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND || g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD ||
        g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        show = false;

    if (!show && m_TeleportArmed)
        SetTeleportArmed(false);
    if (show == m_TeleportButton->HasFlag(WIN3D_VISIBLE))
        return;
    m_TeleportButton->SetVisible(show);
    m_TeleportText->SetVisible(show);
}

void CNNNavMap::TeleportPlayerTo(Vector const& pos)
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    if (!SinglePlayer())
    {
        SendTeleportCommand(pos);
        return;
    }
    CBase const* const base = static_cast<IObjInspectImpl*>(player);
    CObject* const object = ObjectCast<CObject>(base->Cobject(), CObject::CLASS_OBJECT);
    object->BeamObject(pos, player->GetOrientation(), false);
}

bool CNNNavMap::ShowZoneInfoCard()
{
    Vector const pos = MapToWorld(m_ClickMapPos, m_SystemScale);
    Universe::IZone const* const zone =
        NavMapZoneAt(m_CurrentSystem, &pos, false, true, m_DebugShowAll);
    if (zone == nullptr)
        return false;
    unsigned char visit = GetPlayerVisitFlags(zone->GetID());
    visit = (unsigned char)(visit | zone->GetVisit());
    int const idsInfo = zone->GetIDsInfo();
    int const idsName = zone->GetName();
    ShowInfoCard(idsName, idsInfo, visit, 0);
    return true;
}

// The visit flags decide how much the card shows.
void CNNNavMap::ShowItemInfoCard(NavMapItem* item)
{
    RefreshItemVisit(item);
    int const idsName = item->StridName;
    int const idsInfo = item->IDsInfo;
    unsigned char visit = GetPlayerVisitFlags(item->ID);
    visit = (unsigned char)(visit | item->Visit);
    ShowInfoCard(idsName, idsInfo, visit, ObjectBaseID(item->ID));
}

void CNNNavMap::RefreshWaypointButtons()
{
    bool const canClear = GetPlayerWaypointCount() != 0 && !m_BestPathObjectives;
    m_ClearAllWaypointsButton->SetVisible(canClear);
    m_ClearAllWaypointsText->SetVisible(canClear);
    RefreshObjectives();
    BuildJumpLinks();
}

// A click on empty space, a waypoint or the player keeps its own position.
unsigned CNNNavMap::SnapToWaypointTarget()
{
    NavMapItem const* const item = ItemAt(&m_ClickMapPos, false);
    if (item == nullptr || item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH ||
        item->Kind == NAV_MAP_ITEM_PLAYER)
        return 0;

    m_ClickMapPos = item->Position;
    return item->ID;
}

void CNNNavMap::AddClickedWaypoint()
{
    if (BestPathHasText())
        return;

    SnapToWaypointTarget();
    Vector const pos = MapToWorld(m_ClickMapPos, m_SystemScale);
    AddPlayerWaypoint(pos, m_CurrentSystem->GetID(), 0);
    PlayOrRewindUISoundSlot(UI_SOUND_HUD_WAYPOINT);
    HideObjectTools();
    if (m_BestPathObjectives)
    {
        m_BestPathObjectives = false;
        m_ObjectiveFirstRow = 0;
    }
    RefreshWaypointButtons();
}

void CNNNavMap::RequestClickedPath()
{
    unsigned const targetID = SnapToWaypointTarget();

    // PlayerMapPosition uses m_SystemScale, so it is set to the scale of the player's system.
    float const destinationScale = m_SystemScale;
    m_SystemScale = 1.0f;
    Universe::ISystem const* const playerSystem =
        Universe::GetSystem(GetPlayerStarSystemID());
    if (playerSystem != nullptr)
        m_SystemScale = playerSystem->GetNavMapScale();
    float const playerScale = m_SystemScale;
    Vector playerPos;
    float playerHeading = 0.0f;
    PlayerMapPosition(&playerPos, &playerHeading);
    m_SystemScale = destinationScale;

    Vector const to = MapToWorld(m_ClickMapPos, destinationScale);
    Vector const from = MapToWorld(playerPos, playerScale);
    RequestPlayerBestPath(from, to, targetID, m_CurrentSystem->GetID());
    PlayOrRewindUISoundSlot(UI_SOUND_HUD_WAYPOINT);
    HideObjectTools();
    RefreshWaypointButtons();
}

void CNNNavMap::ClearClickedWaypoint()
{
    NavMapItem* const item = ItemAt(&m_ClickMapPos, false);
    if (item != nullptr && item->Kind == NAV_MAP_ITEM_WAYPOINT)
    {
        int const count = GetPlayerWaypointCount();
        for (int index = 0; index < count; ++index)
        {
            if (m_WaypointItems[index] != item)
                continue;
            if (index <= m_ObjectiveFirstRow)
                m_ObjectiveFirstRow = 0;
            RemovePlayerWaypoint(index);
            PlayOrRewindUISoundSlot(UI_SOUND_HUD_WAYPOINT);
            break;
        }
    }
    HideObjectTools();
    if (GetPlayerWaypointCount() == 0)
        m_BestPathObjectives = true;
    RefreshWaypointButtons();
}

NavMapItem* CNNNavMap::FindWaypointObject(NavMapItem const* marker) const
{
    PlayerWaypointRecord const* const record = GetPlayerWaypoint(marker->Ordinal - 1);
    if (record == nullptr || record->ObjectID == 0)
        return nullptr;
    for (NavMapItem* item : m_Items)
    {
        if (item->Shown && item->ID == record->ObjectID)
            return item;
    }
    return nullptr;
}

NavMapItem* CNNNavMap::ClickedSystemItem()
{
    HideObjectTools();
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        return nullptr;
    return ItemAt(&m_ClickMapPos, false);
}

bool CNNNavMap::SelectClickedObject()
{
    NavMapItem const* const item = ClickedSystemItem();
    if (item == nullptr)
        return false;
    if (item->Kind == NAV_MAP_ITEM_WAYPOINT)
    {
        if (item->Variant == 1)
            CHUD_Waypoint::SelectPlayerWaypoint(0);
        return true;
    }
    if (item->Kind == NAV_MAP_ITEM_BEST_PATH)
    {
        if (item->Variant == 1)
            CHUD_Waypoint::SelectBestPath(0);
        return true;
    }
    SpaceSendSetTarget(item->ID, SUBOBJ_ID_NONE);
    return true;
}

bool CNNNavMap::OpenLinkedSystem()
{
    NavMapItem const* const item = ClickedSystemItem();
    if (item == nullptr)
        return false;
    if (item->Kind == NAV_MAP_ITEM_SOLAR && item->System != nullptr)
    {
        m_PendingSystem = item->System;
        return true;
    }
    if (item->Kind == NAV_MAP_ITEM_WAYPOINT)
    {
        NavMapItem const* const target = FindWaypointObject(item);
        if (target == nullptr)
            return false;
        // A click on a waypoint at a visible object is used up even when the object leads to no
        // other system.
        if (target->System != nullptr)
            m_PendingSystem = target->System;
        return true;
    }

    // A best-path marker stands for the object under it.
    if (item->Kind != NAV_MAP_ITEM_BEST_PATH)
        return false;
    NavMapItem* const under = ItemAt(&m_ClickMapPos, true);
    if (under == nullptr || under->Kind != NAV_MAP_ITEM_SOLAR || under->System == nullptr)
        return false;
    m_PendingSystem = under->System;
    return true;
}

void CNNNavMap::ZoomAtSelection()
{
    HideObjectTools();
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        NavMapItem const* const item = ItemAt(&m_ClickMapPos, false);
        if (item == nullptr || !IsSystemMarker(item->Kind))
            return;
        m_CurrentSystem = item->System;
        BeginViewFade(NAV_MAP_VIEW_SYSTEM);
        PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_FADE);
        return;
    }
    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
    {
        ZoomToClick();
        return;
    }
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED || m_Dragging)
        return;

    HideObjectTools();
    double const distance = (double)m_MapExtentX / m_ZoomScale;
    m_TransitionStart = m_PanOffset;
    m_ZoomDistance = (float)distance;
    m_TransitionDelta.x = -m_PanOffset.x;
    m_TransitionDelta.y = -m_PanOffset.y;
    m_Transition = true;
    m_TransitionDelta.z = (float)(m_MapExtentX - distance);
    m_TransitionView = NAV_MAP_VIEW_SYSTEM;
    m_TransitionTime = 0.0f;
    m_TransitionDuration = g_NavMapZoomOutSeconds;
    NNToolTipHideGlobal();
    PlayOrRewindUISoundSlot(UI_SOUND_HUD_ZOOM_OUT);
}

void CNNNavMap::OpenBaseListRow(int row)
{
    NavMapBaseEntry const* const entry = m_BaseEntries.data() + (m_BaseListFirstRow + row);
    SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
    m_CurrentSystem = Universe::GetSystem(entry->SystemID);
    RefreshSystemName();
    m_ZoomScale = 1.0f;
    m_ViewSwitch = false;
    m_Transition = false;
    EnterSystemView();

    // EnterSystemView has set the scale and the extents.
    double const x = (double)entry->Pos.x * m_SystemScale;
    float const z = entry->Pos.z * m_SystemScale;
    m_ClickU = (float)((x + m_MapExtentX) / (2.0f * m_MapExtentX));
    m_ClickV = (z + m_MapExtentZ) / (2.0f * m_MapExtentZ);
    ZoomToClick();
}

void CNNNavMap::RefreshZoneFilters()
{
    m_NeutralFilter->SetLit(g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_NEUTRAL);
    m_HostileFilter->SetLit(g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_HOSTILE);
    m_FriendlyFilter->SetLit(g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_FRIENDLY);
}

bool CNNNavMap::HandleFilterClick(CWinControl const* source)
{
    if (source == m_BaseListFilter)
    {
        BuildBaseList();
        RefreshBaseList();
        SetFilterMode(NAV_MAP_FILTER_BASE_LIST);
    }
    else if (source == m_LegendFilter)
        SetFilterMode(NAV_MAP_FILTER_LEGEND);
    else if (source == m_PhysicalFilter)
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
    else if (source == m_PoliticalFilter)
        SetFilterMode(NAV_MAP_FILTER_POLITICAL);
    else if (source == m_PatrolFilter)
        SetFilterMode(NAV_MAP_FILTER_PATROL);
    else if (source == m_MissionFilter)
        SetFilterMode(NAV_MAP_FILTER_MISSION);
    else if (source == m_NeutralFilter || source == m_HostileFilter || source == m_FriendlyFilter)
    {
        if (source == m_NeutralFilter)
            g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_NEUTRAL;
        else if (source == m_HostileFilter)
            g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_HOSTILE;
        else
            g_NavMapZoneFilter = NAV_MAP_ZONE_FILTER_FRIENDLY;
        RefreshZoneFilters();
    }
    else if (source == m_MineableFilter)
        SetFilterMode(NAV_MAP_FILTER_MINEABLE);
    else
        return false;
    return true;
}

// Clicks do nothing while the side panels slide; the other messages are handled.
// Retail: 0x00493680
intptr_t CNNNavMap::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    CWinControl const* const source = reinterpret_cast<CWinControl const*>(param2);
    if (msg == WIN_NOTIFY_HIGHLIGHT || msg == WIN_NOTIFY_UNHIGHLIGHT)
    {
        for (int row = 0; row < OBJECTIVE_ROWS; ++row)
        {
            if (source != m_MissionObjective[row])
                continue;
            if (msg == WIN_NOTIFY_HIGHLIGHT)
                m_HoveredObjective = row;
            else if (m_HoveredObjective == row)
                m_HoveredObjective = NO_HOVERED_OBJECTIVE;
            return 0;
        }
        return 0;
    }
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (source == m_ObjectiveScroll)
        {
            m_ObjectiveFirstRow = (int)param3;
            RefreshObjectives();
            return 1;
        }
        if (source == m_BaseListScroll)
        {
            m_BaseListFirstRow = (int)param3;
            RefreshBaseList();
            return 1;
        }
    }
    else if (msg != WIN_NOTIFY_CLICK)
    {
        return 0;
    }

    if (CButtonMover::IsActive())
        return 0;

    if (source == m_UniverseButton)
    {
        if (m_Transition)
            return 0;
        BeginViewFade(NAV_MAP_VIEW_UNIVERSE);
        PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_FADE);
        return 0;
    }
    if (source == m_AbortMissionButton)
    {
        AskAbortMission();
        return 0;
    }
    if (source == m_AbortYesButton)
    {
        ConfirmAbortMission();
        return 0;
    }
    if (source == m_AbortNoButton)
    {
        m_AbortYesButton->Hide();
        m_AbortYesText->Hide();
        m_AbortNoButton->Hide();
        m_AbortNoText->Hide();
        RefreshMissionInfo();
        return 0;
    }
    if (source == m_CloseInfocardButton)
    {
        SetFilterMode(m_FilterModeBeforeInfoCard);
        return 0;
    }
    if (source == m_LabelButton)
    {
        g_NavMapShowLabels = !g_NavMapShowLabels;
        m_LabelButton->SetLit(g_NavMapShowLabels);
        return 0;
    }
    if (source == m_InfoButton)
    {
        NavMapItem* const item = ItemAt(&m_ClickMapPos, true);
        if (item != nullptr)
            ShowItemInfoCard(item);
        else
            ShowZoneInfoCard();
        return 1;
    }
    if (source == m_SetWaypointButton)
    {
        AddClickedWaypoint();
        return 1;
    }
    if (source == m_BestPathButton)
    {
        RequestClickedPath();
        return 1;
    }
    if (source == m_ClearWaypointButton)
    {
        ClearClickedWaypoint();
        return 1;
    }
    if (source == m_ClearAllWaypointsButton)
    {
        m_BestPathObjectives = true;
        ResetPlayerWaypoints();
        RefreshWaypointButtons();
        return 0;
    }
    if (source == m_TeleportButton)
    {
        SetTeleportArmed(!m_TeleportArmed);
        return 0;
    }
    if (source == m_CloseButton)
    {
        NNMainButtonOnModalOpen();
        return 1;
    }
    if (source == m_ContinueButton)
    {
        RequestMissionBriefingContinue();
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return 1;
    }
    if (source == m_ShipButton)
    {
        m_PendingSystem = Universe::GetSystem(GetPlayerStarSystemID());
        return 0;
    }
    if (HandleFilterClick(source))
        return 0;
    if (source == m_SelectObjectButton)
        return SelectClickedObject();
    if (source == m_JumpGateButton)
        return OpenLinkedSystem();
    if (source == m_InZoomButton || source == m_OutZoomButton)
    {
        ZoomAtSelection();
        return 1;
    }
    if (source == m_BaseTitleText || source == m_SystemTitleText)
    {
        SortBaseList(source == m_BaseTitleText);
        RefreshBaseList();
        return 1;
    }
    for (int row = 0; row < OBJECTIVE_ROWS; ++row)
    {
        if (source != m_MissionObjective[row])
            continue;
        int const waypoint = m_ObjectiveWaypoints[row];
        if (m_BestPathObjectives)
        {
            if (waypoint < BestPathGetWaypointCount())
                m_PendingSystem = BestPathWaypointSystem(waypoint);
        }
        else if (waypoint < GetPlayerWaypointCount())
            m_PendingSystem = Universe::GetSystem(GetPlayerWaypoint(waypoint)->SystemID);
        return 1;
    }
    for (int row = 0; row < BASE_LIST_ROWS; ++row)
    {
        if (source != m_BaseTexts[row] && source != m_BaseSystemTexts[row])
            continue;

        OpenBaseListRow(row);
        return 1;
    }
    return 0;
}

bool CNNNavMap::ContainsCursor(int mouseX, int mouseY) const
{
    double const dx = (double)mouseX - m_ScreenRectMin.x;
    float const dy = (float)((double)mouseY - m_ScreenRectMin.y);
    return dx >= 0.0 && dy >= 0.0f && dx < m_ScreenRectSize.x && dy < m_ScreenRectSize.y;
}

// Retail: 0x00497d30
bool CNNNavMap::MouseEvent(Win3DMouseEvent const* event)
{
    if (event->Button != WIN3D_MOUSE_LEFT && event->Button != WIN3D_MOUSE_RIGHT)
        return false;
    NNToolTipHideGlobal();

    if (g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND || g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD ||
        g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        return true;

    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    if (!ContainsCursor(mouseX, mouseY))
        return true;

    if (event->Action == WIN3D_MOUSE_PRESS && m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        m_MouseDown = true;
        m_Dragging = false;
        m_DragMouseX = mouseX;
        m_DragMouseY = mouseY;
    }

    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        // An object is taken from under the cursor, a zone from the last click.
        Vector mapPos;
        if (!MapPointUnderCursor(&mapPos))
            return true;
        NavMapItem* const item = ItemAt(&mapPos, false);
        if (item != nullptr)
        {
            if (item->Kind != NAV_MAP_ITEM_SOLAR)
                return true;
            ShowItemInfoCard(item);
            return true;
        }
        ShowZoneInfoCard();
        return true;
    }
    if (event->Action != WIN3D_MOUSE_RELEASE || m_Dragging)
        return true;
    if (!m_TeleportArmed || (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED))
    {
        ShowObjectTools();
        return true;
    }

    // A right click cancels the teleport.
    if (event->Button == WIN3D_MOUSE_RIGHT)
    {
        SetTeleportArmed(false);
        return true;
    }
    if (IsPlayerDocked())
        return true;
    Vector mapPos;
    if (!MapPointUnderCursor(&mapPos))
        return true;
    TeleportPlayerTo(MapToWorld(mapPos, m_SystemScale));
    SetTeleportArmed(false);
    return true;
}

// Retail: 0x004980d0
bool CNNNavMap::CursorMapFraction(float* outU, float* outV)
{
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    float const screenX = (float)mouseX;
    float const screenY = (float)mouseY;
    if (!ContainsCursor(mouseX, mouseY))
        return false;

    // From the ray to the map plane, then to fractions with V downwards.
    Vector ray;
    AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
    double const k = NAV_MAP_PLANE_DEPTH / ray.z;
    double const rayX = ray.x * k;
    float const rayY = (float)(ray.y * k);
    *outU = (float)(rayX / (m_MapSize.x * 0.5));
    *outV = -(rayY / (m_MapSize.y * 0.5f));
    *outU = *outU * 0.5f + 0.5f;
    *outV = *outV * 0.5f + 0.5f;
    return true;
}

void CNNNavMap::PlaceObjectTools(Vector const& rayPos)
{
    Vector const left = rayPos - Vector{NAV_MAP_TOOL_SPACING, 0.0f, 0.0f};
    m_InZoomButton->SetOwnOffset(left);
    m_OutZoomButton->SetOwnOffset(left);
    m_JumpGateButton->SetOwnOffset(left);
    Vector const right = rayPos + Vector{NAV_MAP_TOOL_SPACING, 0.0f, 0.0f};
    m_SetWaypointButton->SetOwnOffset(right);
    m_SelectObjectButton->SetOwnOffset(right);
    Vector const above = rayPos + Vector{0.0f, NAV_MAP_TOOL_SPACING, 0.0f};
    m_InfoButton->SetOwnOffset(above);
    Vector const below = rayPos - Vector{0.0f, NAV_MAP_TOOL_SPACING, 0.0f};
    m_ClearWaypointButton->SetOwnOffset(below);
    m_BestPathButton->SetOwnOffset(below);
}

// Retail: 0x0049ea50
void CNNNavMap::ShowObjectTools()
{
    if (m_Transition)
        return;
    Vector mapPos;
    if (!MapPointUnderCursor(&mapPos))
        return;
    Vector rayPos;
    if (!CursorRayPoint(&rayPos))
        return;
    float u = 0.0f;
    float v = 0.0f;
    if (!CursorMapFraction(&u, &v))
        return;

    // Never true: CursorMapFraction gives a V of at least 0 inside the map.
    if ((g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL) && u > NAV_MAP_TOOLS_LEGEND_U &&
        v < NAV_MAP_TOOLS_LEGEND_V)
        return;

    PlaceObjectTools(rayPos);

    bool info = false;
    bool jump = false;
    bool waypointEnd = false;
    bool waypointMarker = false;
    NavMapItem* const item = ItemAt(&mapPos, false);
    if (item != nullptr)
    {
        if (item->Kind == NAV_MAP_ITEM_WAYPOINT)
        {
            waypointMarker = true;
            waypointEnd = IsRouteEnd(item->Variant);
            NavMapItem const* const target = FindWaypointObject(item);
            if (target != nullptr && target->System != nullptr)
                jump = true;
        }
        else if (item->Kind == NAV_MAP_ITEM_BEST_PATH)
        {
            // A star has more to offer than the best-path marker over it.
            NavMapItem* const under = ItemAt(&mapPos, true);
            if (under != nullptr && m_ViewMode != NAV_MAP_VIEW_UNIVERSE && under->System != nullptr)
            {
                info = true;
                jump = true;
            }
        }
        else if (IsSystemMarker(item->Kind))
        {
            info = true;
            if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && item->System != nullptr)
                jump = true;
        }

        if (item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH)
        {
            NavMapItem* const under = ItemAt(&mapPos, true);
            if (under != nullptr && under->Kind == NAV_MAP_ITEM_SOLAR)
                info = true;
        }
    }

    // Without an object a zone with an info card is enough, but not in the universe view.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE && !info)
        return;
    bool zoneHit = false;
    if (!info)
    {
        Vector const scaled = MapToWorld(mapPos, m_SystemScale);
        if (NavMapZoneAt(m_CurrentSystem, &scaled, false, true, m_DebugShowAll) != nullptr)
        {
            info = true;
            zoneHit = true;
        }
    }

    m_ClickMapPos = mapPos;
    m_ClickRayPos = rayPos;
    m_ClickV = v;
    m_ClickU = u;
    m_ObjectToolsShown = true;
    m_OptionBridge->Show();
    rayPos += m_OptionBridge->GetStoredAttachPosition();
    m_OptionBridge->SetOwnOffset(rayPos);

    CWinControl* const zoomButton = m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED ? m_OutZoomButton : m_InZoomButton;
    zoomButton->SetVisible(!jump);

    bool const waypointsFull = GetPlayerWaypointMaxID() >= WAYPOINT_SLOTS;

    // Only objects in the player's own system can be selected in space, small ones only in the
    // zoomed view. The ends of the route can be cleared, and the first waypoint selected.
    bool select = false;
    bool clear = false;
    if (info || waypointEnd)
    {
        select = true;
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || IsPlayerDocked())
            select = false;
        if (m_CurrentSystem->GetID() != GetPlayerStarSystemID())
            select = false;
        if (waypointEnd)
        {
            if (item->Variant != 1)
                select = false;
            if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
                clear = true;
        }
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM && item != nullptr)
        {
            if (m_SystemScale * item->Size < NAV_MAP_SELECT_MIN_SIZE)
                select = false;
        }
    }
    m_ClearWaypointButton->SetVisible(clear);
    m_InfoButton->SetVisible(info);

    // A best path with a text belongs to a mission and stays.
    bool bestPathLocked = false;
    if (BestPathGetWaypointCount() > 0 && BestPathHasText())
        bestPathLocked = true;
    if (zoneHit)
    {
        select = false;
        info = false;
    }

    bool const bestPath = !waypointsFull && !waypointEnd && m_ViewMode != NAV_MAP_VIEW_UNIVERSE &&
                          !waypointMarker && !bestPathLocked;
    m_SetWaypointButton->SetVisible(bestPath && !info);
    m_BestPathButton->SetVisible(bestPath);
    m_JumpGateButton->SetVisible(jump);
    m_SelectObjectButton->SetVisible(select);
    PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_SUBMENU);
}

// Retail: 0x004978c0
unsigned CNNNavMap::ObjectBaseID(unsigned objectID)
{
    Universe::SystemObject object;
    unsigned const count = (unsigned)m_CurrentSystem->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (m_CurrentSystem->GetSystemObject(index, &object) && CreateID(object.Nickname.Data) == objectID)
            return object.BaseID;
    }
    return 0;
}

// The card shows the goods of a base that the player has discovered.
// Retail: 0x00497970
void CNNNavMap::ShowInfoCard(int idsName, int idsInfo, unsigned char visit, unsigned baseID)
{
    if (idsName == 0 && idsInfo == 0)
        return;

    RenderDisplayList card;
    {
        CStyleNode style(TEXT_STYLE_CARD_TITLE);
        RdlAppendNode(card, style.Clone());
    }
    if (idsName != 0)
    {
        GetIDsStringWWithRawFallback((unsigned)idsName, g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        CharUpperW(g_NNTextScratchB);
        wcscat(g_NNTextScratchB, L"\n");
        AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                              card, false);
    }
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(card, style.Clone());
    }
    g_NNTextScratchB[0] = 0;

    if (idsInfo != 0)
    {
        LoadIDsIntoRdl((unsigned)idsInfo, card);
        InfocardMapEntry const* entry = nullptr;
        if (InfocardMapFind((unsigned)idsInfo, &entry))
        {
            if (baseID != 0)
            {
                bool const showCommodities = g_InfoCardBaseCommodities &&
                                             (visit & VISIT_COMMODITIES) != 0 &&
                                             entry->ShowCommodities;
                bool const showEquipment = g_InfoCardBaseEquipment &&
                                           (visit & VISIT_EQUIPMENT) != 0 &&
                                           entry->ShowEquipment;
                bool const showShips = g_InfoCardBaseShips &&
                                       (visit & VISIT_SHIPS) != 0 &&
                                       entry->ShowShips;
                NNHelpAppendBaseGoods(&card, baseID, showCommodities, showEquipment, showShips);
            }
            if ((visit & VISIT_EXTRA_INFO) != 0 && entry->ExtraIDs != 0)
            {
                wcscpy(g_NNTextScratchB, L"<RDL><TEXT><PARA/></TEXT></RDL>");
                AppendTextMaybeXMLRdl(g_NNTextScratchB,
                                      (unsigned)wcslen(g_NNTextScratchB), card,
                                      false);
                LoadIDsIntoRdl((unsigned)entry->ExtraIDs, card);
            }
        }
    }

    m_InfoCard->ShowAndActivate();
    m_CloseInfocardButton->ShowAndActivate();
    m_CloseInfocardText->ShowAndActivate();
    m_InfoCard->ClearContent();
    m_InfoCard->AppendContent(card);
    m_InfoCard->SetScrollOrigin(0, 0);
    m_FilterModeBeforeInfoCard = g_NavMapFilterMode;
    SetFilterMode(NAV_MAP_FILTER_INFO_CARD);
    for (int index = 0; index < FACTION_LABELS; ++index)
        m_FactionLabels[index]->Hide();
    HideObjectTools();
}

// Retail: 0x0049f2e0
void CNNNavMap::AskAbortMission()
{
    // The question replaces the text of the mission.
    m_AbortMissionButton->Hide();
    m_AbortMissionText->Hide();
    if (g_BestPaths.empty())
        return;

    g_BestPaths.begin()->second.Title.Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    wcsncat_s(g_NNTextScratchB, L"\n", _TRUNCATE);
    GetIDsStringWWithRawFallback(SinglePlayer() ? IDS_ABORT_MISSION_QUESTION
                                                 : IDS_ABORT_MISSION_LEAVE_QUESTION,
                                 g_NNTextScratchA, g_NNTextScratchCapacity);
    wcsncat_s(g_NNTextScratchB, g_NNTextScratchA, _TRUNCATE);
    m_InfoText->Flags |= WIN3D_VISIBLE;

    RenderDisplayList text;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(text, style.Clone());
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          text, false);
    m_InfoText->ClearContent();
    m_InfoText->AppendContent(text);
    m_InfoText->SetScrollOrigin(0, 0);

    m_AbortYesButton->Show();
    m_AbortYesText->Show();
    m_AbortNoButton->Show();
    m_AbortNoText->Show();
}

// Retail: 0x0049f540
void CNNNavMap::ConfirmAbortMission()
{
    m_AbortYesButton->Hide();
    m_AbortYesText->Hide();
    m_AbortNoButton->Hide();
    m_AbortNoText->Hide();
    g_NNTextScratchB[0] = 0;

    RenderDisplayList text;
    {
        CStyleNode style(TEXT_STYLE_BODY);
        RdlAppendNode(text, style.Clone());
    }
    AppendTextMaybeXMLRdl(g_NNTextScratchB, (unsigned)wcslen(g_NNTextScratchB),
                          text, false);
    m_InfoText->ClearContent();
    m_InfoText->AppendContent(text);
    m_InfoText->SetScrollOrigin(0, 0);
    m_InfoText->Flags &= ~WIN3D_VISIBLE;
    for (int row = 0; row < OBJECTIVE_ROWS; ++row)
        m_ObjectiveText[row]->SetText(g_NNTextScratchB);
    m_ObjectiveScroll->Disable();

    // Some missions cannot be aborted.
    BestPath const* const first = BestPathGetFirst();
    if (first == nullptr || first->MissionType == RM_MISSION_TYPE_SCRIPTED ||
        first->MissionType == RM_MISSION_TYPE_UNKNOWN_8)
        return;
    g_Server->AbortMission(GetPlayerConnectionID(), first->MissionType);
    StoryStarReset();
    if (m_Briefing)
    {
        RequestMissionBriefingContinue();
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }
    else
    {
        NNMainButtonOnModalOpen();
    }
}

// The positions are not scaled.
// Retail: 0x004a2370
void CNNNavMap::BuildBaseList()
{
    if (m_BaseListBuilt)
        return;
    m_BaseListBuilt = true;
    m_BaseEntries.clear();
    m_BaseNames.clear();
    m_SystemNames.clear();

    int baseIndex = 0;
    int systemIndex = -1;
    for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
         system = Universe::GetNextSystem())
    {
        unsigned char systemVisit = GetPlayerVisitFlags(system->GetID());
        systemVisit = (unsigned char)(systemVisit | system->GetVisit());
        if ((systemVisit & VISIT_SHOWN) == 0)
            continue;

        GetIDsStringWWithRawFallback((unsigned)system->GetStridName(), g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        m_SystemNames.push_back(std::wstring(g_NNTextScratchB));
        ++systemIndex;

        Universe::SystemObject object;
        unsigned const count = (unsigned)system->GetObjectCount();
        for (unsigned index = 0; index < count; ++index)
        {
            if (!system->GetSystemObject(index, &object) || object.BaseID == 0)
                continue;
            unsigned char objectVisit = GetPlayerVisitFlags(CreateID(object.Nickname.Data));
            objectVisit = (unsigned char)(objectVisit | object.Visit);
            if ((objectVisit & VISIT_SHOWN) == 0)
                continue;
            if (!IsCommodityByBaseListedName(object.IDsName))
                continue;

            NavMapBaseEntry entry;
            entry.SystemID = system->GetID();
            entry.Pos = object.Pos;
            entry.BaseIndex = baseIndex;
            entry.SystemIndex = systemIndex;
            ++baseIndex;
            m_BaseEntries.push_back(entry);

            GetIDsStringWWithRawFallback((unsigned)object.IDsName, g_NNTextScratchB,
                                         g_NNTextScratchCapacity);
            m_BaseNames.push_back(std::wstring(g_NNTextScratchB));
        }
    }
    SortBaseList(true);
}

// Retail: 0x004a2760
void CNNNavMap::SortBaseList(bool byBase)
{
    m_BaseListByBase = byBase;
    int const last = (int)m_BaseEntries.size() - 1;
    bool sorted = false;
    do
    {
        sorted = true;
        if (last <= 0)
            return;
        for (int index = 0; index < last; ++index)
        {
            NavMapBaseEntry& first = m_BaseEntries[index];
            NavMapBaseEntry& second = m_BaseEntries[index + 1];
            int order = 0;
            if (byBase)
            {
                order = _wcsicmp(m_BaseNames[first.BaseIndex].c_str(),
                                 m_BaseNames[second.BaseIndex].c_str());
            }
            else
            {
                order = _wcsicmp(m_SystemNames[first.SystemIndex].c_str(),
                                 m_SystemNames[second.SystemIndex].c_str());
                if (order == 0)
                {
                    order = _wcsicmp(m_BaseNames[first.BaseIndex].c_str(),
                                     m_BaseNames[second.BaseIndex].c_str());
                }
            }
            if (order <= 0)
                continue;

            NavMapBaseEntry const swap = first;
            first = second;
            second = swap;
            sorted = false;
        }
    } while (!sorted);
}

// Retail: 0x004a2930
void CNNNavMap::RefreshBaseList()
{
    int const count = (int)m_BaseEntries.size();
    for (int row = 0; row < BASE_LIST_ROWS; ++row)
    {
        int const index = m_BaseListFirstRow + row;
        CWinControl* const baseText = m_BaseTexts[row];
        CWinControl* const systemText = m_BaseSystemTexts[row];
        if (index >= count)
        {
            baseText->HideAndDeactivate();
            systemText->HideAndDeactivate();
            continue;
        }
        baseText->ShowAndActivate();
        systemText->ShowAndActivate();
        NavMapBaseEntry const* const entry = m_BaseEntries.data() + index;
        baseText->SetText(m_BaseNames[entry->BaseIndex].c_str());
        systemText->SetText(m_SystemNames[entry->SystemIndex].c_str());
    }

    // The scroll range is two larger than the number of hidden rows.
    CWinControl* const scroll = m_BaseListScroll;
    int const extra = count - BASE_LIST_ROWS;
    if (extra <= 0)
    {
        scroll->Disable();
        scroll->Flags &= ~WIN3D_VISIBLE;
        return;
    }
    scroll->Enable();
    scroll->Flags |= WIN3D_VISIBLE;
    scroll->SetScrollRange(0, extra + 2);
}
