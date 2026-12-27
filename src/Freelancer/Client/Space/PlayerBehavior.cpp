// Commands from the player to the behavior of his ship, and mouse flight.
//
// Retail: freelancer.exe, the player behaviour command family and GetPlayerObjRW.

#include "PlayerBehavior.h"

#include "PlayerSpawn.h"

#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Ship.h"
#include "Common/DecompExtended.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUD_Status.h"
#include "Common/Mouse.h"
#include "Interface/UISounds.h"
#include "NeuroNet/NNModal.h"
#include "Letterbox.h"
#include "Interface/Win3D.h"

// Helpers local to this file.
namespace
{
    float s_PlayerThrottle = 0.0f;

    // The roll of the keys, which mouse flight keeps with [Controls] roll_in_mouse_flight.
    float s_PlayerKeyRoll = 0.0f;

    bool s_MouseFlightLocked = false;

    float s_MouseFlightHoldTimer = 0.0f;    // seconds
    bool s_MouseFlightEngaged = false;      // the ship is steered now
    bool s_MouseFlightButtonTrigger = false;// an unclaimed press of the left button since the last flight
    float s_MouseFlightOriginX = 0.0f;
    float s_MouseFlightOriginY = 0.0f;

    // Seconds.
    constexpr float MOUSE_FLIGHT_HOLD_THRESHOLD = 0.25f;

    // A cursor that moves farther than this ends the delay at once. In pixels for a surface that
    // is MOUSE_FLIGHT_REFERENCE_WIDTH wide.
    constexpr double MOUSE_FLIGHT_REFERENCE_WIDTH = 800.0;
    constexpr double MOUSE_FLIGHT_CANCEL_RADIUS = 50.0;

    constexpr unsigned MOUSE_BUTTON_LEFT = 0x1;

    constexpr float PLAYER_THROTTLE_MIN = -1.0f;
    constexpr float PLAYER_THROTTLE_MAX = 1.0f;

    // Inverts the reading while the mouse steers or the delay is over.
    int MouseFlightAdjustedCursorY(int rawCursorY)
    {
        bool const lockOrHoldReady =
            (!NNMainButtonHasActivePanel() && s_MouseFlightLocked) ||
            (s_MouseFlightHoldTimer >= MOUSE_FLIGHT_HOLD_THRESHOLD);
        if (lockOrHoldReady && GetGameOption(GAME_OPT_INVERSE_MOUSE) != 0)
            return (int)g_RenderSurfaceHeight - rawCursorY;
        return rawCursorY;
    }

    IBehaviorManager* PlayerBehaviorManager()
    {
        return GetBehaviorManager(GetPlayerObjRW());
    }

    CEqObj* GetPlayerShipEqObj()
    {
        IObjRW* const objRW = GetPlayerObjRW();
        CBase const* const base = static_cast<IObjInspectImpl*>(objRW);
        if (base == nullptr)
            return nullptr;

        CEqObj* const eqObj = static_cast<CEqObj*>(base->Cobject());
        if (eqObj == nullptr)
            return nullptr;

        if (!IsObjectClass(eqObj, CObject::CLASS_SHIP))
            return nullptr;

        return eqObj;
    }

    CEEngine* GetPlayerEngineEquip()
    {
        CEqObj const* const ship = GetPlayerShipEqObj();
        if (ship == nullptr)
            return nullptr;

        CEquip* const eq = const_cast<CEquip*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
        return CEEngine::Cast(eq);
    }

    // Only a zero direction gets through in the rear view and, with turretViewBlocks, in the
    // turret view.
    void SetDirectionUnlessViewBlocks(float x, float y, float z, bool turretViewBlocks)
    {
        bool const dirIsZero = (x == 0.0f) && (y == 0.0f);
        if (!dirIsZero && ((turretViewBlocks && HUDStatusIsTurretView()) || HUDStatusIsRearView()))
            return;

        IBehaviorManager* const manager = PlayerBehaviorManager();
        if (manager == nullptr)
            return;

        Vector dir;
        dir = {x, y, z};
        manager->UpdateCurrentBehaviorDirection(dir);
    }

    // [TurretView] mouse_flies_ship
    bool s_TurretViewMouseFliesShip = false;

    // [Cruise] zero_throttle_on_exit
    bool s_ZeroThrottleOnCruiseExit = false;

    // [Controls] roll_in_mouse_flight
    bool s_RollInMouseFlight = true;

    const DecompExtended::Key PLAYER_BEHAVIOR_KEYS[] = {
        DecompExtended::Bool("TurretView", "mouse_flies_ship", &s_TurretViewMouseFliesShip, false,
                           DecompExtended::SIDE_CLIENT,
                           "In the turret view mouse flight steers the ship and the mouse no "
                           "longer turns the turret camera; otherwise the mouse turns the "
                           "camera."),
        DecompExtended::Bool("Cruise", "zero_throttle_on_exit", &s_ZeroThrottleOnCruiseExit, false,
                           DecompExtended::SIDE_CLIENT,
                           "Leaving cruise sets the player's throttle to 0, so the ship slows "
                           "down (by drag) instead of flying on at full throttle."),
        DecompExtended::Bool("Controls", "roll_in_mouse_flight", &s_RollInMouseFlight, true,
                           DecompExtended::SIDE_CLIENT,
                           "The roll keys also work in mouse flight. Off, as in the original, "
                           "they have no effect there. Multiplayer advantage: rolling in mouse "
                           "flight."),
    };

    DecompExtended::Registration s_PlayerBehaviorKeysRegistration(PLAYER_BEHAVIOR_KEYS);
} // namespace

// Retail: 0x0054baf0
IObjRW* GetPlayerObjRW()
{
    return ObjRwFromWatchable(GetPlayerShipWatcher());
}

// Retail: 0x004c7950
void ResetPlayerBehaviorDirection()
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->ResetCurrentBehaviorDirection();
}

// Retail: 0x004c7a30
void SetPlayerStrafeBurst(StrafeDir dir)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorSlideStrafeBurst(dir);
}

// Retail: 0x004c7970
void SetPlayerAfterburner(bool on)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorAfterburner(on);
}

// Retail: 0x004c79a0
void SetPlayerAutoLevel(bool on)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorAutoLevel(on);
}

// Retail: 0x004c79d0
void SetPlayerAutoAvoidance(bool on)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorAutoAvoidance(on);
}

// Retail: 0x004c7a60
void SetPlayerBrakeReverse(bool on)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorBrakeReverse(on);
}

// Retail: 0x004c7a90
void SetPlayerCruise(bool on)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorCruise(on);
    if (!on && s_ZeroThrottleOnCruiseExit)
        SetPlayerThrottle(0.0f);
}

// Retail: 0x004c7ac0
void SetPlayerEngageEngine(bool on)
{
    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorEngageEngine(on);
}

// Retail: 0x004c7af0
void SetPlayerThrottle(float throttle)
{
    s_PlayerThrottle = throttle;

    if (throttle < PLAYER_THROTTLE_MIN)
        s_PlayerThrottle = PLAYER_THROTTLE_MIN;
    else if (throttle > PLAYER_THROTTLE_MAX)
        s_PlayerThrottle = PLAYER_THROTTLE_MAX;

    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorThrottle(s_PlayerThrottle);

    if (s_PlayerThrottle == 0.0f && manager != nullptr)
        manager->UpdateCurrentBehaviorCruise(false);
}

// Reads the throttle from the ship first. 0 without a ship.
// Retail: 0x004c7a00
float GetLastPlayerThrottle()
{
    IObjRW const* const player = GetPlayerObjRW();
    if (player == nullptr)
        return 0.0f;

    player->GetThrottle(s_PlayerThrottle);
    return s_PlayerThrottle;
}

// Retail: 0x004c78d0
void SetPlayerBehaviorDirectionGated(float x, float y, float z)
{
    SetDirectionUnlessViewBlocks(x, y, z, HUDStatusKeysTurnCamera());
}

void SteerPlayerByKeys(float x, float y, float z)
{
    SetPlayerBehaviorDirectionGated(x, y, z);
    s_PlayerKeyRoll = z;
}

CShip* GetPlayerShipObject()
{
    return static_cast<CShip*>(GetPlayerShipEqObj());
}

// Retail: 0x004c7b90
bool GetPlayerEngineCruiseActive()
{
    CEEngine const* const engine = GetPlayerEngineEquip();
    if (engine == nullptr)
        return false;
    return engine->IsCruiseEngaged();
}

// Retail: 0x004c7be0
bool GetPlayerEngineIsActive()
{
    CEEngine const* const engine = GetPlayerEngineEquip();
    if (engine == nullptr)
        return false;
    return engine->IsActive();
}

// Retail: 0x004c7270
bool IsMouseFlightUnlocked()
{
    if (NNMainButtonHasActivePanel())
        return true;
    return !s_MouseFlightLocked;
}

// Retail: 0x004c7c80
bool IsMouseFlightLocked()
{
    if (NNMainButtonHasActivePanel())
        return false;
    return s_MouseFlightLocked;
}

bool MouseFlightSteersInTurretView()
{
    return s_TurretViewMouseFliesShip;
}

// Retail: 0x004c7c40
void ToggleMouseFlightLock()
{
    s_MouseFlightLocked = !s_MouseFlightLocked;
    PlayOrRewindUISoundSlot(UI_SOUND_TOGGLE_MOUSE_FLIGHT);
}

// Retail: 0x004c80f0
void OnMouseFlightRawMessage(unsigned msg)
{
    if (msg == WM_LBUTTONDOWN)
        s_MouseFlightButtonTrigger = true;
}

// Helpers local to this file.
namespace
{
    void ReleaseMouseFlight()
    {
        s_MouseFlightHoldTimer = 0.0f;
        if (!s_MouseFlightEngaged)
            return;

        s_MouseFlightEngaged = false;
        s_MouseFlightButtonTrigger = false;

        IBehaviorManager* const manager = PlayerBehaviorManager();
        if (manager == nullptr)
            return;

        // A roll key that is held down keeps rolling.
        Vector zero;
        zero = {0.0f, 0.0f, s_RollInMouseFlight ? s_PlayerKeyRoll : 0.0f};
        manager->UpdateCurrentBehaviorDirection(zero);
    }
} // namespace

// Once per frame. Steers towards the cursor after the button was down for the time of the
// threshold.
// Retail: 0x004c7cb0
void UpdateMouseFlightDirection()
{
    CEqObj* const shipEqObj = GetPlayerShipEqObj();
    IBehaviorManager const* const shipBehavior =
        (shipEqObj != nullptr) ? shipEqObj->GetBehaviorInterface() : nullptr;

    bool suppressMouseFlight = false;
    if (shipBehavior != nullptr)
    {
        suppressMouseFlight = !shipBehavior->GetAllowUserSteering();
    }

    if (IsLetterboxVisible() ||
        (shipEqObj != nullptr && static_cast<CShip*>(shipEqObj)->IsUsingTradelane()))
    {
        suppressMouseFlight = true;
    }

    bool const mouseButtonHeld = (GetClientMouseButtons() & MOUSE_BUTTON_LEFT) != 0;

    if ((!mouseButtonHeld && !s_MouseFlightLocked) || suppressMouseFlight)
    {
        ReleaseMouseFlight();
        return;
    }

    if (!(s_MouseFlightButtonTrigger || s_MouseFlightLocked))
        return;

    // Over a control the delay starts again.
    if (!s_MouseFlightEngaged && Win3DGetHover() != nullptr)
    {
        s_MouseFlightHoldTimer = 0.0f;
        return;
    }

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);

    // The delay starts here.
    if (s_MouseFlightHoldTimer == 0.0f)
    {
        s_MouseFlightOriginX = (float)cursorX;
        s_MouseFlightOriginY = (float)MouseFlightAdjustedCursorY(cursorY);
    }

    double const holdSum = GetClientFrameTimeCapped() + s_MouseFlightHoldTimer;
    s_MouseFlightHoldTimer = (float)holdSum;

    if (holdSum >= MOUSE_FLIGHT_HOLD_THRESHOLD)
    {
        float const halfW = (int)g_RenderSurfaceWidth * 0.5f;
        float const normX = (cursorX - halfW) / halfW;
        float const halfH = (int)g_RenderSurfaceHeight * 0.5f;
        float const normY = (MouseFlightAdjustedCursorY(cursorY) - halfH) / halfH;

        SetDirectionUnlessViewBlocks(normX, normY, s_RollInMouseFlight ? s_PlayerKeyRoll : 0.0f,
                                     !s_TurretViewMouseFliesShip);

        s_MouseFlightEngaged = true;
        return;
    }

    float const deltaX = cursorX - s_MouseFlightOriginX;
    float const deltaY = MouseFlightAdjustedCursorY(cursorY) - s_MouseFlightOriginY;
    double const cancelRadius =
        MOUSE_FLIGHT_REFERENCE_WIDTH / (int)g_RenderSurfaceWidth * MOUSE_FLIGHT_CANCEL_RADIUS;
    float const distSq = deltaX * deltaX + deltaY * deltaY;
    if (cancelRadius * cancelRadius < distSq)
        s_MouseFlightHoldTimer = MOUSE_FLIGHT_HOLD_THRESHOLD;
}

bool MouseFlightUsesCursor()
{
    // Looks at the timer, too, because the lock stays on while a cutscene, trade lane or the
    // autopilot steers.
    if (g_NNScreenUp || IsClientServerTickPaused() || NNMainButtonHasActivePanel())
        return false;
    return s_MouseFlightHoldTimer > 0.0f && (s_MouseFlightLocked || IsMouseFlightHoldThresholdReached());
}

void ResetMouseFlightState()
{
    s_MouseFlightLocked = false;
    s_MouseFlightHoldTimer = 0.0f;
    s_MouseFlightEngaged = false;
    s_MouseFlightButtonTrigger = false;
    s_MouseFlightOriginX = 0.0f;
    s_MouseFlightOriginY = 0.0f;
}

// Retail: 0x004c7c60
bool IsMouseFlightHoldThresholdReached()
{
    return s_MouseFlightHoldTimer >= MOUSE_FLIGHT_HOLD_THRESHOLD;
}
