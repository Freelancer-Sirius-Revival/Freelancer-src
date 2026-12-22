// Which object is under the mouse.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"
#include "Common/Hierarchy.h"
#include "Common/Solar.h"
#include "Decomp/BitCast.h"
#include "Common/Archetype.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "Core/RenderMgr.h"
#include "HUD_Waypoint.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Space/PlayerBehavior.h"
#include "Space/Environment/StarSys.h"
#include "HUDTargetBase.h"
#include "HUDTargetableObjectsInternal.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <tuple>
#include <utility>

// Constants local to this file.
namespace
{
    // Meters. A ring farther away cannot be picked.
    constexpr float NO_PICKABLE_DISTANCE = 1.0e20f;
    constexpr float PICKABLE_RING_RANGE = 11000.0f;

    // As a square of a fraction of the screen.
    constexpr float HOSTILE_PICK_SLACK_SQ = 0.003f;
} // namespace

// Helpers local to this file.
namespace
{
    // Meters.
    float s_PickRayLength = 1.0e7f;

    const DecompExtended::Key PICK_KEYS[] = {
        DecompExtended::Float("Targeting", "mouse_pick_distance", &s_PickRayLength, 1.0e7f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Range of the mouse cursor for picking an object in space. "
                            "Multiplayer advantage: objects picked at a longer range.")
            .Range(1.0, 1.0e9),
    };

    DecompExtended::Registration s_PickKeysRegistration(PICK_KEYS);
} // namespace

bool CursorInBracket(Vector const& screen, float radius, int cursorX, int cursorY)
{
    return cursorX >= (double)screen.x - radius && cursorX <= (double)screen.x + radius &&
           cursorY >= (double)screen.y - radius && cursorY <= (double)screen.y + radius;
}

// The object of the hit is the whole ship or station, the instance is the part.
// Retail: 0x0051ddd0
CameraRayHit* CameraRayPickTo(CameraRayHit* out, ICamera* camera, Vector const* to,
                               CObject const* ignore, bool skipCloaked)
{
    CameraRayHit result;
    result.Object = nullptr;
    result.Instance = INVALID_INSTANCE_INDEX;
    result.Point = {0.0f, 0.0f, 0.0f};
    result.Distance = 0.0f;

    Vector const* const from = camera->GetPosition();
    unsigned const systemID = StarSysGetActiveSystemID();
    int const MAX_RAY_HITS = 8;
    PhySys::RayHit hits[MAX_RAY_HITS];
    int const hitCount = PhySys::FindRayCollisions(systemID, *from, *to, hits, MAX_RAY_HITS);

    for (int index = 0; index < hitCount; ++index)
    {
        PhySys::RayHit const& hit = hits[index];
        if (hit.Object == ignore)
            continue;
        CObject* const hitRoot = GetRoot(hit.Object);
        if (hitRoot == ignore)
            continue;
        if (hit.Object->IsShieldPart(hit.PartID))
            continue;
        if (skipCloaked && hitRoot != nullptr &&
            IsObjectClass(hitRoot, CObject::CLASS_SHIP) &&
            static_cast<CEqObj const*>(hitRoot)->GetCloakPercentage() >= FULLY_CLOAKED_PERCENTAGE)
        {
            continue;
        }

        // A part without an instance counts as the whole object.
        long instance = hit.Object->PartToInst(hit.PartID);
        if (instance == INVALID_INSTANCE_INDEX)
            instance = hit.Object->GetIndex();

        result.Object = GetRoot(hit.Object);
        result.Instance = instance;
        Vector const* const cameraPos = camera->GetPosition();
        result.Point = hit.Point;
        double const dx = (double)hit.Point.x - cameraPos->x;
        double const dy = (double)hit.Point.y - cameraPos->y;
        double const dz = (double)hit.Point.z - cameraPos->z;
        result.Distance = (float)std::sqrt(dz * dz + dy * dy + dx * dx);
        break;
    }

    *out = result;
    return out;
}

// Retail: 0x0051dd20
CameraRayHit* CameraRayPick(CameraRayHit* out, ICamera* camera, float screenX, float screenY,
                             CObject const* ignore, bool skipCloaked)
{
    Vector direction;
    camera->Unproject(&direction, screenX, screenY);

    double const length = std::sqrt((double)direction.y * direction.y +
                                    (double)direction.z * direction.z +
                                    (double)direction.x * direction.x);
    double const scale = s_PickRayLength / length;
    direction.x = (float)(direction.x * scale);
    direction.y = (float)(direction.y * scale);
    direction.z = (float)(direction.z * scale);

    Vector const to = direction + *camera->GetPosition();
    CameraRayPickTo(out, camera, &to, ignore, skipCloaked);
    return out;
}

// The arrows at the border come first, then the brackets, then the ray. A quiet pick selects no
// waypoint; that happens when the button is released.
// Retail: 0x004ed9f0
bool CHUDTargetableObjects::PickUnderCursor(bool quiet)
{
    m_PickSubObjID = SUBOBJ_ID_NONE;
    m_PickID = 0;

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return false;
    CObject* const playerShip = CObjectOfObjRW(player);
    if (playerShip == nullptr)
        return false;
    if (!IsObjectClass(playerShip, CObject::CLASS_SHIP))
        return false;

    if (g_HUDPickOverrideID != 0)
    {
        m_PickID = g_HUDPickOverrideID;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        return true;
    }

    // The mouse is over the arrow of a waypoint.
    HUDContactRecord const* const hover = g_HUDHoverRecord;
    if (hover == &m_WaypointRecord || (hover != nullptr && hover->IsWaypoint))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        CHUD_Waypoint::SelectPlayerWaypoint(0);
        return true;
    }
    if (hover == &m_BestPathRecord || (hover != nullptr && hover->IsBestPath))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        CHUD_Waypoint::SelectBestPath(0);
        return true;
    }

    RebuildContacts();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    HUDContactRecord const* record = nullptr;
    if (m_WaypointRecord.OnScreen &&
        CursorInBracket(m_WaypointRecord.Screen, m_WaypointRecord.ScreenRadius, cursorX, cursorY))
    {
        record = &m_WaypointRecord;
    }
    else if (m_BestPathRecord.OnScreen &&
             CursorInBracket(m_BestPathRecord.Screen, m_BestPathRecord.ScreenRadius, cursorX,
                             cursorY))
    {
        record = &m_BestPathRecord;
    }

    // A contact with a smaller bracket wins over the waypoint.
    if (record != nullptr && (m_HotIndex < 0 || m_HotScreenRadius > record->ScreenRadius))
    {
        if (record == &m_WaypointRecord)
        {
            if (!quiet)
                CHUD_Waypoint::SelectPlayerWaypoint(0);
        }
        else if (!quiet)
        {
            CHUD_Waypoint::SelectBestPath(0);
        }
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        return !quiet;
    }

    if (m_HotIndex >= 0 && PickHotContact())
        return m_PickID != 0;

    ICamera* const camera = GetClientSoundListenerObject();
    CameraRayHit hit;
    CameraRayPick(&hit, camera, (float)cursorX, (float)cursorY,
                  playerShip, true);
    PickRayTarget(&hit, &m_PickID, &m_PickSubObjID);

    // The square of the distance that a hostile fighter must beat. It always wins over an object
    // that the ray has hit. When there is neither such an object nor a ring, it never wins.
    float hostileLimitSq = 0.0f;
    if (m_PickID != 0)
    {
        hostileLimitSq = std::numeric_limits<float>::infinity();
    }
    else
    {
        unsigned const argumentDword = quiet ? 1u : 0u;
        BitCopy(hostileLimitSq, argumentDword);
        CClientGameobj* const nearGameobj = FindPickableNearCursor();
        if (nearGameobj != nullptr)
        {
            IObjRW* const nearObject = nearGameobj;
            m_PickID = nearObject->GetID();
            Vector const* const cameraPos = camera->GetPosition();
            Vector const& nearPos = nearObject->GetPosition();
            double const dx = (double)nearPos.x - cameraPos->x;
            double const dy = (double)nearPos.y - cameraPos->y;
            double const dz = (double)nearPos.z - cameraPos->z;
            hostileLimitSq = (float)(dz * dz + dx * dx + dy * dy);
        }
    }

    IObjRW* const hostile = FindHostileContactNearCursor();
    if (hostile == nullptr)
        return m_PickID != 0;

    Vector const* const cameraPos = camera->GetPosition();
    Vector const& hostilePos = hostile->GetPosition();
    double const dx = (double)hostilePos.x - cameraPos->x;
    double const dy = (double)hostilePos.y - cameraPos->y;
    double const dz = (double)hostilePos.z - cameraPos->z;
    if (dz * dz + dy * dy + dx * dx < hostileLimitSq)
    {
        m_PickID = hostile->GetID();
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "Used Hostile Pick Assistance!");
    }
    return m_PickID != 0;
}

// A part of a station counts as the station. False when the object is gone.
bool CHUDTargetableObjects::PickHotContact()
{
    IObjRW* const hot = WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
    if (hot == nullptr)
        return false;
    m_PickID = hot->GetID();
    m_PickSubObjID = SUBOBJ_ID_NONE;
    CObject const* const hotObject = hot->Cobject();
    if (hotObject != nullptr && IsObjectClass(hotObject, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<CSolar const*>(hotObject));
        if (parent != nullptr)
            m_PickID = static_cast<IObjRW*>(parent)->GetID();
    }
    return true;
}

// A part of a station gives the id of the station and the part that was hit.
// Retail: 0x004edeb0
void CHUDTargetableObjects::PickRayTarget(CameraRayHit const* hit, unsigned* outID,
                                         unsigned short* outSubObjID)
{
    *outID = 0;
    *outSubObjID = SUBOBJ_ID_NONE;

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    CObject* const playerShip = CObjectOfObjRW(player);
    if (playerShip == nullptr)
        return;
    if (!IsObjectClass(playerShip, CObject::CLASS_SHIP))
        return;

    CObject* const object = hit->Object;
    if (object == nullptr)
        return;
    if (!IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;
    CSimple const* const simple = static_cast<CSimple const*>(object);

    float range = g_DefaultRadarRange;
    if (m_Scanner != nullptr)
        range = m_Scanner->GetRadarRange();
    bool outOfRange = false;
    if (range < g_DefaultRadarRange)
    {
        Vector center;
        float const radius = object->GetPhysicalRadiusR(center);
        Vector const offset = center - playerShip->GetPosition();
        double const length = std::sqrt((double)offset.y * offset.y +
                                        (double)offset.z * offset.z +
                                        (double)offset.x * offset.x);
        if (std::fabs(length - radius) > range)
            outOfRange = true;
    }

    // Moons, planets and suns can be picked at any distance.
    if (!outOfRange)
    {
        unsigned const type = simple->GetType();
        if ((type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) == 0)
        {
            if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
            {
                *outID = simple->GetID();
            }
            else
            {
                Vector center;
                float const radius = object->GetPhysicalRadiusR(center);
                Vector const& shipPos = playerShip->GetPosition();
                double const dx = (double)center.x - shipPos.x;
                double const dy = (double)center.y - shipPos.y;
                double const dz = (double)center.z - shipPos.z;
                double const ratio = std::sqrt(dz * dz + dy * dy + dx * dx) / radius;
                if (ratio < RAY_PICK_MAX_RADII)
                    *outID = simple->GetID();
            }
        }
    }

    CObject* const equipped = hit->Object;
    if (equipped == nullptr)
        return;
    if (!IsObjectClass(equipped, CObject::CLASS_EQ_OBJ))
        return;
    if (outOfRange)
        return;

    if (IsObjectClass(equipped, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<CSolar const*>(equipped));
        if (parent != nullptr)
        {
            *outID = static_cast<IObjRW*>(parent)->GetID();
            *outSubObjID = SUBOBJ_ID_NONE;
        }
    }

    // Hits on the hull have no part.
    *outSubObjID = static_cast<CEqObj const*>(equipped)->InstToSubobjID(hit->Instance);
    if (*outSubObjID == SUBOBJ_ID_ROOT)
        *outSubObjID = SUBOBJ_ID_NONE;
}

// The brackets count twice as large. The ring closest to the player wins.
// Retail: 0x004ee100
CClientGameobj* CHUDTargetableObjects::FindPickableNearCursor()
{
    CClientGameobj* best = nullptr;
    float bestDistance = NO_PICKABLE_DISTANCE;
    ClientGameobjKind const kind = ClientGameobjKind::SOLAR;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        IObjRW* const object = gameobj;
        CObject const* const target = object->Cobject();
        if (target == nullptr)
            continue;
        if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
            continue;
        if ((static_cast<CSimple const*>(target)->GetType() & OBJ_TRADELANE_RING) == 0)
            continue;

        Vector const center = object->GetCenterOfMass();
        Vector partCenter;
        float const radius = object->Cobject()->GetPhysicalRadiusR(partCenter);
        Vector screen;
        float screenRadius = 0.0f;
        float distance = 0.0f;
        if (!ProjectContact(&center, radius, &screen, &screenRadius, &distance))
            continue;

        screenRadius = screenRadius + screenRadius;
        int cursorX = 0;
        int cursorY = 0;
        int cursorZ = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
        if (!CursorInBracket(screen, screenRadius, cursorX, cursorY))
            continue;

        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = gameobj;
        }
    }

    if (bestDistance < PICKABLE_RING_RANGE)
        return best;
    return nullptr;
}

// The closest hostile fighter near the mouse.
// Retail: 0x004f1c20
IObjRW* CHUDTargetableObjects::FindHostileContactNearCursor()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return nullptr;

    IObjRW* best = nullptr;
    float bestDistance = FLT_MAX;
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const width = (int)g_RenderSurfaceWidth;
    double const height = (int)g_RenderSurfaceHeight;
    float const halfWidth = (float)(width * 0.5);
    float const cursorFracX = (float)((cursorX - halfWidth) / width);
    float const halfHeight = (float)(height * 0.5);
    float const cursorFracY = (float)((cursorY - halfHeight) / height);

    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        IObjRW* const object =
            WatchedObject(m_ScanEntries->GetEntries()[index]);
        if (object == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (!record.OnScreen)
            continue;
        if ((record.TypeFlags & OBJ_FIGHTER) == 0)
            continue;
        if (GetAttitudeClass(player, object) != ATTITUDE_HOSTILE)
            continue;

        double const dx = cursorFracX - ((double)record.Screen.x - halfWidth) / width;
        double const dy = cursorFracY - ((double)record.Screen.y - halfHeight) / height;
        double const r = record.ScreenRadius / width;
        if (!(r * r + HOSTILE_PICK_SLACK_SQ > dy * dy + dx * dx))
            continue;

        if (record.Distance < bestDistance)
        {
            best = object;
            bestDistance = record.Distance;
        }
    }
    return best;
}
