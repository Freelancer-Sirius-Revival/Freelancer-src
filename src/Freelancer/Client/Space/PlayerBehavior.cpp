// The player behaviour command forwarders and the player ship lookup.
//
// The declarations are in PlayerBehavior.h.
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

// Whether mouse flight steers the ship in the turret view ([TurretView] mouse_flies_ship).
bool g_TurretViewMouseFliesShip = false;

float g_PlayerKeyRoll = 0.0f;

// Helpers local to this file.
namespace
{
    // The clamped throttle is kept here rather than on any object, and GetLastPlayerThrottle
    // both refreshes and returns it.
    float s_PlayerThrottle = 0.0f;

    // See the mouse-flight lock toggle section in the header.
    bool s_MouseFlightLocked = false;

    // UpdateMouseFlightDirection's own state.
    float s_MouseFlightHoldTimer = 0.0f;    // seconds accumulated this hold
    bool s_MouseFlightEngaged = false;      // hold threshold reached during steering
    bool s_MouseFlightButtonTrigger = false;// OnMouseFlightRawMessage's one-shot
    float s_MouseFlightOriginX = 0.0f;      // cursor X latched at timer==0
    // Cursor Y latched at timer==0 (the same invert-aware reading as every other cursor Y below).
    float s_MouseFlightOriginY = 0.0f;

    // The hold threshold.
    constexpr float MOUSE_FLIGHT_HOLD_THRESHOLD = 0.25f;

    // Moving the cursor more than MOUSE_FLIGHT_CANCEL_RADIUS pixels at a render surface
    // MOUSE_FLIGHT_REFERENCE_WIDTH pixels wide (scaled by the width) ends the hold at once.
    constexpr double MOUSE_FLIGHT_REFERENCE_WIDTH = 800.0;
    constexpr double MOUSE_FLIGHT_CANCEL_RADIUS = 50.0;

    // The bit of GetClientMouseButtons() for the left button (Mouse.cpp).
    constexpr unsigned MOUSE_BUTTON_LEFT = 0x1;

    // The throttle range.
    constexpr float PLAYER_THROTTLE_MIN = -1.0f;
    constexpr float PLAYER_THROTTLE_MAX = 1.0f;

    // Apply inversion using the lock and hold state at the time of each cursor reading.
    int MouseFlightAdjustedCursorY(int rawCursorY)
    {
        bool const lockOrHoldReady =
            (!NNMainButtonHasActivePanel() && s_MouseFlightLocked) ||
            (s_MouseFlightHoldTimer >= MOUSE_FLIGHT_HOLD_THRESHOLD);
        // The created surface height.
        if (lockOrHoldReady && GetGameOption(GAME_OPT_INVERSE_MOUSE) != 0)
            return (int)g_RenderSurfaceHeight - rawCursorY;
        return rawCursorY;
    }

    // The lines every function in this family opens with.
    IBehaviorManager* PlayerBehaviorManager()
    {
        // The result goes straight into GetBehaviorManager, null included -- Common's own entry
        // test is what turns a missing ship into a null manager.
        return GetBehaviorManager(GetPlayerObjRW());
    }

    // Shared preamble of GetPlayerEngineCruiseActive / GetPlayerEngineIsActive: the player's CEqObj read directly (not
    // through GetBehaviorManager), class-tested as a ship. The object is reached through its
    // CBase sub-object, null tested.
    CEqObj* GetPlayerShipEqObj()
    {
        IObjRW* const objRW = GetPlayerObjRW();
        CBase* const base = static_cast<IObjInspectImpl*>(objRW);
        if (base == nullptr)
            return nullptr;

        CEqObj* const eqObj = static_cast<CEqObj*>(base->Cobject());
        if (eqObj == nullptr)
            return nullptr;

        if (!IsObjectClass(eqObj, CObject::CLASS_SHIP))
            return nullptr;

        return eqObj;
    }

    // Shared tail of GetPlayerEngineCruiseActive / GetPlayerEngineIsActive: the player's engine equipment, or null.
    CEEngine* GetPlayerEngineEquip()
    {
        CEqObj* const ship = GetPlayerShipEqObj();
        if (ship == nullptr)
            return nullptr;

        CEquip* const eq = const_cast<CEquip*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
        return CEEngine::Cast(eq);
    }

    // IBehaviorManager::UpdateCurrentBehaviorDirection, unless the direction is not zero and the
    // rear view is up, or the turret view is up and turretViewBlocks is set. NaN is not zero.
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

    // SetPlayerCruise(false) also sets the throttle to 0 ([Cruise] zero_throttle_on_exit).
    bool s_ZeroThrottleOnCruiseExit = false;

    // Whether mouse flight keeps the roll of the roll keys ([Controls] roll_in_mouse_flight).
    bool s_RollInMouseFlight = true;

    const DecompExtended::Key PLAYER_BEHAVIOR_KEYS[] = {
        DecompExtended::Bool("TurretView", "mouse_flies_ship", &g_TurretViewMouseFliesShip, false,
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
                           "The roll keys roll the ship also while it is steered by mouse "
                           "flight; otherwise mouse flight holds the roll at zero. In "
                           "multiplayer this gives the player rolling while steering with the "
                           "mouse, which the stock game does not allow."),
    };

    DecompExtended::Registration s_PlayerBehaviorKeysRegistration(PLAYER_BEHAVIOR_KEYS);
} // namespace

// Retail: 0x0054baf0
IObjRW* GetPlayerObjRW()
{
    // A null watchable yields a null object.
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

// Clamp the requested throttle and cancel cruise at exactly zero.
// Retail: 0x004c7af0
void SetPlayerThrottle(float throttle)
{
    // The argument is stored first, unclamped.
    s_PlayerThrottle = throttle;

    // The low bound is compared as a double, the high as a float.
    if ((double)throttle < (double)PLAYER_THROTTLE_MIN)
        s_PlayerThrottle = PLAYER_THROTTLE_MIN;
    else if (throttle > PLAYER_THROTTLE_MAX)
        s_PlayerThrottle = PLAYER_THROTTLE_MAX;

    IBehaviorManager* const manager = PlayerBehaviorManager();
    if (manager != nullptr)
        manager->UpdateCurrentBehaviorThrottle(s_PlayerThrottle);

    // A zero throttle (ordered equal only) cancels cruise.
    if (s_PlayerThrottle != 0.0f)
        return;

    // The manager is fetched again rather than reused.
    IBehaviorManager* const again = PlayerBehaviorManager();
    if (again != nullptr)
        again->UpdateCurrentBehaviorCruise(false);
}

// Refresh the cached throttle from the ship, returning zero if the ship is gone.
// Retail: 0x004c7a00
float GetLastPlayerThrottle()
{
    // GetThrottle's result is discarded.
    if (GetPlayerObjRW() == nullptr)
        return 0.0f;

    IObjRW* const player = GetPlayerObjRW();
    player->GetThrottle(s_PlayerThrottle);
    return s_PlayerThrottle;
}

// Retail: 0x004c78d0
void SetPlayerBehaviorDirectionGated(float x, float y, float z)
{
    SetDirectionUnlessViewBlocks(x, y, z, g_TurretViewKeysTurnCamera);
}

// Decomp-only.
CShip* GetPlayerShipObject()
{
    return static_cast<CShip*>(GetPlayerShipEqObj());
}

// Retail: 0x004c7b90
bool GetPlayerEngineCruiseActive()
{
    CEEngine* const engine = GetPlayerEngineEquip();
    if (engine == nullptr)
        return false;
    return engine->IsCruiseEngaged();
}

// Retail: 0x004c7be0
bool GetPlayerEngineIsActive()
{
    CEEngine* const engine = GetPlayerEngineEquip();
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

// Retail: 0x004c7c40
void ToggleMouseFlightLock()
{
    s_MouseFlightLocked = !s_MouseFlightLocked;
    PlayOrRewindUISoundSlot(UI_SOUND_TOGGLE_MOUSE_FLIGHT);
}

// Retail: 0x004c80f0
void OnMouseFlightRawMessage(unsigned msg)
{
    // WM_LBUTTONDOWN only.
    if (msg == WM_LBUTTONDOWN)
        s_MouseFlightButtonTrigger = true;
}

// Steer from the cursor after a hold. Dragging beyond the radius ends the delay early.
// Retail: 0x004c7cb0
void UpdateMouseFlightDirection()
{
    CEqObj* const shipEqObj = GetPlayerShipEqObj();
    IBehaviorManager* const shipBehavior =
        (shipEqObj != nullptr) ? shipEqObj->GetBehaviorInterface() : nullptr;

    // The behavior manager's allow-user-steering flag.
    bool suppressMouseFlight = false;
    if (shipBehavior != nullptr)
    {
        suppressMouseFlight = (shipBehavior->GetAllowUserSteering() == 0);
    }

    // The cinematic letterbox, or riding a tradelane, forces the reset path below regardless of
    // the byte above.
    if (IsLetterboxVisible() ||
        (shipEqObj != nullptr && static_cast<CShip*>(shipEqObj)->IsUsingTradelane()))
    {
        suppressMouseFlight = true;
    }

    bool const mouseButtonHeld = (GetClientMouseButtons() & MOUSE_BUTTON_LEFT) != 0;

    if ((!mouseButtonHeld && !s_MouseFlightLocked) || suppressMouseFlight)
    {
        // Reset.
        s_MouseFlightHoldTimer = 0.0f;
        if (!s_MouseFlightEngaged)
            return;

        s_MouseFlightEngaged = false;
        s_MouseFlightButtonTrigger = false;

        IBehaviorManager* const manager = PlayerBehaviorManager();
        if (manager == nullptr)
            return;

        // With roll_in_mouse_flight a held roll key keeps rolling.
        Vector zero;
        zero = {0.0f, 0.0f, s_RollInMouseFlight ? g_PlayerKeyRoll : 0.0f};
        manager->UpdateCurrentBehaviorDirection(zero);
        return;
    }

    if (!(s_MouseFlightButtonTrigger || s_MouseFlightLocked))
        return;

    // Not engaged yet and something under the mouse: the timer goes back to zero.
    if (!s_MouseFlightEngaged && Win3DGetHover() != nullptr)
    {
        s_MouseFlightHoldTimer = 0.0f;
        return;
    }

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);

    // Only an ordered-equal zero timer latches the origin.
    if (s_MouseFlightHoldTimer == 0.0f)
    {
        s_MouseFlightOriginX = (float)cursorX;
        s_MouseFlightOriginY = (float)MouseFlightAdjustedCursorY(cursorY);
    }

    // The sum is stored as float; the unrounded sum is compared (less or unordered goes to the
    // cancel-radius test).
    double const holdSum = GetClientFrameTimeCapped() + (double)s_MouseFlightHoldTimer;
    s_MouseFlightHoldTimer = (float)holdSum;

    if (holdSum >= (double)MOUSE_FLIGHT_HOLD_THRESHOLD)
    {
        // The half width stays on the FPU.
        double const halfW = (double)(int)g_RenderSurfaceWidth * 0.5;
        float const normX =
            (float)(((double)cursorX - halfW) / halfW);
        // The half height is stored as a float first.
        float const halfH =
            (float)((double)(int)g_RenderSurfaceHeight * 0.5);
        int const adjustedY = MouseFlightAdjustedCursorY(cursorY);
        float const normY = (float)(
            ((double)adjustedY - (double)halfH) /
            (double)halfH);

        // The mouse path's own copy of the gate; the turret view blocks it unless mouse flight
        // flies the ship there. The roll is zero, or the roll keys' with roll_in_mouse_flight.
        SetDirectionUnlessViewBlocks(normX, normY, s_RollInMouseFlight ? g_PlayerKeyRoll : 0.0f,
                                     !g_TurretViewMouseFliesShip);

        s_MouseFlightEngaged = true;
        return;
    }

    // Below the threshold. dx is stored as a float, dy stays on the FPU. Only an ordered
    // r*r < sum forces the timer to the threshold.
    float const deltaX = (float)((double)cursorX - (double)s_MouseFlightOriginX);
    int const adjustedY2 = MouseFlightAdjustedCursorY(cursorY);
    double const deltaY = (double)adjustedY2 - (double)s_MouseFlightOriginY;
    double const cancelRadius =
        MOUSE_FLIGHT_REFERENCE_WIDTH / (double)(int)g_RenderSurfaceWidth * MOUSE_FLIGHT_CANCEL_RADIUS;
    double const distSq =
        (double)deltaX * (double)deltaX + deltaY * deltaY;
    if (cancelRadius * cancelRadius < distSq)
        s_MouseFlightHoldTimer = MOUSE_FLIGHT_HOLD_THRESHOLD;
}

bool MouseFlightUsesCursor()
{
    // A panel can suspend mouse flight without clearing the toggle. The hold timer
    // also resets when a cutscene, trade lane or autopilot takes over steering.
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

// Variables local to this file.
namespace
{
    // The server's "target_window" / "status_window" interface notification parameters
    // (IClientImpl::SendServerCfgInterfaceNotification). Only the setters below write them;
    // nothing reads them.
    float s_TargetWindowNotification = 0.0f;
    float s_StatusWindowNotification = 0.0f;
} // namespace

// Retail: 0x004c83a0
void SetTargetWindowNotification(float value)
{
    s_TargetWindowNotification = value;
}

// Retail: 0x004c83b0
void SetStatusWindowNotification(float value)
{
    s_StatusWindowNotification = value;
}
