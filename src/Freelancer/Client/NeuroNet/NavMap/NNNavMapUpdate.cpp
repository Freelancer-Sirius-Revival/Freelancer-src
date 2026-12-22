// The nav map's per-frame work: Update and the helpers only it reaches. See NNNavMap.h.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "Resources/StringIDs.h"
#include "Common/Geometry.h"
#include "NeuroNet/Missions/BestPath.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Core/Player.h"
#include "Common/Graphics/MeshHolder.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUD.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "Space/Environment/MissionCreatedSolars.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"

#include <io.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// Constants local to this file.
namespace
{
    // GroupMemberAt's answer when no group member is under the point.
    constexpr int NO_GROUP_MEMBER = -1;
    // The universe view moves its star highlight after NAV_MAP_PULSE_DELAY_MIN_MS plus a
    // random part below NAV_MAP_PULSE_DELAY_SPREAD_MS.
    constexpr int NAV_MAP_PULSE_DELAY_MIN_MS = 100;
    constexpr int NAV_MAP_PULSE_DELAY_SPREAD_MS = 2000;
    // The bit of GetClientMouseButtons for the left button.
    constexpr unsigned MOUSE_LEFT_BUTTON = 0x1;
    // A press starts a drag once the cursor moved more than this many pixels (Manhattan).
    constexpr int DRAG_START_PIXELS = 4;
    // The blink flag of the player marker and the target star toggles at this interval.
    constexpr float BLINK_SECONDS = 1.0f;
} // namespace

// Helpers local to this file.
namespace
{
    float const NAV_MAP_MILLI = 0.001f;
    // The pulse's swing of NavMapItem::Size.
    float const NAV_MAP_PULSE_SWING = 1000.0f;
    // The pulse of a star's tint: 0 to 64 above 191.
    float const NAV_MAP_PULSE_LEVELS = 64.0f;
    int const NAV_MAP_PULSE_BASE = 191;

    // Not the nearest float to 180/pi.
    float const NAV_MAP_RAD_TO_DEG = 57.2957763671875f;
    float const NAV_MAP_FULL_TURN = 360.0f;

    // The map plane's depth in front of the camera (double): a picking ray is scaled to reach
    // it.
    double const NAV_MAP_PLANE_DEPTH = -0.55;
    // The pick circles' margin.
    float const NAV_MAP_PICK_MARGIN = 1.0499999523162842f;
    // A universe-view system's (OBJ_SUN type) pick circle.
    float const NAV_MAP_SYSTEM_PICK_SCALE = 1.5f;
    // CursorRayPoint's cursor offsets.
    float const NAV_MAP_RAY_OFFSET_X = 0.0024999999441206455f;
    float const NAV_MAP_RAY_OFFSET_Y = 0.0010000000474974513f;
    // The object tools close once the cursor moved this far (squared).
    float const NAV_MAP_TOOLS_CLOSE_DIST2 = 0.004999999888241291f;
    // A hover tip's y offset below the cursor.
    float const NAV_MAP_HOVER_DROP = 0.029999999329447746f;
    // PlaceItems' mesh scale terms.
    float const NAV_MAP_SYSTEM_MESH_SCALE = 1.2000000476837158f;
    float const NAV_MAP_MESH_SCALE = 60.0f;
    // PlaceItems: the item's depth, one ulp short of the nearest float to -0.55, so it is
    // spelled out.
    float const NAV_MAP_ITEM_DEPTH = -0.54999995231628418f;
    // m_NoBestPathText's time on screen.
    float const NAV_MAP_NO_BEST_PATH_SECONDS = 8.0f;

    char const NAV_MAP_SPACE_OBJECTS_DIR[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\";
    char const NAV_MAP_SPACE_OBJECTS_MAT[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\spaceobjects.mat";

    // Colours a star by its Variant (NavMapStarTint): the full channels stay at 255, the others
    // take level.
    void ApplyStarTint(NavMapItem* item, unsigned char level, unsigned char alpha)
    {
        unsigned char const full = 0xff;
        ColorRGBA8 tint = {level, level, level, alpha};
        switch (item->Variant)
        {
        case NAV_MAP_STAR_TINT_RED:
            tint.r = full;
            break;
        case NAV_MAP_STAR_TINT_GREEN:
            tint.g = full;
            break;
        case NAV_MAP_STAR_TINT_BLUE:
            tint.b = full;
            break;
        case NAV_MAP_STAR_TINT_CYAN:
            tint.g = full;
            tint.b = full;
            break;
        case NAV_MAP_STAR_TINT_MAGENTA:
            tint.r = full;
            tint.b = full;
            break;
        case NAV_MAP_STAR_TINT_YELLOW:
            tint.r = full;
            tint.g = full;
            break;
        default:
            // NAV_MAP_STAR_TINT_GREY has no full channel.
            break;
        }
        item->Mesh.SetColor(tint);
    }

    // PlaceItems: a NAV_MAP_ITEM_PLAYER item's mesh swapped for Name (the holder released, then
    // "...\SpaceObjects\" Name ".3db" loaded when the file exists).
    void NavMapReloadItemMesh(NavMapItem* item, char const* name)
    {
        item->Mesh.ReleaseWithAnim();
        char path[MAX_PATH];
        strcpy(path, NAV_MAP_SPACE_OBJECTS_DIR);
        strcat(path, name);
        strcat(path, ".3db");
        char fullPath[MAX_PATH];
        GetFileSysPath(fullPath, path, DALib::g_DataFileSystem);
        if (_access(fullPath, ACCESS_EXISTS) == -1)
            return;
        item->Mesh.LoadFromPath(path, NAV_MAP_SPACE_OBJECTS_MAT, true);
    }

    // The place of a hover tip: the cursor's ray point 0.03 lower, no extents, live.
    void NavMapPlaceHoverAtCursor(ToolTipHoverInfo* record)
    {
        Vector ray;
        Win3DGetMouseRay(&ray);
        record->WorldPos[0] = ray.x;
        record->WorldPos[1] = ray.y - NAV_MAP_HOVER_DROP;
        record->WorldPos[2] = ray.z;
        record->HalfExtents[0] = 0.0f;
        record->HalfExtents[1] = 0.0f;
        record->HalfExtents[2] = 0.0f;
        record->Live = true;
    }

    // Feeds record to the tool tip. It keeps the position of the current tip when that shows the
    // same ids.
    void NavMapSubmitHover(ToolTipHoverInfo* record)
    {
        ToolTipHoverInfo current;
        current.Reset();
        if (NNToolTipReadHover(&current) && current.IDsAlt == record->IDsAlt)
        {
            record->WorldPos[0] = current.WorldPos[0];
            record->WorldPos[1] = current.WorldPos[1];
            record->WorldPos[2] = current.WorldPos[2];
        }
        NNToolTipFeedHover(record);
        // Current is torn down by ~ToolTipHoverInfo.
    }

    // The tip with a name, keyed by the object it belongs to; fed only with a name.
    void ShowNameTip(int nameIDs, void const* key)
    {
        ToolTipHoverInfo record;
        ToolTipHoverInit(&record);
        record.IDsAlt = nameIDs;
        record.IDs = (int)reinterpret_cast<intptr_t>(key);
        NavMapPlaceHoverAtCursor(&record);
        if (record.IDsAlt != 0)
            NavMapSubmitHover(&record);
    }

    // The tip of a group member, named by Reputation::Vibe::GetName's display name. A member with
    // an affiliation has none.
    void ShowGroupMemberTip(int rep)
    {
        ToolTipHoverInfo record;
        ToolTipHoverInit(&record);
        // Only read when GetAffiliation returns 0 (it then wrote it).
        unsigned affiliation = 0;
        if (Reputation::Vibe::GetAffiliation(rep, affiliation, false) == VIBE_RESULT_OK &&
            affiliation != NO_AFFILIATION)
            return;
        FmtStr name;
        FmtStr pilotName;
        wchar_t const* display = nullptr;
        if (Reputation::Vibe::GetName(rep, name, pilotName, display) != VIBE_RESULT_OK)
            return;
        if (display != nullptr)
            ToolTipHoverSetCaption(&record, display);
        else
            record.Caption.Clear();
        record.IDs = rep + 1;
        NavMapPlaceHoverAtCursor(&record);
        NavMapSubmitHover(&record);
    }
} // namespace

void CNNNavMap::RefreshSystemName()
{
    if (m_CurrentSystem == nullptr || IsSkippedSystem(m_CurrentSystem))
    {
        m_SystemNameText->SetTextIDs(IDS_NAV_MAP_NOT_AVAILABLE);
        return;
    }
    GetIDsStringWWithRawFallback((unsigned)m_CurrentSystem->GetStridName(), g_NNTextScratchB,
                                 g_NNTextScratchCapacity);
    CharUpperW(g_NNTextScratchB);
    m_SystemNameText->SetText(g_NNTextScratchB);
}

// Both halves of a view switch use the same duration. Only the fade out plays a sound.
void CNNNavMap::BeginViewFade(NavMapView view)
{
    m_ViewSwitch = true;
    m_Transition = true;
    m_TransitionView = view;
    m_TransitionTime = 0.0f;
    m_TransitionDuration = g_NavMapViewSwitchSeconds;
}

// ----------------------------------------------------------------------------------------
// Positions
// ----------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // The position of the first object of system that docks with the base; false without one.
    bool FindDockingObjectPosition(Universe::ISystem const& system, unsigned baseID, Vector* outPos)
    {
        Universe::SystemObject object;
        unsigned const count = (unsigned)system.GetObjectCount();
        for (unsigned index = 0; index < count; ++index)
        {
            if (system.GetSystemObject(index, &object) && object.DockWith == baseID)
            {
                *outPos = object.Pos;
                return true;
            }
        }
        return false;
    }

    // The position of a base a mission created, zero without one.
    Vector MissionBasePosition(unsigned baseID)
    {
        Vector pos;
        int idsInfo;
        if (FindMissionCreatedSolar(baseID, &pos, &idsInfo))
            return pos;
        return {0.0f, 0.0f, 0.0f};
    }
} // namespace

// Retail: 0x0048d780
Vector* NavMapBasePosition(Vector* out, unsigned baseID, unsigned systemID)
{
    Universe::ISystem const* const system = Universe::GetSystem(systemID);
    if (system == nullptr)
        *out = {0.0f, 0.0f, 0.0f};
    else if (!FindDockingObjectPosition(*system, baseID, out))
        *out = MissionBasePosition(baseID);
    return out;
}

// Cache system object positions by base ID. Mission-created solars are looked up each time.
// Retail: 0x00491e10
Vector* CNNNavMap::CachedBasePosition(Vector* out, unsigned baseID,
                                          Universe::ISystem const* system)
{
    if (m_CachedBaseID == baseID)
    {
        *out = m_CachedBasePosition;
    }
    else if (system == nullptr)
    {
        *out = {0.0f, 0.0f, 0.0f};
    }
    else if (FindDockingObjectPosition(*system, baseID, out))
    {
        m_CachedBasePosition = *out;
        m_CachedBaseID = baseID;
    }
    else
    {
        *out = MissionBasePosition(baseID);
    }
    return out;
}

// Use the system star in universe view, the base when docked and the ship's heading in space.
// Retail: 0x00491be0
void CNNNavMap::PlayerMapPosition(Vector* outPos, float* outHeading)
{
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        // The universe view -- the player's system's map position, not
        // scaled by m_SystemScale.
        *outPos = {0.0f, 0.0f, 0.0f};
        *outHeading = 0.0f;
        for (Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
             system = Universe::GetNextSystem())
        {
            if (system->GetID() != GetPlayerStarSystemID())
                continue;
            Vector const* const pos = system->GetPos();
            float const z = pos->y * g_NavMapUniverseMarkerScale - g_NavMapUniverseOffset;
            *outPos = {pos->x * g_NavMapUniverseMarkerScale - g_NavMapUniverseOffset, 0.0f,
                       z + g_NavMapUniverseLift};
            return;
        }
        return;
    }

    // The system view -- the player's last position.
    float const* const lastPos = GetPlayerLastPosition();
    *outPos = {lastPos[0], lastPos[1], lastPos[2]};
    *outHeading = 0.0f;

    if (IsPlayerDocked())
    {
        // Docked -- the base's solar (CachedBasePosition), looked up by the base's nickname
        // id.
        Universe::IBase const* const base = Universe::GetBase(GetPlayerBaseID());
        if (base != nullptr)
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            Vector pos;
            Vector const* const result = CachedBasePosition(&pos, base->NicknameID, system);
            *outPos = *result;
        }
    }
    else
    {
        // In space -- the direction of the orientation's third column (m[0][2], m[2][2]) on the
        // map, in degrees from 0 to 360.
        float const* const orientation = GetPlayerLastOrientation();
        *outHeading = -HUDVectorAngle(orientation[2], orientation[8]) * NAV_MAP_RAD_TO_DEG;
        if (*outHeading < 0.0f)
            *outHeading += NAV_MAP_FULL_TURN;
    }

    // Scaled by the system's navMapScale.
    *outPos *= m_SystemScale;
}

// ----------------------------------------------------------------------------------------
// Item pulse
// ----------------------------------------------------------------------------------------

// Pulse the size and colour of visible stars. Only the chosen index also varies in opacity.
// Retail: 0x004a1710
void CNNNavMap::AnimateItems()
{
    float const dt = (float)GetClientFrameTimeCapped();

    // The highlight moves to another star when its time is up.
    if (g_NavMapStarHighlightMoves)
        m_PulseTimer -= dt;
    if (m_PulseTimer <= 0.0f)
    {
        int const delay =
            rand() * NAV_MAP_PULSE_DELAY_SPREAD_MS / (RAND_MAX + 1) + NAV_MAP_PULSE_DELAY_MIN_MS;
        int const itemCount = (int)m_Items.size();
        m_PulseTimer += (float)delay * NAV_MAP_MILLI;
        m_PulseIndex = rand() * itemCount * 3 / (RAND_MAX + 1);
    }

    int index = 0;
    for (std::list<NavMapItem*>::iterator it = m_Items.begin(); it != m_Items.end(); ++it, ++index)
    {
        NavMapItem* const item = *it;
        if (!item->Shown || item->Kind != NAV_MAP_ITEM_SOLAR)
            continue;

        item->PulsePhase += dt * item->PulseRate;
        while (item->PulsePhase > 1.0f)
            item->PulsePhase -= 1.0f;

        // A triangle wave, 0 -> 1 -> 0 over one phase.
        float const phase = item->PulsePhase;
        float const wave = 2.0f * (phase < 0.5f ? phase : 1.0f - phase);
        item->Size = item->RestSize + NAV_MAP_PULSE_SWING * wave;

        // Only the highlighted star also pulses its alpha.
        int const level = (int)(wave * NAV_MAP_PULSE_LEVELS);
        int alpha = 0xff;
        if (m_PulseIndex == index && level * 4 < alpha)
            alpha = level * 4;
        ApplyStarTint(item, (unsigned char)(level + NAV_MAP_PULSE_BASE), (unsigned char)alpha);
    }
}

// ----------------------------------------------------------------------------------------
// Group positions
// ----------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Whether all three components lie within 128 of the origin.
    bool IsNearOrigin(Vector const& pos)
    {
        float const NEAR_ORIGIN = 128.0f;
        return fabsf(pos.x) < NEAR_ORIGIN && fabsf(pos.y) < NEAR_ORIGIN &&
               fabsf(pos.z) < NEAR_ORIGIN;
    }
} // namespace

// Replace the group markers, using base positions for docked members and dropping near-origin entries.
// Retail: 0x0048d8a0
void NavMapSetGroupPositions(void const* data, unsigned int size)
{
    g_NavMapGroupPositions.clear();

    // Each record is stored, and Count is bounded by the records Size holds. The original
    // stores the first record Count times.
    if (size < sizeof(int))
        return;
    int count = 0;
    memcpy(&count, data, sizeof(count));
    unsigned int const maxCount =
        (unsigned int)((size - sizeof(int)) / sizeof(NavMapGroupMember));
    if (count > 0 && (unsigned int)count > maxCount)
        count = (int)maxCount;
    NavMapGroupMember const* record = reinterpret_cast<NavMapGroupMember const*>(
        static_cast<unsigned char const*>(data) + sizeof(int));
    for (int index = 0; index < count; ++index, ++record)
    {
        NavMapGroupMember member;
        if (record->BaseID != 0)
        {
            // Docked -- the base's position.
            Vector pos;
            NavMapBasePosition(&pos, record->BaseID, record->SystemID);
            if (IsNearOrigin(pos))
                continue;

            member.Pos = pos;
            member.BaseID = record->BaseID;
            member.SystemID = record->SystemID;
            member.RepID = record->RepID;
            g_NavMapGroupPositions.push_back(member);
            continue;
        }

        // In space -- the record's own position.
        if (IsNearOrigin(record->Pos))
            continue;

        member.Pos = record->Pos;
        member.BaseID = 0;
        member.SystemID = record->SystemID;
        member.RepID = record->RepID;
        g_NavMapGroupPositions.push_back(member);
    }
}

// Return the first member's reputation ID within the zoom-adjusted pick radius, or
// NO_GROUP_MEMBER.
// Retail: 0x004a21f0
int CNNNavMap::GroupMemberAt(Vector const* mapPos)
{
    if (SinglePlayer())
        return NO_GROUP_MEMBER;
    int const count = (int)g_NavMapGroupPositions.size();

    // The pick radius m_ShipMarkerSize / max(m_ZoomScale / 2, 1) * 1.05, squared.
    double half = m_ZoomScale * 0.5;
    if (half < 1.0)
        half = 1.0;
    double const radius = m_ShipMarkerSize / half * NAV_MAP_PICK_MARGIN;
    float const radius2 = (float)(radius * radius);

    for (int index = 0; index < count; ++index)
    {
        NavMapGroupMember const& member = g_NavMapGroupPositions[(size_t)index];
        if (member.SystemID != m_CurrentSystem->GetID())
            continue;
        double const dx = (double)mapPos->x - member.Pos.x;
        double const dy = (double)mapPos->y - member.Pos.y;
        double const dz = (double)mapPos->z - member.Pos.z;
        if (dx * dx + dz * dz + dy * dy <= radius2)
            return member.RepID;
    }
    return NO_GROUP_MEMBER;
}

// ----------------------------------------------------------------------------------------
// Picking
// ----------------------------------------------------------------------------------------

// Pick the smallest eligible zone containing the point in the XZ plane.
// Retail: 0x004a1b50
Universe::IZone const* NavMapZoneAt(Universe::ISystem const* system, Vector const* pos,
                                    bool named, bool info, bool showAll)
{
    ISpatialPartition* const tree = system->GetZoneTree();
    if (tree == nullptr)
        return nullptr;

    // A 0.1 sphere at Pos into a full-size result.
    Geometry::Sphere query;
    query.center = {pos->x, pos->y, pos->z};
    query.radius = 0.1f;
    SpatialQueryResult result;
    result.Capacity = (unsigned)_countof(result.Items);
    result.Count = 0;
    if (SpatialFill(tree, &query, &result) == 0)
        return nullptr;

    Universe::IZone const* best = nullptr;
    float bestRadius = 1.0e20f;
    // The caller's position is copied into a local Vector.
    Vector point = {pos->x, pos->y, pos->z};
    for (unsigned index = 0; index < result.Count; ++index)
    {
        Universe::IZone const* const zone =
            static_cast<Universe::IZone const*>(result.Items[index]);
        if (named && zone->GetName() == 0)
            continue;
        if (info && zone->GetIDsInfo() == 0)
            continue;
        if (!showAll)
        {
            // The visit map's flags | the zone's own visit byte.
            unsigned char const visitFlags = GetPlayerVisitFlags(zone->GetID());
            unsigned char const visit = (unsigned char)(visitFlags | zone->GetVisit());
            if ((visit & VISIT_SHOWN) == 0)
                continue;
            if (info && (visit & VISIT_ZONE_INFO) == 0)
                continue;
        }
        if (!zone->InZoneXZ(point, 0.0f))
            continue;
        // Only a strictly smaller radius wins.
        float const radius = zone->GetRadius();
        if (radius < bestRadius)
        {
            bestRadius = radius;
            best = zone;
        }
    }
    return best;
}

// Project the cursor onto the map plane and undo pan and zoom to get map units.
// Retail: 0x00492410
bool CNNNavMap::MapPointUnderCursor(Vector* outMapPos)
{
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    float const screenX = (float)mouseX;
    float const screenY = (float)mouseY;
    if (!ContainsCursor(mouseX, mouseY))
        return false;

    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM || m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        // The camera ray to the map plane, then the map-frame fractions to
        // map units.
        Vector ray;
        AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
        double const k = NAV_MAP_PLANE_DEPTH / ray.z;
        double const rayX = ray.x * k;
        double const rayY = ray.y * k;
        float const v = (float)(-(rayY / (m_MapSize.y * 0.5)));
        outMapPos->x = (float)(rayX / (m_MapSize.x * 0.5) * m_MapExtentX);
        outMapPos->y = 0.0f;
        outMapPos->z = v * m_MapExtentZ;
        return true;
    }
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        return false;

    // Zoomed in -- the ray's point as fractions of the zoomed frame, less
    // the pan, back to map units.
    Vector ray;
    AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
    double const k = NAV_MAP_PLANE_DEPTH / ray.z;
    double const rayX = ray.x * k;
    float const rayY = (float)(ray.y * k);
    double const u = rayX / (m_MapSize.x * 0.5) * 0.5 + 0.5;
    double const v = -1.0 / (m_MapSize.y * 0.5) * rayY * 0.5 + 0.5;
    double const invZoom = 1.0 / m_ZoomScale;
    float const zoomedX = (float)(m_MapSize.x * invZoom);
    float const zoomedY = (float)(m_MapSize.y * invZoom);
    float const fracX = (float)(u * zoomedX);
    float const halfZoomedY = zoomedY * 0.5f;
    double const localX = fracX - zoomedX * 0.5;
    float const localY = (float)(v * zoomedY - halfZoomedY);
    double const pannedX = localX - m_PanOffset.x;
    double const pannedY = (double)localY + m_PanOffset.y;
    float const halfY = m_MapSize.y * 0.5f;
    float const sumX = (float)(m_MapSize.x * 0.5 + pannedX);
    double const sumY = halfY + pannedY;
    double const fracY = sumY / m_MapSize.y;
    outMapPos->x = (float)(((double)sumX / m_MapSize.x * 2.0 - 1.0) * m_MapExtentX);
    outMapPos->y = 0.0f;
    outMapPos->z = (float)((fracY * 2.0 - 1.0) * m_MapExtentZ);
    return true;
}

// Locate the object tools relative to the window at its drawing depth.
// Retail: 0x0049e890
bool CNNNavMap::CursorRayPoint(Vector* outPoint)
{
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    float const screenX = (float)mouseX;
    float const screenY = (float)mouseY;
    if (!ContainsCursor(mouseX, mouseY))
        return false;

    // The cursor's ray to this control's depth, moved by (0.0025, -0.001) and made relative to
    // the control in x / y.
    Vector ray;
    AsCamera(Win3DGetCamera())->Unproject(&ray, screenX, screenY);
    Vector const origin = Offset + Placement.translation;
    float const k = origin.z / ray.z;
    *outPoint = {ray.x * k + NAV_MAP_RAY_OFFSET_X - origin.x,
                 ray.y * k - NAV_MAP_RAY_OFFSET_Y - origin.y, 0.0f};
    return true;
}

// Pick the first visible marker within its radius, optionally looking through route markers.
// Retail: 0x00496d40
NavMapItem* CNNNavMap::ItemAt(Vector const* mapPos, bool skipWaypoints)
{
    for (NavMapItem* const item : m_Items)
    {
        if (skipWaypoints && (item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH))
            continue;
        if (!item->Shown)
            continue;

        // The distance in the XZ plane, squared.
        double const dx = (double)mapPos->x - item->Position.x;
        double const dz = (double)mapPos->z - item->Position.z;
        double const dist2 = dz * dz + dx * dx;

        // The pick radius -- a universe-view system's is 1.5 x; the markers
        // (player, waypoint and best-path kinds) shrink with the zoom (over max(m_ZoomScale / 2, 1)), the rest follow
        // m_SystemScale; then the 1.05 margin.
        double radius = item->Size;
        if ((item->Type & OBJ_SUN) != 0)
            radius *= NAV_MAP_SYSTEM_PICK_SCALE;
        if (item->Kind == NAV_MAP_ITEM_PLAYER || item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH)
        {
            double half = m_ZoomScale * 0.5;
            if (half < 1.0)
                half = 1.0;
            radius /= half;
        }
        else
        {
            radius *= m_SystemScale;
        }
        radius *= NAV_MAP_PICK_MARGIN;

        if (dist2 <= radius * radius)
            return item;
    }
    return nullptr;
}

// ----------------------------------------------------------------------------------------
// Waypoint markers
// ----------------------------------------------------------------------------------------

// Cache the system and position resolved from the best-path marker by waypoint hash.
// Retail: 0x004a0800
bool CNNNavMap::ResolveBestPathWaypoint(int index, Vector* outPos, unsigned* outSystem)
{
    // The cached answer while the waypoint's hash matches.
    unsigned const hash = BestPathWaypointHash(index);
    if (hash == m_CachedWaypointHash)
    {
        *outPos = m_CachedWaypointPos;
        *outSystem = m_CachedWaypointSystem;
        return true;
    }

    FmtStr::Val const* token = BestPathGetWaypoint(index)->Marker.GetHead();
    bool systemKnown = false;
    for (; token != nullptr; token = token->Next)
    {
        unsigned short const tag = token->TypeTag;
        if (tag == FmtStr::TAG_SYSTEM)
        {
            // 'S' -- the star system.
            *outSystem = token->Value;
            systemKnown = true;
            continue;
        }
        if (tag == FmtStr::TAG_NAV_MARKER)
        {
            // 'N' -- a nav marker: {system, ?, position}.
            FmtStr::NavMarker const* const marker = token->Marker;
            *outSystem = marker->SystemID;
            *outPos = marker->Position;
            m_CachedWaypointPos = marker->Position;
            m_CachedWaypointSystem = *outSystem;
            m_CachedWaypointHash = hash;
            return true;
        }
        if (tag != FmtStr::TAG_BASE)
            continue;

        // 'B' -- the base: the system object docking with it, searched in the 'S' system (when
        // one came first) and then, as the iterator runs on, in every system after the first.
        unsigned const baseID = token->Value;
        Universe::ISystem const* system = Universe::GetFirstSystem();
        if (systemKnown)
            system = Universe::GetSystem(*outSystem);
        while (system != nullptr)
        {
            Universe::SystemObject object;
            unsigned const count = (unsigned)system->GetObjectCount();
            for (unsigned slot = 0; slot < count; ++slot)
            {
                if (!system->GetSystemObject(slot, &object))
                    continue;
                if (object.DockWith != baseID)
                    continue;
                *outPos = object.Pos;
                *outSystem = system->GetID();
                m_CachedWaypointPos = *outPos;
                m_CachedWaypointSystem = *outSystem;
                m_CachedWaypointHash = hash;
                return true;
            }
            system = Universe::GetNextSystem();
        }
    }
    return false;
}

bool CNNNavMap::RefreshPlayerWaypointItems()
{
    bool moved = false;
    int const waypointCount = GetPlayerWaypointCount();
    for (int index = 0; index < waypointCount; ++index)
    {
        if (m_WaypointItems[index] == nullptr)
        {
            NavMapItem* const item =
                AddItem(NAV_MAP_ITEM_WAYPOINT, 0, 0.0f, 0.0f, 0.0f,
                        2.0f * m_WaypointMarkerSize,
                        "NAV_waypointdiamond", IDS_NAV_MAP_WAYPOINT, 0, 0.0f, 0, 0);
            m_WaypointItems[index] = item;
            item->Variant = index + 1;
            item->Ordinal = index + 1;
            item->Shown = true;
            item->Mesh.SetColor(g_NNPaletteViolet);
        }

        NavMapItem* const item = m_WaypointItems[index];
        PlayerWaypointRecord const* const record = GetPlayerWaypoint(index);
        // The record's system is compared with the current system's id.
        if (record == nullptr || record->SystemID != m_CurrentSystem->GetID())
        {
            item->Shown = false;
            continue;
        }

        // The first and the last waypoint show their id; the markers
        // between show none.
        int number = record->AutoID;
        if (index > 0 && index < waypointCount - 1)
            number = 0;
        item->Shown = true;
        item->Ordinal = record->AutoID;
        Vector const pos = record->Pos * m_SystemScale;
        if ((item->Position.x == pos.x) && (item->Position.y == pos.y) &&
            (item->Position.z == pos.z) && item->Variant == number)
            continue;

        item->Position = pos;
        item->Variant = number;
        moved = true;
    }
    for (int index = waypointCount; index < WAYPOINT_SLOTS; ++index)
    {
        if (m_WaypointItems[index] != nullptr)
            m_WaypointItems[index]->Shown = false;
    }
    return moved;
}

bool CNNNavMap::RefreshBestPathItems(bool& outPathChanged)
{
    outPathChanged = false;
    bool moved = false;
    int const pathCount = BestPathGetWaypointCount();
    int nextNumber = 1;
    for (int index = 0; index < pathCount; ++index)
    {
        if (m_BestPathItems[index] == nullptr)
        {
            NavMapItem* const item =
                AddItem(NAV_MAP_ITEM_BEST_PATH, 0, 0.0f, 0.0f, 0.0f,
                        2.0f * m_WaypointMarkerSize,
                        "NAV_waypointdiamond", IDS_NAV_MAP_WAYPOINT, 0, 0.0f, 0, 0);
            m_BestPathItems[index] = item;
            item->Shown = false;
            outPathChanged = true;
            item->Mesh.SetColor(g_NNPaletteViolet);
        }

        NavMapItem* const item = m_BestPathItems[index];
        // The record's objective state: OBJECTIVE_STATE_NUMBERED takes the next stop number,
        // OBJECTIVE_STATE_NO_NUMBER none (0), anything else NavMapItem::UNLISTED_STOP.
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        unsigned const recordKind = waypoint->ObjectiveState & OBJECTIVE_STATE_MASK;
        if (recordKind == OBJECTIVE_STATE_NUMBERED)
            item->Variant = nextNumber++;
        else if (recordKind == OBJECTIVE_STATE_NO_NUMBER)
            item->Variant = 0;
        else
            item->Variant = NavMapItem::UNLISTED_STOP;

        // The record's own position (ResolvePosition), else ResolveBestPathWaypoint.
        Vector pos;
        unsigned systemID = 0;
        bool resolvedFlag = waypoint->ResolvePosition(&pos, &systemID);
        if (!resolvedFlag)
        {
            Vector resolved;
            resolvedFlag = ResolveBestPathWaypoint(index, &resolved, &systemID);
            pos = resolved;
        }
        if (!resolvedFlag)
        {
            item->Shown = false;
            continue;
        }
        if (systemID != m_CurrentSystem->GetID())
        {
            item->Shown = false;
            continue;
        }

        item->Shown = true;
        Vector const scaled = pos * m_SystemScale;
        if ((item->Position.x == scaled.x) && (item->Position.y == scaled.y) &&
            (item->Position.z == scaled.z))
            continue;

        item->Position = scaled;
        moved = true;
        outPathChanged = true;
    }
    for (int index = pathCount; index < WAYPOINT_SLOTS; ++index)
    {
        if (m_BestPathItems[index] != nullptr)
            m_BestPathItems[index]->Shown = false;
    }
    return moved;
}

void CNNNavMap::UpdateObjectiveSource()
{
    if (GetPlayerWaypointCount() != 0 && BestPathHasText())
        return;

    if (GetPlayerWaypointCount() != 0 && m_BestPathObjectives)
    {
        m_BestPathObjectives = false;
        RefreshObjectives();
    }
    else if (BestPathHasText() && !m_BestPathObjectives)
    {
        m_BestPathObjectives = true;
        RefreshObjectives();
    }
}

// Reuse route markers by slot, hide unused ones and update the objectives when the route changes.
// Retail: 0x00496e50
bool CNNNavMap::RefreshWaypointItems()
{
    bool moved = RefreshPlayerWaypointItems();
    bool pathChanged = false;
    if (RefreshBestPathItems(pathChanged))
        moved = true;

    if (pathChanged)
        RefreshMissionZones();

    UpdateObjectiveSource();

    if (g_NavMapRouteChanged)
    {
        RefreshObjectives();
        RefreshMissionInfo();
    }

    // The clear-all button with the waypoint count.
    if (GetPlayerWaypointCount() == m_LastWaypointCount)
        return moved;

    m_LastWaypointCount = GetPlayerWaypointCount();
    RefreshWaypointButtons();
    return moved;
}

// ----------------------------------------------------------------------------------------
// Item placement
// ----------------------------------------------------------------------------------------

void CNNNavMap::ClampPlayerMarker(NavMapItem* item)
{
    bool const wasClamped = m_ItemClamped;
    m_ItemClamped = false;
    if (item->Position.x > g_NavMapPlayerMarkerLimit)
    {
        item->Position.x = g_NavMapPlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 0.0f;
    }
    if (item->Position.x < -g_NavMapPlayerMarkerLimit)
    {
        item->Position.x = -g_NavMapPlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 180.0f;
    }
    if (item->Position.z > g_NavMapPlayerMarkerLimit)
    {
        item->Position.z = g_NavMapPlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 270.0f;
    }
    if (item->Position.z < -g_NavMapPlayerMarkerLimit)
    {
        item->Position.z = -g_NavMapPlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 90.0f;
    }
    // The mesh follows the change -- the off-screen arrow, or the
    // position marker back.
    if (wasClamped != m_ItemClamped)
    {
        if (m_ItemClamped)
            NavMapReloadItemMesh(item, "NAV_offscreenarrow");
        else
            NavMapReloadItemMesh(item, "NNM_SM_INFO_POSITION");
    }
}

// Place visible and hidden items, replacing the player mesh with an arrow at the map edge.
// Retail: 0x00496600
void CNNNavMap::PlaceItems()
{
    IEngine* const engine = DALib::g_Engine;
    for (NavMapItem* const item : m_Items)
    {
        NavMapItemKind const kind = item->Kind;
        int const type = item->Type;
        // Stars and objects only with a type the mask lets through.
        if ((kind == NAV_MAP_ITEM_SOLAR || kind == NAV_MAP_ITEM_UNUSED) && (m_SolarTypeMask & (unsigned)type) == 0)
            continue;

        if (kind == NAV_MAP_ITEM_PLAYER)
        {
            ClampPlayerMarker(item);
        }
        else
        {
            // The rest clamped to the extents.
            if (item->Position.x > m_MapExtentX)
                item->Position.x = m_MapExtentX;
            if (-m_MapExtentX > item->Position.x)
                item->Position.x = -m_MapExtentX;
            if (item->Position.z > m_MapExtentZ)
                item->Position.z = m_MapExtentZ;
            if (-m_MapExtentZ > item->Position.z)
                item->Position.z = -m_MapExtentZ;
        }

        // The markers (player, waypoint and best-path kinds) shrink with the zoom, the rest
        // follow m_SystemScale.
        float size = item->Size;
        if (kind == NAV_MAP_ITEM_PLAYER || kind == NAV_MAP_ITEM_WAYPOINT || kind == NAV_MAP_ITEM_BEST_PATH)
            size = MarkerSize(size, m_Transition && !m_ViewSwitch);
        else
            size *= m_SystemScale;
        float meshScale =
            size / (2.0f * m_MapExtentZ) * m_MapSize.x * m_ZoomScale * NAV_MAP_MESH_SCALE;
        if ((type & OBJ_SUN) != 0)
            meshScale *= NAV_MAP_SYSTEM_MESH_SCALE;

        // Turned about z by the heading.
        float const radians = item->Heading * DEGREES_TO_RADIANS_FLOAT;
        float const cosValue = cosf(radians);
        float const sinValue = sinf(radians);
        Transform xform;
        xform.rotation = ScaleMatrix(Matrix(cosValue, -sinValue, 0.0f,
                                            sinValue, cosValue, 0.0f,
                                            0.0f, 0.0f, 1.0f), meshScale);
        xform.translation = FramePoint(item->Position);
        xform.translation.z = NAV_MAP_ITEM_DEPTH;
        engine->SetInstanceMatrix(item->Mesh.EngineInstance, &xform);
        engine->UpdateInstance(item->Mesh.EngineInstance, 0, 0.0f);

        RefreshItemVisit(item);
    }
}

// ----------------------------------------------------------------------------------------
// Update
// ----------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // g_NNPaletteCyan's own alpha byte (the colour copied unchanged at the end of a switch).
    unsigned char NavMapPaletteAlpha()
    {
        return g_NNPaletteCyan.a;
    }

    // The fade's alpha: (1 - Ease) * the palette's alpha byte, truncated.
    unsigned char NavMapFadeAlpha(float ease)
    {
        return (unsigned char)((1.0f - ease) * (float)NavMapPaletteAlpha());
    }
} // namespace

// Update's text colour writes: g_NNPaletteCyan with
// the given alpha, switched on or off with on, on the system name and the four faction
// labels, then -- from a second copy of the same colour -- on the sixteen grid labels.
void CNNNavMap::TintTexts(unsigned char alpha, bool on)
{
    ColorRGBA8 colour = g_NNPaletteCyan;
    colour.a = alpha;
    m_SystemNameText->SetColourOverride(colour, on);
    for (int index = 0; index < FACTION_LABELS; ++index)
        m_FactionLabels[index]->SetColourOverride(colour, on);
    ColorRGBA8 gridColour = g_NNPaletteCyan;
    gridColour.a = alpha;
    for (int index = 0; index < GRID_LABELS; ++index)
        m_GridLetters[index]->SetColourOverride(gridColour, on);
    for (int index = 0; index < GRID_LABELS; ++index)
        m_GridNumbers[index]->SetColourOverride(gridColour, on);
}

void CNNNavMap::CloseDistantObjectTools()
{
    if (!m_ObjectToolsShown)
        return;
    Vector ray;
    if (!CursorRayPoint(&ray))
        return;
    Vector const moved = ray - m_ClickRayPos;
    if (Dot(moved, moved) > NAV_MAP_TOOLS_CLOSE_DIST2)
    {
        m_ObjectToolsShown = false;
        HideObjectTools();
    }
}

void CNNNavMap::BuildPendingSystemView()
{
    m_SystemViewPending = false;
    BuildSystemItems();
    AddPlayerMarker();
    PlaceItems();
    if (!g_NavMapRequestedPosFlag)
        return;

    g_NavMapRequestedPosFlag = false;
    g_NavMapRequestedPos *= m_SystemScale;
    m_ClickU = (g_NavMapRequestedPos.x + m_MapExtentX) / (2.0f * m_MapExtentX);
    m_ClickV = (g_NavMapRequestedPos.z + m_MapExtentZ) / (2.0f * m_MapExtentZ);
    ZoomToClick();
}

void CNNNavMap::OpenPendingSystem()
{
    Universe::ISystem const* const pending = m_PendingSystem;
    if (pending == m_CurrentSystem && (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED || m_ViewMode == NAV_MAP_VIEW_SYSTEM))
    {
        // It is open -- done.
        m_PendingSystem = nullptr;
    }
    else if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        // The universe view zooms into its star first (UI_SOUND_NAV_MAP_FADE); no
        // star, no switch.
        for (NavMapItem* const item : m_Items)
        {
            if (item->System != pending)
                continue;
            m_CurrentSystem = item->System;
            BeginViewFade(NAV_MAP_VIEW_SYSTEM);
            PlayOrRewindUISoundSlot(UI_SOUND_NAV_MAP_FADE);
            break;
        }
    }
    else
    {
        // From a system straight to the other one.
        SetFilterMode(NAV_MAP_FILTER_PHYSICAL);
        m_CurrentSystem = m_PendingSystem;
        RefreshSystemName();
        m_ZoomScale = 1.0f;
        m_ViewSwitch = false;
        m_Transition = false;
        EnterSystemView();
        m_TransitionView = m_ViewMode;
    }
}

void CNNNavMap::UpdateBlink()
{
    m_BlinkTimer += (float)GetClientFrameTimeCapped();
    while (m_BlinkTimer > BLINK_SECONDS)
    {
        m_BlinkTimer -= BLINK_SECONDS;
        m_Blink = !m_Blink;
    }
}

// Apply pending view changes before picking. A completed view switch ends the update early.
// Retail: 0x00494920
void CNNNavMap::Update()
{
    CWin3D::Update();
    CButtonMover::Update();
    SyncSidePanels();

    // The ship button shows unless the player's own system is open (not
    // the universe) or a transition runs; SetVisible only on a change of the visible
    // bit.
    unsigned const shownSystem = m_CurrentSystem->GetID();
    bool shipButton = true;
    if (shownSystem == GetPlayerStarSystemID() && m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
        shipButton = false;
    if (m_Transition)
        shipButton = false;
    if (shipButton != m_ShipButton->HasFlag(WIN3D_VISIBLE))
        m_ShipButton->SetVisible(shipButton);
    RefreshTeleportButton();

    CloseDistantObjectTools();
    if (m_SystemViewPending && m_DrawnOnce)
        BuildPendingSystemView();
    if (!m_Transition && m_PendingSystem != nullptr)
        OpenPendingSystem();

    bool rebuild = false;
    float const frameTime = (float)GetClientFrameTimeCapped();

    UpdateHoverTip();

    if (UpdateDrag())
        rebuild = true;

    UpdateScreenRect();

    if (UpdateMarkers())
        rebuild = true;

    UpdateBlink();

    // The transition; when it ends on a view switch Update stops here.
    if (m_Transition && !UpdateTransition(frameTime, &rebuild))
        return;

    UpdateTimers();

    if (rebuild)
        PlaceItems();
}

// Give items priority over group members and group members priority over zones.
void CNNNavMap::UpdateHoverTip()
{
    // Nothing when the tool tip was fed this frame or the legend, info card or base list filter
    // mode is up.
    if (NNToolTipWasFedThisFrame() || g_NavMapFilterMode == NAV_MAP_FILTER_LEGEND ||
        g_NavMapFilterMode == NAV_MAP_FILTER_INFO_CARD || g_NavMapFilterMode == NAV_MAP_FILTER_BASE_LIST)
        return;
    Vector mapPos;
    if (!MapPointUnderCursor(&mapPos))
        return;
    NavMapItem* const item = ItemAt(&mapPos, false);
    if (item != nullptr)
    {
        ShowNameTip(item->StridName, item);
        return;
    }
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        return;
    int const rep = GroupMemberAt(&mapPos);
    if (rep != NO_GROUP_MEMBER)
    {
        ShowGroupMemberTip(rep);
        return;
    }

    // The smallest named, visited zone under the cursor (map units back to system units).
    float const invScale = 1.0f / m_SystemScale;
    Vector const pos = mapPos * invScale;
    Universe::IZone const* const zone =
        NavMapZoneAt(m_CurrentSystem, &pos, true, false, m_DebugShowAll);
    if (zone != nullptr)
        ShowNameTip(zone->GetName(), zone);
}

// Return true when a drag moves the map and its markers need placing again.
bool CNNNavMap::UpdateDrag()
{
    // The drag. A press (MouseEvent) arms it; with the left button still
    // down and no transition it starts after more than DRAG_START_PIXELS and pans the map by
    // twice the cursor's move over the frame's pixel size, clamped to half m_MapSize.
    // True when it panned.
    if (!m_MouseDown)
        return false;
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    if (!m_Transition && (GetClientMouseButtons() & MOUSE_LEFT_BUTTON) != 0)
    {
        if (!m_Dragging &&
            abs(m_DragMouseY - mouseY) + abs(m_DragMouseX - mouseX) > DRAG_START_PIXELS)
            m_Dragging = true;
    }
    else
    {
        m_MouseDown = false;
        m_Dragging = false;
    }
    if (!m_Dragging)
        return false;
    double const moveX = (mouseX - m_DragMouseX) * 2.0 / m_ScreenRectSize.x;
    double const moveY = (m_DragMouseY - mouseY) * 2.0 / m_ScreenRectSize.y;
    float const panScale = m_MapSize.x / (2.0f * m_ZoomScale);
    float const panX = (float)(moveX * panScale);
    m_PanOffset.x += panX;
    m_PanOffset.y = (float)(moveY * panScale + m_PanOffset.y);

    // Each bound only when strictly passed;
    // the upper one is tested only when the lower one was not.
    float const halfX = m_MapSize.x * g_NavMapZoomedPanLimit;
    float const halfY = m_MapSize.y * g_NavMapZoomedPanLimit;
    if (-halfX > m_PanOffset.x)
        m_PanOffset.x = -halfX;
    else if (m_PanOffset.x > halfX)
        m_PanOffset.x = halfX;
    if (-halfY > m_PanOffset.y)
        m_PanOffset.y = -halfY;
    else if (m_PanOffset.y > halfY)
        m_PanOffset.y = halfY;

    SetMapMeshTransform(m_ViewMode, 1.0f);
    m_DragMouseX = mouseX;
    m_DragMouseY = mouseY;
    PlaceGridLabels();
    return true;
}

// Project the frame through the window camera to set the map camera's pixel viewport.
void CNNNavMap::UpdateScreenRect()
{
    // ScreenRect -- the frame's two corners (with g_NavMapScreenRectOffset's
    // offset, at z -1.25) through the Win3D camera, floored; then this map's own camera takes
    // the Win3D camera's near / far / half fov and ScreenRect as its viewport.
    CSpaceCamera* const sceneCamera = Win3DGetCamera();
    Vector const end = m_MapOrigin + m_MapSize;
    Vector const topLeft = {g_NavMapScreenRectOffset[0] + m_MapOrigin.x,
                            g_NavMapScreenRectOffset[1] + end.y, -1.25f};
    AsCamera(sceneCamera)->Project(&m_ScreenRectMin.x, &m_ScreenRectMin.y, &m_ScreenRectMin.z,
                                   &topLeft);
    m_ScreenRectMin.x = floorf(m_ScreenRectMin.x);
    m_ScreenRectMin.y = floorf(m_ScreenRectMin.y);
    Vector const bottomRight = {g_NavMapScreenRectOffset[0] + end.x,
                                g_NavMapScreenRectOffset[1] + m_MapOrigin.y, -1.25f};
    Vector rectEnd;
    AsCamera(sceneCamera)->Project(&rectEnd.x, &rectEnd.y, &rectEnd.z, &bottomRight);
    rectEnd.x = floorf(rectEnd.x);
    rectEnd.y = floorf(rectEnd.y);
    m_ScreenRectSize = rectEnd - m_ScreenRectMin;
    int const viewport[4] = {(int)m_ScreenRectMin.x, (int)m_ScreenRectMin.y, (int)rectEnd.x,
                             (int)rectEnd.y};
    m_Camera.ZNear = sceneCamera->ZNear;
    m_Camera.ZFar = sceneCamera->ZFar;
    m_Camera.SetHalfFovX(sceneCamera->HalfFovXDeg);
    m_Camera.SetViewportEx(viewport, 1);
}

// Return true if a marker moved or the universe stars need their new pulse sizes.
bool CNNNavMap::UpdateMarkers()
{
    // The system view follows the player (marker position / heading) and
    // the waypoints; the universe view pulses its stars.
    // True when the items need placing again.
    bool moved = false;
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
    {
        if (m_PlayerItem != nullptr)
        {
            Vector pos;
            float heading = 0.0f;
            PlayerMapPosition(&pos, &heading);
            if (!(pos.x == m_PlayerItem->Position.x) || !(pos.y == m_PlayerItem->Position.y) ||
                !(pos.z == m_PlayerItem->Position.z) || !(m_PlayerItem->Heading == heading))
            {
                m_PlayerItem->Position = pos;
                m_PlayerItem->Heading = heading;
                moved = true;
            }
        }
        if (RefreshWaypointItems())
            moved = true;
    }
    else
    {
        AnimateItems();
        moved = true;
    }
    return moved;
}

bool CNNNavMap::FinishTransition()
{
    NavMapView const view = m_TransitionView;
    m_TransitionTime = m_TransitionDuration;
    m_Transition = false;
    if (view == NAV_MAP_VIEW_UNIVERSE)
    {
        m_ViewSwitch = false;
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            // Back on the universe -- the texts opaque again.
            TintTexts(NavMapPaletteAlpha(), false);
            RefreshMissionInfo();
            return false;
        }
        // Out of a system -- the universe view, faded back in.
        m_ZoomScale = 1.0f;
        EnterUniverseView();
        BeginViewFade(NAV_MAP_VIEW_UNIVERSE);
        return false;
    }
    if (view == NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        m_ViewSwitch = false;
        if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
        {
            TintTexts(NavMapPaletteAlpha(), false);
            RefreshMissionInfo();
            return false;
        }
        // Into the system -- its view, its name, faded back in.
        EnterSystemView();
        RefreshSystemName();
        BeginViewFade(NAV_MAP_VIEW_SYSTEM);
        return false;
    }
    // A zoom ended -- the view is the target one; both zoomed map
    // meshes opaque.
    m_ViewMode = view;
    m_ZoomedMapMesh.GetInstanceColor().Ambient.r = 1.0f;
    m_ZoomedMapMesh.GetInstanceColor().Ambient.g = 1.0f;
    m_ZoomedMapMesh.GetInstanceColor().Ambient.b = 1.0f;
    m_ZoomedMapMesh.GetInstanceColor().DiffuseAlpha = 1.0f;
    m_ZoomedViewMapMesh.GetInstanceColor().Ambient.r = 1.0f;
    m_ZoomedViewMapMesh.GetInstanceColor().Ambient.g = 1.0f;
    m_ZoomedViewMapMesh.GetInstanceColor().Ambient.b = 1.0f;
    m_ZoomedViewMapMesh.GetInstanceColor().DiffuseAlpha = 1.0f;
    return true;
}

// A view switch fades out and back in. Each completed fade ends this frame's update.
bool CNNNavMap::UpdateTransition(float frameTime, bool* rebuild)
{
    // A zoom sets *rebuild so Update places the markers again.
    m_TransitionTime += frameTime;
    if (m_TransitionTime >= m_TransitionDuration && !FinishTransition())
        return false;

    // From 0 to 1 along half a cosine wave.
    float const ease = 0.5f - 0.5f * cosf(m_TransitionTime / m_TransitionDuration * PI_FLOAT);
    m_TransitionEase = ease;
    if (m_ViewSwitch)
    {
        // A view switch fades the texts (out, then -- on the way into
        // the target view -- back in); nothing moves.
        if (m_TransitionView == m_ViewMode)
            m_TransitionEase = 1.0f - ease;
        TintTexts(NavMapFadeAlpha(m_TransitionEase), true);
    }
    else
    {
        // A zoom pans / scales towards the target.
        m_PanOffset = m_TransitionStart + m_TransitionDelta * ease;
        m_PanOffset.z = m_TransitionStart.z;
        m_ZoomScale = m_MapExtentX / (m_ZoomDistance + m_TransitionDelta.z * ease);
        *rebuild = true;
        if (m_TransitionView != NAV_MAP_VIEW_UNIVERSE)
        {
            if (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED)
            {
                SetMapMeshTransform(m_ViewMode, 1.0f - ease);
                SetMapMeshTransform(m_TransitionView, ease);
            }
            else if (m_ViewMode == NAV_MAP_VIEW_SYSTEM)
            {
                SetMapMeshTransform(m_TransitionView, ease);
                SetMapMeshTransform(m_ViewMode, 1.0f);
            }
        }
        PlaceGridLabels();
    }
    return true;
}

// Expire the route failure notice and poll the server for group positions in multiplayer.
void CNNNavMap::UpdateTimers()
{
    // The server's "no best path" answer (g_NavMapNoBestPath) shows m_NoBestPathText for 8 s.
    if (g_NavMapNoBestPath)
    {
        g_NavMapNoBestPath = false;
        m_NoBestPathText->Show();
        m_NoBestPathTimer = NAV_MAP_NO_BEST_PATH_SECONDS;
    }
    if (m_NoBestPathTimer > 0.0f)
    {
        m_NoBestPathTimer -= (float)GetClientFrameTimeCapped();
        if (m_NoBestPathTimer <= 0.0f)
        {
            m_NoBestPathText->Hide();
            m_NoBestPathTimer = 0.0f;
        }
    }

    // In multiplayer the group's positions are asked for every g_NavMapGroupPollSeconds
    // (RequestGroupPositions with one zero dword).
    {
        double const poll = GetClientFrameTimeCapped() + m_GroupPollTimer;
        m_GroupPollTimer = (float)poll;
        if (poll > g_NavMapGroupPollSeconds)
        {
            m_GroupPollTimer = (float)(poll - g_NavMapGroupPollSeconds);
            if (!SinglePlayer())
            {
                unsigned zero = 0;
                g_Server->RequestGroupPositions(GetPlayerConnectionID(),
                                                reinterpret_cast<unsigned char*>(&zero), sizeof(zero));
            }
        }
    }
}

