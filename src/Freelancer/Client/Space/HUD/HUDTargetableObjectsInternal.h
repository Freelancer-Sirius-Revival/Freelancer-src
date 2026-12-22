// Used by the source files of the marks on objects in space.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#pragma once

class CClientGameobj;
struct CObject;
struct CSolar;
struct HUDContactRecord;
struct IObjRW;
struct Vector;

// Depth of labels and tiles.
constexpr float HUD_PLANE_DEPTH = -1.0f;

// Depth of the arrows at the border of the screen.
constexpr float EDGE_ARROW_DEPTH = -1.3f;

// How close the mouse must be to an arrow of a waypoint, in units at EDGE_ARROW_DEPTH.
constexpr float WAYPOINT_ARROW_PICK_SCALE = 0.02733f;

// An object without a bracket can only be picked closer than this many of its radii.
constexpr double RAY_PICK_MAX_RADII = 45.0;

// Seconds.
constexpr float MISSILE_BLINK_MIN_PERIOD = 0.1f;

// Seconds.
constexpr float TRAIL_BLINK_PERIOD = 0.5f;

// Seconds.
constexpr float LAG_CHECK_SECONDS = 1.0f;

CObject* CObjectOfObjRW(IObjRW* objRW);

// The station that a part belongs to. Null for a solar that is no part or when the station is not
// in space.
CClientGameobj* ParentSolarObject(CSolar const* solar);

// Only such ships are marked.
bool IsShipWithAffiliation(IObjRW* object);

// The object whose arrow at the border of the screen is under the mouse. 0 for none.
extern unsigned g_HUDPickOverrideID;

// The waypoint whose arrow is under the mouse. Null for none.
extern HUDContactRecord const* g_HUDHoverRecord;

bool NotBelow(double value, float limit);

// radius is half the size of the bracket in pixels.
bool CursorInBracket(Vector const& screen, float radius, int cursorX, int cursorY);

// The point at the border of the view in the direction of local, which is in the space of the
// camera. The fractions move it inwards.
Vector EdgeArrowPoint(Vector const& local, float sideFraction, float topFraction);

// scale is in units at EDGE_ARROW_DEPTH.
bool IsCursorOverEdgeArrow(Vector const& arrowPos, float scale);

void QueueHazardVoiceLine(unsigned voiceID);
