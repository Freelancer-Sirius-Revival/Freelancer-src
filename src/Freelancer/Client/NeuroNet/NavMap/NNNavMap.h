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
#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

struct FontString;
class IFont;
struct IRPDraw;
struct IRPIndexBuffer;
struct IRPVertexBuffer;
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
    NAV_MAP_ITEM_UNUSED = 1,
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
    NavMapItem();
    ~NavMapItem();

    NavMapItemKind Kind;
    int Type;                   // the object type (OBJ_*); OBJ_SUN for a system
    CClientMeshHolder Mesh;
    Vector Position;
    float Size;                 // in map units; also the radius in which the cursor picks the
                                // marker
    float RestSize;             // the size around which a star pulses
    float Heading;              // in degrees
    bool Shown;
    int StridName;
    int IDsInfo;
    int Variant;                // a star: NavMapStarTint; a waypoint or best-path marker: the
                                // number it shows, 0 for none
    // Variant of a best-path marker that is not drawn.
    static constexpr int UNLISTED_STOP = -1;
    int Ordinal;                // the slot + 1, then the auto id of the waypoint
    Universe::ISystem const* System; // only in the universe view
    float PulseRate;            // pulses per second
    float PulsePhase;           // 0..1
    unsigned ID;
    unsigned char Visit;
    FontString* Label;          // owned
    float LabelWidth;           // in pixels; set with the label
    bool LabelStarred;          // the label text has the "*" prefix
    bool LabelCrowded;          // another label did not fit beside this one

private:
    NavMapItem(NavMapItem const&) = delete;
    NavMapItem& operator=(NavMapItem const&) = delete;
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
    unsigned ArchetypeID;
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
    unsigned SystemID;
    Vector Pos;        // not scaled
    std::wstring BaseName;
    std::wstring SystemName;
};

// A view for which triangles of the map were built.
struct NavMapBuiltView
{
    Vector Pan = {0.0f, 0.0f, 0.0f};
    float Zoom = -1.0f;        // -1 before the first build
    unsigned SystemID = 0;

    bool operator==(NavMapBuiltView const& other) const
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
    NAV_MAP_FILTER_BASE_LIST = 7
};

enum NavMapZoneFilter : int
{
    NAV_MAP_ZONE_FILTER_NEUTRAL = 0, // the button is named "NavMapAllFilter"
    NAV_MAP_ZONE_FILTER_HOSTILE = 1,
    NAV_MAP_ZONE_FILTER_FRIENDLY = 2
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

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    // WIN_MSG_SHOW opens the map; WIN_MSG_HIDE closes and deletes it.
    bool ProcessMessage(unsigned msg, unsigned value, unsigned extra) override;

    // During a briefing USER_CANCEL continues the mission and sends WIN_MSG_HIDE.
    bool OnEvent(unsigned msgID) override;

    // Starts a drag in the zoomed view, opens the info card on a double click and the object tools
    // on a release, or teleports.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;
    // The base of the object of the current system with this id, 0 for none.
    unsigned ObjectBaseID(unsigned objectID);
    void ShowInfoCard(int idsName, int idsInfo, unsigned char visit, unsigned baseID);
    // False without a mission. Some missions cannot be aborted.
    static bool CanAbortMission();
    void AskAbortMission();
    // Aborts the mission on the server and closes the map.
    void ConfirmAbortMission();
    // The yes and no buttons of the question whether to abort the mission.
    void ShowAbortAnswers(bool show);
    // The cursor in fractions of the map (0..1); false outside of it.
    bool CursorMapFraction(float* outU, float* outV);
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
    void TeleportPlayerTo(Vector const& pos);

    // Loads the meshes and textures of the map, once.
    void LoadMapResources();
    // Opens the first view, once.
    void InitialShow();
    void BuildUniverseItems();
    // Null when the mesh file does not exist.
    NavMapItem* AddItem(NavMapItemKind kind, int type, float x, float y, float z, float size,
                         char const* meshName, int stridName, int idsInfo, float heading,
                         unsigned id, unsigned char visit);
    void BuildJumpLinks();
    // Adds the link unless the pair is linked already, in either direction.
    void AddJumpLink(NavMapItem* from, NavMapItem* to);
    // The system of a waypoint of the best path, null for none.
    Universe::ISystem const* BestPathWaypointSystem(int index);
    void RefreshMissionInfo();
    void HideObjectTools();
    void RefreshObjectives();
    void SetFilterMode(NavMapFilterMode mode);
    // Whether the legend, the info card or the list of bases lies over the map.
    static bool IsMapCovered();
    // Collects the zones of the best path and shows the mission filter when there are any.
    void RefreshMissionZones();
    // The pulse of the stars.
    void AnimateItems();
    // The position of the object that docks with the base, of a solar created by a mission, or
    // zero. The last result for an object of the system is cached. Returns out.
    Vector* CachedBasePosition(Vector* out, unsigned baseID, Universe::ISystem const* system);
    // The objects, trade lanes and zones of the system. Without a visited object or zone there are
    // no trade lanes.
    void BuildSystemItems();
    // The marker and the digit meshes for the waypoints.
    void AddPlayerMarker();
    // Chains m_LaneRings into m_LaneSegments and empties m_LaneRings.
    void BuildLaneSegments();
    void BuildMapZones();
    // Whether an object other than a lane ring or sun, or a zone of the map, has been visited.
    bool HasVisitedContent();
    bool IsSkippedSystem(Universe::ISystem const* system) const;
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
    NavMapItem* ItemAt(Vector const* mapPos, bool skipWaypoints);
    // In map units; false when the cursor is outside of the map.
    bool MapPointUnderCursor(Vector* outMapPos);
    // The cursor on the near plane of the camera; false outside of the map.
    bool CursorRayPoint(Vector* outPoint);
    // The reputation id of the group member whose marker is under mapPos, -1 for none.
    int GroupMemberAt(Vector const* mapPos);
    void SetMapMeshTransform(NavMapView view, float alpha);
    void PlaceGridLabels();
    void ZoomToClick();
    void ClearItems();
    void EnterSystemView();
    void EnterUniverseView();
    // Moves the waypoint and best-path markers; true when one has moved.
    bool RefreshWaypointItems();
    // The position and system of a waypoint of the best path. The last result is cached.
    bool ResolveBestPathWaypoint(int index, Vector* outPos, unsigned* outSystem);
    void SyncSidePanels();
    void SlideSidePanels(bool open);

    void Draw() override;
    void DrawJumpLinks();
    void DrawRouteLines();
    void DrawLabels();
    // Creates the label, or changes its text when LabelCrowded has changed.
    void EnsureItemLabel(IFont* font, NavMapItem* item);
    // When the label does not fit, the labels it overlaps are marked as crowded.
    void DrawItemLabel(IFont* font, NavMapItem* item);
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

    Matrix const& GetMapRotation() const { return m_MapRotation; }

private:
    CClientMeshHolder m_ZoomedMapMesh;      // background of the system view and the info card
    CClientMeshHolder m_ZoomedViewMapMesh;  // background of the zoomed view
    CClientMeshHolder m_PrettyMapMesh;      // background of the universe view
    Vector m_MapLabelOrigin;                // z is the depth of the labels
    Matrix m_MapRotation;
    float m_ZoomScale;                      // 1 in the universe and system view
    std::list<NavMapItem*> m_Items;
    bool m_InitialShowDone;
    Vector m_MapOrigin;                     // lower left corner of the map in the window
    Vector m_MapSize;
    Vector m_ScreenRectMin;                 // in pixels
    Vector m_ScreenRectSize;                // in pixels
    Vector m_PanOffset;                     // x and y in units of m_MapSize; z moves the
                                            // camera distance during a zoom
    bool m_Transition;
    float m_TransitionEase;                 // 0..1, smooth at both ends
    float m_TransitionTime;                 // in seconds
    float m_TransitionDuration;             // in seconds
    Vector m_TransitionDelta;               // pan and distance added by a zoom
    Vector m_TransitionStart;               // m_PanOffset at the start of a zoom
    float m_ZoomDistance;                   // m_MapExtentX / m_ZoomScale at the start of a zoom
    NavMapView m_TransitionView;            // the view at the end of the transition
    float m_MapExtentX;                     // half the width of the map in map units
    float m_MapExtentZ;                     // half the height
    unsigned m_SolarTypeMask;               // the object types that the system view shows
    NavMapItem* m_PlayerItem;
    // The markers of the waypoints and of the best path, one slot per waypoint. m_Items owns them.
    static constexpr int WAYPOINT_SLOTS = 99;
    NavMapItem* m_WaypointItems[WAYPOINT_SLOTS];
    NavMapItem* m_BestPathItems[WAYPOINT_SLOTS];
    NavMapView m_ViewMode;
    bool m_MouseDown;                       // a drag can start
    bool m_Dragging;                        // the cursor has moved more than 4 pixels since then
    int m_DragMouseX;                       // where the cursor was when the drag last moved the map
    int m_DragMouseY;
    Universe::ISystem const* m_CurrentSystem;
    float m_ShipMarkerSize;                 // also the pick radius of a group member
    float m_WaypointMarkerSize;             // the markers use twice this
    CWinControl* m_UniverseButton;
    CWinControl* m_LabelButton;
    CWinControl* m_SetWaypointButton;
    CWinControl* m_BestPathButton;
    CWinControl* m_JumpGateButton;
    CWinControl* m_SelectObjectButton;
    CWinControl* m_ShipButton;
    CWinControl* m_CloseButton;
    std::vector<NavMapJumpLink> m_JumpLinks;
    // While set, the next left click on the map of a system teleports the player to the cursor.
    bool m_TeleportArmed;
    Vector m_MeshPosition;                  // of the three map meshes
    Vector m_ZoomedMeshPosition;            // of the background mesh in the zoomed view
    bool m_ResourcesLoaded;
    static constexpr unsigned NO_CACHED_BASE = 0xffffffff;
    unsigned m_CachedBaseID;
    Vector m_CachedBasePosition;
    std::vector<NavMapSegment> m_LaneSegments;
    // Filled by BuildSystemItems, emptied by BuildLaneSegments.
    std::vector<NavMapRing> m_LaneRings;
    // The labels placed in this frame.
    std::vector<NavMapLabelRect> m_LabelRects;
    // The system to which Update switches, null for none.
    Universe::ISystem const* m_PendingSystem;
    bool m_SystemViewPending;               // the system view is built after the first Draw
    bool m_DrawnOnce;
    bool m_DebugShowAll;                    // ignore the visit flags of stars, objects and zones
    ShapeDB m_Shapes;
    // From [Developer] nav_map_zone_outlines; always off in Freelancer 1.1.
    bool m_DrawZoneOutlines;
    CClientMeshHolder m_GroupMarkerMesh;
    CWinControl* m_SystemNameText;
    CWinControl* m_DebugText;
    CWinControl* m_TeleportButton;
    CWinControl* m_TeleportText;
    CWinControl* m_NoBestPathText;
    bool m_ViewSwitch;                      // a switch between universe and system runs
    CWinControl* m_PhysicalFilter;
    CWinControl* m_PoliticalFilter;
    CWinControl* m_InZoomButton;
    CWinControl* m_OutZoomButton;
    CWinControl* m_InfoButton;
    CWinControl* m_ClearWaypointButton;
    CWinControl* m_InfoTitle;
    CRichTextWin* m_InfoText;
    CWinControl* m_ClearAllWaypointsButton;
    CWinControl* m_ClearAllWaypointsText;
    CWinControl* m_AbortMissionButton;
    CWinControl* m_AbortMissionText;
    // The place of the click for which the object tools are open: in map units, as a ray point and
    // in fractions of the map.
    Vector m_ClickMapPos;
    Vector m_ClickRayPos;
    float m_ClickU;
    float m_ClickV;
    bool m_ObjectToolsShown;
    // The digits 0..9 on the waypoint markers.
    static constexpr int DIGIT_MESHES = 10;
    CClientMeshHolder m_DigitMeshes[DIGIT_MESHES];
    CWinControl* m_AbortYesButton;
    CWinControl* m_AbortYesText;
    CWinControl* m_AbortNoButton;
    CWinControl* m_AbortNoText;
    CWinControl* m_OptionBridge;
    static constexpr int OBJECTIVE_ROWS = 3;
    CWinControl* m_MissionObjective[OBJECTIVE_ROWS];
    CUIScroll* m_ObjectiveScroll;
    CWinControl* m_ObjectiveText[OBJECTIVE_ROWS];
    static constexpr int NO_HOVERED_OBJECTIVE = -1;
    int m_HoveredObjective;                 // the row under the cursor, drawn last
    int m_ObjectiveFirstRow;                // counts the listed objectives
    int m_ObjectiveWaypoints[OBJECTIVE_ROWS]; // the waypoint index of each shown row
    static constexpr int FACTION_LABELS = 4;
    CWinControl* m_FactionLabels[FACTION_LABELS];
    // The letters A..H below the map and the numbers 1..8 on its left side.
    static constexpr int GRID_LABELS = 8;
    CWinControl* m_GridLetters[GRID_LABELS];
    CWinControl* m_GridNumbers[GRID_LABELS];
    CWinControl* m_PatrolFilter;
    CWinControl* m_MissionFilter;
    CWinControl* m_FilterTitle;
    // The zones of the best path.
    std::vector<unsigned> m_MissionZoneIDs;
    TexShape* m_TerrainShapes[TERRAIN_SHAPES];
    // The zones of the current system that the map shows.
    std::vector<Universe::IZone const*> m_MapZones;
    // The last result of ResolveBestPathWaypoint and the hash of its waypoint.
    unsigned m_CachedWaypointHash;
    Vector m_CachedWaypointPos;
    unsigned m_CachedWaypointSystem;
    float m_BlinkTimer;                     // in seconds
    bool m_Blink;
    CWinControl* m_RightWindow;
    CWinControl* m_LeftWindow;
    bool m_SidePanelsOpen;
    float m_PulseTimer;                     // seconds until the pulse moves to another star
    int m_PulseIndex;                       // the star that pulses, as an index into m_Items
    bool m_BestPathObjectives;              // the objectives come from the best path
    TexShape* m_WaypathShape;
    static constexpr int TRADE_LANE_FRAMES = 16;
    TexShape* m_TradeLaneShapes[TRADE_LANE_FRAMES];
    CWinControl* m_LegendFilter;
    CWinControl* m_BaseListFilter;
    CClientMeshHolder m_LegendMesh;
    static constexpr int LEGEND_LABELS = 5;
    CWinControl* m_LegendLabels[LEGEND_LABELS];
    CWinControl* m_MineableFilter;
    CWinControl* m_NeutralFilter;
    CWinControl* m_HostileFilter;
    CWinControl* m_FriendlyFilter;
    bool m_ItemClamped;                     // the player marker is held at the edge of the map
    float m_NoBestPathTimer;                // seconds for which m_NoBestPathText stays
    float m_GroupPollTimer;                 // seconds since the last request of the group positions
    int m_TradeLaneFrame;
    float m_TradeLaneFrameTimer;            // in seconds
    int m_LastWaypointCount;                // -1 before the first update
    CSpaceCamera m_Camera;
    // The triangles of the trade lanes and the view for which they were built.
    std::vector<NavMapTexVertex> m_TradeLaneVertices;
    std::vector<unsigned short> m_TradeLaneIndices;
    unsigned m_TradeLaneVBOffset;
    NavMapBuiltView m_TradeLaneView;
    int m_TradeLaneSegmentCount;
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
    float m_TerrainRecheckTimer;
    int m_TerrainZoneCount;                 // visited zones at the last count
    unsigned m_TerrainVBOffset;
    NavMapBuiltView m_TerrainView;
    // The triangles of the zone shading and the view and filter for which they were built.
    static constexpr int SHADE_VERTEX_CAPACITY = 6000;
    std::vector<NavMapColorVertex> m_ShadeVertices;
    std::vector<unsigned short> m_ShadeIndices;
    NavMapBuiltView m_ShadeView;
    int m_ShadeCacheZoneFilter;
    int m_ShadeCacheFilterMode;
    float m_ShadeRecheckTimer;
    int m_ShadeZoneCount;                   // zones that pass the filter, at the last count
    unsigned m_ShadeVBOffset;
    CWinControl* m_MissionBriefingText;     // only in a briefing
    CWinControl* m_ContinueButton;          // only in a briefing
    CWinControl* m_ContinueText;            // only in a briefing
    bool m_Briefing;                        // the map belongs to a mission briefing
    static constexpr int SKIPPED_SYSTEMS = 4;
    unsigned m_SkipSystemIDs[SKIPPED_SYSTEMS]; // systems of the story whose map stays empty
    CRichTextWin* m_InfoCard;
    CWinControl* m_CloseInfocardButton;
    CWinControl* m_CloseInfocardText;
    NavMapFilterMode m_FilterModeBeforeInfoCard; // restored when the info card closes
    float m_SystemScale;                    // navMapScale of the system; 1 in the universe view
    static constexpr int BASE_LIST_ROWS = 15;
    CWinControl* m_BaseTexts[BASE_LIST_ROWS];
    CWinControl* m_BaseSystemTexts[BASE_LIST_ROWS];
    CUIScroll* m_BaseListScroll;
    CWinControl* m_BaseTitleText;
    CWinControl* m_SystemTitleText;
    bool m_BaseListByBase;                  // sorted by base, not by system
    std::vector<NavMapBaseEntry> m_BaseEntries;
    bool m_BaseListBuilt;
    int m_BaseListFirstRow;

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
    // Opens the system view after the first Draw and zooms on the point that NavMapRequestFocus has
    // set.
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
    void DrawMapItems(unsigned targetID);
    // The system view leaves out small items, the zoomed view those far from its centre.
    bool IsItemOutOfView(NavMapItem const* item) const;
    void DrawRouteMarker(NavMapItem* item);
    void DrawDigit(int digit, Vector const& position);
    // The background of the info card, the legend and the base list.
    void DrawFlatMap();
    void DrawLegend();
    void DrawBaseList();

    // False when the view, system or filter differs, or when the number of matching zones has
    // changed. The zones are counted once a second.
    bool IsZoneShadingCurrent();
    // The same for the terrain.
    bool IsTerrainCurrent();
    // Adds the triangles of a zone whose vertices are about to be added.
    void AppendShadeTriangles(int pointCount, unsigned shape);

    // Where a point in map units is drawn at the current pan and zoom.
    Vector FramePoint(Vector const& mapPoint) const;
    // Markers shrink with the zoom from a zoom of 2 on. zooming blends between the sizes at the two
    // ends of the zoom.
    float MarkerSize(float size, bool zooming) const;

    // Holds the marker at the edge of the map, with an arrow that points outwards.
    void ClampPlayerMarker(NavMapItem* item);
    unsigned SnapToWaypointTarget();
    void AddClickedWaypoint();
    void RequestClickedPath();
    void ClearClickedWaypoint();
    NavMapItem* FindWaypointObject(NavMapItem const* marker) const;
    NavMapItem* ClickedSystemItem();
    bool SelectClickedObject();
    bool OpenLinkedSystem();
    void ZoomAtSelection();
    void OpenBaseListRow(int row);
    void RefreshZoneFilters();
    void SetObjectiveHovered(CWinControl const* source, bool hovered);
    intptr_t HandleClick(CWinControl const* source);
    bool HandleFilterClick(CWinControl const* source);
    void OpenObjectiveSystem(int waypoint);
    bool ContainsCursor(int mouseX, int mouseY) const;
    void RefreshSystemName();
    void BeginViewFade(NavMapView view);

    // Whether the player is in the system or the best path leads through it.
    bool IsSystemOnBestPath(Universe::ISystem const* system);
    // The first row goes back to 0 when it is past the end.
    void UpdateObjectiveScroll(int count);
    void HideObjectiveRows(int firstRow);
    void PlaceObjectTools(Vector const& rayPos);

    void RefreshWaypointButtons();
    // Reads the visit flags of the item again.
    void RefreshItemVisit(NavMapItem* item);
    void ShowItemInfoCard(NavMapItem* item);
    // False when the last click was not in a zone with an info card.
    bool ShowZoneInfoCard();
    void TintTexts(unsigned char alpha, bool on);

    CNNNavMap(CNNNavMap const&) = delete;
    CNNNavMap& operator=(CNNNavMap const&) = delete;
};

extern NavMapFilterMode g_NavMapFilterMode;
extern NavMapZoneFilter g_NavMapZoneFilter;
extern bool g_NavMapNoBestPath;             // the server found no best path
extern unsigned g_NavMapRequestedSystem;    // where the map opens; 0: the player's system
extern Vector g_NavMapRequestedPos;         // the point on which the map zooms when it opens
extern bool g_NavMapRequestedPosFlag;       // g_NavMapRequestedPos is valid
// The offset of the map in the window, added to its corners before they are projected.
extern float g_NavMapScreenRectOffset[3];
extern bool g_NavMapRouteChanged;           // the best path has changed
extern bool g_NavMapShowLabels;
// Not in Freelancer 1.1: values that a plugin can change (ClientValues.cpp). The labels of the
// houses in the universe view; whether the political and patrol modes show only the band of the
// zone filter.
extern bool g_NavMapHouseLabels;
extern bool g_NavMapZoneBandFilter;

// The [NavMap] keys of decomp_extended.ini.
extern float g_NavMapViewSwitchSeconds;     // view_switch_time
extern float g_NavMapZoomInSeconds;         // zoom_in_time
extern float g_NavMapZoomOutSeconds;        // zoom_out_time
// zoom_factor and three values computed from it: the zoomed scale, the zoomed distance per unit of
// m_MapExtentX and the scale of the zoomed background per unit of zoom.
extern double g_NavMapZoomFactor;
extern float g_NavMapZoomedScale;
extern double g_NavMapZoomedDistance;
extern float g_NavMapZoomedMeshScale;
extern float g_NavMapZoomedPanLimit;        // zoomed_pan_limit, as a fraction of m_MapSize
// Grid labels, in screen units.
extern float g_NavMapGridLetterStartX;      // grid_letter_start_x
extern float g_NavMapGridNumberStartY;      // grid_number_start_y
extern float g_NavMapGridSpacing;           // grid_label_spacing
extern float g_NavMapGridLetterY;           // grid_letter_y
extern float g_NavMapGridNumberX;           // grid_number_x
extern float g_NavMapGridLetterMinX;        // grid_letter_min_x; letters left of it are hidden
extern float g_NavMapGridLetterMaxX;        // grid_letter_max_x
extern float g_NavMapGridNumberMinY;        // grid_number_min_y; numbers below it are hidden
extern float g_NavMapGridNumberMaxY;        // grid_number_max_y
extern float g_NavMapPickHalfWidth;         // pick_box_half_width
extern float g_NavMapPickHalfHeight;        // pick_box_half_height
extern float g_NavMapSystemNameX;           // system_name_x
extern float g_NavMapSystemNameY;           // system_name_y
extern float g_NavMapLabelTopLimit;         // label_top_limit
extern float g_NavMapLabelBottomLimit;      // label_bottom_limit
// The universe view. The stretch factors also apply to the legend.
extern double g_NavMapUniverseStretchX;     // universe_map_stretch_x
extern double g_NavMapUniverseStretchY;     // universe_map_stretch_y
extern float g_NavMapUniversePosScale;      // universe_pos_scale, per unit of [system] pos
extern float g_NavMapUniverseSpan;          // universe_map_span
// The scale of the player marker per unit of [system] pos: universe_pos_scale * universe_map_span.
extern float g_NavMapUniverseMarkerScale;
extern float g_NavMapUniverseOffset;        // universe_map_offset
extern float g_NavMapUniverseLift;          // universe_map_lift
extern float g_NavMapUniverseExtent;        // universe_map_extent
extern float g_NavMapUniverseScale;         // universe_map_scale
extern float g_NavMapJumpLinkWidth;         // jump_link_width
extern int g_NavMapStarSizeMin;             // universe_star_size_min
extern int g_NavMapStarSizeRange;           // universe_star_size_range
extern bool g_NavMapStarPulse;              // universe_star_pulse
extern float g_NavMapStarPulseRate;         // universe_star_pulse_rate
extern bool g_NavMapStarHighlightMoves;     // universe_star_highlight_moves
// The system view.
extern float g_NavMapSystemExtent;          // system_map_extent
extern bool g_NavMapDrawTradeLanes;         // draw_trade_lanes
extern float g_NavMapTradeLaneFrameSeconds; // trade_lane_frame_time
extern float g_NavMapPlayerMarkerLimit;     // player_marker_limit
extern float g_NavMapGroupPollSeconds;      // group_position_poll_interval

void NavMapScaleMeshRotation(CMeshHolder* holder, float factor);

// CNNNavMap::CachedBasePosition without the cache. Returns out.
Vector* NavMapBasePosition(Vector* out, unsigned baseID, unsigned systemID);

// The smallest zone around pos in the XZ plane, null for none. named and info ask for a zone with a
// name or an info card. Without showAll only visited zones count.
Universe::IZone const* NavMapZoneAt(Universe::ISystem const* system, Vector const* pos,
                                    bool named, bool info, bool showAll);

// Opens the map when NavMapRequestFocus has set a system.
void NavMapPostPendingOpen();

// The map position of a group member, as the server sends it.
struct NavMapGroupMember
{
    Vector Pos;        // +0x00; that of the base for a docked member
    unsigned BaseID;   // +0x0c; 0 in space
    unsigned SystemID; // +0x10
    int RepID;         // +0x14; reputation id
};
static_assert(sizeof(NavMapGroupMember) == 0x18, "server record size");

extern std::vector<NavMapGroupMember> g_NavMapGroupPositions;

// Replaces g_NavMapGroupPositions with the list of the server: a count and that many
// NavMapGroupMember. A docked member gets the position of its base. A member within 128 of the
// origin on all axes is left out. No more records are read than size holds; Freelancer 1.1 stores
// the first record for every member.
void NavMapSetGroupPositions(void const* data, unsigned int size);

// Lets the map open on a zone (zone true), a system or an object of a system.
void NavMapRequestFocus(unsigned id, bool zone);
