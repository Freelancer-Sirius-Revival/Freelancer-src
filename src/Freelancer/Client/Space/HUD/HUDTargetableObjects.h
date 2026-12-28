// The marks on objects in space: brackets around the contacts of the scanner, waypoints, lead
// marks, the reticle of the target, four alert icons, and the pick with the mouse.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#pragma once

#include "Common/Graphics/MeshHolder.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/FontString.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/CmnMisc.h"
#include "Common/Equip.h"
#include "Common/Object.h"

#include <list>
#include <map>
#include <vector>

enum AttitudeClass : int;
class INIReader;
class IFont;
struct IObjRW;
struct ICamera;
struct CSpaceCamera;
struct ButtonMontageTile;
class CClientGameobj;
class CNNTextControl;
class CEScanner;
struct HUDTargetBars;
struct ScanList;
struct CShip;
struct CSimple;

// What is known about a contact in this frame. The two waypoints have records of their own.
struct HUDContactRecord
{
    unsigned TypeFlags = 0;
    Vector Screen{};
    Vector World{};             // position in space
    WorldObjectID ObjectID = NO_OBJECT_ID;
    float ScreenRadius = 0.0f;  // half the size of the bracket in pixels
    bool Hot = false;
    float Distance = 0.0f;      // meters from the player
    bool WatchListed = false;
    bool OnScreen = false;      // False when it lies outside of the screen.
    bool PlayerShip = false;
    bool Valid = false;         // False in the record of an object that is gone.
    bool OnBestPath = false;    // It lies at the first waypoint of the route.
    bool AtWaypoint = false;    // It lies at the waypoint of the player.
};

// Where to shoot to hit a moving object.
struct HUDLeadMarker
{
    BaseWatcher Target;
    Vector LeadWorld{};
    Vector LeadScreen{};
};

struct HUDNameLabel
{
    HUDNameLabel() = default;
    ~HUDNameLabel() = default;

    FontString Text;

private:
    HUDNameLabel(HUDNameLabel const&) = delete;
    HUDNameLabel& operator=(HUDNameLabel const&) = delete;
};

// What a ray from the camera has hit.
struct CameraRayHit
{
    CObject* Object = nullptr;
    long Instance = INVALID_INSTANCE_INDEX;  // the part that was hit
    Vector Point{};                          // in space
    float Distance = 0.0f;                   // meters from the camera
};

// From the camera to to. ignore and shields are left out, with skipCloaked also cloaked ships.
// Object is null when nothing was hit. Returns out.
CameraRayHit* CameraRayPickTo(CameraRayHit* out, ICamera const* camera, Vector const* to,
                               CObject const* ignore, bool skipCloaked);
CameraRayHit* CameraRayPick(CameraRayHit* out, ICamera* camera, float screenX, float screenY,
                             CObject const* ignore, bool skipCloaked);

// The measures of a bar of the reticle, from its mesh.
struct HUDMeshRect
{
    float Left = 0.0f;
    float Bottom = 0.0f;        // minY; for the bars at the border of the screen minZ
    float Width = 0.0f;         // width, not the right side
    float Top = 0.0f;           // maxY; for the bars at the border of the screen maxZ. For the reticle the
                                // height.
};

class CHUDTargetableObjects : public CHUDItem, public CWinControl, public CEventHandler
{
public:
    // The section [Targetable_Objects] has no keys.
    explicit CHUDTargetableObjects(INIReader& reader);
    ~CHUDTargetableObjects() override;

    // target is the player's ship. Its scanner supplies the contacts.
    void SetTarget(IObjRW* target) override;
    void Render(CSpaceCamera* camera, float deltaSeconds) override;

    bool Create(CWin3D* newParent, void* data) override;

    bool OnEvent(unsigned msgID) override;

    void HideAlerts();

private:
    friend Vector HUDGetAimPoint();

    // The arrow at the border of the screen that is under the mouse.
    enum class HoveredArrow
    {
        NONE,
        CONTACT,
        WAYPOINT,
        BEST_PATH,
    };

    // False when the point is outside of the screen. outDistance is always set.
    static bool ProjectContact(Vector const* world, float radius, Vector* outScreen,
                               float* outScreenRadius, float* outDistance);
    void LoadMeshes();
    void MeasureMeshes();
    void FindTiles();
    void CreateLabels();
    void CreateAlerts();
    void RebuildContacts();
    HUDContactRecord MakeContactRecord(IObjRW const* object) const;
    void PickRayContact(IObjRW const* player);
    void UpdateNavWaypointRecord();
    void UpdateBestPathRecord();
    // Finds the object that a click selects: an arrow at the border, a waypoint, a contact under
    // the mouse, the object that the ray hits, or a trade lane ring nearby. A hostile fighter
    // near the mouse wins over the last two when it is closer to the camera. True when something is
    // selected. A quiet call selects no waypoint.
    bool PickUnderCursor(bool quiet);
    // Only objects in the range of the scanner, and except for moons, planets and suns not
    // farther away than 45 radii. outSubObjID is the part that was hit.
    void PickRayTarget(CameraRayHit const* hit, WorldObjectID* outID, unsigned short* outSubObjID);
    // The trade lane ring under the mouse that is closest to the player. Null beyond 11000 m.
    CClientGameobj* FindPickableNearCursor();
    IObjRW* FindHostileContactNearCursor();
    bool PickHotContact();
    HUDContactRecord const* WaypointAt(int cursorX, int cursorY) const;

    void UpdateRadiationAlert();
    void UpdateCursor(IObjRW* player);
    IObjInspect const* FindCursorObject(IObjRW* player, AttitudeClass& outAttitude);
    bool IsRayObjectOutOfRange(IObjRW const* player) const;
    void FeedToolTipUnderCursor(IObjRW const* player);
    void DrawContactMarkers();
    // Hostile objects have cut corners. Players and marked objects have marks at the sides.
    static void DrawContactBracket(HUDContactRecord const* record, ColorRGBA8 const& colour,
                                   bool hostile, bool watchListed);
    // Draws the waypoints, the target and the names of the players.
    void DrawTargetReticle();
    void DrawWaypoint(HUDContactRecord const* record, FontString* label);
    void DrawUnscannedTarget(IObjRW const* shipTarget);
    void DrawPlayerNameLabel(CShip const* ship, Vector const& point);
    // A diamond.
    static void DrawWaypointMarker(HUDContactRecord const* record, ColorRGBA8 const& colour);
    void DrawWaypointArrow(HUDContactRecord const* record);
    // The brackets, bars and labels of a target on the screen, and its lead mark.
    void DrawOnScreenTarget(IObjRW const* object, HUDContactRecord const* record);
    float AdvanceSelectPulse();
    void DrawTargetBrackets(HUDContactRecord const* record, Vector const& p, float scale, float pulse,
                            ColorRGBA8 const& color);
    void DrawReticleCorners(Vector const& p, Vector const& corner, float scale, ColorRGBA8 const& color);
    void DrawWaypointTile(Vector const& p, float scale, ColorRGBA8 const& color);
    void DrawReticleBars(Transform const& reticle, HUDTargetBars const& bars);
    void DrawTargetCaption(HUDContactRecord const* record, CSimple const* simple, Vector const& p, float scale,
                           bool waypointObject);
    void DrawShipToughness(IObjRW const* object, Vector const& p, float scale);
    void AddLeadMarker(IObjRW const* object, CShip const* playerShip);
    // radius is taken off the distance. Meters, or km from the limit on.
    void DrawRangeLabel(float radius, int distance, Vector const* point);
    void DrawOffScreenContact(IObjRW const* object, HUDContactRecord const* record, bool isTarget);
    void DrawOffScreenTarget(IObjRW const* object, HUDContactRecord const* record,
                             Transform const& arrowXform, ColorRGBA8 const& color, float angle);
    void DrawOffScreenWaypoint(HUDContactRecord const* record, Vector const& arrowPos, ColorRGBA8 const& color,
                               float size);
    void DrawContactArrow(HUDContactRecord const* record, Vector const& arrowPos, ColorRGBA8 const& color,
                          float angle);
    void DrawOffScreenTargetBars(IObjRW const* object, Transform const& arrowXform);
    // Also gives asteroids that move a lead mark.
    void CollectLeadMarkers();
    void DrawLeadMarkers();
    void UpdateAimPoint();
    bool LatchRayTargetAttitude(IObjRW const* player);
    // Blinks faster the closer the missile is. The first missile starts a warning by the voice.
    void UpdateMissileAlert();
    // Another ship follows the player within 500 m.
    void UpdateTrailAlert();
    // Only in multiplayer: lit above a ping of 600 ms, red and blinking above 1200 ms.
    void UpdateLagAlert();

    CEScanner* m_Scanner = nullptr;
    ScanList* m_ScanEntries = nullptr;
    std::vector<HUDContactRecord> m_Contacts;
    HUDContactRecord m_WaypointRecord;
    HUDContactRecord m_BestPathRecord;
    int m_HotIndex = 0;
    float m_HotScreenRadius = 0.0f;                // Pixels.
    CameraRayHit m_RayHit;
    CSimple* m_RayObject = nullptr;                // Object that the ray hits and that has no bracket under
                                                   // the mouse.
    CNNTextControl* m_ReticleRangeText;
    CWinControl* m_MissileAlert;
    CWinControl* m_TrailAlert;
    CWinControl* m_RadiationAlert;
    CWinControl* m_LagAlert;
    float m_MissileBlinkTimer;
    float m_MissileBlinkPeriod;                    // Seconds.
    bool m_MissileBlinkOn = true;
    float m_TrailBlinkTimer;
    float m_TrailBlinkPeriod;
    bool m_TrailBlinkOn = true;
    float m_RadiationBlinkTimer;
    bool m_RadiationBlinkOn = true;
    float m_LagTimer;
    bool m_LagBlinkOn = false;
    // Set in Render for the next click. The id belongs to the arrow of a contact.
    HoveredArrow m_HoveredArrow = HoveredArrow::NONE;
    WorldObjectID m_HoveredObjectID = NO_OBJECT_ID;
    unsigned short m_PickSubObjID = SUBOBJ_ID_NONE;
    WorldObjectID m_PickID = NO_OBJECT_ID;
    bool m_MissileWarned = false;
    CClientMeshHolder m_TargetArrow;
    CClientMeshHolder m_TargetArrowHat;
    CClientMeshHolder m_TargetArrowPlayer;
    CClientMeshHolder m_TargetHealth;
    CClientMeshHolder m_TargetShields;
    CClientMeshHolder m_TargetArrowQuotes;
    CClientMeshHolder m_NonselectedArrow;
    CClientMeshHolder m_NonselectedArrowHat;
    CClientMeshHolder m_NonselectedArrowQuotes;
    CClientMeshHolder m_NonselectedPlayerArrow;
    CClientMeshHolder m_LootArrow;
    HUDMeshRect m_HealthBarRect;
    HUDMeshRect m_ShieldBarRect;
    CClientMeshHolder m_Reticle;
    CClientMeshHolder m_ReticleQuotes;
    CClientMeshHolder m_ReticleArrows;
    CClientMeshHolder m_ReticleHealth;
    CClientMeshHolder m_ReticleShields;
    CClientMeshHolder m_WaypointReticle;
    CClientMeshHolder m_SelectedWaypoint;
    CClientMeshHolder m_NonselectedWaypoint;
    float m_WaypointReticleWidth = 0.0f;
    HUDMeshRect m_ReticleRect;                    // Its Top is the height.
    HUDMeshRect m_ReticleHealthRect;
    HUDMeshRect m_ReticleShieldsRect;
    ButtonMontageTile* m_CurrentTargetCorner;
    ButtonMontageTile* m_CurrentTargetArrow;
    ButtonMontageTile* m_CurrentTargetArrowOutline;
    ButtonMontageTile* m_CurrentTargetArrowHat;
    ButtonMontageTile* m_CurrentTargetHat;
    ButtonMontageTile* m_WaypointTarget;
    ButtonMontageTile* m_WaypointArrow;
    ButtonMontageTile* m_LootArrowTile;
    ButtonMontageTile* m_NSTargetArrow;
    ButtonMontageTile* m_NSTargetHat;
    ButtonMontageTile* m_PlayerArrow;
    ButtonMontageTile* m_NSArrowBackground;
    ButtonMontageTile* m_LootArrowBackground;
    ButtonMontageTile* m_WaypointArrowBackground;
    ButtonMontageTile* m_PlayerArrowBackground;
    FontString m_WaypointLabel;
    FontString m_BestPathLabel;
    // The label of the target is made again when one of these changes. The timer is only for
    // trade lane rings, whose names can change direction.
    WorldObjectID m_NameCacheSimpleID = NO_OBJECT_ID;
    int m_NameCacheLootUnits;
    int m_NameCacheVisited;
    float m_NameCacheTimer = 0.0f;
    FontString m_TargetNameText;
    FontString m_TargetInfoText;
    int m_CachedToughness;
    FontString m_ToughnessText;
    IFont* m_SmallFont;
    IFont* m_PlayerNameFont;
    std::map<WorldObjectID, HUDNameLabel> m_NameLabels;
    std::list<HUDLeadMarker> m_LeadMarkers;
    Vector m_AimPoint{};
    bool m_FireAttitudeFlag = false;
    AttitudeClass m_FireAttitude;
    WorldObjectID m_FireAttitudeID = NO_OBJECT_ID;  // The object of m_FireAttitude, 0 for none.
    WorldObjectID m_LastTargetID = NO_OBJECT_ID;
    float m_SelectPulse = 0.0f;                    // Seconds since the target has changed.
    bool m_PickPending = false;
};

// The point in the world at which the weapons aim. Only while the HUD exists.
Vector HUDGetAimPoint();

// Nothing happens without the letterbox.
void HUDTargetableObjectsHideAlertsInLetterbox();

// Violet for a waypoint, white for loot, red for a missile or mine, otherwise the color of the
// reputation. Returns outColour.
ColorRGBA8 HUDTargetMarkerColor(IObjRW const* object);

// The waypoint of the player or of the route is this object or lies at its position.
bool HUDIsWaypointObjectID(WorldObjectID objectID);

// What the voice has warned about.
struct HUDHazardWarning
{
    unsigned ZoneFlags; // ZONE_PROP bits of the last test
    float Timer;        // seconds since the last test

    void Update(float deltaSeconds);

private:
    void AnnounceZoneHazards(CShip const* ship, unsigned newFlags);
};

void UpdateHUDHazardWarning(float deltaSeconds);

// The player has found a jump hole ("Anomaly detected", [Hud] jump_hole_voice).
void AnnounceJumpHoleDiscovery();

// The ship is in a zone with radiation and not in an atmosphere.
bool IsHUDRadiationZoneWarningOn();
