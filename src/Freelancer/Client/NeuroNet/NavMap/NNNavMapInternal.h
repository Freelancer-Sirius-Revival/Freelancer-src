// What the files NNNavMap*.cpp share.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

#include "NNNavMap.h"
#include "Common/Universe.h"

#include <string>
#include <vector>

// Values of the [NavMap] keys of decomp_extended.ini. The defaults are those of Freelancer 1.1.
struct NavMapSettings
{
    float ViewSwitchSeconds = 0.4f;             // view_switch_time
    float ZoomInSeconds = 1.5f;                 // zoom_in_time
    float ZoomOutSeconds = 1.5f;                // zoom_out_time
    double ZoomFactor = 8.6;                    // zoom_factor
    float ZoomedPanLimit = 0.5f;                // zoomed_pan_limit, as a fraction of m_MapSize

    // Grid labels, in screen units.
    float GridLetterStartX = -0.279f;           // grid_letter_start_x
    float GridNumberStartY = 0.252f;            // grid_number_start_y
    float GridSpacing = 0.07f;                  // grid_label_spacing
    float GridLetterY = -0.294f;                // grid_letter_y
    float GridNumberX = -0.309f;                // grid_number_x
    float GridLetterMinX = -0.31f;              // grid_letter_min_x; letters left of it are hidden
    float GridLetterMaxX = 0.23f;               // grid_letter_max_x
    float GridNumberMinY = -0.257f;             // grid_number_min_y; numbers below it are hidden
    float GridNumberMaxY = 0.274f;              // grid_number_max_y

    float PickHalfWidth = 0.35f;                // pick_box_half_width
    float PickHalfHeight = 0.33f;               // pick_box_half_height
    float SystemNameX = -0.274f;                // system_name_x
    float SystemNameY = -0.252f;                // system_name_y
    float LabelTopLimit = -0.198f;              // label_top_limit
    float LabelBottomLimit = 0.192f;            // label_bottom_limit

    // The universe view. The stretch factors also apply to the legend.
    double UniverseStretchX = 1.175;            // universe_map_stretch_x
    double UniverseStretchY = 1.5;              // universe_map_stretch_y
    float UniversePosScale = 0.06666667f;       // universe_pos_scale, per unit of [system] pos
    float UniverseSpan = 200000.0f;             // universe_map_span
    float UniverseOffset = 100000.0f;           // universe_map_offset
    float UniverseLift = 5000.0f;               // universe_map_lift
    float UniverseExtent = 112000.0f;           // universe_map_extent
    float UniverseScale = 1.0f;                 // universe_map_scale
    float JumpLinkWidth = 0.005f;               // jump_link_width
    int StarSizeMin = 3000;                     // universe_star_size_min
    int StarSizeRange = 2000;                   // universe_star_size_range
    bool StarPulse = true;                      // universe_star_pulse
    float StarPulseRate = 0.01f;                // universe_star_pulse_rate
    bool StarHighlightMoves = true;             // universe_star_highlight_moves

    // The system view.
    float SystemExtent = 112000.0f;             // system_map_extent
    bool DrawTradeLanes = true;                 // draw_trade_lanes
    float TradeLaneFrameSeconds = 0.06666667f;  // trade_lane_frame_time
    float PlayerMarkerLimit = 112000.0f;        // player_marker_limit
    float GroupPollSeconds = 1.0f;              // group_position_poll_interval

    // Computed from zoom_factor when the keys are read: the zoomed scale, the zoomed distance per
    // unit of m_MapExtentX and the scale of the zoomed background per unit of zoom.
    float ZoomedScale = 8.6f;
    double ZoomedDistance = 0.11627906976744186;
    float ZoomedMeshScale = 0.11627906560897827f;
    // Computed: the scale of the player marker per unit of [system] pos, universe_pos_scale *
    // universe_map_span.
    float UniverseMarkerScale = 13333.333f;
};

extern NavMapSettings g_NavMapSettings;

// What the player has chosen on the map. A new map starts with the choices of the last one.
struct NavMapChoices
{
    NavMapFilterMode FilterMode = NAV_MAP_FILTER_PHYSICAL;
    NavMapZoneFilter ZoneFilter = NAV_MAP_ZONE_FILTER_NEUTRAL;
    bool ShowLabels = true;
};

extern NavMapChoices g_NavMapChoices;

// The map position of a group member, as the server sends it.
struct NavMapGroupMember
{
    Vector Pos;        // +0x00; that of the base for a docked member
    UniverseBaseID BaseID; // +0x0c; 0 in space
    StarSystemID SystemID; // +0x10
    int RepID;         // +0x14; reputation id
};
static_assert(sizeof(NavMapGroupMember) == 0x18, "server record size");

// The list of the last answer of the server, which the next map also starts with.
extern std::vector<NavMapGroupMember> g_NavMapGroupPositions;

float const NAV_MAP_COLOR_BYTE_SCALE = 255.0f;
// The depth of the zone shading, terrain, trade lanes and group markers.
float const NAV_MAP_ZONE_DEPTH = -0.5499999523162842f;
// The depth of the map in front of the camera, for the point under the cursor.
double const NAV_MAP_PLANE_DEPTH = -0.55;
float const NAV_MAP_RAD_TO_DEG = 57.2957763671875f;

// A waypoint or a stop of the best path.
inline bool IsRouteMarker(NavMapItemKind kind)
{
    return kind == NAV_MAP_ITEM_WAYPOINT || kind == NAV_MAP_ITEM_BEST_PATH;
}

// The visit flags of the player together with those of the game data (own).
unsigned char NavMapKnownVisit(unsigned id, unsigned char own);

// The position of the first object of the system that docks with the base; false without one.
bool NavMapFindDockingObject(Universe::ISystem const& system, UniverseBaseID baseID, Vector* outPos);

// The materials of all marker meshes.
inline constexpr char NAV_MAP_MARKER_MATERIALS[] =
    "Interface\\NeuroNet\\NavMap\\NewNavMap\\SpaceObjects\\spaceobjects.mat";

// The path of a marker mesh below DATA; empty when the file does not exist.
std::string NavMapMarkerMeshPath(char const* meshName);

// Places the map drawing at this depth.
void BindMapModelview(CNNNavMap const* map, float depth);

// Binds the modelview and sets the render state for blended lines.
void BeginMapLines(CNNNavMap const* map, float depth);

// The offset from the line to the edge of its band, at a right angle in x and y. Zero for a line
// without a length.
Vector NavMapBandSide(Vector const& from, Vector const& to, float width);

// A band of the given width whose colour fades from the line to its edges.
void NavMapDrawBand(Vector const& from, Vector const& to, ColorRGBA8 const& centerColour,
                    ColorRGBA8 const& edgeColour, float width);
