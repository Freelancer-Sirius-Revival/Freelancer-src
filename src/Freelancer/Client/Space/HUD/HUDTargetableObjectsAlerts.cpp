// Lead marks, the aim point and the alert icons.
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

#include "Math/VectorX87.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <tuple>
#include <utility>

// Constants local to this file.
namespace
{
    unsigned const VOICE_INCOMING_TORPEDO = CreateID("incoming_torpedo");

    unsigned const VOICE_INCOMING_MISSILE = CreateID("incoming_missile");

    // Milliseconds. Above the first the icon is lit, above the second red and blinking.
    constexpr int LAG_ALERT_PING_MS = 600;
    constexpr int LAG_ALERT_SEVERE_PING_MS = 1200;

    // Fractions of the width of the screen, and the size of the mark on the target in these
    // units.
    constexpr float LEAD_MARK_UNIT = 0.0015625f;
    constexpr float TARGET_LEAD_MARK_UNITS = 6.0f;

    // (5 m/s)². An object that moves slower than this needs no lead mark.
    constexpr double SLOW_RAY_TARGET_SPEED_SQ = 25.0;

    // Squares of fractions of the screen.
    constexpr float TARGET_LEAD_MARK_PICK_SQ = 0.003f;
    constexpr float LEAD_MARK_PICK_SQ = 0.002f;
    // So close to the mouse the aim point jumps to the mark.
    constexpr float LEAD_MARK_SNAP_SQ = 0.001f;

    constexpr float NO_GUN_RANGE = 1.0e10f;

    constexpr float NO_MISSILE_DISTANCE_SQ = 1.0e12f;

    // Seconds per meter to the closest missile.
    constexpr float MISSILE_BLINK_SECONDS_PER_METRE = 0.001f;

    // Meters.
    constexpr float TRAIL_ALERT_RANGE = 500.0f;

    // Pixels.
    float s_LeadMarkLineWidth = 2.0f;
    // The lines fade to the ends.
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

// Helpers local to this file.
namespace
{
    // Normalized.
    Vector CursorRayDirection(ICamera* camera, int cursorX, int cursorY)
    {
        Vector direction;
        camera->Unproject(&direction, (float)cursorX, (float)cursorY);
        double const invLength = 1.0 / std::sqrt((double)direction.y * direction.y +
                                                 (double)direction.z * direction.z +
                                                 (double)direction.x * direction.x);
        direction.x = (float)(direction.x * invLength);
        direction.y = (float)(direction.y * invLength);
        direction.z = (float)(direction.z * invLength);
        return direction;
    }
} // namespace

// Asteroids that move and can be hit.
// Retail: 0x004f1dd0
void CHUDTargetableObjects::CollectLeadMarkers()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    ICamera* const camera = GetClientSoundListenerObject();
    int const lastColumn = (int)g_RenderSurfaceWidth - 1;
    int const lastRow = (int)g_RenderSurfaceHeight - 1;

    ClientGameobjKind const kind = ClientGameobjKind::DYNAMIC_ASTEROID;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        if (gameobj->IsDead())
            continue;
        CObject* const object = CObjectOfObjRW(gameobj);
        CObject const* const engine = ObjectCast<CObject>(object, CObject::CLASS_OBJECT);
        if (!PhySys::GetCollisionState(engine))
            continue;

        // Only marks inside of the screen.
        IObjRW* const objRW = gameobj;
        Vector screen = {0.0f, 0.0f, 0.0f};
        if (!camera->ProjectVec(&screen, &objRW->GetPosition()))
            continue;
        bool clamped = false;
        if (screen.x < 0.0f)
        {
            screen.x = 0.0f;
            clamped = true;
        }
        else if (screen.x > (double)lastColumn)
        {
            screen.x = (float)lastColumn;
            clamped = true;
        }
        if (screen.y < 0.0f)
        {
            screen.y = 0.0f;
            clamped = true;
        }
        else if (screen.y > (double)lastRow)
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

        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.Target.Set(gameobj);
        marker.LeadWorld = lead;
        marker.LeadScreen = {0.0f, 0.0f, 0.0f};
        ICamera* const leadCamera = GetClientSoundListenerObject();
        leadCamera->ProjectVec(&marker.LeadScreen, &marker.LeadWorld);
    }
}

// The mark of the target is three times as large as the others.
// Retail: 0x004f2070
void CHUDTargetableObjects::DrawLeadMarkers()
{
    IObjRW* const player = GetPlayerObjRW();
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);

    unsigned long const edgeColor = ((unsigned long)s_LeadMarkColour.r << 16) |
                                    ((unsigned long)s_LeadMarkColour.g << 8) |
                                    (unsigned long)s_LeadMarkColour.b;
    unsigned long const color = ((unsigned long)s_LeadMarkColour.a << 24) | edgeColor;

    // Other objects than these have no mark.
    for (HUDLeadMarker const& marker : m_LeadMarkers)
    {
        IObjRW* const object = WatchedObject(marker.Target);
        if (object == nullptr)
            continue;
        unsigned type = 0;
        object->GetType(type);
        float size = 0.0f;
        // The size follows the height on a wide screen, as the rest of the interface. Freelancer
        // 1.1 uses the width.
        float const unit = (float)(WidescreenEquivalentSurfaceWidth() * LEAD_MARK_UNIT);
        if (object == playerTarget)
            size = unit * TARGET_LEAD_MARK_UNITS;
        else if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT | OBJ_CRUISER | OBJ_TRANSPORT | OBJ_MINING | OBJ_GUIDED | OBJ_MINE)) != 0)
            size = unit * 2.0f;
        else
            continue;
        if (size == 0.0f)
            continue;

        float const x = marker.LeadScreen.x;
        float const y = marker.LeadScreen.y;
        Vector const leftEnd = {x - size, y, 0.0f};
        Vector const rightEnd = {x + size, y, 0.0f};
        Win3DImmedDrawLine(&leftEnd, &rightEnd, color, edgeColor, s_LeadMarkLineWidth);
        Vector const topEnd = {x, y - size, 0.0f};
        Vector const bottomEnd = {x, y + size, 0.0f};
        Win3DImmedDrawLine(&topEnd, &bottomEnd, color, edgeColor, s_LeadMarkLineWidth);
    }
}

// The mark that is closest to the camera among those near the mouse. The attitude of its object
// sets the cursor, also when the weapons aim at the mouse.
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

    bool const rayUsed = LatchRayTargetAttitude(player);

    // As fractions of the screen from its centre.
    ICamera* const camera = GetClientSoundListenerObject();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const width = (int)g_RenderSurfaceWidth;
    double const height = (int)g_RenderSurfaceHeight;
    float bestScreenDistSq = FLT_MAX;
    float bestDepthSq = FLT_MAX;
    AttitudeClass bestAttitude = ATTITUDE_NEUTRAL;
    float const halfWidth = (float)(width * 0.5);
    float const cursorFracX = (float)((cursorX - halfWidth) / width);
    float const halfHeight = (float)(height * 0.5);
    float const cursorFracY = (float)((cursorY - halfHeight) / height);
    if (rayUsed)
        bestDepthSq = m_RayHit.Distance * m_RayHit.Distance;

    HUDLeadMarker const* best = nullptr;
    for (HUDLeadMarker const& marker : m_LeadMarkers)
    {
        IObjRW* const object = WatchedObject(marker.Target);
        float const screenLimitSq = (object->GetID() == playerTargetID) ? TARGET_LEAD_MARK_PICK_SQ
                                                                           : LEAD_MARK_PICK_SQ;
        double const dx = cursorFracX - ((double)marker.LeadScreen.x - halfWidth) / width;
        double const dy = cursorFracY - ((double)marker.LeadScreen.y - halfHeight) / height;
        double const screenDistSq = dy * dy + dx * dx;
        if (!(screenDistSq < screenLimitSq))
            continue;
        Vector const offset = marker.LeadWorld - *camera->GetPosition();
        double const depthSq = (double)offset.z * offset.z +
                               (double)offset.y * offset.y +
                               (double)offset.x * offset.x;
        if (!(depthSq < bestDepthSq))
            continue;
        bestScreenDistSq = (float)screenDistSq;
        bestDepthSq = (float)depthSq;
        best = &marker;
        bestAttitude = GetAttitudeClass(player, object);
        m_FireAttitudeID = object->GetID();
    }

    // The aim point jumps to a mark that is very close to the mouse, except with
    // GAME_OPT_AUTO_AIM 5.
    m_FireAttitudeFlag = false;
    if (best != nullptr)
    {
        m_FireAttitudeFlag = true;
        m_FireAttitude = bestAttitude;
        bool const autoAim5 =
            GetGameOption(GAME_OPT_PLAYER_GROUP) > 0 && GetGameOption(GAME_OPT_AUTO_AIM) == 5;
        if (!autoAim5 && bestScreenDistSq < LEAD_MARK_SNAP_SQ)
        {
            m_AimPoint = best->LeadWorld;
            return;
        }

        // Otherwise the weapons aim at the mouse, at the distance of the mark.
        Vector const direction = CursorRayDirection(camera, cursorX, cursorY);
        Vector const* const cameraPos = camera->GetPosition();
        double const dx = (double)best->LeadWorld.x - cameraPos->x;
        double const dy = (double)best->LeadWorld.y - cameraPos->y;
        double const dz = (double)best->LeadWorld.z - cameraPos->z;
        double const distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        Vector reach;
        reach.x = (float)(direction.x * distance);
        reach.y = (float)(direction.y * distance);
        reach.z = (float)(direction.z * distance);
        m_AimPoint = reach + *camera->GetPosition();
        return;
    }

    // Without a mark the aim point lies at the range of the guns or at the object under the
    // mouse.
    Vector const direction = CursorRayDirection(camera, cursorX, cursorY);
    float gunRange = 0.0f;
    CShip* const playerShip = HUDShipOfObjRw(player);
    if (!playerShip->GetFarthestActiveGunRange(gunRange))
        gunRange = NO_GUN_RANGE;

    float reach = gunRange;
    if (rayUsed && m_RayHit.Distance < gunRange)
        reach = m_RayHit.Distance;
    m_AimPoint = direction * reach + *camera->GetPosition();
}

bool CHUDTargetableObjects::LatchRayTargetAttitude(IObjRW* player)
{
    CObject* const rayTarget = m_RayHit.Object;
    if (rayTarget == nullptr || !IsObjectClass(rayTarget, CObject::CLASS_SIMPLE))
        return false;
    double const speedSq = LengthSquaredX87(rayTarget->GetVelocity());
    CSimple const* const simple = static_cast<CSimple const*>(rayTarget);
    if (!(speedSq < SLOW_RAY_TARGET_SPEED_SQ) ||
        (simple->GetType() & (OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_LOOT)) == 0)
    {
        return false;
    }
    CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->GetID(), ANY_GAMEOBJ_KIND);
    if (gameobj != nullptr)
    {
        m_FireAttitude = GetAttitudeClass(player, gameobj);
        m_FireAttitudeID = gameobj->GetID();
    }
    return true;
}

// The first missile starts the voice, the closest one sets the speed of the blinking.
// Retail: 0x004f18d0
void CHUDTargetableObjects::UpdateMissileAlert()
{
    bool toggled = false;
    double const timer = GetClientFrameTimeCapped() + m_MissileBlinkTimer;
    m_MissileBlinkTimer = (float)timer;
    if (!NotBelow(timer, MISSILE_BLINK_MIN_PERIOD))
        return;
    if (!(timer < m_MissileBlinkPeriod))
    {
        m_MissileBlinkOn = !m_MissileBlinkOn;
        m_MissileBlinkTimer = 0.0f;
        toggled = true;
    }

    // Only missiles that follow the player.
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
            double const dx = (double)playerPos.x - missilePos.x;
            double const dy = (double)playerPos.y - missilePos.y;
            double const dz = (double)playerPos.z - missilePos.z;
            double const distanceSq = dz * dz + dy * dy + dx * dx;
            if (!(distanceSq < nearestSq))
                continue;
            nearestSq = (float)distanceSq;
            any = true;
            if (m_MissileWarned)
                continue;
            m_MissileWarned = true;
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

    // Each change of the light plays a sound.
    m_MissileAlert->SetVisible(any && !m_MissileBlinkOn);
    m_MissileWarned = any;
    if (!any)
    {
        m_MissileBlinkPeriod = MISSILE_BLINK_MIN_PERIOD;
        return;
    }
    if (toggled)
        PlayOrRewindUISoundSlot(UI_SOUND_INCOMING_MISSILE);
    m_MissileBlinkPeriod = std::max<float>(
        std::sqrt(nearestSq) * MISSILE_BLINK_SECONDS_PER_METRE, MISSILE_BLINK_MIN_PERIOD);
}

// Blinks while another ship follows closely.
// Retail: 0x004f1800
void CHUDTargetableObjects::UpdateTrailAlert()
{
    double const timer = GetClientFrameTimeCapped() + m_TrailBlinkTimer;
    m_TrailBlinkTimer = (float)timer;
    if (!NotBelow(timer, TRAIL_BLINK_PERIOD))
        return;
    if (!(timer < m_TrailBlinkPeriod))
    {
        m_TrailBlinkTimer = 0.0f;
        m_TrailBlinkPeriod = TRAIL_BLINK_PERIOD;
        m_TrailBlinkOn = !m_TrailBlinkOn;
    }

    bool show = false;
    CEqObj* const playerShip = HUDShipOfObjRw(GetPlayerObjRW());
    if (playerShip != nullptr)
    {
        IBehaviorManager* const behavior = playerShip->GetBehaviorInterface();
        if (behavior != nullptr && behavior->GetClosestTrailingShip() < TRAIL_ALERT_RANGE &&
            !m_TrailBlinkOn)
        {
            show = true;
        }
    }
    m_TrailAlert->SetVisible(show);
}

// Once per second.
// Retail: 0x004f1b40
void CHUDTargetableObjects::UpdateLagAlert()
{
    if (SinglePlayer())
        return;
    double const timer = GetClientFrameTimeCapped() + m_LagTimer;
    m_LagTimer = (float)timer;
    if (!NotBelow(timer, LAG_CHECK_SECONDS))
        return;
    m_LagTimer = (float)(timer - LAG_CHECK_SECONDS);

    bool const slow = CDPClient::GetPingDelay() > LAG_ALERT_PING_MS;
    if (CDPClient::GetPingDelay() > LAG_ALERT_SEVERE_PING_MS)
    {
        m_LagBlinkOn = !m_LagBlinkOn;
        m_LagAlert->SetMeshColours(g_NNPaletteRed, g_NNPaletteRed);
    }
    else
    {
        m_LagBlinkOn = false;
        m_LagAlert->SetMeshColours(g_NNPaletteAmber, g_NNPaletteAmber);
    }
    m_LagAlert->SetVisible(slow && !m_LagBlinkOn);
}
