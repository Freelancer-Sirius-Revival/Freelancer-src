// CHUDTargetableObjects' cursor picking: the camera-ray pick, the object under the cursor,
// the ray target and the pickable / hostile contact nearest the cursor. The class is declared
// in HUDTargetableObjects.h.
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
    // FindPickableNearCursor's best distance before the first ring, and the distance a ring
    // must be under to be picked.
    constexpr float NO_PICKABLE_DISTANCE = 1.0e20f;
    constexpr float PICKABLE_RING_RANGE = 11000.0f;

    // A hostile fighter's bracket circle is widened by this squared screen fraction for the
    // hostile pick.
    constexpr float HOSTILE_PICK_SLACK_SQ = 0.003f;
} // namespace

// Helpers local to this file.
namespace
{
    // The length of CameraRayPick's ray ([Targeting] mouse_pick_distance).
    float s_PickRayLength = 1.0e7f;

    const DecompExtended::Key PICK_KEYS[] = {
        DecompExtended::Float("Targeting", "mouse_pick_distance", &s_PickRayLength, 1.0e7f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Length of the ray under the mouse cursor that picks an object in "
                            "space. "
                            "In multiplayer this gives the player objects picked with the mouse at "
                            "a longer range; servers that forbid it need their own check.")
            .Range(1.0, 1.0e9),
    };

    DecompExtended::Registration s_PickKeysRegistration(PICK_KEYS);

    // The bracket test of PickUnderCursor and FindPickableNearCursor: the edges are computed in
    // double, and each edge fails when unordered.
    bool CursorInBracket(Vector const& screen, float radius, int cursorX, int cursorY)
    {
        double const mouseX = (double)cursorX;
        double const mouseY = (double)cursorY;
        if (!(mouseX >= (double)screen.x - (double)radius))
            return false;
        if (!(mouseX <= (double)radius + (double)screen.x))
            return false;
        if (!(mouseY >= (double)screen.y - (double)radius))
            return false;
        if (!(mouseY <= (double)radius + (double)screen.y))
            return false;
        return true;
    }
} // namespace

// Keep the first eligible hit's root object together with the struck part's instance.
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

    // The first hit that is not ignore (itself or through its root), not a shield part, and --
    // with skipCloaked -- not on a ship whose cloak percentage is at least 1.0 (NaN keeps the
    // hit).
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

        // INVALID_INSTANCE_INDEX (an unmapped part) falls back to the object's own instance.
        long instance = hit.Object->PartToInst(hit.PartID);
        if (instance == INVALID_INSTANCE_INDEX)
            instance = hit.Object->GetIndex();

        // The camera position is fetched again; the distance is summed z, y, x.
        result.Object = GetRoot(hit.Object);
        result.Instance = instance;
        Vector const* const cameraPos = camera->GetPosition();
        result.Point = hit.Point;
        double const dx = (double)hit.Point.x - (double)cameraPos->x;
        double const dy = (double)hit.Point.y - (double)cameraPos->y;
        double const dz = (double)hit.Point.z - (double)cameraPos->z;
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

    // Stretched to s_PickRayLength; the length sums y, z, x.
    double const length = std::sqrt((double)direction.y * direction.y +
                                    (double)direction.z * direction.z +
                                    (double)direction.x * direction.x);
    double const scale = (double)s_PickRayLength / length;
    direction.x = (float)((double)direction.x * scale);
    direction.y = (float)((double)direction.y * scale);
    direction.z = (float)((double)direction.z * scale);

    const Vector* const from = camera->GetPosition();
    Vector to;
    to.x = direction.x + from->x;
    to.y = direction.y + from->y;
    to.z = direction.z + from->z;
    CameraRayPickTo(out, camera, &to, ignore, skipCloaked);
    return out;
}

// Resolve edge arrows before screen brackets and ray hits. A quiet pick leaves
// waypoint selection to the button release.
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

    // The cursor on a waypoint marker -- the record itself, or a contact standing for it.
    HUDContactRecord const* const hover = g_HUDHoverRecord;
    if (hover == &m_WaypointRecord || (hover != nullptr && hover->IsWaypoint != 0))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        CHUD_Waypoint::SelectPlayerWaypoint(0);
        return true;
    }
    if (hover == &m_BestPathRecord || (hover != nullptr && hover->IsBestPath != 0))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        CHUD_Waypoint::SelectBestPath(0);
        return true;
    }

    // Rebuild the contacts, then the nav waypoint's bracket, else the best-path waypoint's, under
    // the cursor.
    RebuildContacts();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    HUDContactRecord const* record = nullptr;
    if (m_WaypointRecord.OnScreen != 0 &&
        CursorInBracket(m_WaypointRecord.Screen, m_WaypointRecord.ScreenRadius, cursorX, cursorY))
    {
        record = &m_WaypointRecord;
    }
    else if (m_BestPathRecord.OnScreen != 0 &&
             CursorInBracket(m_BestPathRecord.Screen, m_BestPathRecord.ScreenRadius, cursorX,
                             cursorY))
    {
        record = &m_BestPathRecord;
    }

    // The waypoint wins unless a bracketed contact is there too whose bracket is not larger (only
    // an ordered m_HotScreenRadius > record->ScreenRadius keeps the waypoint). The result is "not
    // quiet".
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

    // The bracketed contact; a solar with a known parent picks the parent's id.
    if (m_HotIndex >= 0)
    {
        IObjRW* const hot =
            WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
        if (hot != nullptr)
        {
            m_PickID = hot->GetID();
            m_PickSubObjID = SUBOBJ_ID_NONE;
            CObject const* const hotObject = hot->Cobject();
            if (hotObject == nullptr ||
                !IsObjectClass(hotObject, CObject::CLASS_SOLAR))
                return m_PickID != 0;

            CSolar const* const solar = static_cast<CSolar const*>(hotObject);
            if (!solar->GetParentNickname().IsEmpty())
            {
                CClientGameobj* const parent =
                    ClientObjDB_FindObject(solar->GetParentNickname().ID, (int)ClientGameobjKind::SOLAR);
                if (parent != nullptr)
                    m_PickID = static_cast<IObjRW*>(parent)->GetID();
            }
            return m_PickID != 0;
        }
    }

    // The camera ray from the cursor, past the player's ship and over fully cloaked ships.
    ICamera* const camera = GetClientSoundListenerObject();
    CameraRayHit hit;
    CameraRayPick(&hit, camera, (float)cursorX, (float)cursorY,
                  playerShip, true);
    PickRayTarget(&hit, &m_PickID, &m_PickSubObjID);

    // The squared distance a hostile contact has to beat. With a ray pick it is FLT_MAX squared,
    // which overflows to +inf as a float. With the nearest pickable object it is that object's
    // squared distance from the camera, summed z, x, y. With neither it is quiet's value (1 or 0)
    // read as float bits: the smallest denormal or +0.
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
            double const dx = (double)nearPos.x - (double)cameraPos->x;
            double const dy = (double)nearPos.y - (double)cameraPos->y;
            double const dz = (double)nearPos.z - (double)cameraPos->z;
            hostileLimitSq = (float)(dz * dz + dx * dx + dy * dy);
        }
    }

    // A hostile contact under the cursor takes over when it is nearer the camera (summed z, y, x;
    // only an ordered <).
    IObjRW* const hostile = FindHostileContactNearCursor();
    if (hostile == nullptr)
        return m_PickID != 0;

    Vector const* const cameraPos = camera->GetPosition();
    Vector const& hostilePos = hostile->GetPosition();
    double const dx = (double)hostilePos.x - (double)cameraPos->x;
    double const dy = (double)hostilePos.y - (double)cameraPos->y;
    double const dz = (double)hostilePos.z - (double)cameraPos->z;
    if (dz * dz + dy * dy + dx * dx < (double)hostileLimitSq)
    {
        m_PickID = hostile->GetID();
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              __FILE__, __LINE__,
              "Used Hostile Pick Assistance!");
    }
    return m_PickID != 0;
}

// The parent solar can supply the object ID while the struck object supplies the sub-target.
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

    // With a radar range under g_DefaultRadarRange (ordered <), the object's surface -- its
    // centre's distance from the ship (the offset rounded to floats first; summed y, z, x) less
    // its radius, taken absolute -- must lie within it (only an ordered > is out of range).
    float range = g_DefaultRadarRange;
    if (m_Scanner != nullptr)
        range = m_Scanner->GetRadarRange();
    bool outOfRange = false;
    if (range < g_DefaultRadarRange)
    {
        Vector center;
        float const radius = object->GetPhysicalRadiusR(center);
        Vector offset;
        offset.x = center.x - playerShip->GetPosition().x;
        offset.y = center.y - playerShip->GetPosition().y;
        offset.z = center.z - playerShip->GetPosition().z;
        double const length = std::sqrt((double)offset.y * offset.y +
                                        (double)offset.z * offset.z +
                                        (double)offset.x * offset.x);
        if (std::fabs(length - (double)radius) > (double)range)
            outOfRange = true;
    }

    // In range, the object's id -- at once for a moon, planet or sun, otherwise only within 45
    // of its radii (summed z, y, x; ordered <). Non-targetable objects and asteroids are never
    // picked.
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
                double const dx = (double)center.x -
                                  (double)playerShip->GetPosition().x;
                double const dy = (double)center.y -
                                  (double)playerShip->GetPosition().y;
                double const dz = (double)center.z -
                                  (double)playerShip->GetPosition().z;
                double const ratio =
                    std::sqrt(dz * dz + dy * dy + dx * dx) / (double)radius;
                if (ratio < RAY_PICK_MAX_RADII)
                    *outID = simple->GetID();
            }
        }
    }

    // The sub-object only for an equipped object (CLASS_EQ_OBJ) in range.
    CObject* const equipped = hit->Object;
    if (equipped == nullptr)
        return;
    if (!IsObjectClass(equipped, CObject::CLASS_EQ_OBJ))
        return;
    if (outOfRange)
        return;

    // A solar with a known parent picks the parent, whole.
    if (IsObjectClass(equipped, CObject::CLASS_SOLAR))
    {
        CSolar const* const solar = static_cast<CSolar const*>(equipped);
        if (!solar->GetParentNickname().IsEmpty())
        {
            CClientGameobj* const parent =
                ClientObjDB_FindObject(solar->GetParentNickname().ID, (int)ClientGameobjKind::SOLAR);
            if (parent != nullptr)
            {
                *outID = static_cast<IObjRW*>(parent)->GetID();
                *outSubObjID = SUBOBJ_ID_NONE;
            }
        }
    }

    // Then the hit instance's sub-object, with the root reported as none. This overwrites the
    // parent's SUBOBJ_ID_NONE above too.
    *outSubObjID = static_cast<CEqObj const*>(equipped)->InstToSubobjID(hit->Instance);
    if (*outSubObjID == SUBOBJ_ID_ROOT)
        *outSubObjID = SUBOBJ_ID_NONE;
}

// Allow a double-sized bracket for trade lane rings and choose the closest to the player.
// Retail: 0x004ee100
CClientGameobj* CHUDTargetableObjects::FindPickableNearCursor()
{
    // Bucket 2 of the client ObjDB.
    CClientGameobj* best = nullptr;
    float bestDistance = NO_PICKABLE_DISTANCE;
    int const kind = (int)ClientGameobjKind::SOLAR;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        // A simple that is a trade lane ring.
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

        // The doubled bracket (rounded to float) holds the cursor.
        screenRadius = screenRadius + screenRadius;
        int cursorX = 0;
        int cursorY = 0;
        int cursorZ = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
        if (!CursorInBracket(screen, screenRadius, cursorX, cursorY))
            continue;

        // The nearest (ordered <).
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = gameobj;
        }
    }

    // Only under PICKABLE_RING_RANGE (ordered <).
    if (bestDistance < PICKABLE_RING_RANGE)
        return best;
    return nullptr;
}

// Choose the hostile fighter closest to the player among the enlarged cursor hits.
// Retail: 0x004f1c20
IObjRW* CHUDTargetableObjects::FindHostileContactNearCursor()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return nullptr;

    // GetClientSoundListenerObject's result is not used. The cursor as a fraction of the
    // surface from its centre: (mouse - size * 0.5) / size, the half size and the fraction
    // rounded to float.
    IObjRW* best = nullptr;
    float bestDistance = FLT_MAX;
    GetClientSoundListenerObject();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const width = (double)(int)g_RenderSurfaceWidth;
    double const height = (double)(int)g_RenderSurfaceHeight;
    float const halfWidth = (float)(width * 0.5);
    float const cursorFracX =
        (float)(((double)cursorX - (double)halfWidth) / width);
    float const halfHeight = (float)(height * 0.5);
    float const cursorFracY =
        (float)(((double)cursorY - (double)halfHeight) / height);

    // The scan list and the contact vector walked by one index.
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        IObjRW* const object =
            WatchedObject(m_ScanEntries->GetEntries()[index]);
        if (object == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (record.OnScreen == 0)
            continue;
        if ((record.TypeFlags & OBJ_FIGHTER) == 0)
            continue;
        // Hostile only.
        if (GetAttitudeClass(player, object) != ATTITUDE_HOSTILE)
            continue;

        // The contact's circle, in the same units and widened by 0.003, holds the cursor (NaN
        // fails).
        double const dx = (double)cursorFracX -
                          ((double)record.Screen.x - (double)halfWidth) / width;
        double const dy = (double)cursorFracY -
                          ((double)record.Screen.y - (double)halfHeight) / height;
        double const r = (double)record.ScreenRadius / width;
        if (!(r * r + (double)HOSTILE_PICK_SLACK_SQ > dy * dy + dx * dx))
            continue;

        // The nearest (ordered <).
        if (record.Distance < bestDistance)
        {
            best = object;
            bestDistance = record.Distance;
        }
    }
    return best;
}
