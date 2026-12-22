// The base class of the target and status panels, and helpers for the HUD: picking of parts,
// colors of damage and reputation, names of objects and sectors.
//
// Retail: freelancer.exe, Client\Space\HUD_Target_Base.cpp.

#include "HUDTargetBase.h"

#include "Core/Player.h"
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
#include "Interface/Controls/TextScratch.h"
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
#include <wchar.h>

// Types and helpers local to this file.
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
                            "Added to a position's scaled z before its sector row is looked up "
                            "for the sector text (target info, nav map); the drawn grid stays.")
            .Range(-1.0e7, 1.0e7),
        DecompExtended::Float("NavMap", "sector_start", &s_SectorStart, -99999.0f,
                            DecompExtended::SIDE_CLIENT, "nav map units",
                            "Lower edge of the first sector row and column of the sector text.")
            .Range(-1.0e7, 1.0e7),
        DecompExtended::Float("NavMap", "sector_size", &s_SectorSize, 33333.0f,
                            DecompExtended::SIDE_CLIENT, "nav map units",
                            "Width of a sector row and column of the sector text; eight bands "
                            "follow sector_start, positions past them name the last.")
            .Range(1.0, 1.0e7),
        DecompExtended::Bool("TargetPanel", "catch_mouse", &s_PanelCatchesMouse, true,
                           DecompExtended::SIDE_CLIENT,
                           "The expanded target panel catches the mouse over its view; false "
                           "lets clicks there through to the flight view and stops sub-target "
                           "picking in the panel."),
        DecompExtended::Enum("TargetPanel", "zero_health_part_colour", &s_ZeroHealthPartColour,
                           ZERO_HEALTH_PART_FLASHING, ZERO_HEALTH_PART_COLOUR_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Colour of a piece of equipment at zero health (destroyed or with "
                           "hit_pts = 0) in the target view: flashing (the damage colour), blue "
                           "(the undamaged colour), amber or chrome (the HUD colour)."),
    };

    DecompExtended::Registration s_TargetBaseKeysRegistration(TARGET_BASE_KEYS);

    Transform const* InstanceTransform(InstanceIndex instance)
    {
        return DALib::g_Engine->GetInstanceTransform(instance);
    }

    float const SUB_TARGET_PICK_SLACK = 0.4f;

    // The wireframe is darker than the interface color.
    float const VIEW_WIRE_DIM = 0.7f;

    constexpr float DAMAGE_LIGHT = 0.25f;
    constexpr float DAMAGE_MEDIUM = 0.5f;
    constexpr float DAMAGE_HEAVY = 0.75f;

    // Only parts less than 60 degrees away from the ray.
    constexpr double PICK_MIN_COSINE = 0.5;

    constexpr int NAV_MAP_SECTOR_COUNT = 8;

    constexpr int TRADELANE_ARROW_LENGTH = 2;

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

    CollisionTypeIDs const COLLISION_TYPE_IDS[] = {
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

    CObject* CObjectOfWatcher(BaseWatcher const& watcher)
    {
        CWatchable const* const watched = watcher.Target();
        if (watched == nullptr)
        {
            return nullptr;
        }
        IObjRW* const rw = ObjRwFromWatchable(watched);
        if (rw == nullptr)
        {
            return nullptr;
        }
        IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(rw);
        CBase const* const base = impl;
        return base->Cobject();
    }

    unsigned char DimChromeByte(unsigned char byte)
    {
        return (unsigned char)(byte * VIEW_WIRE_DIM);
    }
} // namespace

// Retail: 0x004e65d0
HUDInstanceBounds::HUDInstanceBounds(InstanceIndex instance, Transform const* xform,
                                       bool includeShieldParts)
{
    float radius = 0.0f;
    Vector center;
    DALib::g_Engine->GetInstanceExtent(instance, INSTANCE_EXTENT_SUBTREE, &radius, &center);
    Transform const* const instanceXform = InstanceTransform(instance);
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
void HUDInstanceBounds::ExpandChildren(InstanceIndex instance, Transform const* xform,
                                        bool includeShieldParts)
{
    InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
        instance, RELATED_CHILDREN, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        if (includeShieldParts || !IsShieldPart(child))
        {
            Vector center;
            float const radius = GetPartSphere(child, &center);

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
    Transform const* const xform = InstanceTransform(instance);
    *outCenter = TransformPoint(*xform, *outCenter);
    return radius;
}

// Retail: 0x004e6960
bool HUDInstanceBounds::IsShieldPart(InstanceIndex instance) const
{
    CObject const* const object = static_cast<CObject const*>(
        DALib::g_Engine->GetInstanceUserData(instance));
    long const engineInst = instance;
    return object->IsShieldPart(object->InstToPart(engineInst));
}

// Retail: 0x00422ba0
HUDSpherePick::HUDSpherePick()
    : HitCount(0)
{
    BestKey = 0.0f;
}

// Retail: 0x00422bc0
void HUDSpherePick::Setup(Vector const* from, Vector const* to)
{
    Origin = *from;
    Dir = *to - *from;
    NormalizeX87(Dir);
    HitCount = 0;
    BestKey = 0.0f;
}

// A centre behind the ray counts with the cosine 1.
// Retail: 0x00422c70
float HUDRaySphereClosest(Vector const* origin, Vector const* dir, Vector const* center,
                          float radius, Vector* outRay, Vector* outSurface,
                          Transform const* xform)
{
    Vector const world = TransformPoint(*xform, *center);

    Vector toCenter;
    toCenter.x = world.x - origin->x;
    toCenter.y = world.y - origin->y;
    toCenter.z = world.z - origin->z;

    float const along = toCenter.x * dir->x + toCenter.z * dir->z + toCenter.y * dir->y;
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

    Vector gap;
    gap.x = outRay->x - world.x;
    gap.y = outRay->y - world.y;
    gap.z = outRay->z - world.z;
    float const distance = sqrtf(gap.z * gap.z + gap.y * gap.y + gap.x * gap.x);
    float const scale = radius / distance;
    outSurface->x = world.x + gap.x * scale;
    outSurface->y = world.y + gap.y * scale;
    outSurface->z = world.z + gap.z * scale;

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
    Transform const* const xform = InstanceTransform(instance);
    Vector rayPoint;
    Vector surfacePoint;
    float const cosine = HUDRaySphereClosest(&Origin, &Dir, &center, radius, &rayPoint,
                                             &surfacePoint, xform);

    if (!(cosine > PICK_MIN_COSINE))
    {
        return hit;
    }
    float const key = -cosine;
    float const dx = rayPoint.x - surfacePoint.x;
    float const dy = rayPoint.y - surfacePoint.y;
    float const dz = rayPoint.z - surfacePoint.z;
    float const gap = sqrtf(dx * dx + dz * dz + dy * dy);
    if (!(gap <= slack))
    {
        return hit;
    }
    if (HitCount != 0 && !(key < BestKey))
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
ColorRGBA8* HUDDamageColor(ColorRGBA8* outColour, float damage)
{
    if (damage < DAMAGE_LIGHT)
    {
        *outColour = g_HUDChromeColorRGBA;
        return outColour;
    }
    if (damage < DAMAGE_MEDIUM)
    {
        *outColour = {0xff, 0x80, 0x40, 0xff};
        return outColour;
    }
    if (!(damage > DAMAGE_HEAVY))
    {
        *outColour = {0xff, 0x40, 0x40, 0xff};
        return outColour;
    }

    float const phase = NNUIPulsePhaseNorm();
    float const level = NNUIPulseDirection() ? 1.0f - phase : phase;
    unsigned char const red = (unsigned char)(255.0f * level);
    unsigned char const green = (unsigned char)(red * level);
    *outColour = {red, green, green, 0xff};
    return outColour;
}

// Retail: 0x004c71b0
int* HUDProjectScreenRect(int* outRect4, Vector const* a, Vector const* b)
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

// Retail: 0x00543320
CShip* HUDShipOfObjRw(IObjRW* objRw)
{
    CBase const* const base = static_cast<IObjInspectImpl*>(objRw);
    return base != nullptr ? ObjectCast<CShip>(base->Cobject(), CObject::CLASS_SHIP) : nullptr;
}

// Helpers local to this file.
namespace
{
    CObject* HUDCObjectOf(IObjInspectImpl* impl)
    {
        if (impl == nullptr)
        {
            return nullptr;
        }
        CBase* const base = impl;
        if (base == nullptr)
        {
            return nullptr;
        }
        return base->Cobject();
    }

    unsigned HUDShipGroupID(CObject const* ship)
    {
        return static_cast<CShip const*>(ship)->GroupID;
    }
} // namespace

// Retail: 0x004d4c70
bool HUDIsUnvisitedSolar(CSimple const* object)
{
    // A marked object is known.
    CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), ANY_GAMEOBJ_KIND);
    if (gameobj != nullptr)
    {
        unsigned type = 0;
        gameobj->GetType(type);
        if ((type & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0 && gameobj->GetWatchListed())
            return false;
    }
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return false;
    unsigned char const ownVisit = static_cast<CSolar const*>(object)->GetVisitValue();
    unsigned char const mapFlags = GetPlayerVisitFlags(object->GetID());
    return ((mapFlags | ownVisit) & VISIT_SHOWN) == 0;
}

bool HUDIsUnknownTarget(CSimple const* object)
{
    if ((object->GetType() & OBJ_WAYPOINT) != 0)
        return false;
    return HUDIsUnvisitedSolar(object);
}

unsigned HUDWaypointNameIDs(CObject const* object, unsigned name)
{
    if (name != IDS_WAYPOINT || object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
        return name;
    if ((static_cast<CSimple const*>(object)->GetType() & OBJ_WAYPOINT) == 0)
        return name;
    CHUD_Waypoint* const waypoint = CHUD_Waypoint::GetInstance();
    bool user = false;
    int index = 0;
    if (waypoint != nullptr && waypoint->GetWaypointEntry(&user, &index) && !user)
        return IDS_MISSION_WAYPOINT;
    return name;
}

// Retail: 0x004d4d00
unsigned char HUDObjectVisitFlags(CObject const* object)
{
    if (object == nullptr)
        return 1;
    if (!IsObjectClass(object, CObject::CLASS_SOLAR))
        return 1;
    CSolar const* const solar = static_cast<CSolar const*>(object);
    unsigned char const ownVisit = solar->GetVisitValue();
    unsigned char const mapFlags = GetPlayerVisitFlags(solar->GetID());
    return (unsigned char)(mapFlags | ownVisit);
}

// Retail: 0x004d4d50
unsigned HUDObjectTypeIDs(CSimple const* object)
{
    unsigned const bits = object->GetType();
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

// Helpers local to this file.
namespace
{
    // The last base that owned a docking ring, and its name.
    unsigned s_CaptionOwnerBaseID = 0;
    unsigned s_CaptionOwnerIDsName = 0;

    void HUDWideTextAssign(HUDWideText* out, wchar_t const* source, size_t length)
    {
        out->Reserve((unsigned)(length + 1));
        wcsncpy(out->Text, source, length);
        out->Text[length] = 0;
    }

    bool HUDCaptionFinish(HUDWideText* out)
    {
        HUDWideTextAssign(out, g_NNTextScratchB, wcslen(g_NNTextScratchB));
        return true;
    }

    // "System, sector".
    void HUDCaptionAppendLocation(CSimple const* object)
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        if (system != nullptr)
        {
            GetIDsStringWWithRawFallback((unsigned)system->GetStridName(),
                                         g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
            GetIDsStringWWithRawFallback(IDS_SYSTEM_COMMA, g_NNTextScratchA, g_NNTextScratchCapacity);
            wcscat(g_NNTextScratchB, g_NNTextScratchA);
        }
        NavMapSectorName(&object->GetPosition(), g_NNTextScratchA);
        wcscat(g_NNTextScratchB, g_NNTextScratchA);
    }

    // " (n)" for a stack of loot.
    void HUDCaptionAppendLootCount(CSimple const* object)
    {
        if (!IsObjectClass(object, CObject::CLASS_LOOT))
        {
            return;
        }
        unsigned const units = static_cast<CLoot const*>(object)->GetUnits();
        if (units <= 1)
        {
            return;
        }
        wchar_t count[0x80];
        swprintf(count, _countof(count), L" (%d)", (int)units);
        wcscat(g_NNTextScratchB, count);
    }

    bool HUDCaptionLocationTail(CSimple const* object, HUDWideText* out, HUDCaptionMode mode)
    {
        if (mode == CAPTION_NAME_AND_LOCATION)
        {
            wcscat(g_NNTextScratchB, L"\n");
            HUDCaptionAppendLocation(object);
        }
        else if (mode == CAPTION_LOCATION)
        {
            HUDCaptionAppendLocation(object);
        }
        return HUDCaptionFinish(out);
    }

    // For an object without a faction. Loot has a count and no place.
    bool HUDCaptionPlain(CSimple const* object, unsigned name, unsigned typeBits,
                         HUDWideText* out, HUDCaptionMode mode)
    {
        if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(name, g_NNTextScratchB, g_NNTextScratchCapacity);
        }
        if (typeBits != OBJ_LOOT)
        {
            return HUDCaptionLocationTail(object, out, mode);
        }
        if (mode != CAPTION_NAME && mode != CAPTION_NAME_AND_LOCATION)
        {
            return false;
        }
        HUDCaptionAppendLootCount(object);
        return HUDCaptionFinish(out);
    }

    // "Faction - ".
    void HUDCaptionAppendFaction(unsigned shortName)
    {
        if (shortName == 0 || shortName == 0xffffffff)
        {
            return;
        }
        wchar_t text[0x80];
        if (GetIDsStringWWithRawFallback(shortName, text, _countof(text)) == 0)
        {
            text[0] = 0;
        }
        if (wcslen(text) > 1 || text[0] != L' ')
        {
            wcscat(g_NNTextScratchB, text);
            wcscat(g_NNTextScratchB, L" - ");
        }
    }

    // The name of the base behind a docking ring. The last one is cached. fallbackIDs without a
    // base.
    unsigned HUDDockOwnerName(CEqObj const* ring, unsigned fallbackIDs)
    {
        unsigned const ownerBase = ring->GetDockTarget();
        if (ownerBase == 0)
        {
            return fallbackIDs;
        }
        if (ownerBase == s_CaptionOwnerBaseID)
        {
            return s_CaptionOwnerIDsName;
        }
        ClientGameobjKind const kind = ClientGameobjKind::SOLAR;
        for (CClientGameobj* scan = ClientObjDB_GetKindHead(&kind); scan != nullptr;
             scan = scan->GetListNext())
        {
            unsigned base = 0;
            scan->GetBase(base);
            if (base != ownerBase)
            {
                continue;
            }
            CObject const* const owner = scan->Cobject();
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
unsigned GetObjectIDsName(CObject const* object)
{
    if (object == nullptr)
    {
        return 0;
    }
    if (IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return (unsigned)object->GetArchetype()->IDsName;
    }
    return static_cast<CSimple const*>(object)->GetName();
}

// Retail: 0x005472d0
unsigned GetShipPilotName(CObject const* object, HUDWideText* out)
{
    wchar_t const* const empty = L"";
    HUDWideTextAssign(out, empty, wcslen(empty));
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP))
    {
        wchar_t const* const pilot = static_cast<CShip const*>(object)->GetPilotName();
        if (pilot != nullptr)
        {
            HUDWideTextAssign(out, pilot, wcslen(pilot));
        }
        else
        {
            if (out->Text == nullptr)
            {
                return 0;
            }
            out->Text[0] = 0;
        }
    }
    if (out->Text == nullptr)
    {
        return 0;
    }
    return (unsigned)wcslen(out->Text);
}

// The field for the name of the pilot is short. The caption has the whole name.
unsigned GetShipPilotNameWhole(CObject const* object, HUDWideText* out)
{
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        return GetShipPilotName(object, out);
    wchar_t const* const shortName = static_cast<CShip const*>(object)->GetPilotName();
    if (shortName == nullptr || shortName[0] == 0)
        return GetShipPilotName(object, out);

    bool const built = HUDBuildObjectCaption(static_cast<CSimple const*>(object), out,
                                             CAPTION_LOCATION, false);
    g_NNTextScratchA[0] = 0;
    g_NNTextScratchB[0] = 0;
    if (!built || out->Text == nullptr || out->Text[0] == 0)
        return GetShipPilotName(object, out);
    return (unsigned)wcslen(out->Text);
}

// Z gives the row and X the column.
// Retail: 0x0048dc10
void NavMapSectorName(Vector const* pos, wchar_t* out)
{
    float scale = 1.0f;
    Universe::ISystem const* const system =
        Universe::GetSystem(GetPlayerStarSystemID());
    if (system != nullptr)
    {
        scale = system->GetNavMapScale();
    }
    float const rowCoord = scale * pos->z + s_SectorRowOffset;
    float const columnCoord = scale * pos->x;
    wchar_t format[0x40];
    GetIDsStringWWithRawFallback(IDS_SECTOR_FORMAT, format, _countof(format));

    // A position outside of the map belongs to the first or last sector.
    int row = 0;
    float bound = s_SectorStart;
    for (row = 0; row < NAV_MAP_SECTOR_COUNT; ++row)
    {
        if (rowCoord < bound)
        {
            break;
        }
        bound += s_SectorSize;
    }
    int column = 0;
    bound = s_SectorStart;
    for (column = 0; column < NAV_MAP_SECTOR_COUNT; ++column)
    {
        if (columnCoord < bound)
        {
            break;
        }
        bound += s_SectorSize;
    }

    // Without a limit for out.
    wchar_t rowText[0x10];
    wchar_t columnText[0x10];
    GetIDsStringWWithRawFallback(IDS_SECTOR_ROW_1 + row, rowText, _countof(rowText));
    GetIDsStringWWithRawFallback(IDS_SECTOR_COLUMN_A + column, columnText, _countof(columnText));
    _swprintf(out, format, rowText, columnText);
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

// Helpers local to this file.
namespace
{
    // The last ring in the direction of next_ring or prev_ring. Null when the client does not have
    // a ring of the lane, or when the rings form a circle.
    CSolar const* LastTradeRing(CSolar const* ring, bool forward)
    {
        std::set<CSolar const*> visited;
        while (visited.insert(ring).second)
        {
            unsigned const nextID = forward ? ring->GetNextTradeRing() : ring->GetPrevTradeRing();
            if (nextID == 0)
                return ring;
            CObject* const next = HUDCObjectOf(ClientObjDB_FindObject(nextID, ANY_GAMEOBJ_KIND));
            if (next == nullptr || !IsObjectClass(next, CObject::CLASS_SOLAR))
                return nullptr;
            ring = static_cast<CSolar const*>(next);
        }
        return nullptr;
    }
} // namespace

// "A->B" in the direction in which the player looks at the ring.
// Retail: 0x004e8d30
bool HUDTradelaneCaption(CSimple const* object, wchar_t* out, int capacity)
{
    CSolar const* const ring = ObjectCast<CSolar>(object, CObject::CLASS_SOLAR);
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr || ring == nullptr)
    {
        return false;
    }

    Matrix const orientation = object->GetOrientation();
    Vector const back = {0.0f, 0.0f, -1.0f};
    Vector const axis = RotateVector(orientation, back);
    double const inverse = 1.0 / LengthX87(axis);
    float const normalX = (float)(axis.x * inverse);
    float const normalY = (float)(axis.y * inverse);
    double const normalZExact = inverse * axis.z;
    float const normalZ = (float)normalZExact;
    Vector const& ringPos = object->GetPosition();
    float const planeOffset = (float)(
        -(normalZExact * ringPos.z + (double)normalY * ringPos.y +
          (double)normalX * ringPos.x));

    Vector const playerPos = player->GetPosition();
    bool const swapFlag =
        (playerPos.z * normalZ + playerPos.y * normalY + playerPos.x * normalX) + planeOffset >
        0.0f;

    CSolar const* const head = LastTradeRing(ring, false);
    CSolar const* const tail = LastTradeRing(ring, true);
    if (head == nullptr || tail == nullptr)
    {
        return false;
    }
    unsigned first = head->GetTradelaneSpaceName();
    unsigned second = tail->GetTradelaneSpaceName();
    if (first == 0 || second == 0)
    {
        return false;
    }
    if (swapFlag)
    {
        unsigned const swap = first;
        first = second;
        second = swap;
    }

    // False when the text does not fit.
    wchar_t text[0x100];
    GetIDsStringWWithRawFallback(first, text, _countof(text) - 1);
    int const firstLength = (int)wcslen(text) + TRADELANE_ARROW_LENGTH;
    if (firstLength >= capacity)
    {
        return false;
    }
    wcscpy(out, text);
    wcscat(out, L"->");
    GetIDsStringWWithRawFallback(second, text, _countof(text) - 1);
    if ((int)wcslen(text) + firstLength >= capacity)
    {
        return false;
    }
    wcscat(out, text);
    return true;
}

// The text is built in the shared text buffers. The second line of a ship can be the name of its
// pilot.
// Retail: 0x004e8100
bool HUDBuildObjectCaption(CSimple const* object, HUDWideText* out, HUDCaptionMode mode,
                           bool factionShortName)
{
    wchar_t* const line = g_NNTextScratchB;
    wchar_t* const scratch = g_NNTextScratchA;

    unsigned const typeBits = object->GetType();
    unsigned const name = HUDWaypointNameIDs(object, GetObjectIDsName(object));
    line[0] = 0;
    bool watched = false;
    CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), ANY_GAMEOBJ_KIND);
    if (gameobj != nullptr && (typeBits & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
    {
        watched = gameobj->GetWatchListed();
    }

    if (((typeBits & OBJ_MISSION_SATELLITE) != 0 || watched) && name != 0)
    {
        if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(name, line, g_NNTextScratchCapacity);
        }
        return HUDCaptionLocationTail(object, out, mode);
    }

    if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        if (name == 0)
        {
            return false;
        }
        return HUDCaptionPlain(object, name, typeBits, out, mode);
    }

    CEqObj const* const eqObj = static_cast<CEqObj const*>(object);
    int const vibeID = (int)eqObj->GetVibe();
    unsigned affiliation = 0;
    if (Reputation::Vibe::GetAffiliation(vibeID, affiliation, false) != VIBE_RESULT_OK ||
        affiliation == NO_AFFILIATION)
    {
        if (name == 0)
        {
            return false;
        }
        if ((typeBits & OBJ_SHIP_MASK) == 0)
        {
            return HUDCaptionPlain(object, name, typeBits, out, mode);
        }
        if (mode != CAPTION_LOCATION && mode != CAPTION_NAME_AND_LOCATION)
        {
            return false;
        }
        // The name of a player is the whole caption.
        FmtStr name1;
        FmtStr name2;
        wchar_t const* displayName = nullptr;
        if (Reputation::Vibe::GetName(vibeID, name1, name2, displayName) == VIBE_RESULT_OK &&
            eqObj->GetOwnerPlayer() != 0 && displayName != nullptr)
        {
            HUDWideTextAssign(out, displayName, wcslen(displayName));
            return true;
        }
        return false;
    }

    unsigned const shortName = Reputation::GetShortName(affiliation);
    if ((typeBits & OBJ_SHIP_MASK) != 0)
    {
        FmtStr name1;
        FmtStr name2;
        wchar_t const* displayName = nullptr;
        if (Reputation::Vibe::GetName(vibeID, name1, name2, displayName) == VIBE_RESULT_OK)
        {
            bool const noName1 = name1.GetMadLibID() == 0;
            if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
            {
                if (!noName1)
                {
                    name1.Sprintf(line, g_NNTextScratchCapacity);
                }
                if (mode == CAPTION_NAME_AND_LOCATION && !noName1)
                {
                    wcscat(line, L"\n");
                }
            }
            if (mode == CAPTION_LOCATION || mode == CAPTION_NAME_AND_LOCATION)
            {
                if (eqObj->GetOwnerPlayer() != 0 && displayName != nullptr)
                {
                    wcscat(line, displayName);
                }
                else
                {
                    if (noName1 && factionShortName)
                    {
                        HUDCaptionAppendFaction(shortName);
                    }
                    name2.Sprintf(scratch, g_NNTextScratchCapacity);
                    wcscat(line, scratch);
                }
            }
            return HUDCaptionFinish(out);
        }
    }

    // An object that belongs to a base: "Faction base", then its name.
    if (eqObj->GetBase() != 0 && shortName != 0)
    {
        if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(shortName, line, g_NNTextScratchCapacity);
            GetIDsStringWWithRawFallback(IDS_BASE_SUFFIX, scratch, g_NNTextScratchCapacity);
            wcscat(line, scratch);
            if (mode == CAPTION_NAME_AND_LOCATION)
            {
                wcscat(line, L"\n");
            }
        }
        if (mode == CAPTION_LOCATION || mode == CAPTION_NAME_AND_LOCATION)
        {
            GetIDsStringWWithRawFallback(name, scratch, g_NNTextScratchCapacity);
            wcscat(line, scratch);
        }
        return HUDCaptionFinish(out);
    }

    // The kind of the object, or its name.
    unsigned const kindIDs = HUDObjectKindIDs(typeBits);
    unsigned const secondIDs = kindIDs != 0 ? kindIDs : name;
    if (mode == CAPTION_NAME || mode == CAPTION_NAME_AND_LOCATION)
    {
        // For a docking ring the owner instead of the faction.
        unsigned const firstIDs =
            (typeBits & OBJ_DOCKING_RING) != 0 ? HUDDockOwnerName(eqObj, shortName) : shortName;
        GetIDsStringWWithRawFallback(firstIDs, line, g_NNTextScratchCapacity);
        GetIDsStringWWithRawFallback(secondIDs, scratch, g_NNTextScratchCapacity);
        wcscat(line, L" ");
        wcscat(line, scratch);
    }

    if (typeBits == OBJ_LOOT)
    {
        if (mode != CAPTION_NAME && mode != CAPTION_NAME_AND_LOCATION)
        {
            return false;
        }
        HUDCaptionAppendLootCount(object);
        return HUDCaptionFinish(out);
    }

    if (mode == CAPTION_NAME_AND_LOCATION)
    {
        wcscat(line, L"\n");
    }
    else if (mode != CAPTION_LOCATION)
    {
        return HUDCaptionFinish(out);
    }

    if ((typeBits & OBJ_TRADELANE_RING) != 0 &&
        HUDTradelaneCaption(object, scratch, g_NNTextScratchCapacity))
    {
        wcscat(line, scratch);
        return HUDCaptionFinish(out);
    }
    if ((typeBits & (OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_JUMP_HOLE)) != 0)
    {
        GetIDsStringWWithRawFallback(name, scratch, g_NNTextScratchCapacity);
        wcscat(line, scratch);
        return HUDCaptionFinish(out);
    }
    HUDCaptionAppendLocation(object);
    return HUDCaptionFinish(out);
}

// Helpers local to this file.
namespace
{
    // False for a ship without a group.
    bool IsInPlayerGroup(CClientGameobj* gameobj)
    {
        CObject* const object = HUDCObjectOf(gameobj);
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP) ||
            HUDShipGroupID(object) == 0)
        {
            return false;
        }
        IObjRW* const playerRw = GetPlayerObjRW();
        if (playerRw == nullptr)
        {
            return false;
        }
        // The player in space is always a ship.
        CObject* playerShip = HUDCObjectOf(static_cast<IObjInspectImpl*>(playerRw));
        if (playerShip != nullptr && !IsObjectClass(playerShip, CObject::CLASS_SHIP))
        {
            playerShip = nullptr;
        }
        return HUDShipGroupID(playerShip) == HUDShipGroupID(object);
    }
} // namespace

// A trade request comes first, then the group, then the attitude to the player.
// Retail: 0x0045a4e0
void HUDReputationColor(ColorRGBA8* outColour, IObjRW* player, IObjRW* other)
{
    if (other == nullptr || player == nullptr)
    {
        *outColour = g_NNPaletteWhite;
        return;
    }

    CClientGameobj* const gameobj = ClientObjDB_FindObject(other->GetID(), ClientGameobjKind::SHIP);
    if (gameobj != nullptr)
    {
        if ((static_cast<CClientShipGameobj*>(gameobj)->GetShipFlags() & SHIP_FLAG_TRADE_REQUEST) != 0)
        {
            *outColour = g_NNPalettePurple;
            return;
        }
        if (gameobj->IsPlayer() && IsInPlayerGroup(gameobj))
        {
            *outColour = g_NNPalettePink;
            return;
        }
    }

    float attitude = 0.0f;
    if (other->GetAttitudeTowards(attitude, player) != 0)
    {
        *outColour = g_NNPaletteWhite;
        return;
    }
    if (attitude <= REP_HOSTILE_THRESHOLD)
    {
        *outColour = g_NNPaletteRed;
        return;
    }
    if (attitude <= REP_LEANING_HOSTILE_THRESHOLD)
    {
        *outColour = g_NNPaletteWhite;
        return;
    }
    if (!(attitude >= REP_FRIEND_THRESHOLD))
    {
        *outColour = g_NNPaletteWhite;
        return;
    }
    *outColour = g_NNPaletteGreen;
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
    : m_ViewObject()
    , m_PartCache()
    , m_SubTargetPickEnabled(false)
    , m_ViewPanel(nullptr)
    , m_Expanded(false)
{
    m_SubTargetID = SUBOBJ_ID_NONE;
}

// Retail: 0x004da630
CHUDTargetBase::~CHUDTargetBase()
{
    m_ViewCamera.ClearWatched();
    m_PartCache.Clear();
}

// OnViewObjectChanged runs before the wireframe is built and can change the object.
// Retail: 0x004e6270
void CHUDTargetBase::SetViewObject(IObjRW* target)
{
    IObjRW* found = nullptr;
    if (target != nullptr)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(target->GetID(), ANY_GAMEOBJ_KIND);
        found = gameobj;
        if (gameobj != nullptr)
        {
            CObject const* const object = gameobj->Cobject();
            if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
            {
                found = nullptr;
            }
        }
    }

    IObjRW* const current = WatchedObject(m_ViewObject);
    if (current == found)
    {
        return;
    }
    CWatchable const* const newWatched = (found != nullptr) ? static_cast<CWatchable*>(found) : nullptr;
    m_ViewObject.Set(newWatched);
    OnViewObjectChanged();

    IObjRW* const viewed = WatchedObject(m_ViewObject);
    if (viewed == nullptr)
    {
        m_PartCache.Clear();
        return;
    }

    Transform const* const xform = &viewed->GetTransform();
    const InstanceIndex instance = viewed->GetIndex();
    HUDInstanceBounds bounds(instance, xform, false);

    Vector center;
    m_ViewCenter = *bounds.GetCenter(&center);

    float const spanX = bounds.Max.x - bounds.Min.x;
    float const spanZ = bounds.Max.z - bounds.Min.z;
    m_ViewRadius = std::max<float>(spanX, spanZ) * 0.5f;

    // The order of the bytes is alpha, red, green, blue.
    ColorRGBA8 const& chrome = g_HUDChromeColorRGBA;
    unsigned const byte0 = DimChromeByte(chrome.r);
    unsigned const byte1 = DimChromeByte(chrome.g);
    unsigned const byte2 = DimChromeByte(chrome.b);
    unsigned const byte3 = DimChromeByte(chrome.a);
    unsigned const tag = (byte3 << 24) | (byte0 << 16) | (byte1 << 8) | byte2;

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
    return CObjectOfWatcher(m_ViewObject);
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
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        m_PartCache.MarkHidden(group->GetRootIndex(), false);
        group = eqObj->GetArchGroups().Traverse(groupWalk);
    }

    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != INVALID_INSTANCE_INDEX)
        {
            m_PartCache.MarkHidden(root, true);
        }
        equip = eqObj->GetEquipManager().Traverse(equipWalk);
    }
}

// Helpers local to this file.
namespace
{
    float const VIEW_HALF_FOV_X = 35.0f;

    unsigned PackPartTag(ColorRGBA8 const& colour)
    {
        return ((unsigned)colour.a << 24) | ((unsigned)colour.r << 16) |
               ((unsigned)colour.g << 8) | (unsigned)colour.b;
    }
} // namespace

// The camera looks from the player's ship, or from above with fixedOrbit.
// Retail: 0x004e70e0
void CHUDTargetBase::SetupViewCamera(bool fixedOrbit, float screenShift)
{
    SetViewportToHitBox(screenShift);

    static float const invTanHalfFov = 1.0f / tanf(VIEW_HALF_FOV_X * HUD_DEGREES_TO_RADIANS);
    m_ViewCamera.SetHalfFovX(VIEW_HALF_FOV_X);

    IObjRW* const viewed = WatchedObject(m_ViewObject);
    Transform const& viewedXform = viewed->GetTransform();

    float distance = invTanHalfFov * m_ViewRadius * VIEW_DISTANCE_MARGIN;
    Matrix rotation;
    if (!fixedOrbit)
    {
        CObject* ship = CObjectOfWatcher(CHUDItem::m_Target);
        if (ship != nullptr && !IsObjectClass(ship, CObject::CLASS_SHIP))
        {
            ship = nullptr;
        }
        rotation = GetDirectionMatrix(ship->GetTransform(), viewed->GetPosition());

        CObject* const viewedObject = GetViewCObject();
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

    m_ViewCamera.MarkViewDirty();
    m_ViewCamera.WorldXform.rotation = rotation;
    m_ViewCamera.WorldXform.translation =
        TransformPoint(viewedXform, m_ViewCenter) + GetMatrixColumn(rotation, 2) * distance;
    Win3DSetViewport(AsCamera(&m_ViewCamera),
                     __FILE__, __LINE__);
    Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
    m_SubTargetPickEnabled = true;
}

// screenShift is in widths of the screen.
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
    int const* const projected = HUDProjectScreenRect(box, &corner0, &corner1);
    int const left = projected[0];
    int const top = projected[1];
    int const right = projected[2];
    int const bottom = projected[3];

    // The inset at the bottom also comes from the width.
    int const* const screen = Win3DGetCamera()->Viewport;
    double const screenWidth = screen[2] - screen[0] + 1;
    double const widthInset = (right - left) * 0.125;
    double const heightInset = (bottom - top) * 0.125;
    int const shiftedLeft = (int)(screenWidth * screenShift + left);
    int const shiftedRight = (int)(screenWidth * screenShift + right);
    int viewport[4];
    viewport[0] = (int)(shiftedLeft + widthInset);
    viewport[1] = (int)(top + heightInset);
    viewport[2] = (int)(shiftedRight - widthInset);
    viewport[3] = (int)(bottom - widthInset);
    m_ViewCamera.SetViewportEx(viewport, 1);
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
    CEqObj* const eqObj = static_cast<CEqObj*>(object);

    ArchGrpTraverser groupWalk;
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        ColorRGBA8 colour = g_HUDChromeColorRGBA;
        float const damage = 1.0f - group->GetRelativeHealth();
        if (damage > 0.0f)
        {
            ColorRGBA8 damaged = {0, 0, 0, 0};
            colour = *HUDDamageColor(&damaged, damage);
        }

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
        group = eqObj->GetArchGroups().Traverse(groupWalk);
    }
}

// Retail: 0x004e6ec0
void CHUDTargetBase::ColourEquipParts()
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

    EquipTraverser equipWalk(ATTACHED_EQUIP_MASK);
    CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        ColorRGBA8 colour = g_NNPaletteBlue;
        float const damage = 1.0f - equip->GetRelativeHealth();
        // A destroyed part with a fixed color.
        bool fixedColour = false;
        if (s_ZeroHealthPartColour != ZERO_HEALTH_PART_FLASHING && damage == 1.0f)
        {
            if (s_ZeroHealthPartColour == ZERO_HEALTH_PART_AMBER)
            {
                colour = g_NNPaletteAmber;
                fixedColour = true;
            }
            else if (s_ZeroHealthPartColour == ZERO_HEALTH_PART_CHROME)
            {
                colour = g_HUDChromeColorRGBA;
                fixedColour = true;
            }
        }
        else if (damage > 0.0f)
        {
            ColorRGBA8 damaged = {0, 0, 0, 0};
            colour = *HUDDamageColor(&damaged, damage);
        }

        // Guns show whether they are active and not their damage. Turrets that fire on their own
        // show damage.
        if (!fixedColour && CELauncher::Cast(equip) != nullptr)
        {
            CEGun* const gun = CEGun::Cast(equip);
            if (gun != nullptr)
            {
                Archetype::CGunArchetype const* const arch = gun->GunArch();
                if (arch != nullptr && !arch->AutoTurret)
                {
                    colour = equip->IsActive() ? g_NNPaletteAmber : g_HUDChromeColorRGBA;
                }
            }
        }

        if (m_SubTargetID == equip->GetID() && !HUDIsMousePickBlocked())
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlendFrom(&pulsed, colour);
            colour = pulsed;
        }

        long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
        if (root != INVALID_INSTANCE_INDEX)
        {
            m_PartCache.ActivatePart(root, true, PackPartTag(colour));
        }
        equip = eqObj->GetEquipManager().Traverse(equipWalk);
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
    unsigned const ids = PickSubTarget(cursorX, cursorY, &pickedSub, &pickedCount);
    if (ids == 0)
    {
        m_SubTargetID = SUBOBJ_ID_NONE;
        return;
    }
    m_SubTargetID = pickedSub;

    if (pickedCount > 1)
    {
        wchar_t name[0x40];
        if (GetIDsStringWWithRawFallback(ids, name, _countof(name)) == 0)
        {
            name[0] = 0;
        }
        wchar_t text[0x80];
        swprintf(text, _countof(text), L"(%d) %s", pickedCount, name);

        ToolTipHoverInfo info;
        info.IDs = (int)m_SubTargetID;

        info.Caption.Assign(text, WIDE_LENGTH_TO_NUL);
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

    float const screenX = (float)x;
    float const screenY = (float)y;
    ICamera* const camera = AsCamera(&m_ViewCamera);
    Vector unprojected;
    camera->Unproject(&unprojected, screenX, screenY);
    const Vector* const cameraPos = camera->GetPosition();
    Vector rayEnd;
    rayEnd.x = unprojected.x + cameraPos->x;
    rayEnd.y = unprojected.y + cameraPos->y;
    rayEnd.z = unprojected.z + cameraPos->z;

    // The mouse must be over the panel.
    CSpaceCamera const* const uiCamera = Win3DGetCamera();
    Vector nearObject;
    nearObject.x = (float)(((double)screenX - uiCamera->ScreenCenterX) *
                                ((double)uiCamera->ZNear / uiCamera->XScale));
    nearObject.y = (float)(((double)screenY - uiCamera->ScreenCenterY) *
                                ((double)uiCamera->ZNear / uiCamera->YScale));
    nearObject.z = -uiCamera->ZNear;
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
    CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
    while (equip != nullptr)
    {
        CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
        if (attached->IsConnected() &&
            pick.Test(attached->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = equip->GetID();
            result = (unsigned)equip->EquipArch()->IDsName;
            CELauncher* const launcher = CELauncher::Cast(equip);
            *outCount = (launcher != nullptr) ? launcher->GetAmmoCount() : 1;
        }
        equip = eqObj->GetEquipManager().Traverse(equipWalk);
    }

    ArchGrpTraverser groupWalk;
    ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
    while (group != nullptr)
    {
        if (group->GetRootIndex() != INVALID_INSTANCE_INDEX &&
            pick.Test(group->GetRootIndex(), SUB_TARGET_PICK_SLACK))
        {
            *outSubID = group->GetID();
            result = HUDCollisionGroupTypeIDs(group->GetCollisionGroupType());
            *outCount = 1;
        }
        group = eqObj->GetArchGroups().Traverse(groupWalk);
    }
    return result;
}

// Retail: 0x004e7d20
bool CHUDTargetBase::HitTest(Vector const* ray)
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
        float const scale = m_HitCenter.z / ray->z;
        float const planeX = scale * ray->x;
        float const planeY = scale * ray->y;
        float const dx = planeX - (m_HitCenter.x - m_HitHalfWidth);
        float const dy = (m_HitCenter.y + m_HitHalfHeight) - planeY;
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
            CWinControl* const asControl = child->AsWinControl();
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
intptr_t CHUDTargetBase::SetProperty(int msg, uintptr_t control, uintptr_t /*param3*/)
{
    if (msg == WIN_NOTIFY_CLICK && control == reinterpret_cast<uintptr_t>(m_ToggleButton))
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
    CObject* const object = CObjectOfWatcher(CHUDItem::m_Target);
    if (object == nullptr)
    {
        return nullptr;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return nullptr;
    }
    return static_cast<CEqObj*>(object)->GetEquipManager().FindByID(subID);
}
