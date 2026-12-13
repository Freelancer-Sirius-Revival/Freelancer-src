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

#include <cstddef>
#include <math.h>
#include <new>
#include <memory>
#include <string.h>
#include <windows.h>

#include <stdlib.h>
#include <set>
#include <stdio.h>

const float GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG = 35.0f;

// Helpers local to this file.
namespace
{
    // The source path BeginFrame() and Clear() hand to Win3DSetViewport().
    const char GAMECAM_CPP[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Gamecam.cpp";

    // The six keyboard steering halves CHUDCamera::OnEvent() writes (1.0 / -1.0 while the key
    // is down, 0.0 otherwise) and CHUDCamera::Update() sums into one steering vector.
    float s_HUDKeySteerPosX = 0.0f; // USER_X_ROTATE
    float s_HUDKeySteerNegX = 0.0f; // USER_X_UNROTATE
    float s_HUDKeySteerPosY = 0.0f; // USER_Y_ROTATE
    float s_HUDKeySteerNegY = 0.0f; // USER_Y_UNROTATE
    float s_HUDKeySteerPosZ = 0.0f; // USER_Z_ROTATE
    float s_HUDKeySteerNegZ = 0.0f; // USER_Z_UNROTATE
    // USER_FIRE_WEAPONS: the fire key's down state and the "just changed" latch
    // CHUDCamera::Update() consumes.
    unsigned char s_HUDFireHeld = 0;
    int s_HUDFireChanged = 0;

    // CHUDCamera::Update()'s keyboard-steering ramp: grows by s_HUDSteerRampRate per second
    // while a steering key is held, capped at 1, dropped to 0 when the keys change or let go.
    float s_HUDSteerRamp = 0.0f;
    // Both 2.0f and each read only by CHUDCamera::Update(): the ramp rate per second and the
    // exponent of the shift-steer falloff.
    float s_HUDSteerRampRate = 2.0f;
    float s_HUDShiftSteerExponent = 2.0f;

    // The cockpit shake amplitude (radians) UpdateShake() decays and raises and ApplyShake()
    // jitters the view with. s_CameraShakeDecay is the decay per update.
    float s_CameraShakeAmount = 0.0f;
    float s_CameraShakeDecay = 0.001f;

    // Whether UpdateShake() starts a shake on a hit or a jump, and the amplitudes it starts
    // for a hull hit and a shield hit.
    bool s_ScreenShake = true;
    float s_HullHitShake = 0.02f;
    float s_ShieldHitShake = 0.005f;

    // Whether holding the fire key also fires the missile launchers every frame.
    bool s_HeldFireLaunchesMissiles = false;

    const DecompExtended::Key GAME_CAMERA_KEYS[] = {
        DecompExtended::Bool("Camera", "screen_shake", &s_ScreenShake, true,
                           DecompExtended::SIDE_CLIENT,
                           "Hull hits, shield hits and jumps shake the camera; otherwise "
                           "nothing starts a shake. "
                           "In multiplayer this gives the player a steady camera under fire when "
                           "off; servers that forbid it need their own check."),
        DecompExtended::Float("Camera", "hull_hit_shake", &s_HullHitShake, 0.02f,
                            DecompExtended::SIDE_CLIENT, "radians",
                            "Camera shake amplitude a hull hit sets; it decays by 0.001 per "
                            "frame.")
            .AtLeast(0.0),
        DecompExtended::Float("Camera", "shield_hit_shake", &s_ShieldHitShake, 0.005f,
                            DecompExtended::SIDE_CLIENT, "radians",
                            "Camera shake amplitude a shield hit raises a smaller shake to.")
            .AtLeast(0.0),
        DecompExtended::Bool("Controls", "held_fire_launches_missiles", &s_HeldFireLaunchesMissiles,
                           false, DecompExtended::SIDE_CLIENT,
                           "Holding the fire key also fires the active missile launchers "
                           "every frame; otherwise it fires the guns only. "
                           "In multiplayer this gives the player missiles fired every frame while "
                           "the fire key is held; servers that forbid it need their own check."),
    };

    DecompExtended::Registration s_GameCameraKeysRegistration(GAME_CAMERA_KEYS);
} // namespace

// Retail: 0x0051b2f0
void CGameCamera::Construct()
{
    // In the original's order.
    CSpaceCamera::Construct();

    // As in the original, the watcher just zeroed is tested again; it is never non-null.
    if (m_Watched.Target() != nullptr)
        m_Watched.Set(nullptr);

    m_Flags = (unsigned char)(m_Flags & ~(GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH));

    // The resting half-FOV is cached BEFORE it is applied, through the base's non-virtual
    // setter rather than the virtual one.
    m_BaseHalfFovXDeg = GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG;
    CSpaceCamera::SetHalfFovX(GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG);

    for (int i = 0; i < 3; ++i)
    {
        m_Velocity[i] = 0.0f;
        m_LastPosition[i] = 0.0f;
    }

    // The m_ClearColor bytes and the unused fields are left as they are, as in the original.
}

// Retail: 0x0051ca80
void CHUDCamera::Construct()
{
    CGameCamera::Construct();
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
    // The position comes through the virtual GetPosition().
    CSpaceCamera* const space = SpaceCameraOf(this);
    const Vector* const position =
        space->GetPosition();

    // Only an exact zero dt skips (a NaN does not). The reciprocal is taken once.
    if (!(deltaSeconds == 0.0f))
    {
        const float diffZ = position->z - m_LastPosition[2];
        const float diffX = position->x - m_LastPosition[0];
        const float diffY = position->y - m_LastPosition[1];
        const float invDt = 1.0f / deltaSeconds;
        m_Velocity[0] = invDt * diffX;
        m_Velocity[1] = invDt * diffY;
        m_Velocity[2] = invDt * diffZ;
    }

    m_LastPosition[0] = position->x;
    m_LastPosition[1] = position->y;
    m_LastPosition[2] = position->z;
}

// Advance the letterbox before clearing and applying the viewport.
// Retail: 0x0051b4b0
void CGameCamera::BeginFrame()
{
    // The letterbox advances and, when it moved, re-cuts this camera's viewport.
    CSpaceCamera* const space = SpaceCameraOf(this);
    const float deltaSeconds = (float)GetClientFrameTimeCapped();
    UpdateLetterbox(space, deltaSeconds);

    if ((m_Flags & (GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH)) != 0)
        Clear();

    Win3DSetViewport(AsCamera(space), GAMECAM_CPP, 0x85);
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
        // The colour bytes scaled by 1/255 in double.
        red = (float)(m_ClearColor[0] * (1.0 / 255.0));
        green = (float)(m_ClearColor[1] * (1.0 / 255.0));
        blue = (float)(m_ClearColor[2] * (1.0 / 255.0));

        // With the letterbox showing and any colour byte non-zero, the whole surface is cleared
        // black first and the colour goes into the camera's own viewport afterwards.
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

    // The whole surface first.
    Win3DSetViewport(nullptr, GAMECAM_CPP, 0xb7);
    ClearWin3DBuffers(clearBits);

    // After a black full-surface clear, the camera's own viewport gets the real colour.
    if ((m_Flags & GAME_CAMERA_CLEAR_COLOUR) != 0 && barsBlackened)
    {
        Win3DSetViewport(AsCamera(SpaceCameraOf(this)), GAMECAM_CPP, 0xc0);
        Win3DSetPipelineClearColor(red, green, blue, 1.0f);
        ClearWin3DBuffers(WIN3D_CLEAR_COLOUR);
    }
}

// Retail: 0x0051b700
void CGameCamera::GetVelocity(Vector* outVelocity)
{
    // The last velocity measured by CGameCamera::Update.
    *outVelocity = {m_Velocity[0], m_Velocity[1], m_Velocity[2]};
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
    // The CBase sub-object (null stays null), then its CObject.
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
    const bool applied = CSpaceCamera::SetViewport(viewRect4);

    // Guarded on that result (always true, see the header). ApplyViewport() is VIRTUAL: a
    // CHUDCamera also hands the rectangle to every HUD element.
    if (applied)
        ApplyViewport(viewRect4);

    return applied;
}

// Retail: 0x0051b490
void CGameCamera::ApplyViewport(int const* viewRect4)
{
    // The viewport setter with the dead flag zero, then the letterbox forgets which camera it
    // last drew on -- this reset has just wiped the bars out of that viewport.
    CSpaceCamera::SetViewportEx(viewRect4, 0);
    ForgetLetterboxCamera();
}

// Retail: 0x0051cbb0
void CHUDCamera::Attach(IObjRW* object)
{
    // CGameCamera's watcher swap, inlined.
    BaseWatcher& watched = this->m_Watched;
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;
    if (target != watched.Target())
        watched.Set(target);

    // The HUD is retargeted to the IObjRW when it is a client ship (ClientGameobjKind::SHIP),
    // otherwise null.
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

    // The nine ids in this order, each registered on the event handler.
    static const unsigned COCKPIT_EVENTS[] = {USER_RADIO, USER_X_ROTATE, USER_X_UNROTATE, USER_Y_ROTATE, USER_Y_UNROTATE,
                                               USER_Z_ROTATE, USER_Z_UNROTATE, USER_FIRE_WEAPONS, USER_TURN_SHIP};
    for (unsigned index = 0; index < _countof(COCKPIT_EVENTS); ++index)
        RegisterEvent(COCKPIT_EVENTS[index]);

    return CGameCamera::Activate(viewRect4);
}

// Retail: 0x0051cb70
void CHUDCamera::Deactivate()
{
    // The base Deactivate() does nothing and is not called.
    UnregisterAcceleratorGroup("IDR_COCKPIT");
    SetCockpitResourceStringLoading(false);
}

// Retail: 0x0051b0b0
void CHUDCamera::DerivedDeactivate()
{
    // Every command registration of the event handler goes, then CHUDCamera::Deactivate().
    UnregisterAllEvents();
    // Qualified: the plain call would reach the derived camera's Deactivate, which calls this.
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

    // A zeroed record, PostedFlag = 1. Only USER_RADIO stores its id into ID, which is what the
    // send test below reads.
    SpaceCommand record;
    memset(&record, 0, sizeof(record));
    record.PostedFlag = 1;

    switch (msgID)
    {
    case USER_RADIO:
        if (g_HUDTargetPanel != nullptr)
            g_HUDTargetPanel->HailFromRadioKey();
        record.ID = (int)msgID;
        break;
    case USER_X_ROTATE:
        s_HUDKeySteerPosX = (HUDCommandRecord()->KeyDown != 0) ? 1.0f : 0.0f;
        break;
    case USER_X_UNROTATE:
        s_HUDKeySteerNegX = (HUDCommandRecord()->KeyDown != 0) ? -1.0f : 0.0f;
        break;
    case USER_Y_ROTATE:
        s_HUDKeySteerPosY = (HUDCommandRecord()->KeyDown != 0) ? 1.0f : 0.0f;
        break;
    case USER_Y_UNROTATE:
        s_HUDKeySteerNegY = (HUDCommandRecord()->KeyDown != 0) ? -1.0f : 0.0f;
        break;
    case USER_Z_ROTATE:
        s_HUDKeySteerPosZ = (HUDCommandRecord()->KeyDown != 0) ? 1.0f : 0.0f;
        break;
    case USER_Z_UNROTATE:
        s_HUDKeySteerNegZ = (HUDCommandRecord()->KeyDown != 0) ? -1.0f : 0.0f;
        break;
    case USER_FIRE_WEAPONS:
        // Ignored while the arrow cursor is up.
        if (!MouseIsArrowCursor())
        {
            s_HUDFireHeld = (HUDCommandRecord()->KeyDown != 0) ? 1 : 0;
            s_HUDFireChanged = 1;
        }
        break;
    case USER_TURN_SHIP:
        ToggleMouseFlightLock();
        break;
    default:
        return false;
    }

    // Nothing to send unless ID was stored (USER_RADIO only).
    if (record.ID == 0)
        return false;

    // The watched client object when it is a ship (ClientGameobjKind::SHIP), else null. The
    // camera watches nothing before it is attached to the player's ship and after that ship is
    // removed; the command is then not sent.
    CClientGameobj* ship = nullptr;
    CClientGameobj* const object = static_cast<CClientGameobj*>(WatchedObject(m_Watched));
    if (object != nullptr && object->GetManagerKind() == ClientGameobjKind::SHIP)
        ship = object;
    if (ship == nullptr)
        return false;

    // The original reaches the ship's equip-update handler through the object's virtual table;
    // here it is called directly.
    static_cast<CClientEquippedObj*>(ship)->ShipHandleEquipUpdate(&record);
    return true;
}

// Helpers local to this file.
namespace
{
    // HUDCameraScanVisits()'s clock: frame time summed, one second taken off per scan.
    float s_HUDVisitScanClock = 0.0f;

    // HUDCameraScanVisits()'s constants: the solar radius factor, the smallest solar visit
    // range, the range for a solar whose visit byte carries 0x10, and the two query radii.
    const float SOLAR_VISIT_RADIUS_SCALE = 7.0f;
    const float SOLAR_VISIT_MIN_RANGE = 10000.0f;
    const float SOLAR_VISIT_FLAG10_RANGE = 7000.0f;
    const float SOLAR_QUERY_RADIUS = 20000.0f;
    const float ZONE_QUERY_RADIUS = 7500.0f;

    // The visit-byte bit of an object never to be marked visited (VisitFlag leaves it unnamed).
    constexpr unsigned char VISIT_NEVER = 0x80;

    // The control-exclusion bit of a cinematic (landing sets all bits): the letterbox is shown
    // and the fire latch drops.
    constexpr unsigned CONTROL_EXCLUSION_CINEMATIC = 4;

    // The arrival caption names the zones with an ids_name that the player's ship enters and
    // leaves ([ArrivalText] show_zone_names, zone_names_caps), and the zones the ship was in at
    // the last check and their system.
    bool s_ShowZoneNames = false;
    bool s_ZoneNamesCaps = false;
    std::set<unsigned> s_NamedZonesInside;
    unsigned s_NamedZonesSystem = 0;

    const DecompExtended::Key ZONE_NAME_KEYS[] = {
        DecompExtended::Bool("ArrivalText", "show_zone_names", &s_ShowZoneNames, false,
                           DecompExtended::SIDE_CLIENT,
                           "The arrival caption names each zone with a name (nebulae, asteroid "
                           "fields) the player's ship enters or leaves: 'Entering <zone>', "
                           "'Leaving <zone>'. Checked once a second."),
        DecompExtended::Bool("ArrivalText", "zone_names_caps", &s_ZoneNamesCaps, false,
                           DecompExtended::SIDE_CLIENT,
                           "The show_zone_names captions are in capitals, as the system arrival "
                           "caption is."),
    };

    DecompExtended::Registration s_ZoneNameKeysRegistration(ZONE_NAME_KEYS);

    // Shows the caption format (one %s) with the name of zone nameIDs.
    void ShowZoneCaption(DecompStrings::Text const& format, int nameIDs)
    {
        wchar_t name[0x80];
        GetIDsStringWWithRawFallback((unsigned)nameIDs, name, 0x80);
        wchar_t text[0x100];
        _snwprintf(text, 0xff, DecompStrings::Get(format), name);
        text[0xff] = L'\0';
        if (s_ZoneNamesCaps)
            CharUpperW(text);
        NNArrivalTextShowText(text);
    }

    // [ArrivalText] show_zone_names: compares the named zones that hold playerPos with the last
    // check's. The first check in a system only takes note.
    void AnnounceNamedZoneChanges(Vector const& playerPos)
    {
        unsigned const systemID = GetPlayerStarSystemID();
        Universe::ISystem const* const system = Universe::GetSystem(systemID);
        if (system == nullptr || system->GetZoneTree() == nullptr)
            return;

        Geometry::Sphere query;
        query.center = playerPos;
        query.radius = 1.0f;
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
            for (std::set<unsigned>::const_iterator it = s_NamedZonesInside.begin();
                 it != s_NamedZonesInside.end(); ++it)
            {
                Universe::IZone const* const zone = Universe::GetZone(*it);
                if (inside.count(*it) == 0 && zone != nullptr)
                    ShowZoneCaption(DecompStrings::ZONE_LEAVING, zone->GetName());
            }
            for (std::set<unsigned>::const_iterator it = inside.begin(); it != inside.end(); ++it)
            {
                Universe::IZone const* const zone = Universe::GetZone(*it);
                if (s_NamedZonesInside.count(*it) == 0 && zone != nullptr)
                    ShowZoneCaption(DecompStrings::ZONE_ENTERING, zone->GetName());
            }
        }
        s_NamedZonesInside.swap(inside);
    }

    // Once a second, marks nearby solars, zones and factions as visited.
    // Retail: 0x0051cc00
    void HUDCameraScanVisits()
    {
        if (IsLetterboxVisible())
            return;

        // The unrounded sum is compared with 1.0f; only "below" leaves (a NaN scans). Then one
        // second comes off the stored float.
        const double clock = GetClientFrameTimeCapped() + s_HUDVisitScanClock;
        s_HUDVisitScanClock = (float)clock;
        if (clock < 1.0f)
            return;
        s_HUDVisitScanClock = (float)((double)s_HUDVisitScanClock - 1.0f);

        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;

        const Vector playerPos = player->GetPosition();

        if (s_ShowZoneNames)
            AnnounceNamedZoneChanges(playerPos);

        // Pass 1: the object DB's spatial bucket (OBJ_SOLAR_NO_WAYPOINT_MASK), everything within
        // 20000 of the player. A system with no solar has no bucket and skips the pass.
        {
            ISpatialPartition* const bucket =
                GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
            Geometry::Sphere query;
            query.center = playerPos;
            query.radius = SOLAR_QUERY_RADIUS;
            SpatialQueryResult result;
            result.Capacity = _countof(result.Items);
            result.Count = 0;
            if (bucket != nullptr && SpatialFill(bucket, &query, &result) != 0)
            {
                for (unsigned index = 0; index < result.Count; ++index)
                {
                    // The entry's CObject when it is a solar (CObject::CLASS_SOLAR), else null
                    // -- and GetVisitValue is called either way.
                    CClientGameobj* const entry = static_cast<CClientGameobj*>(result.Items[index]);
                    CObject const* const obj = entry->Cobject();
                    CSolar const* const solar = ObjectCast<CSolar>(obj, CObject::CLASS_SOLAR);
                    const unsigned char visit = solar->GetVisitValue();

                    // Already visited or never to be.
                    if ((visit & (VISIT_SHOWN | VISIT_NEVER)) != 0)
                        continue;

                    // Each component rounded to float; |d| sums y*y + z*z first.
                    const float dx = (float)((double)solar->GetPosition().x - playerPos.x);
                    const float dy = (float)((double)solar->GetPosition().y - playerPos.y);
                    const float dz = (float)((double)solar->GetPosition().z - playerPos.z);
                    double sumSq = (double)dy * dy + (double)dz * dz;
                    sumSq = sumSq + (double)dx * dx;
                    const float radius = solar->GetRadius();
                    const double gap = sqrt(sumSq) - radius;

                    // The visit range: radius * 7, at least 10000, and 7000 outright for bit 0x10.
                    double range = (double)radius * SOLAR_VISIT_RADIUS_SCALE;
                    if (range < SOLAR_VISIT_MIN_RANGE)
                        range = SOLAR_VISIT_MIN_RANGE;
                    if ((visit & 0x10) != 0)
                        range = SOLAR_VISIT_FLAG10_RANGE;

                    // Strictly inside: the object id marked with the visit byte | VISIT_SHOWN,
                    // server told.
                    if (gap < range)
                        SetPlayerVisitFlags(solar->GetID(),
                                                  (unsigned char)(visit | VISIT_SHOWN), true);
                }
            }
        }

        // Pass 2: the current system's zone tree (system pointer unchecked), everything within
        // 7500.
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemID());
            ISpatialPartition* const zones = system->GetZoneTree();
            if (zones != nullptr)
            {
                Geometry::Sphere query;
                query.center = playerPos;
                query.radius = ZONE_QUERY_RADIUS;
                SpatialQueryResult result;
                result.Capacity = _countof(result.Items);
                result.Count = 0;
                if (SpatialFill(zones, &query, &result) != 0)
                {
                    for (unsigned index = 0; index < result.Count; ++index)
                    {
                        // Unless VISIT_SHOWN or VISIT_NEVER is set, a player inside the zone grown
                        // by 7500 marks it with the byte | 0x29.
                        Universe::IZone const* const zone =
                            static_cast<Universe::IZone const*>(result.Items[index]);
                        const unsigned char visit = zone->GetVisit();
                        if ((visit & (VISIT_SHOWN | VISIT_NEVER)) != 0)
                            continue;
                        if (!zone->InZone(playerPos, ZONE_QUERY_RADIUS))
                            continue;
                        SetPlayerVisitFlags(zone->GetID(),
                                                  (unsigned char)(visit | 0x29u), true);
                    }
                }
            }
        }

        // Pass 3. The radar range: the player ship's first scanner (ship pointer unchecked) or
        // the default.
        CEqObj* const playerShip = GameCameraShipOf(player);
        float radarRange = g_DefaultRadarRange;
        CEquip* const scanner = playerShip->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER);
        if (scanner != nullptr)
            radarRange = static_cast<CEScanner*>(scanner)->GetRadarRange();

        // Every ship Gameobj (ClientGameobjKind::SHIP).
        int kind = (int)ClientGameobjKind::SHIP;
        for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->GetListNext())
        {
            // Check each ship once, even if the affiliation lookup fails. Skip the player.
            if (go->HasCheckedFaction() != 0)
                continue;
            if (static_cast<void*>(go) == static_cast<void*>(player))
                continue;

            // Its ship (CObject::CLASS_SHIP, else null -- read unchecked); only while not fully cloaked
            // (a NaN passes).
            CEqObj* const ship = GameCameraShipOf(go);
            if (ship->GetCloakPercentage() >= 1.0f)
                continue;

            // Squared distance in double, strictly inside the squared radar range.
            const double dx = (double)ship->GetPosition().x - playerPos.x;
            const double dy = (double)ship->GetPosition().y - playerPos.y;
            const double dz = (double)ship->GetPosition().z - playerPos.z;
            double distSq = dz * dz + dy * dy;
            distSq = distSq + dx * dx;
            const double rangeSq = (double)radarRange * radarRange;
            if (!(rangeSq > distSq))
                continue;

            go->SetFactionChecked(1);

            // A non-zero GetAffiliation answer skips it.
            int vibeID = (int)ship->GetVibe();
            unsigned affiliation = 0;
            if (Reputation::Vibe::GetAffiliation(vibeID, affiliation, false) != 0)
                continue;

            // The faction's visit byte (zero when absent); unless VISIT_SHOWN is set, stored as
            // byte | 0x41 and sent.
            unsigned char flags = 0;
            GetPlayerVisitFlags(affiliation, &flags, 0, 1);
            if ((flags & VISIT_SHOWN) != 0)
                continue;
            SetPlayerVisitFlags(affiliation, (unsigned char)(flags | 0x41u), true);
        }
    }
} // namespace

// Process held controls, discovery and warnings before measuring camera velocity.
// Retail: 0x0051d070
void CHUDCamera::Update(float deltaSeconds)
{
    CEqObj* const ship = GameCameraWatchedShip(this);

    // With a ship, CONTROL_EXCLUSION_CINEMATIC drives the cursor latch and the letterbox.
    // Excluded: unless the local server tick is held, cursor off and bars in. Not excluded:
    // cursor on and bars out.
    if (ship != nullptr)
    {
        if (ship->IsControlExcluded(CONTROL_EXCLUSION_CINEMATIC))
        {
            if (!IsClientServerTickPaused())
            {
                SetClientMouseCursorDrawFlag(0);
                if (!IsLetterboxVisible())
                    SetLetterboxTarget(1.0f, 3.0f);
            }
        }
        else
        {
            SetClientMouseCursorDrawFlag(1);
            if (IsLetterboxVisible())
                SetLetterboxTarget(0.0f, 3.0f);
        }
    }

    // The fire latch drops when USER_FIRE_WEAPONS is no longer held, the ship is under
    // CONTROL_EXCLUSION_CINEMATIC, or a NeuroNet window is up. It also drops with no ship (the
    // camera is not attached to the player's ship yet, or the ship is removed).
    if (s_HUDFireHeld != 0)
    {
        if (!KeyMapIsCommandHeld(USER_FIRE_WEAPONS) || ship == nullptr ||
            ship->IsControlExcluded(CONTROL_EXCLUSION_CINEMATIC) || g_NNScreenUp)
            s_HUDFireHeld = 0;
    }

    // The aim point of the Targetable_Objects element (no null test).
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);

    // Every gun gets that point.
    if (ship != nullptr)
    {
        EquipTraverser walk(EQUIP_TYPE_GUN);
        CEGun* gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
        while (gun != nullptr)
        {
            gun->SetTargetPoint(aim);
            gun = CEGun::Cast(ship->GetEquipManager().Traverse(walk));
        }
    }

    // Firing while the latch is up.
    if (s_HUDFireHeld != 0)
    {
        Win3DBroadcast(WIN_MSG_CONFIRM_ANSWER, 0, 0);

        // The watched object's FireWeapons().
        CClientEquippedObj* const firing = static_cast<CClientEquippedObj*>(WatchedObject(m_Watched));

        if (s_HUDFireChanged != 0)
        {
            // The first frame after the key changed fires with no hardpoint list at all.
            s_HUDFireChanged = 0;
            firing->FireWeapons(nullptr, 0, &aim,
                                (int)GetPlayerConnectionID());
        }
        else if (ship != nullptr)
        {
            // Every active gun whose munition has no seeker (with s_HeldFireLaunchesMissiles
            // every active gun) goes into a list of hardpoint ids with room for every gun of the
            // ship; a non-empty list is fired.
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
    }

    // Marks things in range as visited (the player visit map).
    HUDCameraScanVisits();

    // The HUD's per-frame hazard / proximity warning.
    UpdateHUDHazardWarning(deltaSeconds);

    // Function-local statics.
    static Vector s_PreviousSteer = {0.0f, 0.0f, 0.0f};
    static Vector s_LastSentSteer = {0.0f, 0.0f, 0.0f};

    Vector steer;
    steer.x = s_HUDKeySteerNegX + s_HUDKeySteerPosX;
    steer.y = s_HUDKeySteerNegY + s_HUDKeySteerPosY;
    steer.z = s_HUDKeySteerNegZ + s_HUDKeySteerPosZ;

    // The change since last frame; its length (the 0x5f3759df estimate with one Newton step,
    // times the squared length) over 0.5 drops the ramp.
    {
        Vector delta;
        delta.x = steer.x - s_PreviousSteer.x;
        delta.y = steer.y - s_PreviousSteer.y;
        delta.z = steer.z - s_PreviousSteer.z;
        const double lenSq = (double)delta.z * delta.z +
                             (double)delta.y * delta.y +
                             (double)delta.x * delta.x;
        const float lenSqF = (float)lenSq;
        int bits = BitCast<int>(lenSqF);
        bits = 0x5f3759df - (bits >> 1);
        const float seed = BitCast<float>(bits);
        const double length =
            ((1.5 - (double)seed * seed * lenSq * 0.5) * seed) * lenSq;
        if (length > 0.5)
            s_HUDSteerRamp = 0.0f;
    }

    // Remembered before the clamp.
    s_PreviousSteer = steer;

    // A NaN passes both tests.
    if (steer.x < -1.0)
        steer.x = -1.0f;
    else if (steer.x > 1.0)
        steer.x = 1.0f;
    if (steer.y < -1.0)
        steer.y = -1.0f;
    else if (steer.y > 1.0)
        steer.y = 1.0f;
    if (steer.z < -1.0)
        steer.z = -1.0f;
    else if (steer.z > 1.0)
        steer.z = 1.0f;

    // No steering drops the ramp; otherwise it grows by rate * dt, capped at 1.
    {
        const double lenSq = (double)steer.y * steer.y +
                             (double)steer.x * steer.x +
                             (double)steer.z * steer.z;
        if (lenSq < 0.01)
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

    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
    {
        // With a target, steering is scaled by how far the nose is off it:
        // s = 1.5 * (1 - dot^exp), clamped to [0.1, 1], dot = target direction . nose (minus the
        // third orientation column). The ramp is NOT applied on this path.
        IObjRW* const object = WatchedObject(m_Watched);
        IObjRW* target = nullptr;
        object->GetTarget(target);
        if (target != nullptr)
        {
            const Vector targetPos = target->GetPosition();
            const Vector& ownPos = object->GetPosition();
            const double dx = (double)targetPos.x - ownPos.x;
            const double dy = (double)targetPos.y - ownPos.y;
            const double dz = (double)targetPos.z - ownPos.z;
            const float dzF = (float)dz;   // rounded, then multiplied by
            const double lenSq = dz * dzF + dy * dy + dx * dx;
            const float invLen = (float)(1.0 / sqrt(lenSq));
            Vector dir;
            dir.x = (float)(dx * invLen);
            dir.y = (float)(dy * invLen);
            dir.z = dzF * invLen;

            const Matrix& rot = object->GetTransform().rotation;
            Vector nose;
            nose.x = -rot.e[0][2];
            nose.y = -rot.e[1][2];
            nose.z = -rot.e[2][2];
            const double dot = (double)nose.z * dir.z +
                               (double)nose.y * dir.y +
                               (double)nose.x * dir.x;

            double scale = (1.0 - pow(dot, (double)s_HUDShiftSteerExponent)) * 1.5;
            if (scale < 0.1)
                scale = 0.1f;
            if (scale > 1.0)
                scale = 1.0f;
            steer.x = (float)(steer.x * scale);
            steer.y = (float)(steer.y * scale);
            steer.z = (float)(steer.z * scale);
        }
    }
    else
    {
        steer.x = steer.x * s_HUDSteerRamp;
        steer.y = steer.y * s_HUDSteerRamp;
        steer.z = s_HUDSteerRamp * steer.z;
    }

    // Any axis moved by more than 1e-6 squared since the last send (a NaN counts as moved) ->
    // sent as (-y, -x, -z), in that argument order; the unnegated vector is remembered.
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

    CGameCamera::Update(deltaSeconds);
}

void ResetCameraShakeAmount()
{
    // Inlined in the space init in the original.
    s_CameraShakeAmount = 0.0f;
}

// Decay the previous shake before consuming hit flags and sampling the jump effect.
// Retail: 0x0051db00
void CHUDCamera::UpdateShake()
{
    // A positive amplitude decays per call and snaps to zero once under 1e-4f (compared
    // unrounded).
    if (s_CameraShakeAmount > 0.0f)
    {
        const double decayed = (double)s_CameraShakeAmount - s_CameraShakeDecay;
        s_CameraShakeAmount = (float)decayed;
        if (decayed < 9.999999747378752e-05f)
            s_CameraShakeAmount = 0.0f;
    }

    if (!s_ScreenShake)
        return;
    IObjRW* const held = WatchedObject(m_Watched);
    if (held == nullptr)
        return;
    // The watched object is its IObjInspect face, so dynamic_cast gets the object (as
    // GameobjJumpArmState does); the downcast to the Ship class is unchecked, as in the
    // original.
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(dynamic_cast<CClientGameobj*>(
        static_cast<IObjInspect*>(held)));

    // A hull hit.
    if ((ship->GetShipFlags() & SHIP_FLAG_HULL_HIT) != 0)
    {
        s_CameraShakeAmount = s_HullHitShake;
        ship->ClearShipFlags(SHIP_FLAG_HULL_HIT);
    }

    // A shield hit: raises the amplitude to s_ShieldHitShake unless already strictly greater.
    if ((ship->GetShipFlags() & SHIP_FLAG_SHIELD_HIT) != 0)
    {
        if (!(s_CameraShakeAmount > s_ShieldHitShake))
            s_CameraShakeAmount = s_ShieldHitShake;
        ship->ClearShipFlags(SHIP_FLAG_SHIELD_HIT);
    }

    // In a jump with a jump effect: the effect's amplitude unless the current one is strictly
    // greater (NaN takes the effect's).
    if (ship->GetJumpState() != JUMP_STATE_NONE && ship->GetJumpEffect() != nullptr)
    {
        double const jump = ship->GetJumpEffect()->ShakeAmplitude();
        if (!((double)s_CameraShakeAmount > jump))
            s_CameraShakeAmount = (float)jump;
    }
}

// Retail: 0x0051dbd0
void CHUDCamera::ApplyShake(Matrix* orientation)
{
    // On a 3x3 row-major orientation. The same two-rotation shake as the death
    // camera.
    UpdateShake();

    if (!(s_CameraShakeAmount > 0.0f))
        return;

    // a = rand() * (1/32768) * (amp - -amp) + -amp; cos rounded to float, sin kept unrounded.
    {
        const float amp = s_CameraShakeAmount;
        const float negAmp = -s_CameraShakeAmount;
        const int random = rand();
        const double angle = (double)random * 3.0517578125e-05f *
                                 ((double)amp - negAmp) + negAmp;
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);

        // Rows 0 and 2.
        for (int column = 0; column < 3; ++column)
        {
            const float row0 = orientation->e[0][column];
            const float row2 = orientation->e[2][column];
            orientation->e[0][column] = (float)(sinA * row2 + (double)row0 * cosA);
            orientation->e[2][column] =
                (float)((double)cosA * row2 - row0 * sinA);
        }
    }

    // A second draw, rows 0 and 1.
    {
        const float amp = s_CameraShakeAmount;
        const float negAmp = -s_CameraShakeAmount;
        const int random = rand();
        const double angle = (double)random * 3.0517578125e-05f *
                                 ((double)amp - negAmp) + negAmp;
        const float cosB = (float)cos(angle);
        const double sinB = sin(angle);

        for (int column = 0; column < 3; ++column)
        {
            const float row0 = orientation->e[0][column];
            const float row1 = orientation->e[1][column];
            orientation->e[0][column] =
                (float)((double)cosB * row0 - sinB * row1);
            orientation->e[1][column] =
                (float)((double)cosB * row1 + row0 * sinB);
        }
    }
}

// Keep the original right axis when forward and up are nearly parallel or opposite.
// Retail: 0x00516fe0
void CameraOrientFromForwardAndUp(Matrix* out, Matrix const* m, const Vector* up)
{
    // The forward column retains the original precision of each component.
    const double forwardX = m->e[0][2];
    const double forwardY = m->e[1][2];
    const float forwardZ = m->e[2][2];   // kept as a float, as in the original

    // Sum the X and Z terms first.
    double dot = forwardX * up->x + (double)forwardZ * up->z;
    dot = dot + forwardY * up->y;

    float rx;
    float ry;
    float rz;
    // The cross product only when strictly under 0.999 (a NaN takes the fallback).
    if (fabs(dot) < 0.999)
    {
        // R = Up x F, normalised. z is rounded to float once and the square uses z * (float)z;
        // the reciprocal length is rounded to float before use.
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
        // Column 0 of M.
        rx = m->e[0][0];
        ry = m->e[1][0];
        rz = m->e[2][0];
    }

    // C = F x R, each component rounded to float.
    const float c0 = (float)((double)rz * forwardY - (double)ry * forwardZ);
    const float c1 = (float)((double)forwardZ * rx - (double)rz * forwardX);
    const float c2 = (float)((double)ry * forwardX - (double)rx * forwardY);

    // Columns {R, C, F}.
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

// Forwards to the base setter and, when it accepted a "fovx" or "fovy", re-caches the resulting
// half-angle into m_BaseHalfFovXDeg. Returns 0 without doing anything else when the base
// refused the key.
// Retail: 0x0051b3f0
int CGameCamera::SetProperty(char const* key, char const* value)
{
    // The base (called directly) decides whether the key is known.
    if (CSpaceCamera::SetProperty(key, value) == 0)
        return 0;

    // Only the two fov keys re-cache the resting angle, read back through the virtual
    // GetHalfFovXDeg() (which no concrete class overrides).
    if (_stricmp(key, "fovx") == 0 || _stricmp(key, "fovy") == 0)
    {
        m_BaseHalfFovXDeg = AsCamera(this)->GetHalfFovXDeg();
    }

    return 1;
}

char const* CGameCamera::GetName()
{
    return GameCameraGetName();
}

// Binds the camera to an object. `object` is an IObjRW*; it is stored as its Watchable
// subobject, and the work is skipped entirely when that is already the value. Passing null
// unbinds.
// Retail: 0x0051b3c0
void CGameCamera::Attach(IObjRW* object)
{
    // Null unbinds; anything else is stored as its Watchable subobject.
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    // Re-attaching to the same object does not disturb the watcher chain.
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

int CGameCamera::FilterCommand(SpaceCommand* command)
{
    return 0;
}

int CGameCamera::HandleCommand(SpaceCommand* command)
{
    return 0;
}

// Retail: 0x0051c8b0
void CGameCamera::ScaleEnvironmentEffects()
{
    CSpaceCamera::EnvFXBeginCockpitPass();
    CSpaceCamera::EnvFXEndCockpitPass();
}

// Retail: 0x0051ca40
int CGameCamera::GetSoundMode()
{
    return CLIENT_AUDIO_MODE_SPACE;
}

char const* CHUDCamera::GetName()
{
    return HUDCameraGetName();
}

// Retail: 0x0051da40
int CHUDCamera::FilterCommand(SpaceCommand* command)
{
    // While a NeuroNet window holds the screen nothing is offered to the HUD; otherwise 1 when
    // some element's FilterCommand took it.
    if (!g_NNScreenUp && HUDElementListFilterCommand(command))
        return 1;
    return 0;
}

// Retail: 0x0051da70
int CHUDCamera::HandleCommand(SpaceCommand* command)
{
    // The same gate, then HandleCommand.
    if (g_NNScreenUp)
        return 0;
    return HUDElementListHandleCommand(command) ? 1 : 0;
}

// Retail: 0x00517320
int CHUDCamera::GetSoundMode()
{
    return CLIENT_AUDIO_MODE_HUD;
}
