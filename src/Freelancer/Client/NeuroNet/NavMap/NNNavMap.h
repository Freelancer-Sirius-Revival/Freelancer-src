// The nav map window: the universe view (every system as a star) and the system view (solars,
// zones, trade lanes, patrol paths, waypoints and the best path), with the filter, zoom and
// waypoint buttons along its frame, the info card and the known-bases list.
//
// The implementation is split over NNNavMap*.cpp: lifecycle, build, view, update, input, panels,
// zones and draw.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#pragma once

#include "Interface/Controls/ButtonMover.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Fuse.h" // std::vector<unsigned short>, which Common.dll exports
#include "Common/Universe.h"
#include "Interface/EventHandler.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/ShapeDB.h"
#include "Interface/WinControl.h"
#include "Common/FixedString.h"

#include <list>
#include <stdint.h>
#include <string>
#include <vector>

struct FontString;
class IFont;
struct IRPDraw;
struct IRPIndexBuffer;
struct IRPVertexBuffer;
struct RpVertexSrcDesc;
class CRichTextWin;
class CUIScroll;

namespace Universe
{
    struct ISystem;
    struct IZone;
}

enum NavMapItemKind : int
{
    NAV_MAP_ITEM_SOLAR = 0,     // a system object, or a star of the universe view
    NAV_MAP_ITEM_PLAYER = 2,
    NAV_MAP_ITEM_WAYPOINT = 3,
    NAV_MAP_ITEM_BEST_PATH = 4
};

enum NavMapLinkKind : int
{
    NAV_MAP_LINK_PLAIN = 0,
    NAV_MAP_LINK_WAYPOINT = 1,
    NAV_MAP_LINK_BEST_PATH = 2   // both ends on the best path or in the player's system
};

// One marker of the map: a system in the universe view; an object, a waypoint or the player in the
// system view. Owned by CNNNavMap::m_Items.
struct NavMapItem
{
    NavMapItem() = default;
    ~NavMapItem();

    NavMapItemKind Kind = NAV_MAP_ITEM_SOLAR;
    int Type = 0;               // the object type (OBJ_*); OBJ_SUN for a system
    CClientMeshHolder Mesh;
    Vector Position = {0.0f, 0.0f, 0.0f};
    float Size = 0.0f;          // in map units; also the radius in which the cursor picks the
                                // marker
    float RestSize = 0.0f;      // the size around which a star pulses
    float Heading = 0.0f;       // in degrees
    bool Shown = true;
    int StridName = 0;
    int IDsInfo = 0;
    int Variant = 0;            // a star: NavMapStarTint; a waypoint or best-path marker: the
                                // number it shows, 0 for none
    // Variant of a best-path marker that is not drawn.
    static constexpr int UNLISTED_STOP = -1;
    int Ordinal = 0;                            // the slot + 1, then the auto id of the waypoint
    const Universe::ISystem* System = nullptr;  // a star, or the target of a jump gate
    float PulseRate = 0.0f;                     // pulses per second
    float PulsePhase = 0.0f;                    // 0..1
    unsigned ID = 0;
    unsigned char Visit = 0;
    FontString* Label = nullptr;                // owned
    float LabelWidth = 0.0f;                    // in pixels; set with the label
    bool LabelStarred = false;                  // the label text has the "*" prefix
    bool LabelCrowded = false;                  // another label did not fit beside this one

private:
    NavMapItem(const NavMapItem&) = delete;
    NavMapItem& operator=(const NavMapItem&) = delete;
};

// A part of a trade lane from one ring to the next, scaled by m_SystemScale.
struct NavMapSegment
{
    Vector Start;
    Vector End;
};

// A trade lane ring.
struct NavMapRing
{
    FixedString<32> Nickname;  // empty once BuildLaneSegments has used the ring
    Vector Pos;                // not scaled
    FixedString<32> NextRing;
    FixedString<32> PrevRing;
};

// The rectangle of a placed label in fractions of the screen, with a margin.
struct NavMapLabelRect
{
    float x;
    float y;
    float w;
    float h;
    NavMapItem* Item;
};

// A row of the list of known bases.
struct NavMapBaseEntry
{
    StarSystemID SystemID = NO_SYSTEM_ID;
    Vector Pos = {0.0f, 0.0f, 0.0f};    // not scaled
    std::wstring BaseName;
    std::wstring SystemName;
};

// A view for which triangles of the map were built.
struct NavMapBuiltView
{
    Vector Pan = {0.0f, 0.0f, 0.0f};
    float Zoom = -1.0f;        // -1 before the first build
    StarSystemID SystemID = NO_SYSTEM_ID;

    bool operator==(const NavMapBuiltView& other) const
    {
        return Pan.x == other.Pan.x && Pan.y == other.Pan.y && Pan.z == other.Pan.z &&
               Zoom == other.Zoom && SystemID == other.SystemID;
    }
};

struct NavMapJumpLink
{
    NavMapItem* From;
    NavMapItem* To;
    NavMapLinkKind Kind;
};

// The colour in which a star of the universe view pulses. The named channels stay full, the others
// follow the pulse.
enum NavMapStarTint : int
{
    NAV_MAP_STAR_TINT_RED = 0,
    NAV_MAP_STAR_TINT_GREEN = 1,
    NAV_MAP_STAR_TINT_BLUE = 2,
    NAV_MAP_STAR_TINT_CYAN = 3,
    NAV_MAP_STAR_TINT_MAGENTA = 4,
    NAV_MAP_STAR_TINT_YELLOW = 5,
    NAV_MAP_STAR_TINT_GREY = 6,      // all three follow the pulse
};

enum NavMapFilterMode : int
{
    NAV_MAP_FILTER_PHYSICAL = 0,
    NAV_MAP_FILTER_POLITICAL = 1,
    NAV_MAP_FILTER_PATROL = 2,
    NAV_MAP_FILTER_MISSION = 3,
    NAV_MAP_FILTER_LEGEND = 4,
    NAV_MAP_FILTER_MINEABLE = 5,
    NAV_MAP_FILTER_INFO_CARD = 6,
    NAV_MAP_FILTER_BASE_LIST = 7,
    NAV_MAP_FILTERS = 8
};

enum NavMapZoneFilter : int
{
    NAV_MAP_ZONE_FILTER_NEUTRAL = 0, // the button is named "NavMapAllFilter"
    NAV_MAP_ZONE_FILTER_HOSTILE = 1,
    NAV_MAP_ZONE_FILTER_FRIENDLY = 2,
    NAV_MAP_ZONE_FILTERS = 3
};

enum NavMapView : int
{
    NAV_MAP_VIEW_UNIVERSE = 0,
    NAV_MAP_VIEW_SYSTEM = 1,
    NAV_MAP_VIEW_SYSTEM_ZOOMED = 2,
};

struct NavMapColorVertex
{
    float x;
    float y;
    float z;
    unsigned long Diffuse;
};
struct NavMapTexVertex
{
    float x;
    float y;
    float z;
    unsigned long Diffuse;
    float u;
    float v;
};

class CNNNavMap : public CWinControl, public CEventHandler, public CButtonMover
{
public:
    CNNNavMap();
    ~CNNNavMap() override;

    bool HitTest(const Vector* ray) override;
    void SetPosition(const Vector* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    // WIN_MSG_SHOW opens the map; WIN_MSG_HIDE closes and deletes it.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;

    // During a briefing USER_CANCEL continues the mission and sends WIN_MSG_HIDE.
    bool OnEvent(unsigned msgID) override;

    // Starts a drag in the zoomed view, opens the info card on a double click and the object tools
    // on a release, or teleports.
    bool MouseEvent(const Win3DMouseEvent* event) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    // The base of the object of the current system with this id, 0 for none.
    UniverseBaseID ObjectBaseID(WorldObjectID objectID);
    void ShowInfoCard(int idsName, int idsInfo, unsigned char visit, UniverseBaseID baseID);
    // False without a mission. Some missions cannot be aborted.
    static bool CanAbortMission();
    void AskAbortMission();
    // Aborts the mission on the server and closes the map.
    void ConfirmAbortMission();
    // The yes and no buttons of the question whether to abort the mission.
    void ShowAbortAnswers(bool show);
    // The cursor in fractions of the map (0..1); false outside of it.
    bool CursorMapFraction(float* outU, float* outV);
    // What the object under the cursor offers.
    struct ObjectTools
    {
        bool Info = false;
        bool Jump = false;
        bool WaypointEnd = false;    // the first or the last waypoint of the route
        bool WaypointMarker = false;
    };
    ObjectTools FindObjectTools(const NavMapItem* item, const Vector& mapPos);
    bool CanSelectObject(const NavMapItem* item, const ObjectTools& tools) const;
    void ShowObjectTools();
    // Collects the visited bases of the visited systems, once.
    void BuildBaseList();
    // By base name, or by system name and then base name.
    void SortBaseList(bool byBase);
    void RefreshBaseList();
    void SetTeleportArmed(bool armed);
    // Shows the button when [Developer] nav_map_teleport is on and the map shows the system in
    // which the player flies.
    void RefreshTeleportButton();
    // Single player moves the ship at once. In multiplayer the server is asked with the chat
    // command "/teleport <x> <y> <z>".
    void TeleportPlayerTo(const Vector& pos);

    // Loads the meshes and textures of the map, once.
    void LoadMapResources();
    // Opens the first view, once.
    void InitialShow();
    void BuildUniverseItems();
    // Null when the mesh file does not exist.
    NavMapItem* AddItem(NavMapItemKind kind, int type, float x, float y, float z, float size,
                         const char* meshName, int stridName, int idsInfo, float heading,
                         unsigned id, unsigned char visit);
    // A marker of a waypoint or of a stop of the best path. Null when the mesh file does not exist.
    NavMapItem* AddRouteMarker(NavMapItemKind kind);
    void BuildJumpLinks();
    // Adds the link unless the pair is linked already, in either direction.
    void AddJumpLink(NavMapItem* from, NavMapItem* to);
    // The system of a waypoint of the best path, null for none.
    const Universe::ISystem* BestPathWaypointSystem(int index);
    void RefreshMissionInfo();
    void HideObjectTools();
    void RefreshObjectives();
    void SetFilterMode(NavMapFilterMode mode);
    // The missions filter is only shown with a zone of the mission.
    void ShowFilterButtons(bool show);
    // Shown only with a filter that uses them.
    void ShowZoneFilterButtons(bool show);
    // All controls that belong to the map of a system: the filters, their title and the button for
    // the labels.
    void ShowFilterControls(bool show);
    // Whether the legend, the info card or the list of bases lies over the map.
    static bool IsMapCovered();
    // Collects the zones of the best path and shows the mission filter when there are any.
    void RefreshMissionZones();
    // The pulse of the stars.
    void AnimateItems();
    // The position of the object that docks with the base, of a solar created by a mission, or
    // zero. The last result for an object of the system is cached.
    Vector CachedBasePosition(UniverseBaseID baseID, const Universe::ISystem* system);
    // The objects, trade lanes and zones of the system. Without a visited object or zone there are
    // no trade lanes.
    void BuildSystemItems();
    // The marker and the digit meshes for the waypoints.
    void AddPlayerMarker();
    // Chains m_LaneRings into m_LaneSegments and empties m_LaneRings.
    void BuildLaneSegments();
    void BuildMapZones();
    // Whether an object other than a lane ring or sun, or a zone of the map, has been visited.
    bool HasVisitedContent() const;
    // False for the systems whose map stays empty.
    bool HasSystemMap() const;
    // The place of the player on the current view and the heading in degrees. A docked player is at
    // the object of the base. systemScale is the scale of the player's system; the universe view
    // does not use it.
    void PlayerMapPosition(Vector* outPos, float* outHeading, float systemScale);

    // CButtonMover::Update has the same name, so callers name the class.
    void Update() override;
    // Moves the marker meshes to their places at the current pan and zoom and updates Shown from
    // the visit flags.
    void PlaceItems();
    // The first shown item under mapPos, null for none. skipWaypoints leaves out waypoint and
    // best-path markers.
    NavMapItem* ItemAt(const Vector* mapPos, bool skipWaypoints);
    // In map units; false when the cursor is outside of the map.
    bool MapPointUnderCursor(Vector* outMapPos);
    // The cursor on the near plane of the camera; false outside of the map.
    bool CursorRayPoint(Vector* outPoint);
    // The reputation id of the group member whose marker is under mapPos, -1 for none.
    int GroupMemberAt(const Vector* mapPos);
    void SetMapMeshTransform(NavMapView view, float alpha);
    void PlaceGridLabels();
    void ZoomToClick();
    void ClearItems();
    void EnterSystemView();
    void EnterUniverseView();
    // Moves the waypoint and best-path markers; true when one has moved.
    bool RefreshWaypointItems();
    // The position and system of a waypoint of the best path. The last result is cached.
    bool ResolveBestPathWaypoint(int index, Vector* outPos, StarSystemID* outSystem);
    void SyncSidePanels();
    void SlideSidePanels(bool open);

    void Draw() override;
    void DrawMapView();
    void DrawMapContent();
    void DrawJumpLinks();
    void DrawRouteLines();
    void DrawLabels();
    // Creates the label, or changes its text when LabelCrowded has changed.
    void EnsureItemLabel(IFont* font, NavMapItem* item);
    // When the label does not fit, the labels it overlaps are marked as crowded.
    void DrawItemLabel(const IFont* font, NavMapItem* item);
    void ZoomedLabelPosition(const NavMapItem& item, double widthExt, float* outX, float* outY) const;
    void FlatLabelPosition(const NavMapItem& item, double widthExt, float* outX, float* outY) const;
    void MarkCrowdedLabels(float x, float y, float width, float height);
    // Looks for a free place within 14 pixels in eight directions and records it in m_LabelRects.
    bool PlaceLabel(float* x, float* y, float w, float h, NavMapItem* item);
    // Whether the label is inside the frame and clear of the recorded ones.
    bool LabelRectFits(float x, float y, float w, float h);
    void DrawGroupMarkers();

    NavMapBuiltView CurrentView() const;
    void DrawZoneShading();
    // Rebuilds the shading when it is out of date; true when it was rebuilt.
    bool BuildZoneShading();
    void DrawTerrainPatches();
    // Rebuilds the terrain when it is out of date; true when it was rebuilt.
    bool BuildTerrainPatches();
    void DrawTradeLanes();
    // Rebuilds the trade lanes when they are out of date; true when they were rebuilt.
    bool BuildTradeLanes();
    // The outlines of all zones as red lines, for [Developer] nav_map_zone_outlines.
    void DrawZoneOutlines();

    // Indices into m_TerrainShapes. The textures are listed in LoadMapResources.
    enum TerrainShape : int
    {
        TERRAIN_SHAPE_NONE = -1,
        TERRAIN_SHAPE_ASTEROIDS = 0,
        TERRAIN_SHAPE_DEBRIS = 1,
        TERRAIN_SHAPE_DUST_CLOUD = 2,      // nebulae and exclusion zones
        TERRAIN_SHAPE_MINES = 3,
        TERRAIN_SHAPE_BADLANDS = 4,
        TERRAIN_SHAPE_ICE = 5,
        TERRAIN_SHAPE_LAVA = 6,
        TERRAIN_SHAPE_NOMAD_ASTEROIDS = 7,
        TERRAIN_SHAPE_ICE_SECOND = 8,      // the same texture as TERRAIN_SHAPE_ICE
        TERRAIN_SHAPES = 9
    };

    const Matrix& GetMapRotation() const { return m_MapRotation; }

private:
    CClientMeshHolder m_ZoomedMapMesh;      // background of the system view and the info card
    CClientMeshHolder m_ZoomedViewMapMesh;  // background of the zoomed view
    CClientMeshHolder m_PrettyMapMesh;      // background of the universe view
    Vector m_MapLabelOrigin = {0.0f, 0.0f, 0.0f}; // z is the depth of the labels
    Matrix m_MapRotation;
    float m_ZoomScale = 1.0f;               // 1 in the universe and system view
    std::list<NavMapItem*> m_Items;
    bool m_InitialShowDone = false;
    Vector m_MapOrigin = {-0.234f, -0.234f, 0.0f}; // lower left corner of the map in the window
    Vector m_MapSize = {0.468f, 0.468f, 0.0f};
    Vector m_ScreenRectMin = {0.0f, 0.0f, 0.0f}; // in pixels
    Vector m_ScreenRectSize = {1.0f, 1.0f, 0.0f}; // in pixels
    Vector m_PanOffset = {0.0f, 0.0f, 0.0f}; // x and y in units of m_MapSize; z moves the
                                            // camera distance during a zoom
    bool m_Transition = false;
    float m_TransitionEase = 0.0f;          // 0..1, smooth at both ends
    float m_TransitionTime = 0.0f;          // in seconds
    float m_TransitionDuration = 0.0f;      // in seconds
    Vector m_TransitionDelta = {0.0f, 0.0f, 0.0f}; // pan and distance added by a zoom
    Vector m_TransitionStart = {0.0f, 0.0f, 0.0f}; // m_PanOffset at the start of a zoom
    float m_ZoomDistance = 1.0f;            // m_MapExtentX / m_ZoomScale at the start of a zoom
    NavMapView m_TransitionView = NAV_MAP_VIEW_UNIVERSE; // the view at the end of the transition
    float m_MapExtentX = 112000.0f;         // half the width of the map in map units
    float m_MapExtentZ = 112000.0f;         // half the height
    unsigned m_SolarTypeMask = 0;           // the object types that the system view shows
    NavMapItem* m_PlayerItem = nullptr;     // null when its mesh file does not exist
    // The markers of the waypoints and of the best path, one slot per waypoint. m_Items owns them.
    static constexpr int WAYPOINT_SLOTS = 99;
    NavMapItem* m_WaypointItems[WAYPOINT_SLOTS] = {};
    NavMapItem* m_BestPathItems[WAYPOINT_SLOTS] = {};
    NavMapView m_ViewMode = NAV_MAP_VIEW_SYSTEM;
    bool m_MouseDown = false;               // a drag can start
    bool m_Dragging = false;                // the cursor has moved more than 4 pixels since then
    int m_DragMouseX = 0;                   // where the cursor was when the drag last moved the map
    int m_DragMouseY = 0;
    const Universe::ISystem* m_CurrentSystem = nullptr;
    float m_ShipMarkerSize = 5000.0f;       // also the pick radius of a group member
    float m_WaypointMarkerSize = 4500.0f;   // the markers use twice this
    CWinControl* m_UniverseButton = nullptr;
    CWinControl* m_LabelButton = nullptr;
    CWinControl* m_SetWaypointButton = nullptr;
    CWinControl* m_BestPathButton = nullptr;
    CWinControl* m_JumpGateButton = nullptr;
    CWinControl* m_SelectObjectButton = nullptr;
    CWinControl* m_ShipButton = nullptr;
    CWinControl* m_CloseButton = nullptr;
    std::vector<NavMapJumpLink> m_JumpLinks;
    // While set, the next left click on the map of a system teleports the player to the cursor.
    bool m_TeleportArmed = false;
    Vector m_MeshPosition = {0.0f, 0.0f, -0.71f};       // of the three map meshes
    Vector m_ZoomedMeshPosition = {0.0f, 0.0f, -0.55f}; // of the background mesh in the zoomed view
    bool m_ResourcesLoaded = false;
    static constexpr UniverseBaseID NO_CACHED_BASE = (UniverseBaseID)0xffffffff;
    UniverseBaseID m_CachedBaseID = NO_CACHED_BASE;
    Vector m_CachedBasePosition = {0.0f, 0.0f, 0.0f};
    std::vector<NavMapSegment> m_LaneSegments;
    // Filled by BuildSystemItems, emptied by BuildLaneSegments.
    std::vector<NavMapRing> m_LaneRings;
    // The labels placed in this frame.
    std::vector<NavMapLabelRect> m_LabelRects;
    // The system to which Update switches, null for none.
    const Universe::ISystem* m_PendingSystem = nullptr;
    bool m_SystemViewPending = false;       // the system view is built after the first Draw
    bool m_ZoomOnRequestedPos = false;      // NavMapRequestFocus has found a position
    Vector m_RequestedPos = {0.0f, 0.0f, 0.0f}; // not scaled
    bool m_DrawnOnce = false;
    bool m_DebugShowAll = false;            // ignore the visit flags of stars, objects and zones
    ShapeDB m_Shapes;
    // From [Developer] nav_map_zone_outlines; always off in Freelancer 1.1.
    bool m_DrawZoneOutlines = false;
    CClientMeshHolder m_GroupMarkerMesh;
    CWinControl* m_SystemNameText = nullptr;
    CWinControl* m_DebugText = nullptr;
    CWinControl* m_TeleportButton = nullptr;
    CWinControl* m_TeleportText = nullptr;
    CWinControl* m_NoBestPathText = nullptr;
    bool m_ViewSwitch = false;              // a switch between universe and system runs
    CWinControl* m_FilterButtons[NAV_MAP_FILTERS] = {};  // null for the info card
    // How the zones of the political and the patrol filter are chosen.
    CWinControl* m_ZoneFilterButtons[NAV_MAP_ZONE_FILTERS] = {};
    CWinControl* m_InZoomButton = nullptr;
    CWinControl* m_OutZoomButton = nullptr;
    CWinControl* m_InfoButton = nullptr;
    CWinControl* m_ClearWaypointButton = nullptr;
    CWinControl* m_InfoTitle = nullptr;
    CRichTextWin* m_InfoText = nullptr;
    CWinControl* m_ClearAllWaypointsButton = nullptr;
    CWinControl* m_ClearAllWaypointsText = nullptr;
    CWinControl* m_AbortMissionButton = nullptr;
    CWinControl* m_AbortMissionText = nullptr;
    // The place of the click for which the object tools are open: in map units, as a ray point and
    // in fractions of the map.
    Vector m_ClickMapPos = {0.0f, 0.0f, 0.0f};
    Vector m_ClickRayPos = {0.0f, 0.0f, 0.0f};
    float m_ClickU = 0.0f;
    float m_ClickV = 0.0f;
    bool m_ObjectToolsShown = false;
    // The digits 0..9 on the waypoint markers.
    static constexpr int DIGIT_MESHES = 10;
    CClientMeshHolder m_DigitMeshes[DIGIT_MESHES];
    CWinControl* m_AbortYesButton = nullptr;
    CWinControl* m_AbortYesText = nullptr;
    CWinControl* m_AbortNoButton = nullptr;
    CWinControl* m_AbortNoText = nullptr;
    CWinControl* m_OptionBridge = nullptr;
    static constexpr int OBJECTIVE_ROWS = 3;
    CWinControl* m_MissionObjective[OBJECTIVE_ROWS] = {};
    CUIScroll* m_ObjectiveScroll = nullptr;
    CWinControl* m_ObjectiveText[OBJECTIVE_ROWS] = {};
    static constexpr int NO_HOVERED_OBJECTIVE = -1;
    int m_HoveredObjective = NO_HOVERED_OBJECTIVE;  // the row under the cursor, drawn last
    int m_ObjectiveFirstRow = 0;                    // counts the listed objectives
    int m_ObjectiveWaypoints[OBJECTIVE_ROWS] = {};  // the waypoint index of each shown row
    static constexpr int FACTION_LABELS = 4;
    CWinControl* m_FactionLabels[FACTION_LABELS] = {};
    // The letters A..H below the map and the numbers 1..8 on its left side.
    static constexpr int GRID_LABELS = 8;
    CWinControl* m_GridLetters[GRID_LABELS] = {};
    CWinControl* m_GridNumbers[GRID_LABELS] = {};
    CWinControl* m_FilterTitle = nullptr;
    // The zones of the best path.
    std::vector<SpaceZoneID> m_MissionZoneIDs;
    TexShape* m_TerrainShapes[TERRAIN_SHAPES] = {};
    // The zones of the current system that the map shows.
    std::vector<const Universe::IZone*> m_MapZones;
    // The last result of ResolveBestPathWaypoint and the hash of its waypoint.
    unsigned m_CachedWaypointHash = 0;
    Vector m_CachedWaypointPos = {0.0f, 0.0f, 0.0f};
    StarSystemID m_CachedWaypointSystem = NO_SYSTEM_ID;
    float m_BlinkTimer = 0.0f;              // in seconds
    bool m_Blink = false;
    CWinControl* m_RightWindow = nullptr;
    CWinControl* m_LeftWindow = nullptr;
    bool m_SidePanelsOpen = false;
    float m_PulseTimer = 0.0f;              // seconds until the pulse moves to another star
    int m_PulseIndex = -1;                  // the star that pulses, as an index into m_Items
    bool m_BestPathObjectives = true;       // the objectives come from the best path
    TexShape* m_WaypathShape = nullptr;
    static constexpr int TRADE_LANE_FRAMES = 16;
    TexShape* m_TradeLaneShapes[TRADE_LANE_FRAMES] = {};
    CClientMeshHolder m_LegendMesh;
    static constexpr int LEGEND_LABELS = 5;
    CWinControl* m_LegendLabels[LEGEND_LABELS] = {};
    bool m_ItemClamped = false;             // the player marker is held at the edge of the map
    float m_NoBestPathTimer = 0.0f;         // seconds for which m_NoBestPathText stays
    float m_GroupPollTimer = 0.0f;          // seconds since the last request of the group positions
    int m_TradeLaneFrame = 0;
    float m_TradeLaneFrameTimer = 0.0f;     // in seconds
    int m_LastWaypointCount = -1;           // -1 before the first update
    CSpaceCamera m_Camera;
    IRPVertexBuffer* m_VertexBuffer = nullptr;
    IRPIndexBuffer* m_IndexBuffer = nullptr;
    IRPDraw* m_Draw = nullptr;
    enum MapBuffer : int
    {
        MAP_BUFFER_TERRAIN = 0,
        MAP_BUFFER_SHADE = 1,
        MAP_BUFFER_TRADE_LANE = 2,
        MAP_BUFFERS = 3
    };
    void* m_BufferHandles[MAP_BUFFERS] = {};
    // The triangles of the trade lanes and the view for which they were built.
    std::vector<NavMapTexVertex> m_TradeLaneVertices;
    std::vector<unsigned short> m_TradeLaneIndices;
    unsigned m_TradeLaneVBOffset = 0;
    NavMapBuiltView m_TradeLaneView;
    int m_TradeLaneSegmentCount = 0;
    // The triangles of the terrain, grouped into patches of one texture, and the view for which
    // they were built.
    static constexpr int TERRAIN_VERTEX_CAPACITY = 0x600;
    static constexpr int TERRAIN_INDEX_CAPACITY = 0x1200;
    static constexpr int MAX_TERRAIN_PATCHES = 16;
    std::vector<NavMapTexVertex> m_TerrainVertices;
    std::vector<unsigned short> m_TerrainIndices;
    struct TerrainPatch
    {
        TerrainShape Shape;
        int FirstVertex;
        int VertexCount;
        int FirstIndex;
        int IndexCount;
    };
    std::vector<TerrainPatch> m_TerrainPatches;
    // While the view stays the same, the zones are counted again after this time, because a visit
    // can add one.
    static constexpr float ZONE_RECHECK_SECONDS = 1.0f;
    float m_TerrainRecheckTimer = ZONE_RECHECK_SECONDS;
    int m_TerrainZoneCount = 0;             // visited zones at the last count
    unsigned m_TerrainVBOffset = 0;
    NavMapBuiltView m_TerrainView;
    // The triangles of the zone shading and the view, filter and reputation for which they were
    // built.
    static constexpr int SHADE_VERTEX_CAPACITY = 6000;
    std::vector<NavMapColorVertex> m_ShadeVertices;
    std::vector<unsigned short> m_ShadeIndices;
    NavMapBuiltView m_ShadeView;
    int m_ShadeCacheZoneFilter = -1;
    int m_ShadeCacheFilterMode = -1;
    unsigned m_ShadeCacheReputation = 0;            // GetPlayerReputationRevision
    float m_ShadeRecheckTimer = ZONE_RECHECK_SECONDS;
    int m_ShadeZoneCount = 0;                       // zones that pass the filter, at the last count
    unsigned m_ShadeVBOffset = 0;
    CWinControl* m_MissionBriefingText = nullptr;   // only in a briefing
    CWinControl* m_ContinueButton = nullptr;        // only in a briefing
    CWinControl* m_ContinueText = nullptr;          // only in a briefing
    bool m_Briefing = false;                        // the map belongs to a mission briefing
    static constexpr int SKIPPED_SYSTEMS = 4;
    // Systems of the story whose map stays empty.
    StarSystemID m_SkipSystemIDs[SKIPPED_SYSTEMS] = {};
    CRichTextWin* m_InfoCard = nullptr;
    CWinControl* m_CloseInfocardButton = nullptr;
    CWinControl* m_CloseInfocardText = nullptr;
    // Restored when the info card closes.
    NavMapFilterMode m_FilterModeBeforeInfoCard = NAV_MAP_FILTER_PHYSICAL;
    float m_SystemScale = 1.0f;             // navMapScale of the system; 1 in the universe view
    static constexpr int BASE_LIST_ROWS = 15;
    CWinControl* m_BaseTexts[BASE_LIST_ROWS] = {};
    CWinControl* m_BaseSystemTexts[BASE_LIST_ROWS] = {};
    CUIScroll* m_BaseListScroll = nullptr;
    CWinControl* m_BaseTitleText = nullptr;
    CWinControl* m_SystemTitleText = nullptr;
    bool m_BaseListByBase = true;           // sorted by base, not by system
    std::vector<NavMapBaseEntry> m_BaseEntries;
    bool m_BaseListBuilt = false;
    int m_BaseListFirstRow = 0;

    unsigned m_DestroyedSolarCount = 0;     // GetDestroyedSolarCount at the last update

private:
    // The parts of Create.
    void CreateSideWindows();
    void CreateFrameButtons();
    void CreateBriefingControls();
    void CreateMapTexts();
    void CreateTeleportButton();
    void CreateFilterButtons();
    void CreateObjectTools();
    void CreateInfoPanel();
    void CreateMissionButtons();
    void CreateOptionBridge();
    void CreateObjectiveRows();
    void CreateFactionLabels();
    void CreateGridLabels();
    void CreateLegendLabels();
    void CreateInfoCardCloseButton();
    void CreateBaseList();

    // The parts of Update.
    void UpdateHoverTip();
    bool UpdateDrag();
    void UpdateScreenRect();
    bool UpdateMarkers();
    bool UpdateTransition(float frameTime, bool* rebuild);
    void UpdateTimers();

    // Closes the tools when the cursor has moved away from where they were opened.
    void CloseDistantObjectTools();
    // Opens the system view after the first Draw and zooms on m_RequestedPos.
    void BuildPendingSystemView();
    void OpenPendingSystem();
    void UpdateBlink();
    // False when it was a switch between universe and system.
    bool FinishTransition();

    // Creates the missing markers; true when one has moved.
    bool RefreshPlayerWaypointItems();
    // outPathChanged is also set for new markers.
    bool RefreshBestPathItems(bool& outPathChanged);
    // The objectives come from the waypoints when there are any and the best path has no text.
    void UpdateObjectiveSource();

    // The hovered row is drawn last, over the others.
    void DrawObjectiveRows();
    // While blinking, the player marker and the object of targetID are left out.
    void DrawMapItems(WorldObjectID targetID);
    // The system view leaves out small items, the zoomed view those far from its centre.
    bool IsItemOutOfView(const NavMapItem* item) const;
    void DrawRouteMarker(NavMapItem* item);
    void DrawDigit(int digit, const Vector& position);
    // The background of the info card, the legend and the base list.
    void DrawFlatMap();
    void DrawLegend();
    void DrawBaseList();

    // Selects the vertex buffer. When the vertices were rebuilt, or the buffer was lost, it is
    // created again from desc. False on failure.
    bool UploadVertices(MapBuffer buffer, bool rebuilt, unsigned fvf, int count,
                        const RpVertexSrcDesc* desc, unsigned* outOffset);
    // Copies the indices to the scratch buffer and selects it. False on failure.
    bool SelectIndices(const std::vector<unsigned short>& indices, unsigned vertexOffset,
                       unsigned* outIndexOffset);

    // False when the view, system or filter differs, or when the number of matching zones has
    // changed. The zones are counted once a second.
    bool IsZoneShadingCurrent();
    // The same for the terrain.
    bool IsTerrainCurrent();
    // Adds the triangles of a zone whose vertices are about to be added.
    void AppendShadeTriangles(int pointCount, unsigned shape);

    // Where a point in map units is drawn at the current pan and zoom.
    Vector FramePoint(const Vector& mapPoint) const;
    // Markers shrink with the zoom from a zoom of 2 on. zooming blends between the sizes at the two
    // ends of the zoom.
    float MarkerSize(float size, bool zooming) const;

    // Holds the marker at the edge of the map, with an arrow that points outwards.
    void ClampPlayerMarker(NavMapItem* item);
    WorldObjectID SnapToWaypointTarget();
    void AddClickedWaypoint();
    void RequestClickedPath();
    void ClearClickedWaypoint();
    NavMapItem* FindWaypointObject(const NavMapItem* marker) const;
    NavMapItem* ClickedSystemItem();
    bool SelectClickedObject();
    bool OpenLinkedSystem();
    void ZoomAtSelection();
    void OpenBaseListRow(int row);
    void RefreshZoneFilters();
    void SetObjectiveHovered(const CWinControl* source, bool hovered);
    intptr_t HandleClick(const CWinControl* source);
    bool HandleFilterClick(const CWinControl* source);
    void OpenObjectiveSystem(int waypoint);
    bool ContainsCursor(int mouseX, int mouseY) const;
    void RefreshSystemName();
    void BeginViewFade(NavMapView view);

    // Whether the player is in the system or the best path leads through it.
    bool IsSystemOnBestPath(const Universe::ISystem* system);
    // The first row goes back to 0 when it is past the end.
    void UpdateObjectiveScroll(int count);
    void HideObjectiveRows(int firstRow);
    void PlaceObjectTools(const Vector& rayPos);

    void RefreshWaypointButtons();
    // Reads the visit flags of the item again.
    void RefreshItemVisit(NavMapItem* item);
    void ShowItemInfoCard(NavMapItem* item);
    // False when the last click was not in a zone with an info card.
    bool ShowZoneInfoCard();
    void TintTexts(unsigned char alpha, bool on);

    CNNNavMap(const CNNNavMap&) = delete;
    CNNNavMap& operator=(const CNNNavMap&) = delete;
};

// What other code reports to the open map. The map clears a field when it has reacted, and a new map
// starts with both cleared.
struct NavMapEvents
{
    bool NoBestPath = false;    // the server found no best path
    bool RouteChanged = false;  // the best path has changed
};

extern NavMapEvents g_NavMapEvents;

// Not in Freelancer 1.1: switches that a plugin can change (ClientValues.cpp).
struct NavMapPluginSwitches
{
    // The labels of the houses in the universe view.
    bool HouseLabels = true;
    // The political and patrol modes show only the band of the zone filter.
    bool ZoneBandFilter = true;
};

extern NavMapPluginSwitches g_NavMapPluginSwitches;

void NavMapScaleMeshRotation(CMeshHolder* holder, float factor);

// CNNNavMap::CachedBasePosition without the cache.
Vector NavMapBasePosition(UniverseBaseID baseID, StarSystemID systemID);

// The smallest zone around pos in the XZ plane, null for none. named and info ask for a zone with a
// name or an info card. Without showAll only visited zones count.
const Universe::IZone* NavMapZoneAt(const Universe::ISystem* system, const Vector* pos,
                                    bool named, bool info, bool showAll);

// Opens the map when NavMapRequestFocus has set a system.
void NavMapPostPendingOpen();

// Replaces the positions of the group members with the list of the server: a count and that many
// NavMapGroupMember. A docked member gets the position of its base. A member within 128 of the
// origin on all axes is left out. No more records are read than size holds; Freelancer 1.1 stores
// the first record for every member.
void NavMapSetGroupPositions(const void* data, unsigned int size);

// Lets the map open on a zone (zone true), a system or an object of a system.
void NavMapRequestFocus(unsigned id, bool zone);
