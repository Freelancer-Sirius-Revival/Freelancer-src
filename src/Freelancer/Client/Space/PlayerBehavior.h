// Commands from the player to the behavior of his ship, and mouse flight. Without a ship in space
// they do nothing.
//
// Retail: freelancer.exe, the player behaviour command family.

#pragma once

#include "Common/StrafeDir.h"

// Null without a ship.
struct IObjRW;

IObjRW* GetPlayerObjRW();

// Null without a ship.
struct CShip;
CShip* GetPlayerShipObject();

void ResetPlayerBehaviorDirection();

void SetPlayerStrafeBurst(StrafeDir dir);

void SetPlayerAfterburner(bool on);

void SetPlayerAutoLevel(bool on);

void SetPlayerAutoAvoidance(bool on);

void SetPlayerBrakeReverse(bool on);

// Turning cruise off also sets the throttle to 0 with [Cruise] zero_throttle_on_exit.
void SetPlayerCruise(bool on);

void SetPlayerEngageEngine(bool on);

// Clamped to -1..1. Exactly 0 ends cruise.
void SetPlayerThrottle(float throttle);

// The throttle of the ship, 0 without a ship.
float GetLastPlayerThrottle();

// A direction other than zero is ignored in the rear view, and in the turret view while its keys
// turn the camera ([TurretView] steering_keys_turn_camera).
void SetPlayerBehaviorDirectionGated(float x, float y, float z);

// The same for the steering keys. Mouse flight keeps the roll z with [Controls]
// roll_in_mouse_flight.
void SteerPlayerByKeys(float x, float y, float z);

// False without an engine.
bool GetPlayerEngineCruiseActive();

bool GetPlayerEngineIsActive();

// Mouse flight steers while the left button is down or while the lock is on. An open NeuroNet
// panel hides the lock, but does not change it.

bool IsMouseFlightUnlocked();

bool IsMouseFlightLocked();

void ToggleMouseFlightLock();

// Mouse flight also steers the ship in the turret view, and the turret camera does not follow the
// mouse ([TurretView] mouse_flies_ship).
bool MouseFlightSteersInTurretView();

// The press of a mouse button that no control took. The left button starts the delay of mouse
// flight.
void OnMouseFlightRawMessage(unsigned msg);

// Once per frame. After the button was down for 0.25 seconds, or after the cursor moved far
// enough, the ship turns towards the cursor. Over a control the delay starts again. At the end
// the ship stops turning; the roll of a key stays with roll_in_mouse_flight.
void UpdateMouseFlightDirection();

// False while a menu or a panel takes the mouse.
bool MouseFlightUsesCursor();

bool IsMouseFlightHoldThresholdReached();

void ResetMouseFlightState();
