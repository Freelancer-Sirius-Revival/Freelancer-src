// The base class of the target panel and the status panel: a view of one object as a wireframe,
// the picking of its parts with the mouse, and the move of the panel when it opens. Also helpers
// for the HUD.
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

namespace Universe
{
    struct ISystem;
}
class INIReader;
class IFont;
struct CSpaceCamera;
struct IObjRW;
class CNNTextControl;
struct CObject;
struct CEqObj;
struct CShip;
struct CSimple;

// The box around an object and its parts. Each part counts as a sphere.
struct HUDInstanceBounds
{
    Vector Max;
    Vector Min;

    // The box is in the space of xform.
    HUDInstanceBounds(InstanceIndex instance, const Transform* xform, bool includeShieldParts);

    HUDInstanceBounds() = default;

    Vector* GetCenter(Vector* out) const;

    // Without includeShieldParts a shield is left out with its children.
    void ExpandChildren(InstanceIndex instance, const Transform* xform, bool includeShieldParts);

    // outCenter is in world space.
    float GetPartSphere(InstanceIndex instance, Vector* outCenter) const;

    bool IsShieldPart(InstanceIndex instance) const;
};

// Finds the part that lies closest to a ray.
struct HUDSpherePick
{
    Vector Origin{};
    Vector Dir{};               // unit length
    int HitCount = 0;
    float BestKey = 0.0f;       // -cosine of the best hit

    // Starts a new search.
    void Setup(const Vector* from, const Vector* to);

    // Tests instance and all of its children. slack is the allowed distance between the ray and
    // the sphere of a part in meters. True for a better hit than before.
    bool Test(InstanceIndex instance, float slack);
};

// center is in the space of xform. outRay gets the point of the ray that is closest to the
// sphere, outSurface the point of the sphere that is closest to the ray. Both are equal when the
// ray hits. Returns the cosine of the angle to the centre.
float HUDRaySphereClosest(const Vector* origin, const Vector* dir, const Vector* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          const Transform* xform);

// The mouse belongs to a screen, is hidden, or the player is on the way into or out of space.
bool HUDIsMousePickBlocked();

// The name of a type of collision_groups.ini, IDS_PART_COMPONENT for an unknown type or one without a
// name.
unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType);

// Attitudes at which the color of the HUD changes. At or beyond the outer ones a ship is hostile
// or friendly.
constexpr float REP_HOSTILE_THRESHOLD = -0.6f;
constexpr float REP_LEANING_HOSTILE_THRESHOLD = -0.2f;
constexpr float REP_LEANING_FRIEND_THRESHOLD = 0.2f;
constexpr float REP_FRIEND_THRESHOLD = 0.6f;

enum HUDReputationBandValue : int
{
    REPUTATION_BAND_HOSTILE = 0,
    REPUTATION_BAND_LEANING_HOSTILE = 1,
    REPUTATION_BAND_NEUTRAL = 2,
    REPUTATION_BAND_LEANING_FRIEND = 3,
    REPUTATION_BAND_FRIEND = 4,
};

constexpr float FULLY_CLOAKED_PERCENTAGE = 1.0f;

// Another float than DEGREES_TO_RADIANS_FLOAT.
constexpr float HUD_DEGREES_TO_RADIANS = 0.0174533f;

// damage is the lost part of the health, 0 to 1.
ColorRGBA8 HUDDamageColor(float damage);

// Left and top from a, right and bottom from b, in pixels. A point that cannot be projected gives
// 0. Returns outRect4.
int* HUDProjectScreenRect(int* outRect4, const Vector* a, const Vector* b);

// Null for null.
CObject* CObjectOfObjRW(IObjRW* objRW);
const CObject* CObjectOfObjRW(const IObjRW* objRW);

// Null for null and for an object that is no ship.
CShip* HUDShipOfObjRw(IObjRW* objRw);
const CShip* HUDShipOfObjRw(const IObjRW* objRw);

// White, purple for a player who asks for a trade, pink for a member of the player's group, red
// for a hostile and green for a friendly object.
ColorRGBA8 HUDReputationColor(const IObjRW* player, const IObjRW* other);

HUDReputationBandValue HUDReputationBand(float attitude);

// Also false for a solar that a mission has marked.
bool HUDIsUnvisitedSolar(const CSimple* object);

// As HUDIsUnvisitedSolar, but a waypoint always has a name.
bool HUDIsUnknownTarget(const CSimple* object);

// A waypoint of a mission has a name of its own. Any other object keeps name.
unsigned HUDWaypointNameIDs(const CObject* object, unsigned name);

// The visit flags. 1 for an object that is not a solar.
unsigned char HUDObjectVisitFlags(const CObject* object);

// The name of the type for an object that is not known yet.
unsigned HUDObjectTypeIDs(const CSimple* object);

// 0 without a name.
unsigned GetObjectIDsName(const CObject* object);

// "Faction - " for the start of a name. Empty without a faction, or when its name is blank.
std::wstring HUDFactionPrefix(const CEqObj* object);

// At most 23 characters. Empty when object is not a ship with a pilot.
std::wstring GetShipPilotName(const CObject* object);

// The whole name of the pilot.
std::wstring GetShipPilotNameWhole(const CObject* object);

// The sector of pos on the nav map of system, for example "D-5". system can be null.
std::wstring NavMapSectorName(const Universe::ISystem* system, const Vector& pos);

unsigned HUDObjectKindIDs(unsigned typeBits);

// "A->B" with the ends of the trade lane, in the direction in which the player looks at the ring.
// False when a ring of the lane is not in space.
bool HUDTradelaneCaption(std::wstring& outCaption, const CSimple* object);

enum HUDCaptionMode : int
{
    CAPTION_NAME = 0,
    CAPTION_LOCATION = 1,
    CAPTION_NAME_AND_LOCATION = 2,
};

// The caption for the target panel, the contact list and the labels in space. False when the object
// has no such line. factionShortName puts the faction before the name of a pilot.
bool HUDBuildObjectCaption(const CSimple* object, std::wstring& outCaption, HUDCaptionMode mode,
                           bool factionShortName);

class CHUDTargetBase : public CHUDItem, public CWinControl, public CButtonMover, public CEventHandler
{
public:
    // The derived class sets the view radius and centre, the hit box, the toggle button and the
    // home position.
    CHUDTargetBase();
    ~CHUDTargetBase() override;

    virtual void SetViewObject(const IObjRW* target);
    // Called for a click on m_ToggleButton.
    virtual void ToggleExpanded();
    // true hides the controls of the open panel, false shows them.
    virtual void HideExpandedControls(bool hide);
    virtual void DrawViewObject();
    virtual void UpdateLabels();
    virtual void OnViewObjectChanged();

    bool HitTest(const Vector* ray) override;
    void Update() override;
    void Draw() override;
    intptr_t OnControlNotify(WinControlNotify event, CWinControl* sender, uintptr_t value) override;

    void OnMoveFinished() override;

    // A part of the player's ship. Null when there is none.
    CEquip* FindTargetEquip(unsigned short subID);

protected:
    void HideGroupAndEquipParts();

    // Looks at the object through the hit box of the panel. screenShift moves the view to the
    // side, in widths of the screen.
    void SetupViewCamera(bool fixedOrbit, float screenShift);

    // Sets the colors of the parts from their damage and hides the parts that are gone.
    void ColourViewParts();

    // The colors of the hull.
    void ColourGroupParts();

    // The colors of the equipment.
    void ColourEquipParts();

    void UpdateSubTargetToolTip();

    // Returns the name of the part at the pixel x, y, or 0.
    unsigned PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount);

    CObject* GetViewCObject() const;

public:
    bool GetExpanded() const { return m_Expanded; }

protected:
    // The shield is drawn but cannot be picked.
    static constexpr int ATTACHED_NO_SHIELD_MASK = EQUIP_TYPE_MINE_DROPPER | EQUIP_TYPE_CM_DROPPER |
        EQUIP_TYPE_GUN | EQUIP_TYPE_SHIELD_GEN | EQUIP_TYPE_THRUSTER | EQUIP_TYPE_CARGO_POD |
        EQUIP_TYPE_CLOAK;
    static constexpr int ATTACHED_EQUIP_MASK = ATTACHED_NO_SHIELD_MASK | EQUIP_TYPE_SHIELD;

    float m_ViewRadius = 0.0f;
    Vector m_ViewCenter{};
    BaseWatcher m_ViewObject;
    PartCache m_PartCache;
    unsigned short m_SubTargetID = SUBOBJ_ID_NONE;
    CGameCamera m_ViewCamera;
    bool m_SubTargetPickEnabled = false;
    Vector m_HitCenter{};
    float m_HitHalfWidth = 0.0f;
    float m_HitHalfHeight = 0.0f;
    CWinControl* m_ToggleButton = nullptr;
    CWinControl* m_ViewPanel = nullptr;
    bool m_Expanded = false;
    Vector m_HomePosition{};

private:
    void SetViewportToHitBox(float screenShift);
    // The ray meets the box of the view.
    bool IsOverView(const Vector& ray) const;

    CHUDTargetBase(const CHUDTargetBase&) = delete;
    CHUDTargetBase& operator=(const CHUDTargetBase&) = delete;
};
