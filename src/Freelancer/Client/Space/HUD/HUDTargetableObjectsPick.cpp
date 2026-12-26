// Which object is under the mouse.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"
#include "Common/Hierarchy.h"
#include "Common/Solar.h"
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
#include "Math/VectorX87.h"
#include "HUDTargetableObjectsInternal.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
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

bool CursorInBracket(const Vector& screen, float radius, int cursorX, int cursorY)
{
    return cursorX >= (double)screen.x - radius && cursorX <= (double)screen.x + radius &&
           cursorY >= (double)screen.y - radius && cursorY <= (double)screen.y + radius;
}

// The object of the hit is the whole ship or station, the instance is the part.
// Retail: 0x0051ddd0
CameraRayHit* CameraRayPickTo(CameraRayHit* out, const ICamera* camera, const Vector* to,
                               const CObject* ignore, bool skipCloaked)
{
    CameraRayHit result;
    result.Object = nullptr;
    result.Instance = INVALID_INSTANCE_INDEX;
    result.Point = {0.0f, 0.0f, 0.0f};
    result.Distance = 0.0f;

    const Vector* const from = camera->GetPosition();
    const unsigned systemID = StarSysGetActiveSystemID();
    const int MAX_RAY_HITS = 8;
    PhySys::RayHit hits[MAX_RAY_HITS];
    const int hitCount = PhySys::FindRayCollisions(systemID, *from, *to, hits, MAX_RAY_HITS);

    for (int index = 0; index < hitCount; ++index)
    {
        const PhySys::RayHit& hit = hits[index];
        if (hit.Object == ignore)
            continue;
        const CObject* const hitRoot = GetRoot(hit.Object);
        if (hitRoot == ignore)
            continue;
        if (hit.Object->IsShieldPart(hit.PartID))
            continue;
        if (skipCloaked && hitRoot != nullptr &&
            IsObjectClass(hitRoot, CObject::CLASS_SHIP) &&
            static_cast<const CEqObj*>(hitRoot)->GetCloakPercentage() >= FULLY_CLOAKED_PERCENTAGE)
        {
            continue;
        }

        // A part without an instance counts as the whole object.
        long instance = hit.Object->PartToInst(hit.PartID);
        if (instance == INVALID_INSTANCE_INDEX)
            instance = hit.Object->GetIndex();

        result.Object = GetRoot(hit.Object);
        result.Instance = instance;
        result.Point = hit.Point;
        result.Distance = (float)LengthX87(hit.Point - *camera->GetPosition());
        break;
    }

    *out = result;
    return out;
}

// Retail: 0x0051dd20
CameraRayHit* CameraRayPick(CameraRayHit* out, ICamera* camera, float screenX, float screenY,
                             const CObject* ignore, bool skipCloaked)
{
    Vector direction;
    camera->Unproject(&direction, screenX, screenY);

    const double scale = s_PickRayLength / LengthX87(direction);
    direction.x = (float)(direction.x * scale);
    direction.y = (float)(direction.y * scale);
    direction.z = (float)(direction.z * scale);

    const Vector to = direction + *camera->GetPosition();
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
    const CObject* const playerShip = CObjectOfObjRW(player);
    if (playerShip == nullptr)
        return false;
    if (!IsObjectClass(playerShip, CObject::CLASS_SHIP))
        return false;

    switch (m_HoveredArrow)
    {
    case HoveredArrow::CONTACT:
        m_PickID = m_HoveredObjectID;
        return true;
    case HoveredArrow::WAYPOINT:
        if (quiet)
            return false;
        CHUD_Waypoint::SelectPlayerWaypoint(0);
        return true;
    case HoveredArrow::BEST_PATH:
        if (quiet)
            return false;
        CHUD_Waypoint::SelectBestPath(0);
        return true;
    case HoveredArrow::NONE:
        break;
    }

    RebuildContacts();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    const HUDContactRecord* record = nullptr;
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

    // A hostile fighter near the mouse wins when it is closer to the camera than the object under
    // the mouse or the ring near it, or when there is neither.
    float hostileLimitSq = FLT_MAX;
    if (m_PickID != 0)
    {
        hostileLimitSq = hit.Distance * hit.Distance;
    }
    else if (const CClientGameobj* const nearGameobj = FindPickableNearCursor())
    {
        const IObjRW* const nearObject = nearGameobj;
        m_PickID = nearObject->GetID();
        hostileLimitSq = (float)LengthSquaredX87(nearObject->GetPosition() - *camera->GetPosition());
    }

    const IObjRW* const hostile = FindHostileContactNearCursor();
    if (hostile == nullptr)
        return m_PickID != 0;

    if (LengthSquaredX87(hostile->GetPosition() - *camera->GetPosition()) < hostileLimitSq)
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
    const IObjRW* const hot = WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
    if (hot == nullptr)
        return false;
    m_PickID = hot->GetID();
    m_PickSubObjID = SUBOBJ_ID_NONE;
    const CObject* const hotObject = hot->Cobject();
    if (hotObject != nullptr && IsObjectClass(hotObject, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<const CSolar*>(hotObject));
        if (parent != nullptr)
            m_PickID = static_cast<IObjRW*>(parent)->GetID();
    }
    return true;
}

// A part of a station gives the id of the station and the part that was hit.
// Retail: 0x004edeb0
void CHUDTargetableObjects::PickRayTarget(const CameraRayHit* hit, unsigned* outID,
                                         unsigned short* outSubObjID)
{
    *outID = 0;
    *outSubObjID = SUBOBJ_ID_NONE;

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    const CObject* const playerShip = CObjectOfObjRW(player);
    if (playerShip == nullptr)
        return;
    if (!IsObjectClass(playerShip, CObject::CLASS_SHIP))
        return;

    const CObject* const object = hit->Object;
    if (object == nullptr)
        return;
    if (!IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;
    const CSimple* const simple = static_cast<const CSimple*>(object);

    float range = g_DefaultRadarRange;
    if (m_Scanner != nullptr)
        range = m_Scanner->GetRadarRange();
    bool outOfRange = false;
    if (range < g_DefaultRadarRange)
    {
        Vector center;
        const float radius = object->GetPhysicalRadiusR(center);
        if (std::fabs(LengthX87(center - playerShip->GetPosition()) - radius) > range)
            outOfRange = true;
    }

    // Moons, planets and suns can be picked at any distance.
    if (!outOfRange)
    {
        const unsigned type = simple->GetType();
        if ((type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) == 0)
        {
            if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
            {
                *outID = simple->GetID();
            }
            else
            {
                Vector center;
                const float radius = object->GetPhysicalRadiusR(center);
                if (LengthX87(center - playerShip->GetPosition()) / radius < RAY_PICK_MAX_RADII)
                    *outID = simple->GetID();
            }
        }
    }

    const CObject* const equipped = hit->Object;
    if (equipped == nullptr)
        return;
    if (!IsObjectClass(equipped, CObject::CLASS_EQ_OBJ))
        return;
    if (outOfRange)
        return;

    if (IsObjectClass(equipped, CObject::CLASS_SOLAR))
    {
        CClientGameobj* const parent = ParentSolarObject(static_cast<const CSolar*>(equipped));
        if (parent != nullptr)
        {
            *outID = static_cast<IObjRW*>(parent)->GetID();
            *outSubObjID = SUBOBJ_ID_NONE;
        }
    }

    // Hits on the hull have no part.
    *outSubObjID = static_cast<const CEqObj*>(equipped)->InstToSubobjID(hit->Instance);
    if (*outSubObjID == SUBOBJ_ID_ROOT)
        *outSubObjID = SUBOBJ_ID_NONE;
}

// The brackets count twice as large. The ring closest to the player wins.
// Retail: 0x004ee100
CClientGameobj* CHUDTargetableObjects::FindPickableNearCursor()
{
    CClientGameobj* best = nullptr;
    float bestDistance = NO_PICKABLE_DISTANCE;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(ClientGameobjKind::SOLAR); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        const IObjRW* const object = gameobj;
        const CObject* const target = object->Cobject();
        if (target == nullptr)
            continue;
        if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
            continue;
        if ((static_cast<const CSimple*>(target)->GetType() & OBJ_TRADELANE_RING) == 0)
            continue;

        const Vector center = object->GetCenterOfMass();
        Vector partCenter;
        const float radius = object->Cobject()->GetPhysicalRadiusR(partCenter);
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
    const IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return nullptr;

    IObjRW* best = nullptr;
    float bestDistance = FLT_MAX;
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    const double width = (int)g_RenderSurfaceWidth;
    const double height = (int)g_RenderSurfaceHeight;
    const float halfWidth = (float)(width * 0.5);
    const float cursorFracX = (float)((cursorX - halfWidth) / width);
    const float halfHeight = (float)(height * 0.5);
    const float cursorFracY = (float)((cursorY - halfHeight) / height);

    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        IObjRW* const object =
            WatchedObject(m_ScanEntries->GetEntries()[index]);
        if (object == nullptr)
            continue;
        const HUDContactRecord& record = m_Contacts.data()[index];
        if (!record.OnScreen)
            continue;
        if ((record.TypeFlags & OBJ_FIGHTER) == 0)
            continue;
        if (GetAttitudeClass(player, object) != ATTITUDE_HOSTILE)
            continue;

        const double dx = cursorFracX - ((double)record.Screen.x - halfWidth) / width;
        const double dy = cursorFracY - ((double)record.Screen.y - halfHeight) / height;
        const double r = record.ScreenRadius / width;
        if (r * r + HOSTILE_PICK_SLACK_SQ <= dy * dy + dx * dx)
            continue;

        if (record.Distance < bestDistance)
        {
            best = object;
            bestDistance = record.Distance;
        }
    }
    return best;
}
