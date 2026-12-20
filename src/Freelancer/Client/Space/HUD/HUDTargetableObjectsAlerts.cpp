// CHUDTargetableObjects' lead markers, aim point and alerts (missile, trail, lag). The class
// is declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"
#include "HUDTargetBase.h"
#include "Common/Archetype.h"
#include "DALib/Net.h"
#include "Core/GameOptions.h"
#include "Interface/UISounds.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/DecompExtended.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3DRenderables.h"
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
    // The missile alert's voice lines.
    unsigned const VOICE_INCOMING_TORPEDO = CreateID("incoming_torpedo");

    unsigned const VOICE_INCOMING_MISSILE = CreateID("incoming_missile");

    // The lag alert's ping thresholds in milliseconds: lit above the first, red and blinking
    // above the second.
    constexpr int LAG_ALERT_PING_MS = 600;
    constexpr int LAG_ALERT_SEVERE_PING_MS = 1200;

    // A lead mark's size unit, one 640th of the surface width; the target's cross is
    // TARGET_LEAD_MARK_UNITS of them, other ships' two.
    constexpr float LEAD_MARK_UNIT = 0.0015625f;
    constexpr double TARGET_LEAD_MARK_UNITS = 6.0;

    // A ray-hit object slower than 5 m/s (squared) is a lead mark of its own.
    constexpr double SLOW_RAY_TARGET_SPEED_SQ = 25.0;

    // A lead mark is near the cursor within these squared screen fractions: wider for the target.
    constexpr float TARGET_LEAD_MARK_PICK_SQ = 0.003f;
    constexpr float LEAD_MARK_PICK_SQ = 0.002f;
    // A lead mark within this squared screen fraction of the cursor puts the aim point on it.
    constexpr float LEAD_MARK_SNAP_SQ = 0.001f;

    // The aim reach of a ship with no active gun.
    constexpr float NO_GUN_RANGE = 1.0e10f;

    // The squared distance a missile must be under to count as the nearest one.
    constexpr float NO_MISSILE_DISTANCE_SQ = 1.0e12f;

    // The missile alert's blink period per metre of distance to the nearest missile.
    constexpr double MISSILE_BLINK_SECONDS_PER_METRE = 0.001;

    // The trailing-ship alert shows while the closest trailing ship is nearer than this.
    constexpr float TRAIL_ALERT_RANGE = 500.0f;

    // The width of both strokes of a lead mark's cross ([LeadMarks] line_width).
    float s_LeadMarkLineWidth = 2.0f;
    // The colour of a lead mark's cross, bytes R, G, B, A as the NeuroNet palette ([LeadMarks]
    // colour); the cross fades to alpha 0 at its ends.
    ColorRGBA8 s_LeadMarkColour = {0xBF, 0x1D, 0x1D, 0xFF};

    const DecompExtended::Key LEAD_MARK_KEYS[] = {
        DecompExtended::Float("LeadMarks", "line_width", &s_LeadMarkLineWidth, 2.0f,
                            DecompExtended::SIDE_CLIENT, "pixels",
                            "Width of the horizontal and the vertical line of a lead-fire mark's "
                            "cross.")
            .Range(0.0, 100.0),
        DecompExtended::Colour("LeadMarks", "colour", &s_LeadMarkColour,
                             DecompExtended::Rgba(191, 29, 29, 255), DecompExtended::COLOUR_RGBA,
                             DecompExtended::SIDE_CLIENT,
                             "Colour of the lead-fire marks' crosses; their edges take the "
                             "same colour at alpha 0."),
    };

    DecompExtended::Registration s_LeadMarkKeysRegistration(LEAD_MARK_KEYS);
} // namespace

// Add visible dynamic asteroids with collision enabled to the scanner's lead markers.
// Retail: 0x004f1dd0
void CHUDTargetableObjects::CollectLeadMarkers()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    ICamera* const camera = GetClientSoundListenerObject();
    int const lastColumn = (int)g_RenderSurfaceWidth - 1;
    int const lastRow = (int)g_RenderSurfaceHeight - 1;

    // Every gameobj of ObjDB bucket 9.
    int const kind = (int)ClientGameobjKind::DYNAMIC_ASTEROID;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        // Not being reaped, with a collision state (the object is passed only when its class
        // has bit 0).
        if (gameobj->IsDead())
            continue;
        CObject* const object = CObjectOfObjRW(gameobj);
        CObject const* const engine = ObjectCast<CObject>(object, CObject::CLASS_OBJECT);
        if (!PhySys::GetCollisionState(engine))
            continue;

        // Projected and inside the surface on both axes; a point that had to be clamped (below 0
        // ordered, or above the last pixel) is skipped.
        IObjRW* const objRW = gameobj;
        Vector screen = {0.0f, 0.0f, 0.0f};
        if ((camera->ProjectVec(&screen, &objRW->GetPosition()) & 0xff) == 0)
            continue;
        bool clamped = false;
        if (screen.x < 0.0f)
        {
            screen.x = 0.0f;
            clamped = true;
        }
        else if ((double)screen.x > (double)lastColumn)
        {
            screen.x = (float)lastColumn;
            clamped = true;
        }
        if (screen.y < 0.0f)
        {
            screen.y = 0.0f;
            clamped = true;
        }
        else if ((double)screen.y > (double)lastRow)
        {
            screen.y = (float)lastRow;
            clamped = true;
        }
        if (clamped)
            continue;

        CShip* const playerShip = HUDShipOfObjRw(player);
        Vector lead;
        if (!playerShip->GetTgtLeadFirePos(objRW, lead))
            continue;

        // The projection's result is not tested.
        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.Target.Set(gameobj);
        marker.LeadWorld = lead;
        marker.LeadScreen = {0.0f, 0.0f, 0.0f};
        ICamera* const leadCamera = GetClientSoundListenerObject();
        leadCamera->ProjectVec(&marker.LeadScreen, &marker.LeadWorld);
    }
}

// Draw the selected target's cross at three times the size of the smaller contact crosses.
// Retail: 0x004f2070
void CHUDTargetableObjects::DrawLeadMarkers()
{
    // GetClientSoundListenerObject's result is not used; the player is not null-tested (Render
    // calls this only for a player ship).
    GetClientSoundListenerObject();
    IObjRW* const player = GetPlayerObjRW();
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);

    // [LeadMarks] colour as A:R:G:B, once with its alpha and once with alpha 0 for the edges.
    unsigned long const edgeColor = ((unsigned long)s_LeadMarkColour.r << 16) |
                                    ((unsigned long)s_LeadMarkColour.g << 8) |
                                    (unsigned long)s_LeadMarkColour.b;
    unsigned long const color = ((unsigned long)s_LeadMarkColour.a << 24) | edgeColor;

    // A cross on every marker whose object is still there: 6 pixels of the 640-wide unit on the
    // player's target, 2 on a fighter, freighter, gunboat, cruiser, transport, mining ship,
    // guided munition or mine, none otherwise; a zero size draws nothing (NaN draws).
    for (std::list<HUDLeadMarker>::iterator it = m_LeadMarkers.begin(); it != m_LeadMarkers.end();
         ++it)
    {
        HUDLeadMarker const& marker = *it;
        IObjRW* const object = WatchedObject(marker.Target);
        if (object == nullptr)
            continue;
        unsigned type = 0;
        object->GetType(type);
        float size = 0.0f;
        // Decomp-only Hor+: marker size follows the height-scaled interface; the original uses the
        // surface width.
        double const unit = WidescreenEquivalentSurfaceWidth() * (double)LEAD_MARK_UNIT;
        if (object == playerTarget)
            size = (float)(unit * TARGET_LEAD_MARK_UNITS);
        else if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT | OBJ_CRUISER | OBJ_TRANSPORT | OBJ_MINING | OBJ_GUIDED | OBJ_MINE)) != 0)
            size = (float)(unit + unit);
        else
            continue;
        if (size == 0.0f)
            continue;

        float const x = marker.LeadScreen.x;
        float const y = marker.LeadScreen.y;
        Vector const leftEnd = {x - size, y, 0.0f};
        Vector const rightEnd = {size + x, y, 0.0f};
        Win3DImmedDrawLine(&leftEnd, &rightEnd, color, edgeColor, s_LeadMarkLineWidth);
        Vector const topEnd = {x, y - size, 0.0f};
        Vector const bottomEnd = {x, size + y, 0.0f};
        Win3DImmedDrawLine(&topEnd, &bottomEnd, color, edgeColor, s_LeadMarkLineWidth);
    }
}

// Choose the closest eligible marker by camera depth. Its attitude controls the fire cursor
// even when the aim point stays on the cursor ray.
// Retail: 0x004f2220
void CHUDTargetableObjects::UpdateAimPoint()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    m_FireAttitude = ATTITUDE_NEUTRAL;
    m_FireAttitudeID = 0;
    unsigned playerTargetID = 0;
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);
    if (playerTarget != nullptr)
        playerTargetID = playerTarget->GetID();

    // A simple under the camera ray moving slower than 5 (|v|^2 < 25, summed x, y, z) that is a
    // ship, a solar or loot counts; its client object's attitude towards the player becomes the
    // fire attitude.
    bool rayUsed = false;
    CObject* const rayTarget = m_RayHit.Object;
    if (rayTarget != nullptr && IsObjectClass(rayTarget, CObject::CLASS_SIMPLE))
    {
        Vector const velocity = rayTarget->GetVelocity();
        double const speedSq = (double)velocity.x * velocity.x +
                               (double)velocity.y * velocity.y +
                               (double)velocity.z * velocity.z;
        CSimple const* const simple = static_cast<CSimple const*>(rayTarget);
        if (speedSq < SLOW_RAY_TARGET_SPEED_SQ && (simple->GetType() & (OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_LOOT)) != 0)
        {
            rayUsed = true;
            CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->GetID(), 0);
            if (gameobj != nullptr)
            {
                m_FireAttitude = GetAttitudeClass(player, gameobj);
                m_FireAttitudeID = gameobj->GetID();
            }
        }
    }

    // The cursor as a fraction of the surface from its centre (as FindHostileContactNearCursor),
    // and the depth to beat: FLT_MAX, or the ray hit's distance squared when the ray object
    // counted.
    ICamera* const camera = GetClientSoundListenerObject();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const width = (double)(int)g_RenderSurfaceWidth;
    double const height = (double)(int)g_RenderSurfaceHeight;
    float bestScreenDistSq = FLT_MAX;
    float bestDepthSq = FLT_MAX;
    int bestAttitude = ATTITUDE_NEUTRAL;
    float const halfWidth = (float)(width * 0.5);
    float const cursorFracX =
        (float)(((double)cursorX - (double)halfWidth) / width);
    float const halfHeight = (float)(height * 0.5);
    float const cursorFracY =
        (float)(((double)cursorY - (double)halfHeight) / height);
    if (rayUsed)
        bestDepthSq = (float)((double)m_RayHit.Distance * m_RayHit.Distance);

    // The lead marker nearest the camera among those whose screen position lies within a radius
    // of the cursor (0.003 for the player's target, else 0.002 -- compared against the squared
    // distance), nearer than the depth to beat.
    HUDLeadMarker const* best = nullptr;
    for (std::list<HUDLeadMarker>::iterator it = m_LeadMarkers.begin(); it != m_LeadMarkers.end();
         ++it)
    {
        HUDLeadMarker const& marker = *it;
        IObjRW* const object = WatchedObject(marker.Target);
        float const screenLimitSq = (object->GetID() == playerTargetID) ? TARGET_LEAD_MARK_PICK_SQ
                                                                           : LEAD_MARK_PICK_SQ;
        double const dx = (double)cursorFracX -
                          ((double)marker.LeadScreen.x - (double)halfWidth) / width;
        double const dy = (double)cursorFracY -
                          ((double)marker.LeadScreen.y - (double)halfHeight) / height;
        double const screenDistSq = dy * dy + dx * dx;
        if (!(screenDistSq < (double)screenLimitSq))
            continue;
        Vector const* const cameraPos = camera->GetPosition();
        Vector offset;   // rounded to float
        offset.x = marker.LeadWorld.x - cameraPos->x;
        offset.y = marker.LeadWorld.y - cameraPos->y;
        offset.z = marker.LeadWorld.z - cameraPos->z;
        double const depthSq = (double)offset.z * offset.z +
                               (double)offset.y * offset.y +
                               (double)offset.x * offset.x;
        if (!(depthSq < (double)bestDepthSq))
            continue;
        bestScreenDistSq = (float)screenDistSq;
        bestDepthSq = (float)depthSq;
        best = &marker;
        bestAttitude = GetAttitudeClass(player, object);
        m_FireAttitudeID = object->GetID();
    }

    // A marker latches the fire attitude; unless auto-aim is set to 5 (GAME_OPT_PLAYER_GROUP > 0
    // and GAME_OPT_AUTO_AIM == 5), a marker at squared screen distance below 0.001 puts the aim point on its
    // lead position.
    m_FireAttitudeFlag = 0;
    if (best != nullptr)
    {
        m_FireAttitudeFlag = 1;
        m_FireAttitude = bestAttitude;
        bool const autoAim5 =
            GetGameOption(GAME_OPT_PLAYER_GROUP) > 0 && GetGameOption(GAME_OPT_AUTO_AIM) == 5;
        if (!autoAim5 && bestScreenDistSq < LEAD_MARK_SNAP_SQ)
        {
            m_AimPoint = best->LeadWorld;
            return;
        }

        // Otherwise the cursor ray (normalised: summed y, z, x) out to the marker's distance from
        // the camera (summed z, y, x).
        Vector direction;
        camera->Unproject(&direction, (float)cursorX, (float)cursorY);
        double const invLength = 1.0 / std::sqrt((double)direction.y * direction.y +
                                                 (double)direction.z * direction.z +
                                                 (double)direction.x * direction.x);
        direction.x = (float)(direction.x * invLength);
        direction.y = (float)(direction.y * invLength);
        direction.z = (float)(direction.z * invLength);
        Vector const* const cameraPos = camera->GetPosition();
        double const dx = (double)best->LeadWorld.x - (double)cameraPos->x;
        double const dy = (double)best->LeadWorld.y - (double)cameraPos->y;
        double const dz = (double)best->LeadWorld.z - (double)cameraPos->z;
        double const distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        Vector reach;
        reach.x = (float)(direction.x * distance);
        reach.y = (float)(direction.y * distance);
        reach.z = (float)(direction.z * distance);
        Vector const* const origin = camera->GetPosition();
        m_AimPoint.x = reach.x + origin->x;
        m_AimPoint.y = reach.y + origin->y;
        m_AimPoint.z = reach.z + origin->z;
        return;
    }

    // No marker -- the cursor ray (summed y, z, x) out to the farthest active gun's range, or 1e10
    // when that fails.
    Vector direction;
    camera->Unproject(&direction, (float)cursorX, (float)cursorY);
    double const invLength = 1.0 / std::sqrt((double)direction.y * direction.y +
                                             (double)direction.z * direction.z +
                                             (double)direction.x * direction.x);
    direction.x = (float)(direction.x * invLength);
    direction.y = (float)(direction.y * invLength);
    direction.z = (float)(direction.z * invLength);
    float gunRange = 0.0f;
    CShip* const playerShip = HUDShipOfObjRw(player);
    if (!playerShip->GetFarthestActiveGunRange(gunRange))
        gunRange = NO_GUN_RANGE;

    // A counted ray hit nearer than that range (ordered <) sets the
    // reach instead.
    float reach = gunRange;
    if (rayUsed && m_RayHit.Distance < gunRange)
        reach = m_RayHit.Distance;
    Vector scaled;
    scaled.x = (float)((double)direction.x * reach);
    scaled.y = (float)((double)direction.y * reach);
    scaled.z = (float)((double)direction.z * reach);
    Vector const* const origin = camera->GetPosition();
    m_AimPoint.x = scaled.x + origin->x;
    m_AimPoint.y = scaled.y + origin->y;
    m_AimPoint.z = scaled.z + origin->z;
}

// The first incoming missile determines the voice warning. The closest sets the blink period.
// Retail: 0x004f18d0
void CHUDTargetableObjects::UpdateMissileAlert()
{
    // The blink timer (0.1) -- below it nothing happens; at or past
    // the period the phase flips and the timer restarts.
    bool toggled = false;
    double const timer =
        GetClientFrameTimeCapped() + (double)m_MissileBlinkTimer;
    m_MissileBlinkTimer = (float)timer;
    if (!NotBelow(timer, MISSILE_BLINK_MIN_PERIOD))
        return;
    if (!(timer < (double)m_MissileBlinkPeriod))   // NaN also flips the phase
    {
        m_MissileBlinkOn = (m_MissileBlinkOn == 0) ? 1 : 0;
        m_MissileBlinkTimer = 0.0f;
        toggled = true;
    }

    // The nearest scanned missile (OBJ_GUIDED) targeting the player, by squared distance
    // (summed z, y, x; ordered <). The first one found since the alert went dark queues the
    // voice line: "incoming_torpedo" for a munition of HP_TYPE_TORPEDO, else
    // "incoming_missile".
    float nearestSq = NO_MISSILE_DISTANCE_SQ;
    bool any = false;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
        {
            IObjRW* const missile =
                WatchedObject(m_ScanEntries->GetEntries()[index]);
            if (missile == nullptr)
                continue;
            if ((m_Contacts.data()[index].TypeFlags & OBJ_GUIDED) == 0)
                continue;
            IObjRW* missileTarget = nullptr;
            if (missile->GetTarget(missileTarget) != 0)
                continue;
            if (missileTarget == nullptr)
                continue;
            if (player->GetID() != missileTarget->GetID())
                continue;
            Vector const& missilePos = missile->GetPosition();
            Vector const& playerPos = player->GetPosition();
            double const dx = (double)playerPos.x - (double)missilePos.x;
            double const dy = (double)playerPos.y - (double)missilePos.y;
            double const dz = (double)playerPos.z - (double)missilePos.z;
            double const distanceSq = dz * dz + dy * dy + dx * dx;
            if (!(distanceSq < (double)nearestSq))
                continue;
            nearestSq = (float)distanceSq;
            any = true;
            if (m_MissileWarned != 0)
                continue;
            m_MissileWarned = 1;
            Archetype::CRootArchetype const* const arch = missile->Cobject()->GetArchetype();
            if (arch != nullptr &&
                static_cast<Archetype::CMunitionArchetype const*>(arch)->HPType == HP_TYPE_TORPEDO)
            {
                QueueHazardVoiceLine(VOICE_INCOMING_TORPEDO);
            }
            else
            {
                QueueHazardVoiceLine(VOICE_INCOMING_MISSILE);
            }
        }
    }

    // Shown while a missile is there and the phase is off; the warned latch follows "any". With
    // none, the period drops back to 0.1; with one, a flip rings UI_SOUND_INCOMING_MISSILE
    // ("ui_incoming_missile") and the period becomes sqrt(nearestSq) * 0.001, at least 0.1; the
    // unrounded double is compared.
    uintptr_t const hide = (any && m_MissileBlinkOn == 0) ? 0u : 1u;
    m_MissileAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_MissileWarned = any ? 1 : 0;
    if (!any)
    {
        m_MissileBlinkPeriod = MISSILE_BLINK_MIN_PERIOD;
        return;
    }
    if (toggled)
        PlayOrRewindUISoundSlot(UI_SOUND_INCOMING_MISSILE);
    double const period = std::sqrt((double)nearestSq) * MISSILE_BLINK_SECONDS_PER_METRE;
    m_MissileBlinkPeriod = (float)period;
    if (period < (double)MISSILE_BLINK_MIN_PERIOD)
        m_MissileBlinkPeriod = MISSILE_BLINK_MIN_PERIOD;
}

// Blink while the closest trailing ship is within 500 metres.
// Retail: 0x004f1800
void CHUDTargetableObjects::UpdateTrailAlert()
{
    // The blink timer (0.5) -- below it nothing happens; at or past
    // the period (or for NaN) it restarts with the period 0.5 and the phase flips.
    double const timer =
        GetClientFrameTimeCapped() + (double)m_TrailBlinkTimer;
    m_TrailBlinkTimer = (float)timer;
    if (!NotBelow(timer, TRAIL_BLINK_PERIOD))
        return;
    if (!(timer < (double)m_TrailBlinkPeriod))
    {
        m_TrailBlinkTimer = 0.0f;
        m_TrailBlinkPeriod = TRAIL_BLINK_PERIOD;
        m_TrailBlinkOn = (m_TrailBlinkOn == 0) ? 1 : 0;
    }

    // Shown while the player's ship has a behaviour manager whose
    // closest trailing ship is nearer than 500 (ordered <) and the phase is off.
    uintptr_t hide = 1;
    CEqObj* const playerShip = HUDShipOfObjRw(GetPlayerObjRW());
    if (playerShip != nullptr)
    {
        IBehaviorManager* const behavior = playerShip->GetBehaviorInterface();
        if (behavior != nullptr && behavior->GetClosestTrailingShip() < TRAIL_ALERT_RANGE &&
            m_TrailBlinkOn == 0)
        {
            hide = 0;
        }
    }
    m_TrailAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
}

// Sample multiplayer lag once a second. Severe lag alternates between red and hidden.
// Retail: 0x004f1b40
void CHUDTargetableObjects::UpdateLagAlert()
{
    // Single player: nothing. Once a second the timer loses a second.
    if (SinglePlayer())
        return;
    double const timer =
        GetClientFrameTimeCapped() + (double)m_LagTimer;
    m_LagTimer = (float)timer;
    if (!NotBelow(timer, LAG_CHECK_SECONDS))
        return;
    m_LagTimer = (float)(timer - (double)LAG_CHECK_SECONDS);

    // Lit above 600 ms; above 1200 ms red and blinking, otherwise amber and steady.
    bool const slow = CDPClient::GetPingDelay() > LAG_ALERT_PING_MS;
    if (CDPClient::GetPingDelay() > LAG_ALERT_SEVERE_PING_MS)
    {
        m_LagBlinkOn = (m_LagBlinkOn == 0) ? 1 : 0;
        uintptr_t const red = reinterpret_cast<uintptr_t>(&g_NNPaletteRed);
        m_LagAlert->SetProperty(STATIC_PROP_COLOURS, red, red);
    }
    else
    {
        uintptr_t const amber = reinterpret_cast<uintptr_t>(&g_NNPaletteAmber);
        m_LagBlinkOn = 0;
        m_LagAlert->SetProperty(STATIC_PROP_COLOURS, amber, amber);
    }
    uintptr_t const hide = (slow && m_LagBlinkOn == 0) ? 0u : 1u;
    m_LagAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
}
