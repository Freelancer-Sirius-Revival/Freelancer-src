// CHUDTargetBase: the common base of the target panel (CHUDTarget) and the player-status panel
// (CHUD_Status). It owns a private 3D view of one object (a CGameCamera looking at a
// wireframe part cache of the object), a slide-out animation (CButtonMover) and the
// sub-target pick / tool tip under the mouse. The class is abstract; CHUDTarget and
// CHUD_Status complete it.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#pragma once

#include "EngBase/IEngineInstance.h"
#include "Common/ColorRGBA8.h"
#include "Common/Equip.h"
#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "Common/Fonts/FontString.h"
#include "HUD.h"
#include "Common/Graphics/PartCache.h"
#include "Space/Cameras/GameCam.h"
#include "Interface/WinControl.h"

#include "X86Math/X86Math.h"

#include <map>
#include <string>
#include <vector>

class INIReader;
class IFont;
struct CSpaceCamera;
struct IObjRW;
class CNNTextControl;
struct CObject;
struct CShip;
struct CSimple;

// -------------------------------------------------------------------------------------------
// HUDInstanceBounds -- the object-space AABB of an engine instance hierarchy, each part taken
// as the sphere IEngine::GetInstanceExtent reports, moved into the frame of xform.
// CShipViewControl::SetInstance uses it too.
// -------------------------------------------------------------------------------------------
struct HUDInstanceBounds
{
    Vector Max;
    Vector Min;

    // Start with the subtree sphere in xform's local coordinates, then expand
    // the box to include the child parts.
    HUDInstanceBounds(InstanceIndex instance, Transform const* xform, bool includeShieldParts);

    // An empty box, for code that fills Max / Min itself and then calls ExpandChildren.
    HUDInstanceBounds() = default;

    // *out = (Max + Min) * 0.5; returns out.
    Vector* GetCenter(Vector* out) const;

    // For each child of instance: unless includeShieldParts,
    // skip a shield part (CObject::IsShieldPart of the instance's user-data object); otherwise
    // grow Min / Max by the child's sphere and recurse into it.
    void ExpandChildren(InstanceIndex instance, Transform const* xform, bool includeShieldParts);

    // The part's extent radius; outCenter = its extent centre moved to world
    // space through the instance transform.
    float GetPartSphere(InstanceIndex instance, Vector* outCenter) const;

    // Whether the part is a shield part of the CObject in the instance's user data
    // (CObject::IsShieldPart of CObject::InstToPart).
    bool IsShieldPart(InstanceIndex instance) const;
};

// *out = InverseTransform(xform, in); returns out.
Vector* HUDInverseTransformPoint(Transform const* xform, Vector* out, Vector const* in);

// -------------------------------------------------------------------------------------------
// HUDSpherePick -- a ray against the part spheres of an instance hierarchy, keeping the nearest
// part (the largest cosine to the ray) whose closest point lies within a slack distance of its
// sphere. The original also has a block of members that nothing reads or writes; it is left
// out.
// -------------------------------------------------------------------------------------------
struct HUDSpherePick
{
    Vector Origin;
    Vector Dir;                // unit length
    // The original has a float here that Setup() sets to -1.0f; nothing reads it.
    // The original has a byte here that the constructor sets to its argument; nothing
    // reads it.
    // The original has an int here that the constructor and Setup() set to -1; nothing
    // reads it.
    int HitCount;
    float BestKey;              // -cosine of the best hit
    Vector HitPoint;           // ray point of the best hit
    Vector HitSurface;         // sphere point of the best hit

    explicit HUDSpherePick(unsigned char flag);

    // Origin = from, Dir = normalize(to - from), the rest reset.
    void Setup(Vector const* from, Vector const* to);

    // Test children before their parent, using each part's own sphere. Among hits
    // within slack and with cosine above 0.5, prefer the closest alignment.
    bool Test(InstanceIndex instance, float slack);
};

// W = TransformXform(xform, center). t = (W - origin) . dir. t < 0:
// outRay = origin, cosine 1; else outRay = origin + t * dir, cosine = t / |W - origin|. Q =
// outRay - W; outSurface = W + Q * (radius / |Q|); when |Q| < radius, outRay = outSurface.
// Returns the cosine.
float HUDRaySphereClosest(Vector const* origin, Vector const* dir, Vector const* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          Transform const* xform);

// True while the HUD must not pick under the mouse: a NeuroNet screen is up, the software
// cursor is hidden, the server tick is held or the location controller is in a transition.
// Past those, false while the player is docked; in space, true only when there is no player
// object.
bool HUDIsMousePickBlocked();

// The ids_name of a collision-group type from a table of 0x15 pairs (0 and 1 -> 0x708
// "Component", then GROUP_TYPE_ bit n (n = 1..19) -> 0x708 + n); 0 for any other value.
unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType);

// The attitude band edges of HUDReputationColor, HUDReputationBand and the off-screen arrows:
// at or below REP_HOSTILE_THRESHOLD hostile, at or above REP_FRIEND_THRESHOLD friendly.
constexpr float REP_HOSTILE_THRESHOLD = -0.6f;
constexpr float REP_LEANING_HOSTILE_THRESHOLD = -0.2f;
constexpr float REP_LEANING_FRIEND_THRESHOLD = 0.2f;
constexpr float REP_FRIEND_THRESHOLD = 0.6f;

// HUDReputationBand's result.
enum HUDReputationBandValue : int
{
    REPUTATION_BAND_HOSTILE = 0,          // <= REP_HOSTILE_THRESHOLD
    REPUTATION_BAND_LEANING_HOSTILE = 1,  // <= REP_LEANING_HOSTILE_THRESHOLD
    REPUTATION_BAND_NEUTRAL = 2,
    REPUTATION_BAND_LEANING_FRIEND = 3,   // > REP_LEANING_FRIEND_THRESHOLD
    REPUTATION_BAND_FRIEND = 4,           // >= REP_FRIEND_THRESHOLD
};

// The cloak percentage of a fully cloaked ship (CEqObj::GetCloakPercentage).
constexpr float FULLY_CLOAKED_PERCENTAGE = 1.0f;

// The degree-to-radian factor rounded to six digits that the HUD's angle code uses
// (DEGREES_TO_RADIANS_FLOAT is a different float).
constexpr float HUD_DEGREES_TO_RADIANS = 0.0174533f;

// The damage colour of a part into *outColour, damage = 1 - relative health: < 0.25 the HUD
// chrome (g_HUDChromeColorRGBA); < 0.5 {ff, 80, 40, ff}; <= 0.75 {ff, 40, 40, ff};
// above that a red that follows the UI pulse: t = NNUIPulsePhaseNorm(), flipped to 1 - t while
// NNUIPulseDirection() is set, {R, G, G, ff} with R = ftol(255 * t) and
// G = ftol(R * t). Returns outColour.
ColorRGBA8* HUDDamageColor(ColorRGBA8* outColour, float damage);

// The screen rectangle of two points through the Win3D camera's Project: a gives left / top,
// b right / bottom, each truncated with ftol. A failed projection gives its corner 0, 0 (see
// .cpp). Returns outRect4.
int* HUDProjectScreenRect(int* outRect4, Vector const* a, Vector const* b);

// *out = TransformXform(xform, in) through this file's math engine; returns out.
Vector* HUDTransformPoint(Transform const* xform, Vector* out, Vector const* in);

// Return null if the handle is empty or refers to something other than a ship.
CShip* HUDShipOfObjRw(IObjRW* objRw);

// The reputation colour of other as the player sees it, into *outColour: white
// (g_NNPaletteWhite) without both objects; purple (g_NNPalettePurple) while other's ship has a
// pending trade request (SHIP_FLAG_TRADE_REQUEST); pink (g_NNPalettePink) for a player ship in
// the player's group (CShip::GroupID); else by other's attitude towards player: <= -0.6 red,
// >= 0.6 green, otherwise -- or when the query fails -- white.
void HUDReputationColor(ColorRGBA8* outColour, IObjRW* player, IObjRW* other);

// The band of a reputation attitude (HUDReputationBandValue): REPUTATION_BAND_HOSTILE at or
// below -0.6, REPUTATION_BAND_LEANING_HOSTILE at or below -0.2, REPUTATION_BAND_FRIEND at or
// above 0.6, REPUTATION_BAND_LEANING_FRIEND above 0.2, otherwise REPUTATION_BAND_NEUTRAL.
int HUDReputationBand(float attitude);

// True for a solar the player has not visited. False when the object's client gameobj is
// watch-listed with a solar, ship or loot type, or when the object is not a solar; otherwise
// true unless bit 0 is set in CSolar::GetVisitValue | the visit-map flags
// (GetPlayerVisitFlags).
bool HUDIsUnvisitedSolar(CSimple const* object);

// HUDIsUnvisitedSolar for the target view's name: a waypoint is never unvisited, so it shows
// its name instead of "Unknown Object".
bool HUDIsUnknownTarget(CSimple const* object);

// The name of the active waypoint is "Mission Waypoint" when it is not one of the player's own;
// every other object keeps name.
unsigned HUDWaypointNameIDs(CObject const* object, unsigned name);

// The visit byte of an object: 1 for null or a non-solar; for a solar,
// CSolar::GetVisitValue | the visit-map flags of its id (0 without an entry).
unsigned char HUDObjectVisitFlags(CObject const* object);

// The type caption ids of a CSimple for the first matching OBJ_ bit of its GetType(),
// IDS_UNKNOWN_OBJECT for none.
unsigned HUDObjectTypeIDs(CSimple const* object);

// HUDWideText (the two-word heap wide string) is declared in FontString.h.

// The 3DMathEngine HUDTargetBase.cpp and HUDTargetableObjects.cpp share, acquired on first
// use at every site.
extern CI3DMathEngine* g_HUDObjectsMath;

// The ids_name of an object: 0 for null; a ship reads its archetype's IDsName; anything else
// returns CSimple::GetName.
unsigned GetObjectIDsName(CObject const* object);

// out = "", then for a ship the pilot name (CShip::GetPilotName) when there is one, or out
// cleared when there is none. Returns wcslen(out->Text), 0 without a buffer.
unsigned GetShipPilotName(CObject const* object, HUDWideText* out);

// GetShipPilotName without its cut at 23 characters: the pilot name of a ship as the
// caption's location line (HUDBuildObjectCaption, CAPTION_LOCATION) gives it, both NeuroNet
// text scratch buffers emptied afterwards. GetShipPilotName for anything but a ship with a pilot
// name and when the caption gives no text.
unsigned GetShipPilotNameWhole(CObject const* object, HUDWideText* out);

// The nav-map sector of pos into out: the system's nav-map scale (1.0 without a system) scales
// pos; row = bands of 33333 from -99999 over z * scale + 2700, column = the same over
// x * scale (0..8 each); IDS_SECTOR_ROW_1 + row and IDS_SECTOR_COLUMN_A + column (0x10 chars)
// formatted into IDS_SECTOR_FORMAT (0x40 chars). out has no bound.
void NavMapSectorName(Vector const* pos, wchar_t* out);

// The object-kind caption ids for the first matching OBJ_ bit of typeBits, 0 for none.
unsigned HUDObjectKindIDs(unsigned typeBits);

// "A->B" for a trade-lane ring: walk the previous and next rings (GetPrevTradeRing /
// GetNextTradeRing) through ClientObjDB_FindObject to the two ends of the lane and take their
// CSolar::GetTradelaneSpaceName; the order follows the player's side of the ring's plane
// (its -z axis through TransformMatrix, normalised: player . n - ring . n > 0 swaps them).
// False (out untouched or half written) for a non-solar, no player, a broken chain, a missing
// name or text that would not fit in capacity.
bool HUDTradelaneCaption(CSimple const* object, wchar_t* out, int capacity);

// HUDBuildObjectCaption's mode.
enum HUDCaptionMode : int
{
    CAPTION_NAME = 0,
    CAPTION_LOCATION = 1,
    CAPTION_NAME_AND_LOCATION = 2,  // the two lines, separated by a newline
};

// The caption of an object into out. CAPTION_NAME: the name line; CAPTION_LOCATION: the
// location line; CAPTION_NAME_AND_LOCATION: both, separated by "\n". The name comes from the
// faction (Reputation::Vibe::GetAffiliation / GetName: the two FmtStr names, a player's display
// name, the faction short name + " - " when factionShortName), a docking ring's base owner
// (cached), the object-kind ids or the ids_name, plus " (%d)" for a loot stack; the location is
// the trade-lane "A->B", the ids_name for a jump gate, trade-lane ring or jump hole, or the
// system name, IDS_SYSTEM_COMMA and the nav-map sector. Built in g_NNTextScratchB with
// g_NNTextScratchA as scratch.
bool HUDBuildObjectCaption(CSimple const* object, HUDWideText* out, int mode,
                           bool factionShortName);

// -------------------------------------------------------------------------------------------
// CHUDTargetBase
// -------------------------------------------------------------------------------------------
class CHUDTargetBase : public CHUDItem, public CWinControl, public CButtonMover, public CEventHandler
{
public:
    // m_ViewRadius / m_ViewCenter, m_HitCenter .. m_ToggleButton and m_HomePosition are left
    // to the derived constructors.
    CHUDTargetBase();
    ~CHUDTargetBase() override;

    // --- CHUDItem face, new virtuals ---
    // Point the 3D view at target's client object and rebuild the wireframe part cache (see
    // .cpp).
    virtual void SetViewObject(IObjRW* target);
    // Empty here. SetProperty(WIN_NOTIFY_CLICK, m_ToggleButton) calls it; CHUDTarget starts
    // the slide-out there.
    virtual void ToggleExpanded();
    // Empty here. OnMoveFinished passes false; CHUDTarget hands the value to SetProperty(1,
    // hide, 0) of its panel controls -- CWinControl property 1 hides on param2 == 1
    // (WinControl.cpp), so the value is "hide".
    virtual void HideExpandedControls(bool hide);
    // Empty here. Draw calls it right after drawing m_ViewPanel.
    virtual void DrawViewObject();
    virtual void UpdateLabels();
    // Empty here. SetViewObject calls it after re-pointing the view.
    virtual void OnViewObjectChanged();

    // --- CWinControl face ---
    bool HitTest(Vector const* ray) override;
    void Update() override;
    void Draw() override;
    intptr_t SetProperty(int msg, uintptr_t control, uintptr_t param3) override;

    // --- CButtonMover face ---
    void OnMoveFinished() override;

    // The equipment subID of the CHUDItem target when subID is not SUBOBJ_ID_NONE and the
    // target's CObject is a ship, via EquipManager::FindByID. Otherwise null.
    CEquip* FindTargetEquip(unsigned short subID);

protected:
    // Hide every collision group root in the part cache (MarkHidden, no
    // recursion), then every attached equipment root (with recursion).
    void HideGroupAndEquipParts();

    // Point m_ViewCamera at the viewed object for the
    // target view: the viewport is the hit box (m_HitCenter +- the half extents) projected through
    // the Win3D camera, shifted screenShift screen widths and inset by an eighth; half fov x 35;
    // the camera stands m_ViewRadius * 1.1 / tan(35) from the object's centre, either along the
    // player-ship -> object direction (GetDirectionMatrix; four times as far for loot) or, with
    // fixedOrbit, along the object's own z axis turned -90 degrees about x. Then
    // Win3DSetViewport, the perspective, and m_SubTargetPickEnabled = 1.
    void SetupViewCamera(bool fixedOrbit, float screenShift);

    // Recolour the part cache for the damage view: clear the active flag of the hidden
    // non-root parts, then the collision groups and the equipment.
    void ColourViewParts();

    // For a CEqObj view: every collision group root re-activated (no recursion)
    // in the chrome colour, or the damage colour (HUDDamageColor) while damaged, dimmed to
    // 70 % per byte, pulsed when it is the sub-target and the mouse may pick.
    void ColourGroupParts();

    // For a CEqObj view: every attached equipment with a root, re-activated with recursion, in
    // g_NNPaletteBlue or the damage colour; a gun without auto_turret instead amber
    // (g_NNPaletteAmber) while active, else the chrome colour; pulsed when it is the sub-target
    // and the mouse may pick. Not dimmed.
    void ColourEquipParts();

    // Mouse-over sub-target of the viewed object -> m_SubTargetID and the ToolTip.
    void UpdateSubTargetToolTip();

    // ids_name of the part under screen point (x, y); *outSubID / *outCount
    // describe it (see .cpp).
    unsigned PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount);

    // The CObject m_ViewObject watches (null anywhere along the chain -> null).
    CObject* GetViewCObject() const;

public:
    unsigned char GetExpanded() const { return m_Expanded; }

protected:
    // Picking and cycling skip the shield. The wireframe includes it.
    static constexpr int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER |
        EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
        EQUIP_TYPE_CLOAK;
    static constexpr int ATTACHED_EQUIP_MASK = ATTACHED_NO_SHIELD_MASK | EQUIP_TYPE_SHIELD;

    float m_ViewRadius;
    Vector m_ViewCenter;
    BaseWatcher m_ViewObject;
    PartCache m_PartCache;
    unsigned short m_SubTargetID;
    CGameCamera m_ViewCamera;
    unsigned char m_SubTargetPickEnabled;
    Vector m_HitCenter;                 // derived ctors (CHUDTarget {-0.387, -0.29, -1})
    float m_HitHalfWidth;                // CHUDTarget 0.11
    float m_HitHalfHeight;               // CHUDTarget 0.11
    CWinControl* m_ToggleButton;          // SetProperty(WIN_NOTIFY_CLICK, this) -> ToggleExpanded
    CWinControl* m_ViewPanel;             // Draw -> DrawViewObject after drawing it
    unsigned char m_Expanded;           // toggled by OnMoveFinished
    Vector m_HomePosition;              // derived ctors

private:
    CHUDTargetBase(CHUDTargetBase const&) = delete;
    CHUDTargetBase& operator=(CHUDTargetBase const&) = delete;
};
