// CGameCamera and CHUDCamera: the two intermediate camera classes between the base camera and
// the concrete in-flight cameras.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp.

#include "GameCam.h"
#include "Decomp/BitCast.h"
#include "Common/Geometry.h"

#include "Core/Player.h"
#include "Space/Effects/CliLauncher.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Space/CockpitLoad.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/DecompExtended.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "Space/HUD/HUD.h"
#include "Space/HUD/HUDTarget.h"
#include "Space/HUD/HUD_Core.h"
#include "Space/HUD/HUDTargetableObjects.h"
#include "Common/Mouse.h"
#include "Common/Audio/SoundConfig.h"
#include "Space/Effects/JumpEffect.h"
#include "Interface/KeyMap.h"
#include "NeuroNet/NNModal.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Letterbox.h"
#include "Common/Graphics/OpenGL.h"
#include "Interface/Win3D.h"
#include "NeuroNet/NNArrivalText.h"
#include "Common/Fonts/IDsStrings.h"
#include "Decomp/DecompStrings.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cstddef>
#include <math.h>
#include <memory>
#include <string.h>
#include <windows.h>

#include <stdlib.h>
#include <set>
#include <stdio.h>

const float GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG = 35.0f;

namespace
{
    // A change of the summed keys longer than this restarts the ramp; a sum shorter than the root
    // of STEER_IDLE_LENGTH_SQUARED is no steering.
    constexpr double STEER_CHANGE_RESET_LENGTH = 0.5;
    constexpr double STEER_IDLE_LENGTH_SQUARED = 0.01;

    constexpr int KEY_STATE_DOWN = 0x8000;

    // Steering towards the target with Shift held: scale = SHIFT_STEER_GAIN * (1 - dot^exponent),
    // at least SHIFT_STEER_MIN_SCALE and at most 1.
    constexpr double SHIFT_STEER_GAIN = 1.5;
    constexpr double SHIFT_STEER_MIN_SCALE = 0.1;

    // The shake stops below this amplitude.
    constexpr float SHAKE_CUTOFF = 1.0e-4f;

    constexpr float RAND_UNIT = 1.0f / 32768.0f;

    // Radius of the sphere around the player whose zones the arrival caption names.
    constexpr float NAMED_ZONE_QUERY_RADIUS = 1.0f;

    constexpr float VISIT_SCAN_INTERVAL_SECONDS = 1.0f;
} // namespace

namespace
{
    // The six halves of the keyboard steering: 1 or -1 while the key is down, else 0.
    float s_HUDKeySteerPosX = 0.0f; // USER_X_ROTATE
    float s_HUDKeySteerNegX = 0.0f; // USER_X_UNROTATE
    float s_HUDKeySteerPosY = 0.0f; // USER_Y_ROTATE
    float s_HUDKeySteerNegY = 0.0f; // USER_Y_UNROTATE
    float s_HUDKeySteerPosZ = 0.0f; // USER_Z_ROTATE
    float s_HUDKeySteerNegZ = 0.0f; // USER_Z_UNROTATE
    // The fire key is down, and it has changed since the last update.
    bool s_HUDFireHeld = false;
    bool s_HUDFireChanged = false;

    // Grows by s_HUDSteerRampRate per second to 1 while a steering key is held; 0 after a change of
    // the keys.
    float s_HUDSteerRamp = 0.0f;
    float s_HUDSteerRampRate = 2.0f;
    float s_HUDShiftSteerExponent = 2.0f;

    // The amplitude of the cockpit shake in radians, and its decay per update.
    float s_CameraShakeAmount = 0.0f;
    float s_CameraShakeDecay = 0.001f;

    // [Camera] screen_shake and the amplitudes after a hit on the hull and on the shield.
    bool s_ScreenShake = true;
    float s_HullHitShake = 0.02f;
    float s_ShieldHitShake = 0.005f;

    // Whether holding the fire key also fires the missile launchers.
    bool s_HeldFireLaunchesMissiles = false;

    const DecompExtended::Key GAME_CAMERA_KEYS[] = {
        DecompExtended::Bool("Camera", "screen_shake", &s_ScreenShake, true,
                           DecompExtended::SIDE_CLIENT,
                           "Hull hits, shield hits and jumps shake the camera; off, nothing "
                           "does. Multiplayer advantage when off: a steady camera under fire."),
        DecompExtended::Float("Camera", "hull_hit_shake", &s_HullHitShake, 0.02f,
                            DecompExtended::SIDE_CLIENT, "radians",
                            "Initial camera shake after a hull hit. "
                            "The amplitude drops by 0.001 per frame.")
            .AtLeast(0.0),
        DecompExtended::Float("Camera", "shield_hit_shake", &s_ShieldHitShake, 0.005f,
                            DecompExtended::SIDE_CLIENT, "radians",
                            "Minimum camera shake amplitude after a shield hit.")
            .AtLeast(0.0),
        DecompExtended::Bool("Controls", "held_fire_launches_missiles", &s_HeldFireLaunchesMissiles,
                           false, DecompExtended::SIDE_CLIENT,
                           "Holding the fire key also fires the active missile launchers every "
                           "frame; off, only the guns. Multiplayer advantage: missiles fired "
                           "every frame."),
    };

    DecompExtended::Registration s_GameCameraKeysRegistration(GAME_CAMERA_KEYS);
} // namespace

// Retail: 0x0051b2f0
CGameCamera::CGameCamera()
    : m_BaseHalfFovXDeg(GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG)
    , m_LastPosition{0.0f, 0.0f, 0.0f}
    , m_Velocity{0.0f, 0.0f, 0.0f}
    , m_Flags(0)
{
}

// Retail: 0x0051b3b0
const char* GameCameraGetName()
{
    return "GameCamera";
}

// Retail: 0x0051cac0
const char* HUDCameraGetName()
{
    return "HUDCamera";
}

// Measure velocity from successive camera positions. A zero time step still updates the position.
// Retail: 0x0051b650
void CGameCamera::Update(float deltaSeconds)
{
    if (deltaSeconds != 0.0f)
        m_Velocity = (WorldXform.translation - m_LastPosition) * (1.0f / deltaSeconds);

    m_LastPosition = WorldXform.translation;
}

// Advance the letterbox before clearing and applying the viewport.
// Retail: 0x0051b4b0
void CGameCamera::BeginFrame()
{
    CSpaceCamera* const space = SpaceCameraOf(this);
    const float deltaSeconds = (float)GetClientFrameTimeCapped();
    UpdateLetterbox(space, deltaSeconds);

    if ((m_Flags & (GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH)) != 0)
        Clear();

    Win3DSetViewport(AsCamera(space), __FILE__, __LINE__);
    Win3DApplyCamera(AsCamera(space));
}

// Keep the bars black when clearing a letterboxed view to a nonblack colour.
// Retail: 0x0051b500
void CGameCamera::Clear()
{
    unsigned clearBits = 0;
    bool barsBlackened = false;
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;

    if ((m_Flags & GAME_CAMERA_CLEAR_COLOUR) != 0)
    {
        red = (float)m_ClearColor[0] / 255.0f;
        green = (float)m_ClearColor[1] / 255.0f;
        blue = (float)m_ClearColor[2] / 255.0f;

        // With a letterbox and a colour that is not black, the whole surface is cleared black first
        // and the colour goes into the viewport of the camera.
        if (IsLetterboxVisible() &&
            (m_ClearColor[0] != 0 || m_ClearColor[1] != 0 || m_ClearColor[2] != 0))
        {
            barsBlackened = true;
            Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        }
        else
        {
            Win3DSetPipelineClearColor(red, green, blue, 1.0f);
        }
        clearBits = WIN3D_CLEAR_COLOUR;
    }

    if ((m_Flags & GAME_CAMERA_CLEAR_DEPTH) != 0)
        clearBits = clearBits | WIN3D_CLEAR_DEPTH;

    if (clearBits == 0)
        return;

    Win3DSetViewport(nullptr, __FILE__, __LINE__);
    ClearWin3DBuffers(clearBits);

    if ((m_Flags & GAME_CAMERA_CLEAR_COLOUR) != 0 && barsBlackened)
    {
        Win3DSetViewport(AsCamera(SpaceCameraOf(this)), __FILE__, __LINE__);
        Win3DSetPipelineClearColor(red, green, blue, 1.0f);
        ClearWin3DBuffers(WIN3D_CLEAR_COLOUR);
    }
}

// Retail: 0x0051b700
void CGameCamera::GetVelocity(Vector* outVelocity)
{
    *outVelocity = m_Velocity;
}

// Retail: 0x005172f0
bool CHUDCamera::IsFinished()
{
    return WatchedObject(m_Watched) == nullptr;
}

void CGameCamera::SetClearColor(const unsigned char* rgb)
{
    m_ClearColor[0] = rgb[0];
    m_ClearColor[1] = rgb[1];
    m_ClearColor[2] = rgb[2];
}

IObjRW* GameCameraGetTarget(const CGameCamera* cam)
{
    return WatchedObject(cam->GetWatched());
}

CEqObj* GameCameraShipOf(IObjRW* object)
{
    CBase* const base = static_cast<IObjInspectImpl*>(object);
    if (base == nullptr)
        return nullptr;
    CEqObj* const eqObj = static_cast<CEqObj*>(base->Cobject());
    if (eqObj == nullptr || !IsObjectClass(eqObj, CObject::CLASS_SHIP))
        return nullptr;
    return eqObj;
}

CEqObj* GameCameraWatchedShip(const CGameCamera* cam)
{
    return GameCameraShipOf(GameCameraGetTarget(cam));
}

// Retail: 0x0051b450
bool CGameCamera::Activate(int const* viewRect4)
{
    CSpaceCamera::SetViewport(viewRect4);

    // Virtual: a CHUDCamera also passes the rectangle to every HUD element.
    ApplyViewport(viewRect4);

    return true;
}

// Retail: 0x0051b490
void CGameCamera::ApplyViewport(int const* viewRect4)
{
    // The viewport no longer has the bars, so the letterbox must set them again.
    CSpaceCamera::SetViewportEx(viewRect4, 0);
    ForgetLetterboxCamera();
}

// Retail: 0x0051cbb0
void CHUDCamera::Attach(IObjRW* object)
{
    BaseWatcher& watched = this->m_Watched;
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;
    if (target != watched.Target())
        watched.Set(target);

    // The HUD shows the object only when it is a ship.
    IObjRW* hudTarget = nullptr;
    IObjRW* const held = WatchedObject(watched);
    if (held != nullptr && static_cast<CClientGameobj*>(held)->GetManagerKind() == ClientGameobjKind::SHIP)
        hudTarget = held;
    HUDElementListSetTarget(hudTarget);
}

// Retail: 0x0051cb90
void CHUDCamera::ApplyViewport(int const* viewRect4)
{
    CGameCamera::ApplyViewport(viewRect4);
    HUDElementListSetViewport(viewRect4);
}

// Register cockpit input before the base activation forwards the viewport to the HUD.
// Retail: 0x0051cad0
bool CHUDCamera::Activate(int const* viewRect4)
{
    SetCockpitResourceStringLoading(true);
    RegisterAcceleratorGroup("IDR_COCKPIT");

    static const unsigned COCKPIT_EVENTS[] = {USER_RADIO, USER_X_ROTATE, USER_X_UNROTATE, USER_Y_ROTATE, USER_Y_UNROTATE,
                                               USER_Z_ROTATE, USER_Z_UNROTATE, USER_FIRE_WEAPONS, USER_TURN_SHIP};
    for (unsigned index = 0; index < _countof(COCKPIT_EVENTS); ++index)
        RegisterEvent(COCKPIT_EVENTS[index]);

    return CGameCamera::Activate(viewRect4);
}

// Retail: 0x0051cb70
void CHUDCamera::Deactivate()
{
    UnregisterAcceleratorGroup("IDR_COCKPIT");
    SetCockpitResourceStringLoading(false);
}

// Retail: 0x0051b0b0
void CHUDCamera::DerivedDeactivate()
{
    UnregisterAllEvents();
    // Qualified: the plain call would reach the Deactivate of the derived camera, which calls this.
    CHUDCamera::Deactivate();
}

// Retail: 0x0051daa0
void CHUDCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    if (WatchedObject(m_Watched) == nullptr)
        return;

    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_HUD) == 0)
        return;

    CSpaceCamera* const space = SpaceCameraOf(this);
    Win3DApplyCamera(AsCamera(space));
    const float deltaSeconds = (float)GetClientFrameTimeCapped();
    HUDElementListRender(space, deltaSeconds);
}

// Steering and fire events update state for the next frame. Only radio can return true.
// Retail: 0x0051d7f0
bool CHUDCamera::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
        return false;

    // Only USER_RADIO sets ID.
    SpaceCommand record;
    memset(&record, 0, sizeof(record));

    switch (msgID)
    {
    case USER_RADIO:
        if (g_HUDTargetPanel != nullptr)
            g_HUDTargetPanel->HailFromRadioKey();
        record.ID = (int)msgID;
        break;
    case USER_X_ROTATE:
        s_HUDKeySteerPosX = HUDCommandRecord()->KeyDown ? 1.0f : 0.0f;
        break;
    case USER_X_UNROTATE:
        s_HUDKeySteerNegX = HUDCommandRecord()->KeyDown ? -1.0f : 0.0f;
        break;
    case USER_Y_ROTATE:
        s_HUDKeySteerPosY = HUDCommandRecord()->KeyDown ? 1.0f : 0.0f;
        break;
    case USER_Y_UNROTATE:
        s_HUDKeySteerNegY = HUDCommandRecord()->KeyDown ? -1.0f : 0.0f;
        break;
    case USER_Z_ROTATE:
        s_HUDKeySteerPosZ = HUDCommandRecord()->KeyDown ? 1.0f : 0.0f;
        break;
    case USER_Z_UNROTATE:
        s_HUDKeySteerNegZ = HUDCommandRecord()->KeyDown ? -1.0f : 0.0f;
        break;
    case USER_FIRE_WEAPONS:
        if (!MouseIsArrowCursor())
        {
            s_HUDFireHeld = HUDCommandRecord()->KeyDown;
            s_HUDFireChanged = true;
        }
        break;
    case USER_TURN_SHIP:
        ToggleMouseFlightLock();
        break;
    default:
        return false;
    }

    if (record.ID == 0)
        return false;

    // Null before the camera is attached to the player's ship and after that ship is removed; the
    // command is then not sent.
    CClientGameobj* ship = nullptr;
    CClientGameobj* const object = static_cast<CClientGameobj*>(WatchedObject(m_Watched));
    if (object != nullptr && object->GetManagerKind() == ClientGameobjKind::SHIP)
        ship = object;
    if (ship == nullptr)
        return false;

    static_cast<CClientEquippedObj*>(ship)->ShipHandleEquipUpdate(&record);
    return true;
}

namespace
{
    // Seconds since the last scan for visits.
    float s_HUDVisitScanClock = 0.0f;

    const float SOLAR_VISIT_RADIUS_SCALE = 7.0f;
    const float SOLAR_VISIT_MIN_RANGE = 10000.0f;
    const float SOLAR_VISIT_SHORT_RANGE = 7000.0f;
    const float SOLAR_QUERY_RADIUS = 20000.0f;
    const float ZONE_QUERY_RADIUS = 7500.0f;

    // [ArrivalText] show_zone_names and zone_names_caps, and the named zones and the system of the
    // last check.
    bool s_ShowZoneNames = true;
    bool s_ZoneNamesCaps = true;
    std::set<unsigned> s_NamedZonesInside;
    unsigned s_NamedZonesSystem = 0;

    const DecompExtended::Key ZONE_NAME_KEYS[] = {
        DecompExtended::Bool("ArrivalText", "show_zone_names", &s_ShowZoneNames, true,
                           DecompExtended::SIDE_CLIENT,
                           "Show 'Entering <zone>' or 'Leaving <zone>' "
                           "for named zones such as nebulae and asteroid "
                           "fields. The client checks once per second."),
        DecompExtended::Bool("ArrivalText", "zone_names_caps", &s_ZoneNamesCaps, true,
                           DecompExtended::SIDE_CLIENT,
                           "The show_zone_names captions are in capitals, as the system arrival "
                           "caption is."),
    };

    DecompExtended::Registration s_ZoneNameKeysRegistration(ZONE_NAME_KEYS);

    // Shows a caption; format has one %s for the name of the zone.
    void ShowZoneCaption(DecompStrings::Text const& format, int nameIDs)
    {
        wchar_t name[0x80];
        GetIDsStringWWithRawFallback((unsigned)nameIDs, name, _countof(name));
        wchar_t text[0x100];
        _snwprintf(text, _countof(text) - 1, DecompStrings::Get(format), name);
        text[_countof(text) - 1] = L'\0';
        if (s_ZoneNamesCaps)
            CharUpperW(text);
        NNArrivalTextShowText(text);
    }

    // Shows a caption for each named zone the player has entered or left since the last check. The
    // first check in a system shows nothing.
    void AnnounceNamedZoneChanges(Vector const& playerPos)
    {
        unsigned const systemID = GetPlayerStarSystemID();
        Universe::ISystem const* const system = Universe::GetSystem(systemID);
        if (system == nullptr || system->GetZoneTree() == nullptr)
            return;

        Geometry::Sphere query;
        query.center = playerPos;
        query.radius = NAMED_ZONE_QUERY_RADIUS;
        SpatialQueryResult result;
        result.Capacity = _countof(result.Items);
        result.Count = 0;
        std::set<unsigned> inside;
        if (SpatialFill(system->GetZoneTree(), &query, &result) != 0)
        {
            for (unsigned index = 0; index < result.Count; ++index)
            {
                Universe::IZone const* const zone =
                    static_cast<Universe::IZone const*>(result.Items[index]);
                if (zone->GetName() != 0 && zone->InZone(playerPos, 0.0f))
                    inside.insert(zone->GetID());
            }
        }

        bool const announce = (systemID == s_NamedZonesSystem);
        s_NamedZonesSystem = systemID;
        if (announce)
        {
            for (unsigned const zoneID : s_NamedZonesInside)
            {
                Universe::IZone const* const zone = Universe::GetZone(zoneID);
                if (inside.count(zoneID) == 0 && zone != nullptr)
                    ShowZoneCaption(DecompStrings::ZONE_LEAVING, zone->GetName());
            }
            for (unsigned const zoneID : inside)
            {
                Universe::IZone const* const zone = Universe::GetZone(zoneID);
                if (s_NamedZonesInside.count(zoneID) == 0 && zone != nullptr)
                    ShowZoneCaption(DecompStrings::ZONE_ENTERING, zone->GetName());
            }
        }
        s_NamedZonesInside.swap(inside);
    }

    void DiscoverNearbySolars(Vector const& playerPos)
    {
        ISpatialPartition* const bucket =
            GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        Geometry::Sphere query;
        query.center = playerPos;
        query.radius = SOLAR_QUERY_RADIUS;
        SpatialQueryResult result;
        result.Capacity = _countof(result.Items);
        result.Count = 0;
        if (bucket == nullptr || SpatialFill(bucket, &query, &result) == 0)
            return;

        for (unsigned index = 0; index < result.Count; ++index)
        {
            CClientGameobj* const entry = static_cast<CClientGameobj*>(result.Items[index]);
            CObject const* const obj = entry->Cobject();
            CSolar const* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
            const unsigned char visit = solar->GetVisitValue();

            if ((visit & (VISIT_SHOWN | VISIT_UNKNOWABLE)) != 0)
                continue;

            // The range starts at the surface of the solar.
            Vector const offset = solar->GetPosition() - playerPos;
            double const sumSq = (double)offset.y * offset.y + (double)offset.z * offset.z +
                                 (double)offset.x * offset.x;
            const float radius = solar->GetRadius();
            const double gap = sqrt(sumSq) - radius;

            double range = (double)radius * SOLAR_VISIT_RADIUS_SCALE;
            if (range < SOLAR_VISIT_MIN_RANGE)
                range = SOLAR_VISIT_MIN_RANGE;
            if ((visit & VISIT_SHORT_RANGE) != 0)
                range = SOLAR_VISIT_SHORT_RANGE;

            if (gap < range)
            {
                bool const isNew = (GetPlayerVisitFlags(solar->GetID()) & VISIT_SHOWN) == 0;
                SetPlayerVisitFlags(solar->GetID(), (unsigned char)(visit | VISIT_SHOWN), true);
                if (isNew && solar->GetType() == OBJ_JUMP_HOLE)
                    AnnounceJumpHoleDiscovery();
            }
        }
    }

    void DiscoverNearbyZones(Vector const& playerPos)
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        ISpatialPartition* const zones = system->GetZoneTree();
        if (zones == nullptr)
            return;

        Geometry::Sphere query;
        query.center = playerPos;
        query.radius = ZONE_QUERY_RADIUS;
        SpatialQueryResult result;
        result.Capacity = _countof(result.Items);
        result.Count = 0;
        if (SpatialFill(zones, &query, &result) == 0)
            return;

        for (unsigned index = 0; index < result.Count; ++index)
        {
            Universe::IZone const* const zone =
                static_cast<Universe::IZone const*>(result.Items[index]);
            const unsigned char visit = zone->GetVisit();
            if ((visit & (VISIT_SHOWN | VISIT_UNKNOWABLE)) != 0)
                continue;
            if (!zone->InZone(playerPos, ZONE_QUERY_RADIUS))
                continue;
            unsigned char const flags = visit | VISIT_ZONE | VISIT_SHOWN | VISIT_ZONE_INFO;
            SetPlayerVisitFlags(zone->GetID(), flags, true);
        }
    }

    void DiscoverNearbyFactions(IObjRW* player, Vector const& playerPos)
    {
        CEqObj* const playerShip = GameCameraShipOf(player);
        float radarRange = g_DefaultRadarRange;
        CEquip* const scanner = playerShip->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER);
        if (scanner != nullptr)
            radarRange = static_cast<CEScanner*>(scanner)->GetRadarRange();

        ClientGameobjKind kind = ClientGameobjKind::SHIP;
        for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
        {
            if (go->HasCheckedFaction())
                continue;
            if (static_cast<void*>(go) == static_cast<void*>(player))
                continue;

            CEqObj* const ship = GameCameraShipOf(go);
            if (ship->GetCloakPercentage() >= 1.0f)
                continue;

            const double dx = (double)ship->GetPosition().x - playerPos.x;
            const double dy = (double)ship->GetPosition().y - playerPos.y;
            const double dz = (double)ship->GetPosition().z - playerPos.z;
            double distSq = dz * dz + dy * dy;
            distSq = distSq + dx * dx;
            const double rangeSq = (double)radarRange * radarRange;
            if (!(rangeSq > distSq))
                continue;

            // A ship gets one check, also when its affiliation is unknown.
            go->SetFactionChecked(true);

            int vibeID = (int)ship->GetVibe();
            unsigned affiliation = 0;
            if (Reputation::Vibe::GetAffiliation(vibeID, affiliation, false) == VIBE_RESULT_OK)
                MarkFactionMet(affiliation);
        }
    }

    // Once a second, marks nearby solars, zones and factions as visited.
    // Retail: 0x0051cc00
    void HUDCameraScanVisits()
    {
        if (IsLetterboxVisible())
            return;

        // At most one scan per frame; the rest of the time counts for the next one.
        const double clock = GetClientFrameTimeCapped() + s_HUDVisitScanClock;
        s_HUDVisitScanClock = (float)clock;
        if (clock < VISIT_SCAN_INTERVAL_SECONDS)
            return;
        s_HUDVisitScanClock = (float)((double)s_HUDVisitScanClock - VISIT_SCAN_INTERVAL_SECONDS);

        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;

        const Vector playerPos = player->GetPosition();

        if (s_ShowZoneNames)
            AnnounceNamedZoneChanges(playerPos);

        DiscoverNearbySolars(playerPos);
        DiscoverNearbyZones(playerPos);
        DiscoverNearbyFactions(player, playerPos);
    }

    // A cutscene that takes the controls of the ship hides the cursor and shows the bars, unless
    // the local server is paused.
    void UpdateCinematicView(CEqObj* ship)
    {
        if (ship->IsControlExcluded(CONTROL_EXCLUSION_CINEMATIC))
        {
            if (!IsClientServerTickPaused())
            {
                SetClientMouseCursorDrawFlag(false);
                if (!IsLetterboxVisible())
                    SetLetterboxTarget(LETTERBOX_AMOUNT_FULL, LETTERBOX_SLIDE_SPEED);
            }
        }
        else
        {
            SetClientMouseCursorDrawFlag(true);
            if (IsLetterboxVisible())
                SetLetterboxTarget(LETTERBOX_AMOUNT_NONE, LETTERBOX_SLIDE_SPEED);
        }
    }

    void AimGuns(CEqObj* ship, Vector const& aim)
    {
        EquipTraverser walk(EQUIP_TYPE_GUN);
        CEGun* gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
        while (gun != nullptr)
        {
            gun->SetTargetPoint(aim);
            gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
        }
    }

    // One frame of a held fire key. The first frame after the key went down fires without a list of
    // hardpoints; the others name every active gun without a guided munition, and the launchers
    // with s_HeldFireLaunchesMissiles.
    void FireHeldWeapons(CEqObj* ship, CClientEquippedObj* firing, Vector const& aim)
    {
        if (s_HUDFireChanged)
        {
            s_HUDFireChanged = false;
            firing->FireWeapons(nullptr, 0, &aim,
                                (int)GetPlayerConnectionID());
            return;
        }
        if (ship == nullptr)
            return;

        // Room for every gun of the ship.
        unsigned gunCount = 0;
        EquipTraverser countWalk(EQUIP_TYPE_GUN);
        while (ship->GetEquipManager().Traverse(countWalk) != nullptr)
            ++gunCount;

        std::unique_ptr<unsigned short[]> hardpointIDs(new unsigned short[gunCount]);
        unsigned count = 0;
        EquipTraverser walk(EQUIP_TYPE_GUN);
        CEGun* gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
        while (gun != nullptr)
        {
            if ((s_HeldFireLaunchesMissiles || gun->MunitionArch()->Seeker == 0) &&
                gun->IsActive())
            {
                hardpointIDs[count] = gun->GetID();
                ++count;
            }
            gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
        }
        if (count != 0)
            firing->FireWeapons(hardpointIDs.get(), count, &aim,
                                (int)GetPlayerConnectionID());
    }

    // With a target, the steering gets weaker the closer the nose of object points at it
    // (SHIFT_STEER_GAIN). The order of the sums decides the last bit of the steering, which moves
    // the ship.
    void ScaleSteerTowardsTarget(IObjRW* object, Vector& steer)
    {
        IObjRW* target = nullptr;
        object->GetTarget(target);
        if (target == nullptr)
            return;

        const Vector targetPos = target->GetPosition();
        const Vector& ownPos = object->GetPosition();
        const double dx = (double)targetPos.x - ownPos.x;
        const double dy = (double)targetPos.y - ownPos.y;
        const double dz = (double)targetPos.z - ownPos.z;
        const float dzF = (float)dz;
        const double lenSq = dz * dzF + dy * dy + dx * dx;
        const float invLen = (float)(1.0 / sqrt(lenSq));
        Vector dir;
        dir.x = (float)(dx * invLen);
        dir.y = (float)(dy * invLen);
        dir.z = dzF * invLen;

        Vector const nose = -GetMatrixColumn(object->GetTransform().rotation, 2);
        const double dot = (double)nose.z * dir.z +
                           (double)nose.y * dir.y +
                           (double)nose.x * dir.x;

        double scale = (1.0 - pow(dot, (double)s_HUDShiftSteerExponent)) * SHIFT_STEER_GAIN;
        if (scale < SHIFT_STEER_MIN_SCALE)
            scale = (float)SHIFT_STEER_MIN_SCALE;
        if (scale > 1.0)
            scale = 1.0f;
        steer.x = (float)(steer.x * scale);
        steer.y = (float)(steer.y * scale);
        steer.z = (float)(steer.z * scale);
    }

    // Sums the held steering keys, scales them by the ramp, or by the angle to the target with
    // Shift held, and sends the result when it has changed. object is the ship.
    void UpdateKeySteering(IObjRW* object, float deltaSeconds)
    {
        static Vector s_PreviousSteer = {0.0f, 0.0f, 0.0f};
        static Vector s_LastSentSteer = {0.0f, 0.0f, 0.0f};

        Vector steer;
        steer.x = s_HUDKeySteerNegX + s_HUDKeySteerPosX;
        steer.y = s_HUDKeySteerNegY + s_HUDKeySteerPosY;
        steer.z = s_HUDKeySteerNegZ + s_HUDKeySteerPosZ;

        // A change of the keys restarts the ramp.
        {
            Vector const delta = steer - s_PreviousSteer;
            const double lenSq = (double)delta.z * delta.z +
                                 (double)delta.y * delta.y +
                                 (double)delta.x * delta.x;
            const float lenSqF = (float)lenSq;
            int bits = BitCast<int>(lenSqF);
            bits = FAST_INV_SQRT_SEED - (bits >> 1);
            const float seed = BitCast<float>(bits);
            const double length =
                ((1.5 - (double)seed * seed * lenSq * 0.5) * seed) * lenSq;
            if (length > STEER_CHANGE_RESET_LENGTH)
                s_HUDSteerRamp = 0.0f;
        }

        s_PreviousSteer = steer;

        steer.x = std::clamp(steer.x, -1.0f, 1.0f);
        steer.y = std::clamp(steer.y, -1.0f, 1.0f);
        steer.z = std::clamp(steer.z, -1.0f, 1.0f);

        {
            const double lenSq = (double)steer.y * steer.y +
                                 (double)steer.x * steer.x +
                                 (double)steer.z * steer.z;
            if (lenSq < STEER_IDLE_LENGTH_SQUARED)
            {
                s_HUDSteerRamp = 0.0f;
            }
            else
            {
                const double ramp = (double)s_HUDSteerRampRate * deltaSeconds + s_HUDSteerRamp;
                s_HUDSteerRamp = (float)ramp;
                if (ramp > 1.0f)
                    s_HUDSteerRamp = 1.0f;
            }
        }

        if ((GetKeyState(VK_SHIFT) & KEY_STATE_DOWN) != 0)
        {
            // Without the ramp.
            ScaleSteerTowardsTarget(object, steer);
        }
        else
        {
            steer *= s_HUDSteerRamp;
        }

        // Sent only after a change of more than 0.001 on an axis, as (-y, -x, -z).
        const float SEND_THRESHOLD_SQ = 1.0000001111620804e-06f;
        const double diffX = (double)steer.x - s_LastSentSteer.x;
        const double diffY = (double)steer.y - s_LastSentSteer.y;
        const double diffZ = (double)steer.z - s_LastSentSteer.z;
        if (!(diffX * diffX <= SEND_THRESHOLD_SQ) || !(diffY * diffY <= SEND_THRESHOLD_SQ) ||
            !(diffZ * diffZ <= SEND_THRESHOLD_SQ))
        {
            SetPlayerBehaviorDirectionGated(-steer.y, -steer.x, -steer.z);
            s_LastSentSteer = steer;
            g_PlayerKeyRoll = -steer.z;
        }
    }
} // namespace

// Process held controls, discovery and warnings before measuring camera velocity.
// Retail: 0x0051d070
void CHUDCamera::Update(float deltaSeconds)
{
    CEqObj* const ship = GameCameraWatchedShip(this);

    if (ship != nullptr)
        UpdateCinematicView(ship);

    // The fire key counts as released in a cutscene, under a NeuroNet window and without a ship.
    if (s_HUDFireHeld)
    {
        if (!KeyMapIsCommandHeld(USER_FIRE_WEAPONS) || ship == nullptr ||
            ship->IsControlExcluded(CONTROL_EXCLUSION_CINEMATIC) || g_NNScreenUp)
            s_HUDFireHeld = false;
    }

    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);

    if (ship != nullptr)
        AimGuns(ship, aim);

    if (s_HUDFireHeld)
    {
        Win3DBroadcast(WIN_MSG_CONFIRM_ANSWER, 0, 0);
        FireHeldWeapons(ship, static_cast<CClientEquippedObj*>(WatchedObject(m_Watched)), aim);
    }

    HUDCameraScanVisits();

    UpdateHUDHazardWarning(deltaSeconds);

    UpdateKeySteering(WatchedObject(m_Watched), deltaSeconds);

    CGameCamera::Update(deltaSeconds);
}

void ResetCameraShakeAmount()
{
    s_CameraShakeAmount = 0.0f;
}

// Decay the previous shake before consuming hit flags and sampling the jump effect.
// Retail: 0x0051db00
void CHUDCamera::UpdateShake()
{
    if (s_CameraShakeAmount > 0.0f)
    {
        s_CameraShakeAmount -= s_CameraShakeDecay;
        if (s_CameraShakeAmount < SHAKE_CUTOFF)
            s_CameraShakeAmount = 0.0f;
    }

    if (!s_ScreenShake)
        return;
    IObjRW* const held = WatchedObject(m_Watched);
    if (held == nullptr)
        return;
    // m_Watched holds the IObjInspect part of the object, hence the dynamic_cast.
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(dynamic_cast<CClientGameobj*>(
        static_cast<IObjInspect*>(held)));

    if ((ship->GetShipFlags() & SHIP_FLAG_HULL_HIT) != 0)
    {
        s_CameraShakeAmount = s_HullHitShake;
        ship->ClearShipFlags(SHIP_FLAG_HULL_HIT);
    }

    if ((ship->GetShipFlags() & SHIP_FLAG_SHIELD_HIT) != 0)
    {
        s_CameraShakeAmount = std::max<float>(s_CameraShakeAmount, s_ShieldHitShake);
        ship->ClearShipFlags(SHIP_FLAG_SHIELD_HIT);
    }

    if (ship->GetJumpState() != JUMP_STATE_NONE && ship->GetJumpEffect() != nullptr)
    {
        s_CameraShakeAmount =
            std::max<float>(s_CameraShakeAmount, ship->GetJumpEffect()->ShakeAmplitude());
    }
}

Matrix RandomShakeRotation(float amplitude)
{
    auto const randomAngle = [amplitude]()
    {
        return ((float)rand() * RAND_UNIT * 2.0f - 1.0f) * amplitude;
    };
    Matrix const turnY = RotationY(randomAngle());
    Matrix const turnZ = RotationZ(randomAngle());
    return MultiplyMatrices(turnZ, turnY);
}

// Retail: 0x0051dbd0
void CHUDCamera::ApplyShake(Matrix* orientation)
{
    UpdateShake();

    if (s_CameraShakeAmount > 0.0f)
        *orientation = MultiplyMatrices(RandomShakeRotation(s_CameraShakeAmount), *orientation);
}

// Orients out along the forward column of m and up; keeps the right axis of m when the two are
// nearly parallel. The order of the calculations decides the last bit of the orientation, which
// steers the ship.
// Retail: 0x00516fe0
void CameraOrientFromForwardAndUp(Matrix* out, Matrix const* m, const Vector* up)
{
    const double forwardX = m->e[0][2];
    const double forwardY = m->e[1][2];
    const float forwardZ = m->e[2][2];

    double dot = forwardX * up->x + (double)forwardZ * up->z;
    dot = dot + forwardY * up->y;

    float rx;
    float ry;
    float rz;
    if (fabs(dot) < 0.999)
    {
        const double x = (double)forwardZ * up->y - forwardY * up->z;
        const double y = forwardX * up->z - (double)forwardZ * up->x;
        const double z = forwardY * up->x - forwardX * up->y;
        const float zf = (float)z;
        double sumSq = z * zf + y * y;
        sumSq = sumSq + x * x;
        const float inv = (float)(1.0f / sqrt(sumSq));
        rx = (float)(x * inv);
        ry = (float)(y * inv);
        rz = (float)((double)zf * inv);
    }
    else
    {
        rx = m->e[0][0];
        ry = m->e[1][0];
        rz = m->e[2][0];
    }

    const float c0 = (float)((double)rz * forwardY - (double)ry * forwardZ);
    const float c1 = (float)((double)forwardZ * rx - (double)rz * forwardX);
    const float c2 = (float)((double)ry * forwardX - (double)rx * forwardY);

    out->e[0][0] = rx;
    out->e[0][1] = c0;
    out->e[0][2] = m->e[0][2];
    out->e[1][0] = ry;
    out->e[1][1] = c1;
    out->e[1][2] = m->e[1][2];
    out->e[2][0] = rz;
    out->e[2][1] = c2;
    out->e[2][2] = forwardZ;
}

// A new "fovx" or "fovy" also becomes the angle the camera returns to.
// Retail: 0x0051b3f0
bool CGameCamera::SetProperty(char const* key, char const* value)
{
    if (!CSpaceCamera::SetProperty(key, value))
        return false;

    if (_stricmp(key, "fovx") == 0 || _stricmp(key, "fovy") == 0)
    {
        m_BaseHalfFovXDeg = AsCamera(this)->GetHalfFovXDeg();
    }

    return true;
}

char const* CGameCamera::GetName()
{
    return GameCameraGetName();
}

// Null detaches the camera.
// Retail: 0x0051b3c0
void CGameCamera::Attach(IObjRW* object)
{
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    if (target == m_Watched.Target())
        return;

    m_Watched.Set(target);
}

bool CGameCamera::IsFinished()
{
    return false;
}

// Retail: 0x0051b480
void CGameCamera::Deactivate()
{
}

bool CGameCamera::FilterCommand(SpaceCommand* command)
{
    return false;
}

bool CGameCamera::HandleCommand(SpaceCommand* command)
{
    return false;
}

// Retail: 0x0051c8b0
void CGameCamera::ScaleEnvironmentEffects()
{
    CSpaceCamera::EnvFXBeginCockpitPass();
    CSpaceCamera::EnvFXEndCockpitPass();
}

// Retail: 0x0051ca40
ClientAudioMode CGameCamera::GetSoundMode()
{
    return CLIENT_AUDIO_MODE_SPACE;
}

char const* CHUDCamera::GetName()
{
    return HUDCameraGetName();
}

// Retail: 0x0051da40
bool CHUDCamera::FilterCommand(SpaceCommand* command)
{
    // The HUD gets no commands while a NeuroNet window is open.
    return !g_NNScreenUp && HUDElementListFilterCommand(command);
}

// Retail: 0x0051da70
bool CHUDCamera::HandleCommand(SpaceCommand* command)
{
    return !g_NNScreenUp && HUDElementListHandleCommand(command);
}

// Retail: 0x00517320
ClientAudioMode CHUDCamera::GetSoundMode()
{
    return CLIENT_AUDIO_MODE_HUD;
}
