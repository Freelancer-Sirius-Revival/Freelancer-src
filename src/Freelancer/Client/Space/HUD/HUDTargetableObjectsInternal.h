// Used by the source files of the marks on objects in space.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#pragma once

#include "Common/ColorRGBA8.h"

class CClientGameobj;
struct ButtonMontageTile;
struct CObject;
struct HUDContactRecord;
struct HUDMeshRect;
struct IObjRW;
struct Transform;
struct Vector;

// Depth of labels and tiles.
constexpr float HUD_PLANE_DEPTH = -1.0f;

// Depth of the arrows at the border of the screen.
constexpr float EDGE_ARROW_DEPTH = -1.3f;

// Width of the labels.
constexpr float LABEL_WIDTH = 0.171f;

// Largest half size of a bracket, in pixels.
constexpr float PROJECT_RADIUS_MAX = 100.0f;

// The cached texts are made for no object yet.
constexpr int NAME_CACHE_NONE = -1;
constexpr int TOUGHNESS_NONE = -1;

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

// The station that object is a part of. Null when it is no part and when the station is not in
// space.
CClientGameobj* ParentSolarObject(const CObject* object);

// Only such ships are marked.
bool IsShipWithAffiliation(const IObjRW* object);

// Amber for an object that speaks in the comm window, violet for a waypoint, otherwise as
// HUDTargetMarkerColor.
ColorRGBA8 ContactMarkerColor(const IObjRW* object, bool waypoint);

// What the bars of the target show. The fractions are 0 to 1.
struct HUDTargetBars
{
    bool HasHealth = false;     // not for moons, planets and solars that cannot be destroyed
    bool HasShield = false;     // only for a shield with hit points
    float Health = 0.0f;
    float Shield = 0.0f;
};

HUDTargetBars GetTargetBars(const CObject* object);

// The plane of the mesh that the bars belong to.
enum class BarPlane
{
    XY,
    XZ,
};

// Background, filled part and frame of the bars. place is in front of the camera.
void DrawTargetBars(const HUDTargetBars& bars, const HUDMeshRect& healthRect, const HUDMeshRect& shieldRect,
                    const Transform& place, BarPlane plane);

// An arrow at the border of the screen on its dark background. Draws nothing when one of the tiles
// is missing.
void DrawEdgeArrowTiles(const ButtonMontageTile* background, const ButtonMontageTile* arrow,
                        const Vector& pos, const ColorRGBA8& color, float size, float angle);

// radius is half the size of the bracket in pixels.
bool CursorInBracket(const Vector& screen, float radius, int cursorX, int cursorY);

// The point at the border of the view in the direction of local, which is in the space of the
// camera. The fractions move it inwards.
Vector EdgeArrowPoint(const Vector& local, float sideFraction, float topFraction);

// scale is in units at EDGE_ARROW_DEPTH.
bool IsCursorOverEdgeArrow(const Vector& arrowPos, float scale);

void QueueHazardVoiceLine(VoiceLineID lineID);
