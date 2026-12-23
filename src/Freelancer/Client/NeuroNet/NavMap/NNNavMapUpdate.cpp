// What the navigation map does in every frame.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "NNNavMapInternal.h"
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

namespace
{
    constexpr int NO_GROUP_MEMBER = -1;
    // The highlight moves to another star after the minimum plus a random part of the spread.
    constexpr int NAV_MAP_PULSE_DELAY_MIN_MS = 100;
    constexpr int NAV_MAP_PULSE_DELAY_SPREAD_MS = 2000;
    constexpr unsigned MOUSE_LEFT_BUTTON = 0x1;
    // How far the cursor must move after a press to start a drag, in x and y together.
    constexpr int DRAG_START_PIXELS = 4;
    // How long the player marker and the target stay shown or hidden.
    constexpr float BLINK_SECONDS = 1.0f;
} // namespace

namespace
{
    const float NAV_MAP_MILLI = 0.001f;
    // How much a star grows with its pulse, in map units.
    const float NAV_MAP_PULSE_SWING = 1000.0f;
    // The changing colour channels of a star go from the base up by this many steps.
    const float NAV_MAP_PULSE_LEVELS = 64.0f;
    const int NAV_MAP_PULSE_BASE = 191;

    const float NAV_MAP_FULL_TURN = 360.0f;

    // The cursor picks a marker within its size times this.
    const float NAV_MAP_PICK_MARGIN = 1.0499999523162842f;
    // Stars have a larger radius for the cursor.
    const float NAV_MAP_SYSTEM_PICK_SCALE = 1.5f;
    const float NAV_MAP_RAY_OFFSET_X = 0.0024999999441206455f;
    const float NAV_MAP_RAY_OFFSET_Y = 0.0010000000474974513f;
    // The offset of the map in the window, added to its corners before they are projected.
    const float NAV_MAP_SCREEN_RECT_OFFSET_X = 0.005f;
    const float NAV_MAP_SCREEN_RECT_OFFSET_Y = 0.048f;
    // The object tools close when the cursor is farther away than this (squared).
    const float NAV_MAP_TOOLS_CLOSE_DIST2 = 0.004999999888241291f;
    // How far a tool tip appears below the cursor.
    const float NAV_MAP_HOVER_DROP = 0.029999999329447746f;
    const float NAV_MAP_SYSTEM_MESH_SCALE = 1.2000000476837158f;
    const float NAV_MAP_MESH_SCALE = 60.0f;
    const float NAV_MAP_ITEM_DEPTH = -0.54999995231628418f;
    const float NAV_MAP_NO_BEST_PATH_SECONDS = 8.0f;

    const char NAV_MAP_SPACE_OBJECTS_DIR[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\";
    const char NAV_MAP_SPACE_OBJECTS_MAT[] =
        "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\spaceobjects.mat";

    // The colour channels that NavMapStarTint names stay full, the others take level.
    void ApplyStarTint(NavMapItem* item, unsigned char level, unsigned char alpha)
    {
        const unsigned char full = 0xff;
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
            // NAV_MAP_STAR_TINT_GREY
            break;
        }
        item->Mesh.SetColor(tint);
    }

    // Gives the item another mesh, or none when the file does not exist.
    void NavMapReloadItemMesh(NavMapItem* item, const char* name)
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

    // While the tip stays the same, it does not follow the cursor.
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
    }

    // key tells apart objects with the same name.
    void ShowNameTip(int nameIDs, const void* key)
    {
        ToolTipHoverInfo record;
        ToolTipHoverInit(&record);
        record.IDsAlt = nameIDs;
        record.IDs = (int)reinterpret_cast<intptr_t>(key);
        NavMapPlaceHoverAtCursor(&record);
        if (record.IDsAlt != 0)
            NavMapSubmitHover(&record);
    }

    // Only a member without an affiliation gets a tip.
    void ShowGroupMemberTip(int rep)
    {
        ToolTipHoverInfo record;
        ToolTipHoverInit(&record);
        unsigned affiliation = 0;
        if (Reputation::Vibe::GetAffiliation(rep, affiliation, false) == VIBE_RESULT_OK &&
            affiliation != NO_AFFILIATION)
            return;
        FmtStr name;
        FmtStr pilotName;
        const wchar_t* display = nullptr;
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

void CNNNavMap::BeginViewFade(NavMapView view)
{
    m_ViewSwitch = true;
    m_Transition = true;
    m_TransitionView = view;
    m_TransitionTime = 0.0f;
    m_TransitionDuration = g_NavMapSettings.ViewSwitchSeconds;
}

bool NavMapFindDockingObject(const Universe::ISystem& system, unsigned baseID, Vector* outPos)
{
    Universe::SystemObject object;
    const unsigned count = (unsigned)system.GetObjectCount();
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

namespace
{
    // Zero when no mission has created the base.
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
    const Universe::ISystem* const system = Universe::GetSystem(systemID);
    if (system == nullptr)
        *out = {0.0f, 0.0f, 0.0f};
    else if (!NavMapFindDockingObject(*system, baseID, out))
        *out = MissionBasePosition(baseID);
    return out;
}

// Solars created by a mission are not cached.
// Retail: 0x00491e10
Vector* CNNNavMap::CachedBasePosition(Vector* out, unsigned baseID,
                                          const Universe::ISystem* system)
{
    if (m_CachedBaseID == baseID)
    {
        *out = m_CachedBasePosition;
    }
    else if (system == nullptr)
    {
        *out = {0.0f, 0.0f, 0.0f};
    }
    else if (NavMapFindDockingObject(*system, baseID, out))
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

// Retail: 0x00491be0
void CNNNavMap::PlayerMapPosition(Vector* outPos, float* outHeading, float systemScale)
{
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        *outPos = {0.0f, 0.0f, 0.0f};
        *outHeading = 0.0f;
        for (const Universe::ISystem* system = Universe::GetFirstSystem(); system != nullptr;
             system = Universe::GetNextSystem())
        {
            if (system->GetID() != GetPlayerStarSystemID())
                continue;
            const NavMapSettings& settings = g_NavMapSettings;
            const Vector* const pos = system->GetPos();
            const float z = pos->y * settings.UniverseMarkerScale - settings.UniverseOffset;
            *outPos = {pos->x * settings.UniverseMarkerScale - settings.UniverseOffset, 0.0f,
                       z + settings.UniverseLift};
            return;
        }
        return;
    }

    const float* const lastPos = GetPlayerLastPosition();
    *outPos = {lastPos[0], lastPos[1], lastPos[2]};
    *outHeading = 0.0f;

    if (IsPlayerDocked())
    {
        const Universe::IBase* const base = Universe::GetBase(GetPlayerBaseID());
        if (base != nullptr)
        {
            const Universe::ISystem* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            Vector pos;
            const Vector* const result = CachedBasePosition(&pos, base->NicknameID, system);
            *outPos = *result;
        }
    }
    else
    {
        // The direction in which the ship points on the map, from 0 to 360 degrees.
        const float* const orientation = GetPlayerLastOrientation();
        *outHeading = -HUDVectorAngle(orientation[2], orientation[8]) * NAV_MAP_RAD_TO_DEG;
        if (*outHeading < 0.0f)
            *outHeading += NAV_MAP_FULL_TURN;
    }

    *outPos *= systemScale;
}

// Retail: 0x004a1710
void CNNNavMap::AnimateItems()
{
    const float dt = (float)GetClientFrameTimeCapped();

    if (g_NavMapSettings.StarHighlightMoves)
        m_PulseTimer -= dt;
    if (m_PulseTimer <= 0.0f)
    {
        const int delay =
            rand() * NAV_MAP_PULSE_DELAY_SPREAD_MS / (RAND_MAX + 1) + NAV_MAP_PULSE_DELAY_MIN_MS;
        const int itemCount = (int)m_Items.size();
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

        // From 0 to 1 and back to 0.
        const float phase = item->PulsePhase;
        const float wave = 2.0f * (phase < 0.5f ? phase : 1.0f - phase);
        item->Size = item->RestSize + NAV_MAP_PULSE_SWING * wave;

        const int level = (int)(wave * NAV_MAP_PULSE_LEVELS);
        int alpha = 0xff;
        if (m_PulseIndex == index && level * 4 < alpha)
            alpha = level * 4;
        ApplyStarTint(item, (unsigned char)(level + NAV_MAP_PULSE_BASE), (unsigned char)alpha);
    }
}

namespace
{
    bool IsNearOrigin(const Vector& pos)
    {
        const float NEAR_ORIGIN = 128.0f;
        return fabsf(pos.x) < NEAR_ORIGIN && fabsf(pos.y) < NEAR_ORIGIN &&
               fabsf(pos.z) < NEAR_ORIGIN;
    }
} // namespace

std::vector<NavMapGroupMember> g_NavMapGroupPositions;

// Retail: 0x0048d8a0
void NavMapSetGroupPositions(const void* data, unsigned int size)
{
    g_NavMapGroupPositions.clear();

    // The count comes from the server, so the size of the data limits it.
    if (size < sizeof(int))
        return;
    int count = 0;
    memcpy(&count, data, sizeof(count));
    const unsigned int maxCount =
        (unsigned int)((size - sizeof(int)) / sizeof(NavMapGroupMember));
    if (count > 0 && (unsigned int)count > maxCount)
        count = (int)maxCount;
    const NavMapGroupMember* record = reinterpret_cast<const NavMapGroupMember*>(
        static_cast<const unsigned char*>(data) + sizeof(int));
    for (int index = 0; index < count; ++index, ++record)
    {
        NavMapGroupMember member;
        if (record->BaseID != 0)
        {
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

        if (IsNearOrigin(record->Pos))
            continue;

        member.Pos = record->Pos;
        member.BaseID = 0;
        member.SystemID = record->SystemID;
        member.RepID = record->RepID;
        g_NavMapGroupPositions.push_back(member);
    }
}

// Retail: 0x004a21f0
int CNNNavMap::GroupMemberAt(const Vector* mapPos)
{
    if (SinglePlayer())
        return NO_GROUP_MEMBER;
    const int count = (int)g_NavMapGroupPositions.size();

    double half = m_ZoomScale * 0.5;
    if (half < 1.0)
        half = 1.0;
    const double radius = m_ShipMarkerSize / half * NAV_MAP_PICK_MARGIN;
    const float radius2 = (float)(radius * radius);

    for (int index = 0; index < count; ++index)
    {
        const NavMapGroupMember& member = g_NavMapGroupPositions[(size_t)index];
        if (member.SystemID != m_CurrentSystem->GetID())
            continue;
        const double dx = (double)mapPos->x - member.Pos.x;
        const double dy = (double)mapPos->y - member.Pos.y;
        const double dz = (double)mapPos->z - member.Pos.z;
        if (dx * dx + dz * dz + dy * dy <= radius2)
            return member.RepID;
    }
    return NO_GROUP_MEMBER;
}

// Retail: 0x004a1b50
const Universe::IZone* NavMapZoneAt(const Universe::ISystem* system, const Vector* pos,
                                    bool named, bool info, bool showAll)
{
    ISpatialPartition* const tree = system->GetZoneTree();
    if (tree == nullptr)
        return nullptr;

    Geometry::Sphere query;
    query.center = {pos->x, pos->y, pos->z};
    query.radius = 0.1f;
    SpatialQueryResult result;
    if (SpatialFill(tree, &query, &result) == 0)
        return nullptr;

    const Universe::IZone* best = nullptr;
    float bestRadius = 1.0e20f;
    Vector point = {pos->x, pos->y, pos->z};
    for (unsigned index = 0; index < result.Count; ++index)
    {
        const Universe::IZone* const zone =
            static_cast<const Universe::IZone*>(result.Items[index]);
        if (named && zone->GetName() == 0)
            continue;
        if (info && zone->GetIDsInfo() == 0)
            continue;
        if (!showAll)
        {
            const unsigned char visitFlags = GetPlayerVisitFlags(zone->GetID());
            const unsigned char visit = (unsigned char)(visitFlags | zone->GetVisit());
            if ((visit & VISIT_SHOWN) == 0)
                continue;
            if (info && (visit & VISIT_ZONE_INFO) == 0)
                continue;
        }
        if (!zone->InZoneXZ(point, 0.0f))
            continue;
        const float radius = zone->GetRadius();
        if (radius < bestRadius)
        {
            bestRadius = radius;
            best = zone;
        }
    }
    return best;
}

// The result can become a waypoint, so the order and the rounding of the calculation stay as they
// are.
// Retail: 0x00492410
bool CNNNavMap::MapPointUnderCursor(Vector* outMapPos)
{
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    const float screenX = (float)mouseX;
    const float screenY = (float)mouseY;
    if (!ContainsCursor(mouseX, mouseY))
        return false;

    if (m_ViewMode == NAV_MAP_VIEW_SYSTEM || m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
    {
        Vector ray;
        AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
        const double k = NAV_MAP_PLANE_DEPTH / ray.z;
        const double rayX = ray.x * k;
        const double rayY = ray.y * k;
        const float v = (float)(-(rayY / (m_MapSize.y * 0.5)));
        outMapPos->x = (float)(rayX / (m_MapSize.x * 0.5) * m_MapExtentX);
        outMapPos->y = 0.0f;
        outMapPos->z = v * m_MapExtentZ;
        return true;
    }
    if (m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
        return false;

    // The point of the ray in the zoomed map, minus the pan.
    Vector ray;
    AsCamera(&m_Camera)->Unproject(&ray, screenX, screenY);
    const double k = NAV_MAP_PLANE_DEPTH / ray.z;
    const double rayX = ray.x * k;
    const float rayY = (float)(ray.y * k);
    const double u = rayX / (m_MapSize.x * 0.5) * 0.5 + 0.5;
    const double v = -1.0 / (m_MapSize.y * 0.5) * rayY * 0.5 + 0.5;
    const double invZoom = 1.0 / m_ZoomScale;
    const float zoomedX = (float)(m_MapSize.x * invZoom);
    const float zoomedY = (float)(m_MapSize.y * invZoom);
    const float fracX = (float)(u * zoomedX);
    const float halfZoomedY = zoomedY * 0.5f;
    const double localX = fracX - zoomedX * 0.5;
    const float localY = (float)(v * zoomedY - halfZoomedY);
    const double pannedX = localX - m_PanOffset.x;
    const double pannedY = (double)localY + m_PanOffset.y;
    const float halfY = m_MapSize.y * 0.5f;
    const float sumX = (float)(m_MapSize.x * 0.5 + pannedX);
    const double sumY = halfY + pannedY;
    const double fracY = sumY / m_MapSize.y;
    outMapPos->x = (float)(((double)sumX / m_MapSize.x * 2.0 - 1.0) * m_MapExtentX);
    outMapPos->y = 0.0f;
    outMapPos->z = (float)((fracY * 2.0 - 1.0) * m_MapExtentZ);
    return true;
}

// Retail: 0x0049e890
bool CNNNavMap::CursorRayPoint(Vector* outPoint)
{
    int mouseX = 0;
    int mouseY = 0;
    GetClientSoftwareCursor(&mouseX, &mouseY, nullptr);
    const float screenX = (float)mouseX;
    const float screenY = (float)mouseY;
    if (!ContainsCursor(mouseX, mouseY))
        return false;

    // The depth of this window, in its own coordinates. The offset puts the tools at the tip of the
    // cursor.
    Vector ray;
    AsCamera(Win3DGetCamera())->Unproject(&ray, screenX, screenY);
    const Vector origin = Offset + Placement.translation;
    const float k = origin.z / ray.z;
    *outPoint = {ray.x * k + NAV_MAP_RAY_OFFSET_X - origin.x,
                 ray.y * k - NAV_MAP_RAY_OFFSET_Y - origin.y, 0.0f};
    return true;
}

// With skipWaypoints the object under a waypoint or best-path marker is found.
// Retail: 0x00496d40
NavMapItem* CNNNavMap::ItemAt(const Vector* mapPos, bool skipWaypoints)
{
    for (NavMapItem* const item : m_Items)
    {
        if (skipWaypoints && (item->Kind == NAV_MAP_ITEM_WAYPOINT || item->Kind == NAV_MAP_ITEM_BEST_PATH))
            continue;
        if (!item->Shown)
            continue;

        const double dx = (double)mapPos->x - item->Position.x;
        const double dz = (double)mapPos->z - item->Position.z;
        const double dist2 = dz * dz + dx * dx;

        // Player, waypoint and best-path markers shrink with the zoom like their meshes, the others
        // follow m_SystemScale.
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

// Retail: 0x004a0800
bool CNNNavMap::ResolveBestPathWaypoint(int index, Vector* outPos, unsigned* outSystem)
{
    const unsigned hash = BestPathWaypointHash(index);
    if (hash == m_CachedWaypointHash)
    {
        *outPos = m_CachedWaypointPos;
        *outSystem = m_CachedWaypointSystem;
        return true;
    }

    const FmtStr::Val* token = BestPathGetWaypoint(index)->Marker.GetHead();
    bool systemKnown = false;
    for (; token != nullptr; token = token->Next)
    {
        const unsigned short tag = token->TypeTag;
        if (tag == FmtStr::TAG_SYSTEM)
        {
            *outSystem = token->Value;
            systemKnown = true;
            continue;
        }
        if (tag == FmtStr::TAG_NAV_MARKER)
        {
            const FmtStr::NavMarker* const marker = token->Marker;
            *outSystem = marker->SystemID;
            *outPos = marker->Position;
            m_CachedWaypointPos = marker->Position;
            m_CachedWaypointSystem = *outSystem;
            m_CachedWaypointHash = hash;
            return true;
        }
        if (tag != FmtStr::TAG_BASE)
            continue;

        // The object that docks with the base. With a system token before it, the search starts at
        // that system and goes on in the systems after it.
        const unsigned baseID = token->Value;
        const Universe::ISystem* system = Universe::GetFirstSystem();
        if (systemKnown)
            system = Universe::GetSystem(*outSystem);
        while (system != nullptr)
        {
            Universe::SystemObject object;
            const unsigned count = (unsigned)system->GetObjectCount();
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
    const int waypointCount = GetPlayerWaypointCount();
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
        const PlayerWaypointRecord* const record = GetPlayerWaypoint(index);
        if (record == nullptr || record->SystemID != m_CurrentSystem->GetID())
        {
            item->Shown = false;
            continue;
        }

        // Only the first and the last waypoint show their number.
        int number = record->AutoID;
        if (index > 0 && index < waypointCount - 1)
            number = 0;
        item->Shown = true;
        item->Ordinal = record->AutoID;
        const Vector pos = record->Pos * m_SystemScale;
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
    static_assert(WAYPOINT_SLOTS >= MAX_BEST_PATH_WAYPOINTS);
    const int pathCount = BestPathGetWaypointCount();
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
        // A stop is numbered, has no number or is not listed.
        const BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        const unsigned recordKind = waypoint->ObjectiveState & OBJECTIVE_STATE_MASK;
        if (recordKind == OBJECTIVE_STATE_NUMBERED)
            item->Variant = nextNumber++;
        else if (recordKind == OBJECTIVE_STATE_NO_NUMBER)
            item->Variant = 0;
        else
            item->Variant = NavMapItem::UNLISTED_STOP;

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
        const Vector scaled = pos * m_SystemScale;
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

    if (g_NavMapEvents.RouteChanged)
    {
        RefreshObjectives();
        RefreshMissionInfo();
    }

    if (GetPlayerWaypointCount() == m_LastWaypointCount)
        return moved;

    m_LastWaypointCount = GetPlayerWaypointCount();
    RefreshWaypointButtons();
    return moved;
}

void CNNNavMap::ClampPlayerMarker(NavMapItem* item)
{
    const bool wasClamped = m_ItemClamped;
    m_ItemClamped = false;
    if (item->Position.x > g_NavMapSettings.PlayerMarkerLimit)
    {
        item->Position.x = g_NavMapSettings.PlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 0.0f;
    }
    if (item->Position.x < -g_NavMapSettings.PlayerMarkerLimit)
    {
        item->Position.x = -g_NavMapSettings.PlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 180.0f;
    }
    if (item->Position.z > g_NavMapSettings.PlayerMarkerLimit)
    {
        item->Position.z = g_NavMapSettings.PlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 270.0f;
    }
    if (item->Position.z < -g_NavMapSettings.PlayerMarkerLimit)
    {
        item->Position.z = -g_NavMapSettings.PlayerMarkerLimit;
        m_ItemClamped = true;
        item->Heading = 90.0f;
    }
    if (wasClamped != m_ItemClamped)
    {
        if (m_ItemClamped)
            NavMapReloadItemMesh(item, "NAV_offscreenarrow");
        else
            NavMapReloadItemMesh(item, "NNM_SM_INFO_POSITION");
    }
}

// Retail: 0x00496600
void CNNNavMap::PlaceItems()
{
    IEngine* const engine = DALib::g_Engine;
    for (NavMapItem* const item : m_Items)
    {
        const NavMapItemKind kind = item->Kind;
        const int type = item->Type;
        if ((kind == NAV_MAP_ITEM_SOLAR || kind == NAV_MAP_ITEM_UNUSED) && (m_SolarTypeMask & (unsigned)type) == 0)
            continue;

        if (kind == NAV_MAP_ITEM_PLAYER)
        {
            ClampPlayerMarker(item);
        }
        else
        {
            // The other markers stay on the map.
            if (item->Position.x > m_MapExtentX)
                item->Position.x = m_MapExtentX;
            if (-m_MapExtentX > item->Position.x)
                item->Position.x = -m_MapExtentX;
            if (item->Position.z > m_MapExtentZ)
                item->Position.z = m_MapExtentZ;
            if (-m_MapExtentZ > item->Position.z)
                item->Position.z = -m_MapExtentZ;
        }

        float size = item->Size;
        if (kind == NAV_MAP_ITEM_PLAYER || kind == NAV_MAP_ITEM_WAYPOINT || kind == NAV_MAP_ITEM_BEST_PATH)
            size = MarkerSize(size, m_Transition && !m_ViewSwitch);
        else
            size *= m_SystemScale;
        float meshScale =
            size / (2.0f * m_MapExtentZ) * m_MapSize.x * m_ZoomScale * NAV_MAP_MESH_SCALE;
        if ((type & OBJ_SUN) != 0)
            meshScale *= NAV_MAP_SYSTEM_MESH_SCALE;

        const float radians = item->Heading * DEGREES_TO_RADIANS_FLOAT;
        const float cosValue = cosf(radians);
        const float sinValue = sinf(radians);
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

namespace
{
    unsigned char NavMapPaletteAlpha()
    {
        return g_NNPaletteCyan.a;
    }

    unsigned char NavMapFadeAlpha(float ease)
    {
        return (unsigned char)((1.0f - ease) * (float)NavMapPaletteAlpha());
    }
} // namespace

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
    const Vector moved = ray - m_ClickRayPos;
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
    if (!m_ZoomOnRequestedPos)
        return;

    const Vector mapPos = m_RequestedPos * m_SystemScale;
    m_ClickU = (mapPos.x + m_MapExtentX) / (2.0f * m_MapExtentX);
    m_ClickV = (mapPos.z + m_MapExtentZ) / (2.0f * m_MapExtentZ);
    ZoomToClick();
}

void CNNNavMap::OpenPendingSystem()
{
    const Universe::ISystem* const pending = m_PendingSystem;
    if (pending == m_CurrentSystem && (m_ViewMode == NAV_MAP_VIEW_SYSTEM_ZOOMED || m_ViewMode == NAV_MAP_VIEW_SYSTEM))
    {
        m_PendingSystem = nullptr;
    }
    else if (m_ViewMode != NAV_MAP_VIEW_SYSTEM && m_ViewMode != NAV_MAP_VIEW_SYSTEM_ZOOMED)
    {
        for (const NavMapItem* const item : m_Items)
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

// Retail: 0x00494920
void CNNNavMap::Update()
{
    CWin3D::Update();
    CButtonMover::Update();
    SyncSidePanels();

    // The button leads to the player's own system, so it is hidden while that is open.
    const unsigned shownSystem = m_CurrentSystem->GetID();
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
    const float frameTime = (float)GetClientFrameTimeCapped();

    UpdateHoverTip();

    if (UpdateDrag())
        rebuild = true;

    UpdateScreenRect();

    if (UpdateMarkers())
        rebuild = true;

    UpdateBlink();

    if (m_Transition && !UpdateTransition(frameTime, &rebuild))
        return;

    UpdateTimers();

    // A solar destroyed while the map is open loses its marker at once.
    if (m_DestroyedSolarCount != GetDestroyedSolarCount())
    {
        m_DestroyedSolarCount = GetDestroyedSolarCount();
        rebuild = true;
    }

    if (rebuild)
        PlaceItems();
}

// A marker comes before a group member and a group member before a zone.
void CNNNavMap::UpdateHoverTip()
{
    if (NNToolTipWasFedThisFrame() || IsMapCovered())
        return;
    Vector mapPos;
    if (!MapPointUnderCursor(&mapPos))
        return;
    const NavMapItem* const item = ItemAt(&mapPos, false);
    if (item != nullptr)
    {
        ShowNameTip(item->StridName, item);
        return;
    }
    if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        return;
    const int rep = GroupMemberAt(&mapPos);
    if (rep != NO_GROUP_MEMBER)
    {
        ShowGroupMemberTip(rep);
        return;
    }

    const float invScale = 1.0f / m_SystemScale;
    const Vector pos = mapPos * invScale;
    const Universe::IZone* const zone =
        NavMapZoneAt(m_CurrentSystem, &pos, true, false, m_DebugShowAll);
    if (zone != nullptr)
        ShowNameTip(zone->GetName(), zone);
}

bool CNNNavMap::UpdateDrag()
{
    // The map moves with the cursor. Returns true when it has moved.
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
    const double moveX = (mouseX - m_DragMouseX) * 2.0 / m_ScreenRectSize.x;
    const double moveY = (m_DragMouseY - mouseY) * 2.0 / m_ScreenRectSize.y;
    const float panScale = m_MapSize.x / (2.0f * m_ZoomScale);
    const float panX = (float)(moveX * panScale);
    m_PanOffset.x += panX;
    m_PanOffset.y = (float)(moveY * panScale + m_PanOffset.y);

    const float halfX = m_MapSize.x * g_NavMapSettings.ZoomedPanLimit;
    const float halfY = m_MapSize.y * g_NavMapSettings.ZoomedPanLimit;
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

void CNNNavMap::UpdateScreenRect()
{
    // The camera of the map takes the pixels of the map as its viewport and the rest from the
    // camera of the window.
    CSpaceCamera* const sceneCamera = Win3DGetCamera();
    const Vector end = m_MapOrigin + m_MapSize;
    const Vector topLeft = {NAV_MAP_SCREEN_RECT_OFFSET_X + m_MapOrigin.x,
                            NAV_MAP_SCREEN_RECT_OFFSET_Y + end.y, -1.25f};
    AsCamera(sceneCamera)->Project(&m_ScreenRectMin.x, &m_ScreenRectMin.y, &m_ScreenRectMin.z,
                                   &topLeft);
    m_ScreenRectMin.x = floorf(m_ScreenRectMin.x);
    m_ScreenRectMin.y = floorf(m_ScreenRectMin.y);
    const Vector bottomRight = {NAV_MAP_SCREEN_RECT_OFFSET_X + end.x,
                                NAV_MAP_SCREEN_RECT_OFFSET_Y + m_MapOrigin.y, -1.25f};
    Vector rectEnd;
    AsCamera(sceneCamera)->Project(&rectEnd.x, &rectEnd.y, &rectEnd.z, &bottomRight);
    rectEnd.x = floorf(rectEnd.x);
    rectEnd.y = floorf(rectEnd.y);
    m_ScreenRectSize = rectEnd - m_ScreenRectMin;
    const int viewport[4] = {(int)m_ScreenRectMin.x, (int)m_ScreenRectMin.y, (int)rectEnd.x,
                             (int)rectEnd.y};
    m_Camera.ZNear = sceneCamera->ZNear;
    m_Camera.ZFar = sceneCamera->ZFar;
    m_Camera.SetHalfFovX(sceneCamera->HalfFovXDeg);
    m_Camera.SetViewport(viewport);
}

// Returns true when a marker has moved.
bool CNNNavMap::UpdateMarkers()
{
    bool moved = false;
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE)
    {
        if (m_PlayerItem != nullptr)
        {
            Vector pos;
            float heading = 0.0f;
            PlayerMapPosition(&pos, &heading, m_SystemScale);
            if (pos.x != m_PlayerItem->Position.x || pos.y != m_PlayerItem->Position.y ||
                pos.z != m_PlayerItem->Position.z || m_PlayerItem->Heading != heading)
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
    const NavMapView view = m_TransitionView;
    m_TransitionTime = m_TransitionDuration;
    m_Transition = false;
    if (view == NAV_MAP_VIEW_UNIVERSE)
    {
        m_ViewSwitch = false;
        if (m_ViewMode == NAV_MAP_VIEW_UNIVERSE)
        {
            TintTexts(NavMapPaletteAlpha(), false);
            RefreshMissionInfo();
            return false;
        }
        // From a system to the universe, which now fades in.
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
        // From the universe into a system, which now fades in.
        EnterSystemView();
        RefreshSystemName();
        BeginViewFade(NAV_MAP_VIEW_SYSTEM);
        return false;
    }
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

// False when a view switch has ended a fade; Update then stops for this frame.
bool CNNNavMap::UpdateTransition(float frameTime, bool* rebuild)
{
    m_TransitionTime += frameTime;
    if (m_TransitionTime >= m_TransitionDuration && !FinishTransition())
        return false;

    // From 0 to 1, slow at both ends.
    const float ease = 0.5f - 0.5f * cosf(m_TransitionTime / m_TransitionDuration * PI_FLOAT);
    m_TransitionEase = ease;
    if (m_ViewSwitch)
    {
        // A view switch fades the texts out and then in again.
        if (m_TransitionView == m_ViewMode)
            m_TransitionEase = 1.0f - ease;
        TintTexts(NavMapFadeAlpha(m_TransitionEase), true);
    }
    else
    {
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

void CNNNavMap::UpdateTimers()
{
    if (g_NavMapEvents.NoBestPath)
    {
        g_NavMapEvents.NoBestPath = false;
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

    {
        const double poll = GetClientFrameTimeCapped() + m_GroupPollTimer;
        m_GroupPollTimer = (float)poll;
        if (poll > g_NavMapSettings.GroupPollSeconds)
        {
            m_GroupPollTimer = (float)(poll - g_NavMapSettings.GroupPollSeconds);
            if (!SinglePlayer())
            {
                unsigned zero = 0;
                g_Server->RequestGroupPositions(GetPlayerConnectionID(),
                                                reinterpret_cast<unsigned char*>(&zero), sizeof(zero));
            }
        }
    }
}

