// The nav map's input: MouseEvent, SetProperty and the helpers only they reach
// (the object tools, the info card, the abort prompt, the known-bases list). See NNNavMap.h.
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

// Helpers local to this file.
namespace
{
    // The map plane's depth in front of the camera, in double (the same constant
    // MapPointUnderCursor uses; NNNavMapUpdate.cpp).
    double const NAV_MAP_PLANE_DEPTH = -0.55;
    // The object tools' spacing around the cursor (ShowObjectTools).
    float const NAV_MAP_TOOL_SPACING = 0.038f;
    // ShowObjectTools opens no tools right of U 0.81 and below V -0.0133 in the political and
    // patrol modes.
    float const NAV_MAP_TOOLS_LEGEND_U = 0.81f;
    float const NAV_MAP_TOOLS_LEGEND_V = -0.0133f;
    // The smallest scaled marker size (system view) the select tool accepts.
    float const NAV_MAP_SELECT_MIN_SIZE = 700.0f;

    Vector MapToWorld(Vector const& point, float scale)
    {
        double const inverse = 1.0 / (double)scale;
        return {(float)((double)point.x * inverse),
                (float)((double)point.y * inverse),
                (float)((double)point.z * inverse)};
    }

    bool IsSystemMarker(int kind)
    {
        return kind == NAV_MAP_ITEM_SOLAR || kind == NAV_MAP_ITEM_UNUSED;
    }

    // Ask the server to move the player ship to pos: the chat line "/teleport <x> <y> <z>"
    // to the console id. The decomp's server runs the command for an admin and refuses it
    // otherwise; another server sends the line back to the sender alone as chat text. %.9g
    // prints each float with enough digits to read back the same float.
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
        chatServer->SubmitChat(ChatID(GetPlayerConnectionID() & 0xffff), size, buffer, CHAT_ID_NONE,
                               NO_CHAT_SYSTEM_ID);
    }
} // namespace

void CNNNavMap::SetTeleportArmed(bool armed)
{
    m_TeleportArmed = armed;
    m_TeleportButton->SetProperty(WIN_PROP_LIT, armed ? 1 : 0, 0);
    m_DebugText->SetProperty(WIN_PROP_HIDE, armed ? 0 : 1, 0);
}

void CNNNavMap::RefreshTeleportButton()
{
    bool show = g_DevNavMapTeleport != 0;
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
    m_TeleportButton->SetProperty(WIN_PROP_HIDE, show ? 0 : 1, 0);
    m_TeleportText->SetProperty(WIN_PROP_HIDE, show ? 0 : 1, 0);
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
    // The ship keeps its orientation.
    CBase const* const base = static_cast<IObjInspectImpl*>(player);
    CObject* const object = ObjectCast<CObject>(base->Cobject(), CObject::CLASS_OBJECT);
    object->BeamObject(pos, player->GetOrientation(), false);
}

bool CNNNavMap::ShowZoneInfoCard()
{
    Vector const pos = MapToWorld(m_ClickMapPos, m_SystemScale);
    Universe::IZone const* const zone =
        NavMapZoneAt(m_CurrentSystem, &pos, 0, 1, m_DebugShowAll);
    if (zone == nullptr)
        return false;
    unsigned char visit = GetPlayerVisitFlags(zone->GetID());
    visit = (unsigned char)(visit | zone->GetVisit());
    // The ids_info is read before the ids_name.
    int const idsInfo = zone->GetIDsInfo();
    int const idsName = zone->GetName();
    ShowInfoCard(idsName, idsInfo, visit, 0);
    return true;
}

// Refresh the visit flags before deciding how much information the card can reveal.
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
    bool const hide = GetPlayerWaypointCount() == 0 || m_BestPathObjectives != 0;
    m_ClearAllWaypointsButton->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_ClearAllWaypointsText->SetProperty(WIN_PROP_HIDE, hide, 0);
    RefreshObjectives();
    BuildJumpLinks();
}

// Keep the actual click position on empty space, route markers and the moving player marker.
unsigned CNNNavMap::SnapToWaypointTarget()
{
    NavMapItem const* const item = ItemAt(&m_ClickMapPos, 0);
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
    if (m_BestPathObjectives != 0)
    {
        m_BestPathObjectives = 0;
        m_ObjectiveFirstRow = 0;
    }
    RefreshWaypointButtons();
}

void CNNNavMap::RequestClickedPath()
{
    unsigned const targetID = SnapToWaypointTarget();

    // PlayerMapPosition uses the active map scale, even when viewing another system.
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
    NavMapItem* const item = ItemAt(&m_ClickMapPos, 0);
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
        m_BestPathObjectives = 1;
    RefreshWaypointButtons();
}

NavMapItem* CNNNavMap::FindWaypointObject(NavMapItem const* marker) const
{
    PlayerWaypointRecord const* const record = GetPlayerWaypoint(marker->Ordinal - 1);
    if (record == nullptr || record->ObjectID == 0)
        return nullptr;
    for (NavMapItem* item : m_Items)
    {
        if (item->Shown != 0 && item->ID == record->ObjectID)
            return item;
    }
    return nullptr;
}

NavMapItem* CNNNavMap::ClickedSystemItem()
{
    HideObjectTools();
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        return nullptr;
    return ItemAt(&m_ClickMapPos, 0);
}

// Only the first stop can become the active HUD waypoint.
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
        // A visible target consumes the click even if it has no linked system.
        if (target->System != nullptr)
            m_PendingSystem = target->System;
        return true;
    }

    // Best-path markers take their destination from the solar underneath.
    if (item->Kind != NAV_MAP_ITEM_BEST_PATH)
        return false;
    NavMapItem* const under = ItemAt(&m_ClickMapPos, 1);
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
        NavMapItem const* const item = ItemAt(&m_ClickMapPos, 0);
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
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED || m_Dragging != 0)
        return;

    // Zoom back out and center the map over the full system.
    HideObjectTools();
    double const distance = (double)m_MapExtentX / (double)m_ZoomScale;
    m_TransitionStart = m_PanOffset;
    m_ZoomDistance = (float)distance;
    m_TransitionDelta.x = -m_PanOffset.x;
    m_TransitionDelta.y = -m_PanOffset.y;
    m_Transition = 1;
    m_TransitionDelta.z = (float)((double)m_MapExtentX - distance);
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
    m_ViewSwitch = 0;
    m_Transition = 0;
    EnterSystemView();

    // Convert to map fractions after EnterSystemView updates the scale and extents.
    // The scaled Z coordinate is rounded to float before the fraction is computed.
    double const scale = (double)m_SystemScale;
    double const x = (double)entry->Pos.x * scale;
    float const z = (float)((double)entry->Pos.z * scale);
    m_ClickU = (float)((x + m_MapExtentX) / ((double)m_MapExtentX + m_MapExtentX));
    m_ClickV = (float)(((double)z + m_MapExtentZ) / ((double)m_MapExtentZ + m_MapExtentZ));
    ZoomToClick();
}

void CNNNavMap::RefreshZoneFilters()
{
    m_NeutralFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_NEUTRAL, 0);
    m_HostileFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_HOSTILE, 0);
    m_FriendlyFilter->SetProperty(WIN_PROP_LIT, g_NavMapZoneFilter == NAV_MAP_ZONE_FILTER_FRIENDLY, 0);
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

// Handle hover and scroll notifications even while the sliding panels block clicks.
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
        // A scroll notification from any other control falls through to the click handler.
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
        if (m_Transition != 0)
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
        g_NavMapShowLabels = g_NavMapShowLabels == 0 ? 1 : 0;
        m_LabelButton->SetProperty(WIN_PROP_LIT, g_NavMapShowLabels, 0);
        return 0;
    }
    if (source == m_InfoButton)
    {
        NavMapItem* const item = ItemAt(&m_ClickMapPos, 1);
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
        m_BestPathObjectives = 1;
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
        SortBaseList(source == m_BaseTitleText ? 1 : 0);
        RefreshBaseList();
        return 1;
    }
    for (int row = 0; row < OBJECTIVE_ROWS; ++row)
    {
        if (source != m_MissionObjective[row])
            continue;
        int const waypoint = m_ObjectiveFirstRow + row;
        if (m_BestPathObjectives != 0)
            m_PendingSystem = BestPathWaypointSystem(waypoint);
        else if (waypoint >= 0 && waypoint < GetPlayerWaypointCount())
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

// Include the top and left edges. The vertical offset rounds to float before comparison.
bool CNNNavMap::ContainsCursor(int mouseX, int mouseY) const
{
    double const dx = (double)mouseX - m_ScreenRectMin.x;
    float const dy = (float)((double)mouseY - m_ScreenRectMin.y);
    return dx >= 0.0 && dy >= 0.0f && dx < m_ScreenRectSize.x && dy < m_ScreenRectSize.y;
}

// Double clicks request an info card. An ordinary release after a drag skips the object tools.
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

    // A press while zoomed in arms a drag (Update moves the pan).
    if (event->Action == WIN3D_MOUSE_PRESS && m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        m_MouseDown = 1;
        m_Dragging = 0;
        m_DragMouseX = mouseX;
        m_DragMouseY = mouseY;
    }

    if (event->Action == WIN3D_MOUSE_DOUBLE_CLICK)
    {
        // A double click checks the current cursor for a solar, but the last click for a zone.
        Vector mapPos;
        if (!MapPointUnderCursor(&mapPos))
            return true;
        NavMapItem* const item = ItemAt(&mapPos, 0);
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
    if (event->Action != WIN3D_MOUSE_RELEASE || m_Dragging != 0)
        return true;
    if (!m_TeleportArmed || (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED))
    {
        ShowObjectTools();
        return true;
    }

    // The armed teleport: a right release disarms it, a left release teleports to the cursor.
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

// Return the cursor's position as fractions of the map frame measured from the top left.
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

    // The camera ray scaled to the map plane, as
    // fractions of the map frame: U = x / (m_MapSize x / 2), V = -y / (m_MapSize y / 2), each
    // then * 0.5 + 0.5.
    Vector ray;
    AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
    double const k = NAV_MAP_PLANE_DEPTH / (double)ray.z;
    double const rayX = (double)ray.x * k;
    float const rayY = (float)((double)ray.y * k);
    *outU = (float)(rayX / ((double)m_MapSize.x * 0.5));
    *outV = (float)(-((double)rayY /
                                 ((double)m_MapSize.y * 0.5)));
    *outU = (float)((double)(*outU) * 0.5 + 0.5);
    *outV = (float)((double)(*outV) * 0.5 + 0.5);
    return true;
}

// Remember the click and offer actions for the object, waypoint or zone under the cursor.
// Retail: 0x0049ea50
void CNNNavMap::ShowObjectTools()
{
    // Not during a transition; the cursor's map point,
    // ray point and frame fractions.
    if (m_Transition != 0)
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

    // The political and patrol modes -- none in the corner right of U 0.81 and below V -0.0133 (x87
    // compares; unordered does not return). The bounds are kept although CursorMapFraction
    // gives V from 0 up inside the map.
    if ((g_NavMapFilterMode == NAV_MAP_FILTER_POLITICAL || g_NavMapFilterMode == NAV_MAP_FILTER_PATROL) && u > NAV_MAP_TOOLS_LEGEND_U &&
        v < NAV_MAP_TOOLS_LEGEND_V)
        return;

    // The tools around the ray point -- zoom / jump left, waypoint /
    // select right, info above, clear / best path below.
    Vector pos;
    pos.x = (float)((double)rayPos.x -
                                (double)NAV_MAP_TOOL_SPACING);
    pos.y = rayPos.y;
    pos.z = rayPos.z;
    m_InZoomButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_OutZoomButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_JumpGateButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    pos.x = (float)((double)rayPos.x +
                                (double)NAV_MAP_TOOL_SPACING);
    pos.y = rayPos.y;
    pos.z = rayPos.z;
    m_SetWaypointButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_SelectObjectButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    pos.x = rayPos.x;
    pos.y = (float)((double)rayPos.y +
                                (double)NAV_MAP_TOOL_SPACING);
    pos.z = rayPos.z;
    m_InfoButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    pos.x = rayPos.x;
    pos.y = (float)((double)rayPos.y -
                                (double)NAV_MAP_TOOL_SPACING);
    pos.z = rayPos.z;
    m_ClearWaypointButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    m_BestPathButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);

    // What is under the cursor.
    unsigned char info = 0;
    unsigned char jump = 0;
    unsigned char waypointEnd = 0;
    unsigned char waypointMarker = 0;
    NavMapItem* const item = ItemAt(&mapPos, 0);
    if (item != nullptr)
    {
        if (item->Kind == NAV_MAP_ITEM_WAYPOINT)
        {
            // The first and last waypoint differ from intermediate stops in the object tools.
            waypointMarker = 1;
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
            if (item->Variant == maxID || item->Variant == minID)
                waypointEnd = 1;
            NavMapItem const* const target = FindWaypointObject(item);
            if (target != nullptr && target->System != nullptr)
                jump = 1;
        }
        else if (item->Kind == NAV_MAP_ITEM_BEST_PATH)
        {
            // A best-path stop over a star (in a system view).
            NavMapItem* const under = ItemAt(&mapPos, 1);
            if (under != nullptr && m_ViewMode != NAV_MAP_VIEW_UNIVERSE && under->System != nullptr)
            {
                info = 1;
                jump = 1;
            }
        }
        else if (IsSystemMarker(item->Kind))
        {
            info = 1;
            if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && item->System != nullptr)
                jump = 1;
        }

        // A waypoint marker or stop over a NAV_MAP_ITEM_SOLAR item has its info.
        if (item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH)
        {
            NavMapItem* const under = ItemAt(&mapPos, 1);
            if (under != nullptr && under->Kind == NAV_MAP_ITEM_SOLAR)
                info = 1;
        }
    }

    // The universe view needs an item; else a named-info zone at the point.
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE && info == 0)
        return;
    unsigned char zoneHit = 0;
    if (info == 0)
    {
        Vector const scaled = MapToWorld(mapPos, m_SystemScale);
        if (NavMapZoneAt(m_CurrentSystem, &scaled, 0, 1, m_DebugShowAll) != nullptr)
        {
            info = 1;
            zoneHit = 1;
        }
    }

    // Remember the click, show the option bridge at the ray point
    // plus its attach position (RayPos moved in place).
    m_ClickMapPos = mapPos;
    m_ClickRayPos = rayPos;
    m_ClickV = v;
    m_ClickU = u;
    m_ObjectToolsShown = 1;
    m_OptionBridge->Show();
    rayPos.x = (float)((double)rayPos.x +
                                   (double)m_OptionBridge->GetStoredAttachPosition().x);
    rayPos.y = (float)((double)rayPos.y +
                                   (double)m_OptionBridge->GetStoredAttachPosition().y);
    rayPos.z = (float)((double)rayPos.z +
                                   (double)m_OptionBridge->GetStoredAttachPosition().z);
    m_OptionBridge->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&rayPos), 0);

    // The zoom button of the view, hidden when the jump applies.
    CWinControl* const zoomButton = m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED ? m_OutZoomButton : m_InZoomButton;
    zoomButton->SetProperty(WIN_PROP_HIDE, jump, 0);

    // No more waypoints past autoID 99.
    unsigned char const waypointsFull = GetPlayerWaypointMaxID() >= WAYPOINT_SLOTS ? 1 : 0;

    // Select (in the player's system, undocked; in the unzoomed
    // system view only markers of scaled size >= 700; a route end only when it is waypoint 1)
    // and clear (a route end in a system view).
    unsigned char select = 0;
    uintptr_t hideClear = 1;
    if (info != 0 || waypointEnd != 0)
    {
        select = 1;
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE || IsPlayerDocked())
            select = 0;
        if (m_CurrentSystem->GetID() != GetPlayerStarSystemID())
            select = 0;
        if (waypointEnd != 0)
        {
            if (item->Variant != 1)
                select = 0;
            if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
                hideClear = 0;
        }
        else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM && item != nullptr)
        {
            // x87: kept on not-less (or unordered).
            if ((double)m_SystemScale * (double)item->Size <
                (double)NAV_MAP_SELECT_MIN_SIZE)
                select = 0;
        }
    }
    m_ClearWaypointButton->SetProperty(WIN_PROP_HIDE, hideClear, 0);
    m_InfoButton->SetProperty(WIN_PROP_HIDE, info == 0 ? 1 : 0, 0);

    // A best path with text blocks a new one; a zone is neither
    // selectable nor a waypoint target.
    unsigned char bestPathLocked = 0;
    if (BestPathGetWaypointCount() > 0 && BestPathHasText())
        bestPathLocked = 1;
    if (zoneHit != 0)
    {
        select = 0;
        info = 0;
    }

    // Set waypoint / best path, jump, select, then the sound.
    uintptr_t hideSetWaypoint = 0;
    uintptr_t hideBestPath = 0;
    if (waypointsFull != 0 || waypointEnd != 0 || m_ViewMode == NAV_MAP_VIEW_UNIVERSE || waypointMarker != 0 ||
        bestPathLocked != 0)
    {
        hideSetWaypoint = 1;
        hideBestPath = 1;
    }
    else if (info != 0)
    {
        hideSetWaypoint = 1;
    }
    m_SetWaypointButton->SetProperty(WIN_PROP_HIDE, hideSetWaypoint, 0);
    m_BestPathButton->SetProperty(WIN_PROP_HIDE, hideBestPath, 0);
    m_JumpGateButton->SetProperty(WIN_PROP_HIDE, jump == 0 ? 1 : 0, 0);
    m_SelectObjectButton->SetProperty(WIN_PROP_HIDE, select == 0 ? 1 : 0, 0);
    PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_SUBMENU);
}

// ----------------------------------------------------------------------------------------
// The info card and the abort prompt
// ----------------------------------------------------------------------------------------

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

// Save the current filter and show only the base sections the player has discovered.
// Retail: 0x00497970
void CNNNavMap::ShowInfoCard(int idsName, int idsInfo, unsigned char visit, unsigned baseID)
{
    if (idsName == 0 && idsInfo == 0)
        return;

    // The title (upper case, a line break) in TEXT_STYLE_CARD_TITLE, then TEXT_STYLE_BODY for
    // the body.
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

    // The info text, and from the InfocardMap the base sections (with a
    // base) and the extra ids (VISIT_EXTRA_INFO).
    if (idsInfo != 0)
    {
        LoadIDsIntoRdl((unsigned)idsInfo, card);
        InfocardMapEntry const* entry = nullptr;
        if (InfocardMapFind((unsigned)idsInfo, &entry))
        {
            if (baseID != 0)
            {
                unsigned char const showCommodities = (g_InfoCardBaseCommodities &&
                                                 (visit & VISIT_COMMODITIES) != 0 &&
                                                 entry->ShowCommodities != 0) ? 1 : 0;
                unsigned char const showEquipment = (g_InfoCardBaseEquipment &&
                                                 (visit & VISIT_EQUIPMENT) != 0 &&
                                                 entry->ShowEquipment != 0) ? 1 : 0;
                unsigned char const showShips = (g_InfoCardBaseShips &&
                                                 (visit & VISIT_SHIPS) != 0 &&
                                                 entry->ShowShips != 0) ? 1 : 0;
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

    // Show the card and its close button, the info-card filter mode (the mode
    // before it kept), the faction labels and the object tools hidden.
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
    // The abort button goes; with a route its title and the question (IDS_ABORT_MISSION_QUESTION
    // in single player, IDS_ABORT_MISSION_LEAVE_QUESTION in multiplayer) replace the info text,
    // with yes / no.
    m_AbortMissionButton->Hide();
    m_AbortMissionText->Hide();
    if (g_BestPaths.empty())
        return;

    g_BestPaths.begin()->second.Title.Sprintf(g_NNTextScratchB, g_NNTextScratchCapacity);
    wcscat(g_NNTextScratchB, L"\n");
    GetIDsStringWWithRawFallback(SinglePlayer() ? IDS_ABORT_MISSION_QUESTION
                                                 : IDS_ABORT_MISSION_LEAVE_QUESTION,
                                 g_NNTextScratchA, g_NNTextScratchCapacity);
    wcscat(g_NNTextScratchB, g_NNTextScratchA);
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

// Clear the objective display before checking whether the first mission can be aborted.
// Retail: 0x0049f540
void CNNNavMap::ConfirmAbortMission()
{
    // Yes / no hidden, the info text and the objective
    // rows blanked.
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
        m_ObjectiveText[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    m_ObjectiveScroll->Disable();

    // Abort the first route's mission (not kinds 7 / 8), then leave
    // the briefing (continue + close) or the NeuroNet screen.
    BestPath const* const first = BestPathGetFirst();
    if (first == nullptr || first->MissionType == RM_MISSION_TYPE_SCRIPTED ||
        first->MissionType == RM_MISSION_TYPE_UNKNOWN_8)
        return;
    g_Server->AbortMission(GetPlayerConnectionID(), first->MissionType);
    StoryStarReset();
    if (m_Briefing != 0)
    {
        RequestMissionBriefingContinue();
        ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }
    else
    {
        NNMainButtonOnModalOpen();
    }
}

// ----------------------------------------------------------------------------------------
// The known-bases list
// ----------------------------------------------------------------------------------------

// Cache listed bases in visited systems once, keeping the positions in system units.
// Retail: 0x004a2370
void CNNNavMap::BuildBaseList()
{
    if (m_BaseListBuilt != 0)
        return;
    m_BaseListBuilt = 1;
    m_BaseEntries.clear();
    m_BaseNames.clear();
    m_SystemNames.clear();

    int baseIndex = 0;
    int systemIndex = -1;
    for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
         system = Universe::GetNextSystem())
    {
        // Visited systems only (the visit map | the system's own).
        unsigned char systemVisit = GetPlayerVisitFlags(system->GetID());
        systemVisit = (unsigned char)(systemVisit | system->GetVisit());
        if ((systemVisit & VISIT_SHOWN) == 0)
            continue;

        // The system's name, whether or not it has a listed base.
        GetIDsStringWWithRawFallback((unsigned)system->GetStridName(), g_NNTextScratchB,
                                     g_NNTextScratchCapacity);
        m_SystemNames.push_back(std::wstring(g_NNTextScratchB));
        ++systemIndex;

        // Every visited [Object] with a base and a listed name.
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
            // IsCommodityByBaseListedName's eleven ids_name compares.
            if (!IsCommodityByBaseListedName(object.IDsName))
                continue;

            NavMapBaseEntry entry;
            entry.SystemID = system->GetID();
            entry.Pos = object.Pos;
            entry.BaseIndex = baseIndex;
            entry.SystemIndex = systemIndex;
            ++baseIndex;
            m_BaseEntries.push_back(entry);

            // The base's name.
            GetIDsStringWWithRawFallback((unsigned)object.IDsName, g_NNTextScratchB,
                                         g_NNTextScratchCapacity);
            m_BaseNames.push_back(std::wstring(g_NNTextScratchB));
        }
    }
    SortBaseList(1);
}

// Retail: 0x004a2760
void CNNNavMap::SortBaseList(unsigned char byBase)
{
    // A bubble sort over the adjacent pairs until a pass swaps
    // nothing; _wcsicmp > 0 swaps. By base: the base names; else the system names, the base
    // names on a tie.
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
            if (byBase != 0)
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

// Hide unused rows and include the two extra steps in the scroll range.
// Retail: 0x004a2930
void CNNNavMap::RefreshBaseList()
{
    // The fifteen rows from m_BaseListFirstRow (signed test), shown with their base and system
    // names or hidden past the end.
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
        baseText->SetProperty(TEXT_PROP_SET_TEXT,
                              reinterpret_cast<uintptr_t>(m_BaseNames[entry->BaseIndex].c_str()), 0);
        systemText->SetProperty(
            TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_SystemNames[entry->SystemIndex].c_str()), 0);
    }

    // The scroll bar only past fifteen rows (range + 2).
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
    scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)(extra + 2));
}
