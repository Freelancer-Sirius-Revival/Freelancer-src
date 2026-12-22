// Private to HUDTargetableObjects.cpp and its parts (Pick, OffScreen, Alerts) and
// HUDHazardWarning.cpp: the constants, helpers and variables more than one of them uses.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#pragma once

class CClientGameobj;
struct CObject;
struct CSolar;
struct HUDContactRecord;
struct IObjRW;
struct Vector;

// The depth of the HUD plane the labels and tiles are drawn on.
constexpr float HUD_PLANE_DEPTH = -1.0f;

// The depth of the waypoint and off-screen arrows, slightly behind the HUD plane.
constexpr float EDGE_ARROW_DEPTH = -1.3f;

// The pick radius of the waypoint arrows (DrawWaypointArrow and the off-screen waypoint pair),
// in arrow-plane units before the scale to screen pixels.
constexpr float WAYPOINT_ARROW_PICK_SCALE = 0.02733f;

// A ray-picked object counts only while the player is closer than this many of its radii
// (RebuildContacts and PickUnderCursor).
constexpr double RAY_PICK_MAX_RADII = 45.0;

// The shortest blink period of the incoming-missile alert, its value before the first missile.
constexpr float MISSILE_BLINK_MIN_PERIOD = 0.1f;

// The blink period of the trailing-ship alert.
constexpr float TRAIL_BLINK_PERIOD = 0.5f;

// The lag alert is checked once per this many seconds.
constexpr float LAG_CHECK_SECONDS = 1.0f;

// Return the object behind a handle, or null if the handle is empty.
CObject* CObjectOfObjRW(IObjRW* objRW);

// The client object of the solar's parent; null without a parent or when it is not known.
CClientGameobj* ParentSolarObject(CSolar const* solar);

// The object is a ship whose vibe has an affiliation.
bool IsShipWithAffiliation(IObjRW* object);

// An object id the Render tree forces as the pick (written by DrawOffScreenContact; cleared
// by DrawTargetReticle, DrawWaypointArrow and DrawOffScreenContact). Read by PickUnderCursor
// only.
extern unsigned g_HUDPickOverrideID;

// The waypoint record the Render tree found under the cursor (written by DrawWaypointArrow
// and DrawOffScreenContact; cleared by Render and DrawOffScreenContact). Read by
// PickUnderCursor only.
extern HUDContactRecord const* g_HUDHoverRecord;

// The test every alert timer uses: only an ordered "below" stops; above, equal or unordered
// goes on.
bool NotBelow(double value, float limit);

// The cursor lies inside the square of half size radius around screen, edges included.
bool CursorInBracket(Vector const& screen, float radius, int cursorX, int cursorY);

// Where the direction to local, a point in the listener camera's frame, leaves the view at depth
// EDGE_ARROW_DEPTH, at the given fraction of the side edge or of the top / bottom edge.
Vector EdgeArrowPoint(Vector const& local, float sideFraction, float topFraction);

// The cursor lies within scale arrow-plane units of an edge arrow's point on the screen.
bool IsCursorOverEdgeArrow(Vector const& arrowPos, float scale);

// Queues a hazard voice line (NNVoiceEnqueue).
void QueueHazardVoiceLine(unsigned voiceID);
