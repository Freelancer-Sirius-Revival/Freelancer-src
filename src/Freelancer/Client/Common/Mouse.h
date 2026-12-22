// Mouse input: the DirectInput device, its event queue and the software cursor, whose shapes come
// from mouse.ini [Cursor].
//
// Retail: freelancer.exe, Client\cmn\mouse.cpp.

#pragma once

// While the mouse is active, the position of the software cursor follows the DirectInput movement,
// scaled by the surface width. The Windows cursor's position is read only when the mouse becomes
// active.

#include "Common/ColorRGBA8.h"
#include "Interface/EventHandler.h"

#include <stddef.h>

// One queued input event. Record is what KeyMapRouteMouseEvent takes.
struct MouseEvent
{
    // Key is -1 - button (-9 for the wheel).
    HUDCmdRecord Record;
    bool Move;
    unsigned ButtonIndex;       // 0..7 buttons, 8 wheel
};

// Whether the cursor may not leave the window (the setting or mouse flight).
bool MouseConfinedInWindow();

// WM_MOUSEMOVE: with input focus, activate the mouse; the cursor jumps to the Windows cursor.
void ClientInputOnMouseMove();
// WM_SETFOCUS: activate the mouse and take the input focus.
void ClientInputOnFocusGained();
// WM_KILLFOCUS: deactivate the mouse and give up the input focus.
void ClientInputOnFocusLost();

// Enabling needs full screen or the window to have the focus. In full screen the cursor stops at
// the edges of the surface instead of leaving it. width and height are ignored.
void MouseSetEnabled(bool enable, int width, int height, bool fullscreen);

// Empty the event queue: a move posts USER_MOVE, buttons and the wheel go to the key map, and a
// left press that the key map does not use goes to NNMainButtonOnUnclaimedMouse.
void MouseDispatchEvents();

// Read the device, move the cursor, queue the events and draw the cursor. Does nothing until the
// cursors are loaded. Call it last in the frame, so that the cursor is on top.
void MouseFrameUpdate();

// Load the shapes and cursors of mouse.ini and select "DEFAULT".
void MouseInitCursors();
// Release the device and free the cursors and their shapes.
void MouseShutdown();

// Select a cursor by its nickname. "DEFAULT" selects the name that the last call with setDefault
// stored; a null or unknown name selects no cursor.
void MouseSetCursor(char const* name, bool setDefault);
bool MouseIsArrowCursor();

// The position and the wheel total; null pointers are skipped.
void GetClientSoftwareCursor(int* outX, int* outY, int* outZ);
// The wheel movement of the last frame, in notches.
int GetClientMouseWheel();
// The delta of a WM_MOUSEWHEEL, 120 per notch. Used only with [Mouse] touchpad_scrolling, and only
// while DirectInput reports no wheel movement.
bool MouseOnWindowWheel(int delta);
// Bit n is set while button n is down.
unsigned GetClientMouseButtons();
// The "mouse_speed" option, 0..1.
void ApplyMouseSpeedOption(float value);

// In full screen, move the software cursor to the Windows cursor, so that it does not start in the
// top left corner. A window does this whenever the mouse becomes active.
void MouseCursorToSystemCursor();

enum TargetCursorVariant : int
{
    TARGET_CURSOR_GROUP_MEMBER = 0,
    TARGET_CURSOR_TRADE_REQUEST = 1,
    TARGET_CURSOR_VARIANT_COUNT = 2,
};

// When the current cursor is one of the attitude cursors (friendly, neutral, hostile) or fire
// cursors (fire_friendly, fire_neutral, fire), draw a coloured copy of "neutral" or "fire_neutral"
// in its place for this frame.
void MouseUseTargetCursorVariant(TargetCursorVariant variant, ColorRGBA8 const& colour);

// Whether the software cursor is drawn.
bool GetClientMouseCursorDrawFlag();
void SetClientMouseCursorDrawFlag(bool value);
