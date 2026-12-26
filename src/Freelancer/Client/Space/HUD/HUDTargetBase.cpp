// The base class of the target and status panels, and helpers for the HUD: picking of parts,
// colors of damage and reputation, names of objects and sectors.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#include "HUDTargetBase.h"

#include "Core/Player.h"
#include "Core/Widescreen.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "Common/MiscUtil.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/Graphics/OpenGL.h"
#include "Space/Letterbox.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "Interface/Win3D.h"

#include "Common/Equip.h"
#include "Common/ELauncher.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Decomp/TextOrEmpty.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"
#include "Space/HUD/HUD_Waypoint.h"
#include "Common/FLIDMaker.h"
#include "Math/VectorX87.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <math.h>
#include <set>
#include <stdlib.h>
#include <string.h>
#include <utility>

namespace
{
    // The grid of the nav map: offset of the rows, first border and size of a sector, in scaled
    // meters.
    float s_SectorRowOffset = 2700.0f;
    float s_SectorStart = -99999.0f;
    float s_SectorSize = 33333.0f;

    // The open panel keeps clicks away from the space behind it.
    bool s_PanelCatchesMouse = true;

    enum ZeroHealthPartColour
    {
        ZERO_HEALTH_PART_FLASHING,
        // The color of an undamaged part. Guns stay amber or in the interface color.
        ZERO_HEALTH_PART_BLUE,
        ZERO_HEALTH_PART_AMBER,
        ZERO_HEALTH_PART_CHROME,
    };

    const DecompExtended::EnumName ZERO_HEALTH_PART_COLOUR_NAMES[] = {
        {"flashing", ZERO_HEALTH_PART_FLASHING},
        {"blue", ZERO_HEALTH_PART_BLUE},
        {"amber", ZERO_HEALTH_PART_AMBER},
        {"chrome", ZERO_HEALTH_PART_CHROME},
    };

    int s_ZeroHealthPartColour = ZERO_HEALTH_PART_FLASHING;

    const DecompExtended::Key TARGET_BASE_KEYS[] = {
        DecompExtended::Float("NavMap", "sector_row_offset", &s_SectorRowOffset, 2700.0f,
                            DecompExtended::SIDE_CLIENT, "nav map units",
                            "Correction for the sector number in texts (target info, nav map). It "
                            "is added to the north-south position (z) of an object before its row "
                            "is chosen. Drawn grid does not change.")
            .Range(-1.0e7, 1.0e7),
        DecompExtended::Float("NavMap", "sector_start", &s_SectorStart, -99999.0f,
                            DecompExtended::SIDE_CLIENT, "nav map units",
                            "Position at which the first row and column end and the second ones "
                            "start, for sector names in texts (target info, nav map). Drawn grid "
                            "does not change.")
            .Range(-1.0e7, 1.0e7),
        DecompExtended::Float("NavMap", "sector_size", &s_SectorSize, 33333.0f,
                            DecompExtended::SIDE_CLIENT, "nav map units",
                            "Width of a row and column for sector names in texts (target info, "
                            "nav map). Rows and columns after the first start at sector_start, "
                            "each this far from the last.")
            .Range(1.0, 1.0e7),
        DecompExtended::Bool("TargetPanel", "catch_mouse", &s_PanelCatchesMouse, true,
                           DecompExtended::SIDE_CLIENT,
                           "Mouse clicks on the expanded target panel act on the panel, for "
                           "example to select a sub-target. false: they act on the space view "
                           "behind it."),
        DecompExtended::Enum("TargetPanel", "zero_health_part_colour", &s_ZeroHealthPartColour,
                           ZERO_HEALTH_PART_FLASHING, ZERO_HEALTH_PART_COLOUR_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Colour of equipment with zero health (destroyed or with hit_pts = 0) "
                           "in the target view. flashing: damage colour. blue: colour of "
                           "undamaged equipment. amber: amber. chrome: HUD colour."),
    };

    DecompExtended::Registration s_TargetBaseKeysRegistration(TARGET_BASE_KEYS);

    const Transform* InstanceTransform(InstanceIndex instance)
    {
        return DALib::g_Engine->GetInstanceTransform(instance);
    }

    const float SUB_TARGET_PICK_SLACK = 0.4f;

    // The wireframe is darker than the interface color.
    const float VIEW_WIRE_DIM = 0.7f;

    constexpr float DAMAGE_LIGHT = 0.25f;
    constexpr float DAMAGE_MEDIUM = 0.5f;
    constexpr float DAMAGE_HEAVY = 0.75f;

    // Only parts less than 60 degrees away from the ray.
    constexpr double PICK_MIN_COSINE = 0.5;

    constexpr int NAV_MAP_SECTOR_COUNT = 8;

    constexpr int VIEW_WIREFRAME_LOD = 3;

    // The camera is so many radii away that the object fills the view. Loot is smaller in the
    // view.
    constexpr float VIEW_DISTANCE_MARGIN = 1.1f;
    constexpr float LOOT_VIEW_DISTANCE_FACTOR = 4.0f;

    struct CollisionTypeIDs
    {
        unsigned Type;
        unsigned IDs;
    };

    typedef Archetype::CollisionGroup CollisionGroup;

    const CollisionTypeIDs COLLISION_TYPE_IDS[] = {
        {0x00000000u, IDS_PART_COMPONENT},
        {0x00000001u, IDS_PART_COMPONENT},
        {CollisionGroup::GROUP_TYPE_FIN, IDS_PART_FIN},
        {CollisionGroup::GROUP_TYPE_TOP_FIN, IDS_PART_TOP_FIN},
        {CollisionGroup::GROUP_TYPE_PORT_FIN, IDS_PART_PORT_FIN},
        {CollisionGroup::GROUP_TYPE_STARBOARD_FIN, IDS_PART_STARBOARD_FIN},
        {CollisionGroup::GROUP_TYPE_PORT_WING, IDS_PART_PORT_WING},
        {CollisionGroup::GROUP_TYPE_STARBOARD_WING, IDS_PART_STARBOARD_WING},
        {CollisionGroup::GROUP_TYPE_MIDDLE_WING, IDS_PART_MIDDLE_WING},
        {CollisionGroup::GROUP_TYPE_ENGINE, IDS_PART_ENGINE},
        {CollisionGroup::GROUP_TYPE_PORT_ENGINE, IDS_PART_PORT_ENGINE},
        {CollisionGroup::GROUP_TYPE_MIDDLE_ENGINE, IDS_PART_MIDDLE_ENGINE},
        {CollisionGroup::GROUP_TYPE_STARBOARD_ENGINE, IDS_PART_STARBOARD_ENGINE},
        {CollisionGroup::GROUP_TYPE_TOP_ENGINE, IDS_PART_TOP_ENGINE},
        {CollisionGroup::GROUP_TYPE_BOTTOM_ENGINE, IDS_PART_BOTTOM_ENGINE},
        {CollisionGroup::GROUP_TYPE_SPOILER, IDS_PART_SPOILER},
        {CollisionGroup::GROUP_TYPE_TAIL, IDS_PART_TAIL},
        {CollisionGroup::GROUP_TYPE_PORT_SIDE_PANEL, IDS_PART_PORT_SIDE_PANEL},
        {CollisionGroup::GROUP_TYPE_STARBOARD_SIDE_PANEL, IDS_PART_STARBOARD_SIDE_PANEL},
        {CollisionGroup::GROUP_TYPE_PORT_ARM, IDS_PART_PORT_ARM},
        {CollisionGroup::GROUP_TYPE_STARBOARD_ARM, IDS_PART_STARBOARD_ARM},
    };


    unsigned char DimChromeByte(unsigned char byte)
    {
        return (unsigned char)(byte * VIEW_WIRE_DIM);
    }
} // namespace

// Retail: 0x004e65d0
HUDInstanceBounds::HUDInstanceBounds(InstanceIndex instance, const Transform* xform,
                                       bool includeShieldParts)
{
    float radius = 0.0f;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(instance, INSTANCE_EXTENT_SUBTREE, &radius, &center);
    const Transform* const instanceXform = InstanceTransform(instance);
    center = TransformPoint(*instanceXform, center);

    Vector local = InverseTransformPoint(*xform, center);
    Min.x = local.x - radius;
    Min.y = local.y - radius;
    Min.z = local.z - radius;

    local = InverseTransformPoint(*xform, center);
    Max.x = local.x + radius;
    Max.y = local.y + radius;
    Max.z = local.z + radius;

    ExpandChildren(instance, xform, includeShieldParts);
}

// Retail: 0x004e6580
Vector* HUDInstanceBounds::GetCenter(Vector* out) const
{
    out->x = (Min.x + Max.x) * 0.5f;
    out->y = (Min.y + Max.y) * 0.5f;
    out->z = (Min.z + Max.z) * 0.5f;
    return out;
}

// A shield part is left out with all of its children.
// Retail: 0x004e69c0
void HUDInstanceBounds::ExpandChildren(InstanceIndex instance, const Transform* xform,
                                        bool includeShieldParts)
{
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (includeShieldParts || !IsShieldPart(child))
        {
            Vector center;
            const float radius = GetPartSphere(child, &center);

            Vector local = InverseTransformPoint(*xform, center);
            Vector low;
            low.x = local.x - radius;
            low.y = local.y - radius;
            low.z = local.z - radius;
            if (low.x < Min.x)
            {
                Min.x = low.x;
            }
            if (low.y < Min.y)
            {
                Min.y = low.y;
            }
            if (low.z < Min.z)
            {
                Min.z = low.z;
            }

            local = InverseTransformPoint(*xform, center);
            Vector high;
            high.x = local.x + radius;
            high.y = local.y + radius;
            high.z = local.z + radius;
            if (high.x > Max.x)
            {
                Max.x = high.x;
            }
            if (high.y > Max.y)
            {
                Max.y = high.y;
            }
            if (high.z > Max.z)
            {
                Max.z = high.z;
            }

            ExpandChildren(child, xform, includeShieldParts);
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, RELATED_CHILDREN, child);
    }
}

// Retail: 0x004e68d0
float HUDInstanceBounds::GetPartSphere(InstanceIndex instance, Vector* outCenter) const
{
    float radius = 0.0f;
    DALib::g_Engine->GetInstanceExtent(instance, INSTANCE_EXTENT_SUBTREE, &radius, outCenter);
    const Transform* const xform = InstanceTransform(instance);
    *outCenter = TransformPoint(*xform, *outCenter);
    return radius;
}

// Retail: 0x004e6960
bool HUDInstanceBounds::IsShieldPart(InstanceIndex instance) const
{
    const CObject* const object = static_cast<const CObject*>(
        DALib::g_Engine->GetInstanceUserData(instance));
    const long engineInst = instance;
    return object->IsShieldPart(object->InstToPart(engineInst));
}

// Retail: 0x00422bc0
void HUDSpherePick::Setup(const Vector* from, const Vector* to)
{
    Origin = *from;
    Dir = *to - *from;
    NormalizeX87(Dir);
    HitCount = 0;
    BestKey = 0.0f;
}

// A centre behind the ray counts with the cosine 1.
// Retail: 0x00422c70
float HUDRaySphereClosest(const Vector* origin, const Vector* dir, const Vector* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          const Transform* xform)
{
    const Vector world = TransformPoint(*xform, *center);

    Vector toCenter = world - *origin;

    const float along = toCenter.x * dir->x + toCenter.z * dir->z + toCenter.y * dir->y;
    float cosine = 1.0f;
    if (along < 0.0f)
    {
        *outRay = *origin;
    }
    else
    {
        outRay->x = along * dir->x + origin->x;
        outRay->y = along * dir->y + origin->y;
        outRay->z = along * dir->z + origin->z;
        cosine = along / sqrtf(toCenter.z * toCenter.z + toCenter.y * toCenter.y +
                               toCenter.x * toCenter.x);
    }

    Vector gap = *outRay - world;
    const float distance = sqrtf(gap.z * gap.z + gap.y * gap.y + gap.x * gap.x);
    const float scale = radius / distance;
    *outSurface = world + gap * scale;

    if (distance < radius)
    {
        *outRay = *outSurface;
    }
    return cosine;
}

// A child wins over its parent when both fit equally well.
// Retail: 0x00422e30
bool HUDSpherePick::Test(InstanceIndex instance, float slack)
{
    bool hit = false;
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (Test(child, slack))
        {
            hit = true;
        }
        child = DALib::g_Engine->GetRelatedInstance(instance, RELATED_CHILDREN, child);
    }

    float radius;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(instance, INSTANCE_EXTENT_SELF, &radius, &center);
    const Transform* const xform = InstanceTransform(instance);
    Vector rayPoint;
    Vector surfacePoint;
    const float cosine = HUDRaySphereClosest(&Origin, &Dir, &center, radius, &rayPoint,
                                             &surfacePoint, xform);

    if (cosine <= PICK_MIN_COSINE)
    {
        return hit;
    }
    const float key = -cosine;
    const float dx = rayPoint.x - surfacePoint.x;
    const float dy = rayPoint.y - surfacePoint.y;
    const float dz = rayPoint.z - surfacePoint.z;
    const float gap = sqrtf(dx * dx + dz * dz + dy * dy);
    if (gap > slack)
    {
        return hit;
    }
    if (HitCount != 0 && key >= BestKey)
    {
        return hit;
    }
    BestKey = key;
    ++HitCount;
    return true;
}

// A docked player can always pick.
// Retail: 0x0045a740
bool HUDIsMousePickBlocked()
{
    if (g_NNScreenUp)
    {
        return true;
    }
    if (!GetClientMouseCursorDrawFlag())
    {
        return true;
    }
    if (IsClientServerTickPaused())
    {
        return true;
    }
    if (IsClientLocationInTransition())
    {
        return true;
    }
    if (IsSetID(GetPlayerBaseID()))
    {
        return false;
    }
    return GetPlayerObjRW() == nullptr;
}

// Retail: 0x0045a7c0
unsigned HUDCollisionGroupTypeIDs(unsigned collisionGroupType)
{
    for (int index = 0; index < (int)_countof(COLLISION_TYPE_IDS); ++index)
    {
        if (COLLISION_TYPE_IDS[index].Type == collisionGroupType)
        {
            return COLLISION_TYPE_IDS[index].IDs;
        }
    }
    return 0;
}

// Above 0.75 the red pulses with the interface.
// Retail: 0x0045a1a0
ColorRGBA8 HUDDamageColor(float damage)
{
    if (damage < DAMAGE_LIGHT)
        return g_HUDChromeColorRGBA;
    if (damage < DAMAGE_MEDIUM)
        return {0xff, 0x80, 0x40, 0xff};
    if (damage <= DAMAGE_HEAVY)
        return {0xff, 0x40, 0x40, 0xff};

    const float phase = NNUIPulsePhaseNorm();
    const float level = NNUIPulseDirection() ? 1.0f - phase : phase;
    const unsigned char red = (unsigned char)(255.0f * level);
    const unsigned char green = (unsigned char)(red * level);
    return {red, green, green, 0xff};
}

// Retail: 0x004c71b0
int* HUDProjectScreenRect(int* outRect4, const Vector* a, const Vector* b)
{
    // A corner that cannot be projected is 0, 0. That needs a position in hud.ini at or behind
    // the near plane.
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    ICamera* const camera = AsCamera(Win3DGetCamera());

    int left = 0;
    int top = 0;
    if (camera->Project(&x, &y, &z, a))
    {
        left = (int)x;
        top = (int)y;
    }

    int right = 0;
    int bottom = 0;
    if (camera->Project(&x, &y, &z, b))
    {
        right = (int)x;
        bottom = (int)y;
    }

    outRect4[0] = left;
    outRect4[1] = top;
    outRect4[2] = right;
    outRect4[3] = bottom;
    return outRect4;
}

CObject* CObjectOfObjRW(IObjRW* objRW)
{
    const CBase* const base = static_cast<IObjInspectImpl*>(objRW);
    return base != nullptr ? base->Cobject() : nullptr;
}

const CObject* CObjectOfObjRW(const IObjRW* objRW)
{
    return objRW != nullptr ? objRW->Cobject() : nullptr;
}

// Retail: 0x00543320
CShip* HUDShipOfObjRw(IObjRW* objRw)
{
    return ObjectCast<CShip>(CObjectOfObjRW(objRw), CObject::CLASS_SHIP);
}

const CShip* HUDShipOfObjRw(const IObjRW* objRw)
{
    return ObjectCast<CShip>(CObjectOfObjRW(objRw), CObject::CLASS_SHIP);
}

namespace
{
    PlayerGroupID HUDShipGroupID(const CObject* ship)
    {
        return static_cast<const CShip*>(ship)->GroupID;
    }
} // namespace

// Retail: 0x004d4c70
bool HUDIsUnvisitedSolar(const CSimple* object)
{
    // A marked object is known.
    const CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), ANY_GAMEOBJ_KIND);
    if (gameobj != nullptr)
    {
        unsigned type = 0;
        gameobj->GetType(type);
        if ((type & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0 && gameobj->GetWatchListed())
            return false;
    }
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return false;
    const unsigned char ownVisit = static_cast<const CSolar*>(object)->GetVisitValue();
    const unsigned char mapFlags = GetPlayerVisitFlags((unsigned)object->GetID());
    return ((mapFlags | ownVisit) & VISIT_SHOWN) == 0;
}

bool HUDIsUnknownTarget(const CSimple* object)
{
    if ((object->GetType() & OBJ_WAYPOINT) != 0)
        return false;
    return HUDIsUnvisitedSolar(object);
}

unsigned HUDWaypointNameIDs(const CObject* object, unsigned name)
{
    if (name != IDS_WAYPOINT || object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
        return name;
    if ((static_cast<const CSimple*>(object)->GetType() & OBJ_WAYPOINT) == 0)
        return name;
    CHUD_Waypoint* const waypoint = CHUD_Waypoint::GetInstance();
    bool user = false;
    int index = 0;
    if (waypoint != nullptr && waypoint->GetWaypointEntry(&user, &index) && !user)
        return IDS_MISSION_WAYPOINT;
    return name;
}

// Retail: 0x004d4d00
unsigned char HUDObjectVisitFlags(const CObject* object)
{
    if (object == nullptr)
        return 1;
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return 1;
    const CSolar* const solar = static_cast<const CSolar*>(object);
    const unsigned char ownVisit = solar->GetVisitValue();
    const unsigned char mapFlags = GetPlayerVisitFlags((unsigned)solar->GetID());
    return (unsigned char)(mapFlags | ownVisit);
}

// Retail: 0x004d4d50
unsigned HUDObjectTypeIDs(const CSimple* object)
{
    const unsigned bits = object->GetType();
    if ((bits & OBJ_MOON) != 0)
        return IDS_UNKNOWN_MOON;
    if ((bits & OBJ_PLANET) != 0)
        return IDS_UNKNOWN_PLANET;
    if ((bits & OBJ_SUN) != 0)
        return IDS_UNKNOWN_SUN;
    if ((bits & (OBJ_SATELLITE | OBJ_MISSION_SATELLITE)) != 0)
        return IDS_UNKNOWN;
    if ((bits & OBJ_JUMP_GATE) != 0)
        return IDS_UNKNOWN_JUMP_GATE;
    if ((bits & OBJ_TRADELANE_RING) != 0)
        return IDS_UNKNOWN_TRADE_LANE_RING;
    if ((bits & OBJ_STATION) != 0)
        return IDS_UNKNOWN_STATION;
    return IDS_UNKNOWN_OBJECT;
}

namespace
{
    // The last base that owned a docking ring, and its name.
    UniverseBaseID s_CaptionOwnerBaseID = NO_BASE_ID;
    unsigned s_CaptionOwnerIDsName = 0;

    bool HasNameLine(HUDCaptionMode mode)
    {
        return mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION;
    }

    bool HasLocationLine(HUDCaptionMode mode)
    {
        return mode == CAPTION_LOCATION || mode == CAPTION_NAME_AND_LOCATION;
    }

    // "System, sector".
    std::wstring LocationText(const CSimple* object)
    {
        const Universe::ISystem* const system = Universe::GetSystem(GetPlayerStarSystemID());
        const std::wstring sector = NavMapSectorName(system, object->GetPosition());
        if (system == nullptr)
            return sector;
        return GetIDsText((unsigned)system->GetStridName()) + GetIDsText(IDS_SYSTEM_COMMA) + sector;
    }

    // " (n)" for a stack of loot, otherwise empty.
    std::wstring LootCountText(const CSimple* object)
    {
        const CLoot* const loot = ObjectCast<CLoot>(object, CObject::CLASS_LOOT);
        if (loot == nullptr || loot->GetUnits() <= 1)
            return std::wstring();
        return L" (" + std::to_wstring((int)loot->GetUnits()) + L")";
    }

    // Loot has a count and no place.
    bool CaptionNameAndPlace(std::wstring& outCaption, const CSimple* object, unsigned name,
                             HUDCaptionMode mode)
    {
        const bool loot = object->GetType() == OBJ_LOOT;
        if (loot && !HasNameLine(mode))
            return false;

        outCaption.clear();
        if (HasNameLine(mode))
            outCaption = GetIDsText(name);
        if (loot)
        {
            outCaption += LootCountText(object);
            return true;
        }
        if (mode == CAPTION_NAME_AND_LOCATION)
            outCaption += L'\n';
        if (HasLocationLine(mode))
            outCaption += LocationText(object);
        return true;
    }

    // The name of the base behind a docking ring. The last one is cached. fallbackIDs without a
    // base.
    unsigned HUDDockOwnerName(const CEqObj* ring, unsigned fallbackIDs)
    {
        const UniverseBaseID ownerBase = ring->GetDockTarget();
        if (ownerBase == NO_BASE_ID)
        {
            return fallbackIDs;
        }
        if (ownerBase == s_CaptionOwnerBaseID)
        {
            return s_CaptionOwnerIDsName;
        }
        for (const CClientGameobj* scan = ClientObjDB_GetKindHead(ClientGameobjKind::SOLAR); scan != nullptr;
             scan = scan->GetListNext())
        {
            UniverseBaseID base = NO_BASE_ID;
            scan->GetBase(base);
            if (base != ownerBase)
            {
                continue;
            }
            const CObject* const owner = scan->Cobject();
            if (owner == nullptr || !IsObjectClass(owner, CObject::CLASS_SIMPLE))
            {
                return fallbackIDs;
            }
            s_CaptionOwnerBaseID = ownerBase;
            s_CaptionOwnerIDsName = GetObjectIDsName(owner);
            return s_CaptionOwnerIDsName;
        }
        return fallbackIDs;
    }
} // namespace

// Retail: 0x005472a0
unsigned GetObjectIDsName(const CObject* object)
{
    if (object == nullptr)
    {
        return 0;
    }
    if (IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return (unsigned)object->GetArchetype()->IDsName;
    }
    return static_cast<const CSimple*>(object)->GetName();
}

std::wstring HUDFactionPrefix(const CEqObj* object)
{
    ReputationGroupID affiliation = NO_AFFILIATION;
    if (Reputation::Vibe::GetAffiliation((int)object->GetVibe(), affiliation, false) != VIBE_RESULT_OK)
        return std::wstring();
    const unsigned shortName = Reputation::GetShortName(affiliation);
    if (shortName == 0 || shortName == 0xffffffff)
        return std::wstring();
    const std::wstring faction = GetIDsText(shortName);
    return faction != L" " ? faction + L" - " : std::wstring();
}

// Retail: 0x005472d0
std::wstring GetShipPilotName(const CObject* object)
{
    const CShip* const ship = ObjectCast<CShip>(object, CObject::CLASS_SHIP);
    return ship != nullptr ? TextOrEmpty(ship->GetPilotName()) : L"";
}

// The field for the name of the pilot is short. The caption has the whole name.
std::wstring GetShipPilotNameWhole(const CObject* object)
{
    const std::wstring shortName = GetShipPilotName(object);
    if (shortName.empty())
        return shortName;

    std::wstring wholeName;
    HUDBuildObjectCaption(static_cast<const CSimple*>(object), wholeName, CAPTION_LOCATION, false);
    return wholeName.empty() ? shortName : wholeName;
}

namespace
{
    // The row or column of the nav map: 0 for a position before the map, NAV_MAP_SECTOR_COUNT for
    // one behind it.
    int NavMapSectorIndex(float coord)
    {
        float bound = s_SectorStart;
        for (int index = 0; index < NAV_MAP_SECTOR_COUNT; ++index)
        {
            if (coord < bound)
                return index;
            bound += s_SectorSize;
        }
        return NAV_MAP_SECTOR_COUNT;
    }
} // namespace

// Z gives the row and X the column.
// Retail: 0x0048dc10
std::wstring NavMapSectorName(const Universe::ISystem* system, const Vector& pos)
{
    const float scale = system != nullptr ? system->GetNavMapScale() : 1.0f;
    const int row = NavMapSectorIndex(scale * pos.z + s_SectorRowOffset);
    const int column = NavMapSectorIndex(scale * pos.x);
    return FormatText(GetIDsText(IDS_SECTOR_FORMAT).c_str(),
                      GetIDsText(IDS_SECTOR_ROW_1 + row).c_str(),
                      GetIDsText(IDS_SECTOR_COLUMN_A + column).c_str());
}

// Retail: 0x004e8060
unsigned HUDObjectKindIDs(unsigned typeBits)
{
    if ((typeBits & OBJ_MOON) != 0)
        return IDS_MOON;
    if ((typeBits & OBJ_PLANET) != 0)
        return IDS_PLANET;
    if ((typeBits & OBJ_SUN) != 0)
        return IDS_SUN;
    if ((typeBits & OBJ_BLACKHOLE) != 0)
        return IDS_BLACK_HOLE;
    if ((typeBits & (OBJ_SATELLITE | OBJ_MISSION_SATELLITE)) != 0)
        return IDS_SATELLITE;
    if ((typeBits & OBJ_DOCKING_RING) != 0)
        return IDS_DOCKING_RING;
    if ((typeBits & OBJ_JUMP_GATE) != 0)
        return IDS_JUMP_GATE;
    if ((typeBits & OBJ_TRADELANE_RING) != 0)
        return IDS_TRADE_LANE_RING;
    if ((typeBits & OBJ_STATION) != 0)
        return IDS_STATION;
    if ((typeBits & OBJ_WAYPOINT) != 0)
        return IDS_WAYPOINT;
    if ((typeBits & OBJ_AIRLOCK_GATE) != 0)
        return IDS_AIRLOCK;
    if ((typeBits & OBJ_JUMP_HOLE) != 0)
        return IDS_JUMP_HOLE;
    if ((typeBits & OBJ_WEAPONS_PLATFORM) != 0)
        return IDS_WEAPONS_PLATFORM;
    return (typeBits & OBJ_DESTROYABLE_DEPOT) != 0 ? (unsigned)IDS_DEPOT : 0u;
}

namespace
{
    // The last ring in the direction of next_ring or prev_ring. Null when the client does not have
    // a ring of the lane, or when the rings form a circle.
    const CSolar* LastTradeRing(const CSolar* ring, bool forward)
    {
        std::set<const CSolar*> visited;
        while (visited.insert(ring).second)
        {
            const WorldObjectID nextID = forward ? ring->GetNextTradeRing() : ring->GetPrevTradeRing();
            if (nextID == NO_OBJECT_ID)
                return ring;
            const CObject* const next = CObjectOfObjRW(ClientObjDB_FindObject(nextID, ANY_GAMEOBJ_KIND));
            if (next == nullptr || !IsObjectClass(next, CObject::CLASS_SOLAR))
                return nullptr;
            ring = static_cast<const CSolar*>(next);
        }
        return nullptr;
    }
} // namespace

// "A->B" in the direction in which the player looks at the ring.
// Retail: 0x004e8d30
bool HUDTradelaneCaption(std::wstring& outCaption, const CSimple* object)
{
    const CSolar* const ring = ObjectCast<CSolar>(object, CObject::CLASS_SOLAR);
    const IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr || ring == nullptr)
        return false;

    const CSolar* first = LastTradeRing(ring, false);
    const CSolar* second = LastTradeRing(ring, true);
    if (first == nullptr || second == nullptr)
        return false;
    if (first->GetTradelaneSpaceName() == 0 || second->GetTradelaneSpaceName() == 0)
        return false;

    // The player is in front of the ring.
    const Vector forward = -GetMatrixColumn(object->GetOrientation(), 2);
    if (Dot(player->GetPosition() - object->GetPosition(), forward) > 0.0f)
        std::swap(first, second);

    outCaption = GetIDsText(first->GetTradelaneSpaceName()) + L"->" +
        GetIDsText(second->GetTradelaneSpaceName());
    return true;
}

// The captions of objects that belong to a faction.
namespace
{
    // The name of a player is the whole caption.
    bool CaptionPlayerName(std::wstring& outCaption, const CEqObj* ship)
    {
        FmtStr name1;
        FmtStr name2;
        const wchar_t* displayName = nullptr;
        if (Reputation::Vibe::GetName((int)ship->GetVibe(), name1, name2, displayName) != VIBE_RESULT_OK)
            return false;
        if (ship->GetOwnerPlayer() == NO_CLIENT_ID || displayName == nullptr)
            return false;
        outCaption = displayName;
        return true;
    }

    // The second line is the name of the pilot. False for a ship without a name.
    bool CaptionShip(std::wstring& outCaption, const CEqObj* ship, HUDCaptionMode mode,
                     bool factionShortName)
    {
        FmtStr shipName;
        FmtStr pilotName;
        const wchar_t* playerName = nullptr;
        if (Reputation::Vibe::GetName((int)ship->GetVibe(), shipName, pilotName, playerName) !=
            VIBE_RESULT_OK)
        {
            return false;
        }

        outCaption.clear();
        const bool hasShipName = shipName.GetMadLibID() != 0;
        if (hasShipName && HasNameLine(mode))
        {
            outCaption = FmtStrText(shipName);
            if (mode == CAPTION_NAME_AND_LOCATION)
                outCaption += L'\n';
        }
        if (!HasLocationLine(mode))
            return true;

        if (ship->GetOwnerPlayer() != NO_CLIENT_ID && playerName != nullptr)
        {
            outCaption += playerName;
            return true;
        }
        if (!hasShipName && factionShortName)
            outCaption += HUDFactionPrefix(ship);
        outCaption += FmtStrText(pilotName);
        return true;
    }

    // "Faction base", then the name of the object.
    void CaptionBasePart(std::wstring& outCaption, unsigned faction, unsigned name, HUDCaptionMode mode)
    {
        outCaption.clear();
        if (HasNameLine(mode))
            outCaption = GetIDsText(faction) + GetIDsText(IDS_BASE_SUFFIX);
        if (mode == CAPTION_NAME_AND_LOCATION)
            outCaption += L'\n';
        if (HasLocationLine(mode))
            outCaption += GetIDsText(name);
    }

    // "Faction kind", then the ends of a trade lane, the name of a gate or the place. For a docking
    // ring the owner instead of the faction.
    bool CaptionKind(std::wstring& outCaption, const CEqObj* object, unsigned faction, unsigned name,
                     HUDCaptionMode mode)
    {
        const unsigned typeBits = object->GetType();
        const bool loot = typeBits == OBJ_LOOT;
        if (loot && !HasNameLine(mode))
            return false;

        outCaption.clear();
        if (HasNameLine(mode))
        {
            const unsigned kind = HUDObjectKindIDs(typeBits);
            const unsigned owner =
                (typeBits & OBJ_DOCKING_RING) != 0 ? HUDDockOwnerName(object, faction) : faction;
            outCaption = GetIDsText(owner) + L" " + GetIDsText(kind != 0 ? kind : name);
        }
        if (loot)
        {
            outCaption += LootCountText(object);
            return true;
        }
        if (mode == CAPTION_NAME_AND_LOCATION)
            outCaption += L'\n';
        if (!HasLocationLine(mode))
            return true;

        std::wstring lane;
        if ((typeBits & OBJ_TRADELANE_RING) != 0 && HUDTradelaneCaption(lane, object))
            outCaption += lane;
        else if ((typeBits & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) != 0)
            outCaption += GetIDsText(name);
        else
            outCaption += LocationText(object);
        return true;
    }
} // namespace

// Retail: 0x004e8100
bool HUDBuildObjectCaption(const CSimple* object, std::wstring& outCaption, HUDCaptionMode mode,
                           bool factionShortName)
{
    const unsigned typeBits = object->GetType();
    const unsigned name = HUDWaypointNameIDs(object, GetObjectIDsName(object));
    const CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), ANY_GAMEOBJ_KIND);
    const bool watched = gameobj != nullptr && (typeBits & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0 &&
        gameobj->GetWatchListed();
    if (((typeBits & OBJ_MISSION_SATELLITE) != 0 || watched) && name != 0)
        return CaptionNameAndPlace(outCaption, object, name, mode);

    const CEqObj* const eqObj = ObjectCast<CEqObj>(object, CObject::CLASS_EQ_OBJ);
    if (eqObj == nullptr)
        return name != 0 && CaptionNameAndPlace(outCaption, object, name, mode);

    const bool isShip = (typeBits & OBJ_SHIP_MASK) != 0;
    ReputationGroupID affiliation = NO_AFFILIATION;
    if (Reputation::Vibe::GetAffiliation((int)eqObj->GetVibe(), affiliation, false) != VIBE_RESULT_OK ||
        affiliation == NO_AFFILIATION)
    {
        if (name == 0)
            return false;
        if (!isShip)
            return CaptionNameAndPlace(outCaption, object, name, mode);
        return HasLocationLine(mode) && CaptionPlayerName(outCaption, eqObj);
    }

    const unsigned faction = Reputation::GetShortName(affiliation);
    if (isShip && CaptionShip(outCaption, eqObj, mode, factionShortName))
        return true;
    if (eqObj->GetBase() != NO_BASE_ID && faction != 0)
    {
        CaptionBasePart(outCaption, faction, name, mode);
        return true;
    }
    return CaptionKind(outCaption, eqObj, faction, name, mode);
}

namespace
{
    // False for a ship without a group.
    bool IsInPlayerGroup(CClientGameobj* gameobj)
    {
        const CObject* const object = CObjectOfObjRW(gameobj);
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP) ||
            HUDShipGroupID(object) == NO_PLAYER_GROUP_ID)
        {
            return false;
        }
        IObjRW* const playerRw = GetPlayerObjRW();
        if (playerRw == nullptr)
        {
            return false;
        }
        // The player in space is always a ship.
        const CObject* playerShip = CObjectOfObjRW(playerRw);
        if (playerShip != nullptr && !IsObjectClass(playerShip, CObject::CLASS_SHIP))
        {
            playerShip = nullptr;
        }
        return HUDShipGroupID(playerShip) == HUDShipGroupID(object);
    }
} // namespace

// A trade request comes first, then the group, then the attitude to the player.
// Retail: 0x0045a4e0
ColorRGBA8 HUDReputationColor(const IObjRW* player, const IObjRW* other)
{
    if (other == nullptr || player == nullptr)
        return NN_PALETTE_WHITE;

    CClientGameobj* const gameobj = ClientObjDB_FindObject(other->GetID(), ClientGameobjKind::SHIP);
    if (gameobj != nullptr)
    {
        if ((static_cast<CClientShipGameobj*>(gameobj)->GetShipFlags() & SHIP_FLAG_TRADE_REQUEST) != 0)
            return NN_PALETTE_PURPLE;
        if (gameobj->IsPlayer() && IsInPlayerGroup(gameobj))
            return NN_PALETTE_PINK;
    }

    float attitude = 0.0f;
    if (other->GetAttitudeTowards(attitude, player) != 0)
        return NN_PALETTE_WHITE;
    if (attitude <= REP_HOSTILE_THRESHOLD)
        return NN_PALETTE_RED;
    if (attitude >= REP_FRIEND_THRESHOLD)
        return NN_PALETTE_GREEN;
    return NN_PALETTE_WHITE;
}

// Retail: 0x0045a6e0
HUDReputationBandValue HUDReputationBand(float attitude)
{
    if (attitude <= REP_HOSTILE_THRESHOLD)
        return REPUTATION_BAND_HOSTILE;
    if (attitude <= REP_LEANING_HOSTILE_THRESHOLD)
        return REPUTATION_BAND_LEANING_HOSTILE;
    if (attitude >= REP_FRIEND_THRESHOLD)
        return REPUTATION_BAND_FRIEND;
    if (attitude > REP_LEANING_FRIEND_THRESHOLD)
        return REPUTATION_BAND_LEANING_FRIEND;
    return REPUTATION_BAND_NEUTRAL;
}

// Retail: 0x004e6020
CHUDTargetBase::CHUDTargetBase()
{
}

// Retail: 0x004da630
CHUDTargetBase::~CHUDTargetBase()
{
    m_ViewCamera.ClearWatched();
    m_PartCache.Clear();
}

// OnViewObjectChanged runs before the wireframe is built and can change the object.
// Retail: 0x004e6270
void CHUDTargetBase::SetViewObject(const IObjRW* target)
{
    IObjRW* found = nullptr;
    if (target != nullptr)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(target->GetID(), ANY_GAMEOBJ_KIND);
        found = gameobj;
        if (gameobj != nullptr)
        {
            const CObject* const object = gameobj->Cobject();
            if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
            {
                found = nullptr;
            }
        }
    }

    const IObjRW* const current = WatchedObject(m_ViewObject);
    if (current == found)
    {
        return;
    }
    const CWatchable* const newWatched = (found != nullptr) ? static_cast<CWatchable*>(found) : nullptr;
    m_ViewObject.Set(newWatched);
    OnViewObjectChanged();

    const IObjRW* const viewed = WatchedObject(m_ViewObject);
    if (viewed == nullptr)
    {
        m_PartCache.Clear();
        return;
    }

    const Transform* const xform = &viewed->GetTransform();
    const InstanceIndex instance = viewed->GetIndex();
    HUDInstanceBounds bounds(instance, xform, false);

    Vector center;
    m_ViewCenter = *bounds.GetCenter(&center);

    const float spanX = bounds.Max.x - bounds.Min.x;
    const float spanZ = bounds.Max.z - bounds.Min.z;
    m_ViewRadius = std::max<float>(spanX, spanZ) * 0.5f;

    // The order of the bytes is alpha, red, green, blue.
    const ColorRGBA8& chrome = g_HUDChromeColorRGBA;
    const unsigned byte0 = DimChromeByte(chrome.r);
    const unsigned byte1 = DimChromeByte(chrome.g);
    const unsigned byte2 = DimChromeByte(chrome.b);
    const unsigned byte3 = DimChromeByte(chrome.a);
    const unsigned tag = (byte3 << 24) | (byte0 << 16) | (byte1 << 8) | byte2;

    // The same level of detail at any distance.
    const InstanceIndex buildInstance = viewed->GetIndex();
    RendererLODMap savedLods;
    BindRendererLods(buildInstance, VIEW_WIREFRAME_LOD, &savedLods);
    m_PartCache.Build(buildInstance, tag);
    RestoreRendererLods(savedLods);
    HideGroupAndEquipParts();
}

// Retail: 0x00401e90
void CHUDTargetBase::ToggleExpanded()
{
}

// Retail: 0x0053e4a0
void CHUDTargetBase::HideExpandedControls(bool /*hide*/)
{
}

// Retail: 0x00401e90
void CHUDTargetBase::DrawViewObject()
{
}

// Retail: 0x00401e90
void CHUDTargetBase::UpdateLabels()
{
}

// Retail: 0x00401e90
void CHUDTargetBase::OnViewObjectChanged()
{
}

CObject* CHUDTargetBase::GetViewCObject() const
{
    return CObjectOfObjRW(WatchedObject(m_ViewObject));
}

// Retail: 0x004e6160
void CHUDTargetBase::HideGroupAndEquipParts()
{
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    ArchGrpTraverser groupWalk;
    while (const ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk))
    {
        m_PartCache.MarkHidden(group->GetRootIndex(), false);
    }

    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    while (CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk))
    {
        const long root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != INVALID_INSTANCE_INDEX)
        {
            m_PartCache.MarkHidden(root, true);
        }
    }
}

namespace
{
    const float VIEW_HALF_FOV_X = 35.0f;

    unsigned PackPartTag(const ColorRGBA8& colour)
    {
        return ((unsigned)colour.a << 24) | ((unsigned)colour.r << 16) |
               ((unsigned)colour.g << 8) | (unsigned)colour.b;
    }
} // namespace

// The camera looks from the player's ship, or from above with fixedOrbit and without a ship.
// Retail: 0x004e70e0
void CHUDTargetBase::SetupViewCamera(bool fixedOrbit, float screenShift)
{
    SetViewportToHitBox(screenShift);

    static const float invTanHalfFov = 1.0f / tanf(VIEW_HALF_FOV_X * HUD_DEGREES_TO_RADIANS);
    m_ViewCamera.SetHalfFovX(VIEW_HALF_FOV_X);

    const IObjRW* const viewed = WatchedObject(m_ViewObject);
    const Transform& viewedXform = viewed->GetTransform();

    float distance = invTanHalfFov * m_ViewRadius * VIEW_DISTANCE_MARGIN;
    Matrix rotation;
    const CShip* const ship = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
    if (!fixedOrbit && ship != nullptr)
    {
        rotation = GetDirectionMatrix(ship->GetTransform(), viewed->GetPosition());

        const CObject* const viewedObject = GetViewCObject();
        if (viewedObject != nullptr &&
            IsObjectClass(viewedObject, CObject::CLASS_LOOT))
        {
            distance *= LOOT_VIEW_DISTANCE_FACTOR;
        }
    }
    else
    {
        rotation = MultiplyMatrices(viewedXform.rotation, RotationX(-HALF_PI_FLOAT));
    }

    m_ViewCamera.SetView(rotation, TransformPoint(viewedXform, m_ViewCenter) +
                                       GetMatrixColumn(rotation, 2) * distance);
    Win3DSetViewport(AsCamera(&m_ViewCamera),
                     __FILE__, __LINE__);
    Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
    m_SubTargetPickEnabled = true;
}

// screenShift is in widths of the 4:3 interface.
void CHUDTargetBase::SetViewportToHitBox(float screenShift)
{
    Vector corner0;
    corner0.x = m_HitCenter.x - m_HitHalfWidth;
    corner0.y = m_HitCenter.y + m_HitHalfHeight;
    corner0.z = m_HitCenter.z;
    Vector corner1;
    corner1.x = m_HitCenter.x + m_HitHalfWidth;
    corner1.y = m_HitCenter.y - m_HitHalfHeight;
    corner1.z = m_HitCenter.z;
    int box[4];
    const int* const projected = HUDProjectScreenRect(box, &corner0, &corner1);
    const int left = projected[0];
    const int top = projected[1];
    const int right = projected[2];
    const int bottom = projected[3];

    // The inset at the bottom also comes from the width.
    const double screenWidth = WidescreenEquivalentSurfaceWidth();
    const double widthInset = (right - left) * 0.125;
    const double heightInset = (bottom - top) * 0.125;
    const int shiftedLeft = (int)(screenWidth * screenShift + left);
    const int shiftedRight = (int)(screenWidth * screenShift + right);
    int viewport[4];
    viewport[0] = (int)(shiftedLeft + widthInset);
    viewport[1] = (int)(top + heightInset);
    viewport[2] = (int)(shiftedRight - widthInset);
    viewport[3] = (int)(bottom - widthInset);
    m_ViewCamera.SetViewport(viewport);
}

// Parts that are gone stay hidden.
// Retail: 0x004e7070
void CHUDTargetBase::ColourViewParts()
{
    m_PartCache.ClearHiddenActive();
    ColourGroupParts();
    ColourEquipParts();
}

// Retail: 0x004e6cb0
void CHUDTargetBase::ColourGroupParts()
{
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    const CEqObj* const eqObj = static_cast<CEqObj*>(object);

    ArchGrpTraverser groupWalk;
    while (const ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk))
    {
        ColorRGBA8 colour = g_HUDChromeColorRGBA;
        const float damage = (float)(1.0f - group->GetRelativeHealth());
        if (damage > 0.0f)
            colour = HUDDamageColor(damage);

        colour.r = DimChromeByte(colour.r);
        colour.g = DimChromeByte(colour.g);
        colour.b = DimChromeByte(colour.b);
        colour.a = DimChromeByte(colour.a);

        // The part under the mouse pulses.
        if (m_SubTargetID == group->GetID() && !HUDIsMousePickBlocked())
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlendFrom(&pulsed, colour);
            colour = pulsed;
        }

        m_PartCache.ActivatePart(group->GetRootIndex(), false,
                               PackPartTag(colour));
    }
}

namespace
{
    // Turrets that fire on their own show damage like the other equipment.
    bool IsPlayerGun(CEquip* equip)
    {
        const CEGun* const gun = CELauncher::Cast(equip) != nullptr ? CEGun::Cast(equip) : nullptr;
        return gun != nullptr && gun->GunArch() != nullptr && !gun->GunArch()->AutoTurret;
    }

    ColorRGBA8 EquipPartColour(CEquip* equip)
    {
        // A destroyed part can have a fixed color.
        const float damage = (float)(1.0f - equip->GetRelativeHealth());
        const bool destroyed = damage == 1.0f;
        if (destroyed && s_ZeroHealthPartColour == ZERO_HEALTH_PART_AMBER)
            return g_NNPaletteAmber;
        if (destroyed && s_ZeroHealthPartColour == ZERO_HEALTH_PART_CHROME)
            return g_HUDChromeColorRGBA;

        // Guns show whether they are active and not their damage.
        if (IsPlayerGun(equip))
            return equip->IsActive() ? g_NNPaletteAmber : g_HUDChromeColorRGBA;
        if (destroyed && s_ZeroHealthPartColour == ZERO_HEALTH_PART_BLUE)
            return NN_PALETTE_BLUE;
        return damage > 0.0f ? HUDDamageColor(damage) : NN_PALETTE_BLUE;
    }
} // namespace

// Retail: 0x004e6ec0
void CHUDTargetBase::ColourEquipParts()
{
    CEqObj* const eqObj = ObjectCast<CEqObj>(GetViewCObject(), CObject::CLASS_EQ_OBJ);
    if (eqObj == nullptr)
        return;

    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    while (CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk))
    {
        ColorRGBA8 colour = EquipPartColour(equip);
        if (m_SubTargetID == equip->GetID() && !HUDIsMousePickBlocked())
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlendFrom(&pulsed, colour);
            colour = pulsed;
        }

        const long root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != INVALID_INSTANCE_INDEX)
        {
            m_PartCache.ActivatePart(root, true, PackPartTag(colour));
        }
    }
}

// "(n) name" for a launcher with more than one round.
// Retail: 0x004e75b0
void CHUDTargetBase::UpdateSubTargetToolTip()
{
    if (HUDIsMousePickBlocked())
    {
        m_SubTargetID = SUBOBJ_ID_NONE;
        return;
    }

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    unsigned short pickedSub = 0;
    int pickedCount = 0;
    const unsigned ids = PickSubTarget(cursorX, cursorY, &pickedSub, &pickedCount);
    if (ids == 0)
    {
        m_SubTargetID = SUBOBJ_ID_NONE;
        return;
    }
    m_SubTargetID = pickedSub;

    if (pickedCount > 1)
    {
        const std::wstring text = L"(" + std::to_wstring(pickedCount) + L") " + GetIDsText(ids);
        ToolTipHoverInfo info;
        info.IDs = (int)m_SubTargetID;
        info.Caption.Assign(text.c_str(), WIDE_LENGTH_TO_NUL);
        NNToolTipFeedHover(&info);
        return;
    }

    ToolTipHoverInfo info;
    info.IDs = (int)m_SubTargetID;
    info.IDsAlt = (int)ids;
    NNToolTipFeedHover(&info);
}

// Returns the name of the part, 0 for none. outCount is the ammunition of a launcher, otherwise
// 1.
// Retail: 0x004e79f0
unsigned CHUDTargetBase::PickSubTarget(int x, int y, unsigned short* outSubID, int* outCount)
{
    *outSubID = 0;
    *outCount = 0;
    if (!m_SubTargetPickEnabled)
    {
        return 0;
    }
    CObject* const object = GetViewCObject();
    if (object == nullptr)
    {
        return 0;
    }
    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return 0;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    const float screenX = (float)x;
    const float screenY = (float)y;
    ICamera* const camera = AsCamera(&m_ViewCamera);
    Vector unprojected;
    camera->Unproject(&unprojected, screenX, screenY);
    const Vector* const cameraPos = camera->GetPosition();
    Vector rayEnd = unprojected + *cameraPos;

    // The mouse must be over the panel.
    const CSpaceCamera* const uiCamera = Win3DGetCamera();
    Vector nearObject;
    uiCamera->ScreenToNearPlane(nearObject, screenX, screenY);
    Matrix orientation = uiCamera->WorldXform.rotation;
    Vector direction = RotateVector(orientation, nearObject);
    if (!HitTest(&direction))
    {
        return 0;
    }

    HUDSpherePick pick;
    pick.Setup(camera->GetPosition(), &rayEnd);

    unsigned result = 0;

    EquipTraverser equipWalk(ATTACHED_NO_SHIELD_MASK);
    while (CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk))
    {
        const CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
        if (attached->IsConnected() &&
            pick.Test(attached->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = equip->GetID();
            result = (unsigned)equip->EquipArch()->IDsName;
            const CELauncher* const launcher = CELauncher::Cast(equip);
            *outCount = (launcher != nullptr) ? launcher->GetAmmoCount() : 1;
        }
    }

    ArchGrpTraverser groupWalk;
    while (const ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk))
    {
        if (group->GetRootIndex() != INVALID_INSTANCE_INDEX &&
            pick.Test(group->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = group->GetID();
            result = HUDCollisionGroupTypeIDs(group->GetCollisionGroupType());
            *outCount = 1;
        }
    }
    return result;
}

// Retail: 0x004e7d20
bool CHUDTargetBase::HitTest(const Vector* ray)
{
    if (!GetClientMouseCursorDrawFlag())
    {
        return false;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return false;
    }
    if (IsLetterboxVisible())
    {
        return false;
    }

    if (m_Expanded)
    {
        // The point where the ray meets the plane of the panel.
        const float scale = m_HitCenter.z / ray->z;
        const float planeX = scale * ray->x;
        const float planeY = scale * ray->y;
        const float dx = planeX - (m_HitCenter.x - m_HitHalfWidth);
        const float dy = (m_HitCenter.y + m_HitHalfHeight) - planeY;
        if (dx > 0.0f && dx < m_HitHalfWidth + m_HitHalfWidth && dy > 0.0f &&
            m_HitHalfHeight + m_HitHalfHeight > dy)
        {
            return s_PanelCatchesMouse;
        }
    }
    return CWinControl::HitTest(ray);
}

// Retail: 0x004e7980
void CHUDTargetBase::Update()
{
    CWin3D::Update();
    CButtonMover::Update();
    if (m_Expanded)
    {
        UpdateSubTargetToolTip();
    }
}

// The view is drawn right after its panel, below the other controls.
// Retail: 0x004e7890
void CHUDTargetBase::Draw()
{
    if (!GetClientMouseCursorDrawFlag())
    {
        return;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    if (m_Expanded && !CButtonMover::IsActive())
    {
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        {
            if (!child->HasFlag(WIN3D_VISIBLE))
            {
                continue;
            }
            const CWinControl* const asControl = child->AsWinControl();
            child->Draw();
            if (asControl == m_ViewPanel)
            {
                DrawViewObject();
            }
        }
    }
    else
    {
        for (CWin3D* child = m_ChildHead; child != nullptr; child = child->GetNextSibling())
        {
            if (!child->HasFlag(WIN3D_VISIBLE))
            {
                continue;
            }
            child->Draw();
        }
    }
    PostDraw();
}

// Retail: 0x004e7950
intptr_t CHUDTargetBase::OnControlNotify(WinControlNotify event, CWinControl* sender,
                                         uintptr_t /*value*/)
{
    if (event == WIN_NOTIFY_CLICK && sender == m_ToggleButton)
    {
        ToggleExpanded();
    }
    return 0;
}

// Retail: 0x004e79b0
void CHUDTargetBase::OnMoveFinished()
{
    // The panel has just been opened.
    if (!m_Expanded)
    {
        HideExpandedControls(false);
    }
    m_Expanded = !m_Expanded;
}

// Retail: 0x004e7e20
CEquip* CHUDTargetBase::FindTargetEquip(unsigned short subID)
{
    if (subID == SUBOBJ_ID_NONE)
    {
        return nullptr;
    }
    CShip* const ship = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
    return ship != nullptr ? ship->GetEquipManager().FindByID(subID) : nullptr;
}
