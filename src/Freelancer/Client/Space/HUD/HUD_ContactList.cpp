// The contact list element: rows of icon, range and name for the scanner's objects, with scroll
// bar, filter buttons and the formation list mode.
//
// The class is declared in HUD_ContactList.h.
//
// Retail: freelancer.exe, Client\Space\HUD_ContactList.cpp.

#include "HUD_ContactList.h"

#include "NeuroNet/Missions/BestPath.h"
#include "Core/Player.h"
#include "Space/Environment/StarSys.h"
#include "Space/Objects/GameObj.h"
#include "Common/Geometry.h"
#include "Common/Solar.h"
#include "Common/Graphics/MeshHolder.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Fonts/FontImp.h"
#include "Common/Fonts/FontString.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // decomp-only (widescreen)
#include "HUDComm.h"
#include "Interface/EventHandler.h"
#include "HUD_Core.h"
#include "HUDTarget.h"
#include "HUD_Waypoint.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/UISounds.h"
#include "Space/PlayerGroup.h"
#include "Common/MiscUtil.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Letterbox.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "X86Math/X86Math.h"

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Common/DecompExtended.h"

#include "DACOM/DACOM.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <wchar.h>

unsigned char g_HUDContactListRefreshRequested = 0;

float g_DefaultRadarRange = 2500.0f;

double g_PlayerNameDrop = 0.004;

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // m_LastPanelMode before the first Render() and after the panel left the list modes;
    // s_ContactListLastScroll before the first layout.
    int const NO_PANEL_MODE = -1;
    int const NOT_LAID_OUT = -1;
    // The characters of a row's name buffer.
    int const ROW_NAME_CHARS = 0x100;
    int const METRES_PER_KILOMETRE = 1000;

    // The keys of [ContactList] (and the HUD keys this file defines).
    float s_RebuildSeconds = 1.5f;
    float s_SolarQueryRadius = 14000.0f;
    int s_RangeMetresLimit = 2000;
    int s_RangeDecimalLimit = 10000;
    int s_RangeFarLimit = 999999;
    bool s_ImportantShowsShips = true;
    bool s_ImportantShowsSolars = true;
    bool s_ImportantShowsHostileFreighters = true;
    bool s_ImportantShowsHostileFighters = true;
    bool s_AllPlayersShowFaction = false;
    int s_InitialFilter = CONTACT_FILTER_IMPORTANT;

    const DecompExtended::EnumName CONTACT_FILTER_NAMES[] = {
        {"important", CONTACT_FILTER_IMPORTANT},
        {"ships", CONTACT_FILTER_SHIPS},
        {"solars", CONTACT_FILTER_SOLARS},
        {"loot", CONTACT_FILTER_LOOT},
        {"all", CONTACT_FILTER_ALL},
    };

    const DecompExtended::Key CONTACT_LIST_KEYS[] = {
        DecompExtended::Float("Hud", "default_radar_range", &g_DefaultRadarRange, 2500.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Radar range of a ship without a scanner. A scanner whose range is "
                            "below it limits the contact list, the cursor and the pick to its "
                            "range; a scanner at or above it does not.")
            .AtLeast(0.0),
        DecompExtended::Double("Hud", "player_name_drop", &g_PlayerNameDrop, 0.004,
                             DecompExtended::SIDE_CLIENT, "interface units",
                             "Vertical offset below other names for player "
                             "names in the contact list and target panel."),
        DecompExtended::Float("ContactList", "rebuild_interval", &s_RebuildSeconds, 1.5f,
                            DecompExtended::SIDE_CLIENT, "s",
                            "Time between two rebuilds of the contact list (which objects it "
                            "lists, their order and range); 0 rebuilds every frame.")
            .AtLeast(0.0),
        DecompExtended::Float("ContactList", "solar_range", &s_SolarQueryRadius, 14000.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Range within which the list shows stations, planets, jump gates and "
                            "the other solars that are not large solars; lane rings, platforms, "
                            "depots and nomads keep a 14000 m limit. "
                            "In multiplayer this gives the player solars in the contact list at a "
                            "longer range; servers that forbid it need their own check.")
            .AtLeast(0.0),
        DecompExtended::Int("ContactList", "range_metres_limit", &s_RangeMetresLimit, 2000,
                          DecompExtended::SIDE_CLIENT, "m",
                          "Display shorter distances in metres. At this distance, switch to kilometres.")
            .AtLeast(0.0),
        DecompExtended::Int("ContactList", "range_decimal_limit", &s_RangeDecimalLimit, 10000,
                          DecompExtended::SIDE_CLIENT, "m",
                          "Round kilometre readings to whole kilometres (12K) at this "
                          "distance. Shorter readings use one decimal place (5.2K).")
            .AtLeast(0.0),
        DecompExtended::Int("ContactList", "range_far_limit", &s_RangeFarLimit, 999999,
                          DecompExtended::SIDE_CLIENT, "m",
                          "Replace the numeric distance with 'Far' at this range.")
            .AtLeast(0.0),
        DecompExtended::Bool("ContactList", "important_shows_ships", &s_ImportantShowsShips, true,
                           DecompExtended::SIDE_CLIENT,
                           "The Important filter lists hostile ships and other players."),
        DecompExtended::Bool("ContactList", "important_shows_solars", &s_ImportantShowsSolars,
                           true, DecompExtended::SIDE_CLIENT,
                           "The Important filter lists near hostile solars and nomads."),
        DecompExtended::Bool("ContactList", "important_shows_hostile_freighters",
                           &s_ImportantShowsHostileFreighters, true, DecompExtended::SIDE_CLIENT,
                           "The Important filter lists hostile freighters and miners."),
        DecompExtended::Bool("ContactList", "important_shows_hostile_fighters",
                           &s_ImportantShowsHostileFighters, true, DecompExtended::SIDE_CLIENT,
                           "The Important filter lists hostile fighters (ships that are not "
                           "freighters, miners, transports, capital ships or nomads)."),
        DecompExtended::Bool("ContactList", "all_players_show_faction", &s_AllPlayersShowFaction,
                           false, DecompExtended::SIDE_CLIENT,
                           "Prefix every player's name with their faction abbreviation. "
                           "Otherwise only players on the watch list get the prefix."),
        DecompExtended::Enum("ContactList", "initial_filter", &s_InitialFilter,
                           CONTACT_FILTER_IMPORTANT, CONTACT_FILTER_NAMES,
                           DecompExtended::SIDE_CLIENT,
                           "Default filter when the "
                           "contact list opens."),
    };

    DecompExtended::Registration s_ContactListKeysRegistration(CONTACT_LIST_KEYS);

    // Set while building the list once an entry for the player's target (s_ContactTargetID)
    // has been pushed; RebuildContacts() adds the target itself when it is not.
    unsigned char s_ContactTargetListed = 0;
    // The CSimple id of the player ship's target, 0 without one.
    unsigned s_ContactTargetID = 0;
    // The player's position at the start of the rebuild.
    Vector s_ContactPlayerPos = {0.0f, 0.0f, 0.0f};
    // The 3DMathEngine the layout pass's cursor ray uses, acquired on first use.
    CI3DMathEngine* s_ContactListMath = nullptr;
    // The scroll position the rows were last laid out for. Only Draw() uses it.
    int s_ContactListLastScroll = NOT_LAID_OUT;

    // The icon mesh of each row kind (the two waypoint kinds share one mesh).
    char const* const CONTACT_ICON_PATHS[CONTACT_LIST_ICON_COUNT] = {
        "interface\\HUD\\HUD_contactship.3db",          // 0  ship
        "interface\\HUD\\HUD_contactplanet.3db",        // 1  planet
        "interface\\HUD\\HUD_contactstation.3db",       // 2  station
        "interface\\HUD\\HUD_contactwaypoint.3db",      // 3  best-path waypoint
        "interface\\HUD\\HUD_contactwaypoint.3db",      // 4  player waypoint
        "interface\\HUD\\HUD_contactbattleship.3db",    // 5
        "interface\\HUD\\HUD_contactjumpgate.3db",      // 6
        "interface\\HUD\\HUD_contacttradelane.3db",     // 7
        "interface\\HUD\\HUD_contactfrieghter.3db",     // 8
        "interface\\HUD\\HUD_contacttransport.3db",     // 9
        "interface\\HUD\\HUD_contactnomad.3db",         // 10
        "interface\\HUD\\HUD_contactloot.3db",          // 11
        "interface\\HUD\\HUD_contactweaponplat.3db",    // 12
        "interface\\HUD\\HUD_contactlootabledepot.3db", // 13
        "interface\\HUD\\HUD_contactotherplayers.3db",  // 14 another player
        "interface\\HUD\\HUD_contactgroup.3db",         // 15 a player of the own group
    };
    // The icon of a row whose object is on the comm list.
    char const* const CONTACT_CHAT_ICON_PATH = "interface\\HUD\\HUD_chat.3db";
    // The icon tooltip ids of each row kind.
    unsigned const CONTACT_TOOLTIP_IDS[CONTACT_LIST_ICON_COUNT] = {
        IDS_TIP_SHIP, IDS_PLANET, IDS_STATION, IDS_TIP_MISSION_WAYPOINT,
        IDS_TIP_PLAYER_WAYPOINT, IDS_TIP_BATTLESHIP, IDS_TIP_JUMP_GATE, IDS_TRADE_LANE_RING,
        IDS_TIP_FREIGHTER, IDS_TIP_TRANSPORT, IDS_TIP_NOMAD, IDS_TIP_LOOT,
        IDS_WEAPONS_PLATFORM, IDS_DEPOT, IDS_TIP_PLAYER, IDS_GROUP_MEMBER,
    };

    float const UNLIMITED_RANGE = 1.0e30f;
    float const NEAR_RANGE = 14000.0f;
    float const NEAR_RANGE_SQ = NEAR_RANGE * NEAR_RANGE;
    float const NAME_REFRESH_SECONDS = 30.0f;
    float const LABEL_WIDTH_SCALE = 125.0f;
    float const LABEL_WIDTH_FACTOR = 0.00125f;
    float const LABEL_SCALE = 0.16f;
    float const ROW_STEP = 0.018f;
    float const ROW_TOP = -0.00199999847f;
    float const RANGE_ROW_OFFSET = 0.0075f;
    float const NAME_ROW_OFFSET = 0.015f;
    float const ICON_ROW_TOP = 0.00100000016f;

    // CWatchable is a base of IObjRW; null stays null.
    CWatchable const* WatchableOf(IObjRW* obj)
    {
        return obj;
    }

    // The object's CObject through its IObjInspectImpl CBase. Null for a null object.
    CObject* InlineCObjectOf(IObjRW* rw)
    {
        if (rw == nullptr)
        {
            return nullptr;
        }
        IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(rw);
        CBase* const base = impl;
        return base->Cobject();
    }

    // The object as a CShip (CObject::CLASS_SHIP), else null.
    CShip const* AsShip(CObject const* object)
    {
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        {
            return nullptr;
        }
        return static_cast<CShip const*>(object);
    }

    // The object as a CSimple (CObject::CLASS_SIMPLE), else null.
    CSimple const* AsSimple(CObject const* object)
    {
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
        {
            return nullptr;
        }
        return static_cast<CSimple const*>(object);
    }

    // A CEqObj whose archetype has Nomad set.
    bool IsNomadEqObj(CObject const* object)
    {
        if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return false;
        }
        Archetype::CEqObjArchetype const* const arch = static_cast<Archetype::CEqObjArchetype const*>(object->GetArchetype());
        return arch != nullptr && arch->Nomad;
    }

    // CShip::GroupID, the player group id. There is no test of the ship pointer: a null ship
    // faults.
    unsigned ShipGroupID(CObject const* ship)
    {
        return static_cast<CShip const*>(ship)->GroupID;
    }

    // The player ship, or null for a non-ship.
    CObject const* PlayerShipForGroup(IObjRW* player)
    {
        CObject* const object = InlineCObjectOf(player);
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        {
            return nullptr;
        }
        return object;
    }

    // The same-group test every "other player" row makes: CONTACT_GROUP_MEMBER when ship is in
    // a group (GroupID != 0) and the player ship's group is the same, CONTACT_OTHER_PLAYER
    // otherwise.
    int OtherPlayerKind(CObject const* ship)
    {
        unsigned const group = ShipGroupID(ship);
        if (group != 0)
        {
            IObjRW* const player = GetPlayerObjRW();
            if (player != nullptr && ShipGroupID(PlayerShipForGroup(player)) == group)
            {
                return CONTACT_GROUP_MEMBER;
            }
        }
        return CONTACT_OTHER_PLAYER;
    }

    bool IsShortNameShown(unsigned shortName)
    {
        return shortName != 0 && shortName != 0xffffffff && shortName != IDS_SHORT_NAME_BLANK &&
               shortName != IDS_SHORT_NAME_BLANK_2;
    }

    // GetIDsStringWWithRawFallback() into buf; a zero result leaves an empty string.
    void IDsInto(unsigned ids, wchar_t* buf, int chars)
    {
        if (GetIDsStringWWithRawFallback(ids, buf, chars) == 0)
        {
            buf[0] = 0;
        }
    }

    // entry stands for the object targetID, or for the waypoint the HUD waypoint sits on;
    // byObject also accepts a waypoint whose record names targetID.
    // Retail: 0x004d4120
    bool IsEntryTarget(HUDContactEntry const* entry, unsigned targetID, bool byObject)
    {
        if (entry->Object() != nullptr && entry->ID == targetID)
        {
            return true;
        }
        if (entry->Kind == CONTACT_PLAYER_WAYPOINT)
        {
            int const index = entry->Index;
            if (index >= GetPlayerWaypointCount())
            {
                return false;
            }
            PlayerWaypointRecord* const record = GetPlayerWaypoint(index);
            if (CHUD_Waypoint::GetInstance()->IsWaypointAt(&record->Pos))
            {
                return true;
            }
            return byObject && record->ObjectID != 0 && record->ObjectID == targetID;
        }
        if (entry->Kind != CONTACT_BEST_PATH_WAYPOINT)
            return false;

        int const index = entry->Index;
        if (index >= BestPathGetWaypointCount())
        {
            return false;
        }
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        Vector pos;
        unsigned system = 0;
        if (waypoint->ResolvePosition(&pos, &system) &&
            CHUD_Waypoint::GetInstance()->IsWaypointAt(&pos))
        {
            return true;
        }
        // The object is resolved before byObject is looked at.
        IObjRW* const object = waypoint->ResolveObject();
        return byObject && object != nullptr && object->GetID() == targetID;
    }

    // A client object that belongs in the large-solar vector: CObject radius above
    // g_LargeSolarRadius (200; NaN is false) and OBJ_TRADELANE_RING clear.
    // Retail: 0x00540990
    bool IsLargeSolarCandidate(CClientGameobj* gameobj)
    {
        if (!(gameobj->Cobject()->GetRadius() > g_LargeSolarRadius))
        {
            return false;
        }
        unsigned type = 0;
        gameobj->GetType(type);
        return (type & OBJ_TRADELANE_RING) == 0;
    }

    // The label both name paths of the layout pass build: the client object's FontString
    // flagged, given font, scaled, name cut from the end until its measured width is at most
    // surface width * 125 * 0.00125, then set.
    FontString* ApplyRowLabel(CClientGameobj* gameobj, IFont* font, wchar_t* name)
    {
        gameobj->SetHUDLabelValid(true);
        FontString* const label = gameobj->GetHUDLabel();
        label->SetFont(font);
        label->SetScale(LABEL_SCALE, -1.0f);
        IFont* const measure = label->FontIface;
        int size[2] = {0, 0};
        measure->MeasureString(size, name, -1);
        // Decomp-only Hor+: the list is interface, sized by height; its limit follows the width
        // of a 4:3 surface of this height (the original uses the surface width).
        float const limit = (float)(
            WidescreenEquivalentSurfaceWidth() * LABEL_WIDTH_SCALE * LABEL_WIDTH_FACTOR);
        // The width is read as unsigned; the loop leaves once it is not above the limit or the
        // compare is unordered.
        while ((double)(unsigned)size[0] > limit)
        {
            int const last = (int)wcslen(name) - 1;
            if (last <= 0)
            {
                break;
            }
            name[last] = 0;
            measure->MeasureString(size, name, last);
        }
        label->SetText(name);
        return label;
    }
} // namespace

// The swap Draw() makes around CWinControl::Draw(): every row with a label lends it to its name
// text, the second pass puts the text's own FontString back.
void CHUD_ContactList::SwapRowLabels()
{
    for (int row = 0; row < CONTACT_LIST_ROWS; ++row)
    {
        FontString* const label = m_RowLabels[row];
        if (label == nullptr)
        {
            continue;
        }
        CNNTextControl* const text = m_NameTexts[row];
        m_RowLabels[row] = text->GetFontString();
        text->SetFontString(label);
    }
}

// -------------------------------------------------------------------------------------------
// HUDContactEntry
// -------------------------------------------------------------------------------------------

// Compute the row's sort distance and remember whether it represents the current target.
// Object waypoints truncate the centre distance before subtracting the radius.
// Retail: 0x004cf030
HUDContactEntry::HUDContactEntry(int kind, IObjRW* obj, float distance, unsigned id,
                                   int index)
    : Kind(kind)
    , Distance(distance)
    , ID(id)
    , Index(index)
    , WatchListed(0)
{
    // The watcher takes obj.
    Watcher.Set(WatchableOf(obj));

    IObjRW* const watched = Object();
    if (watched != nullptr)
    {
        ID = watched->GetID();
        if (s_ContactTargetID == ID)
        {
            s_ContactTargetListed = 1;
        }
        // Not the player -- distance from the player to the surface of the physical sphere,
        // z / y / x squared in that order, clamped at 0.
        if (watched != GetPlayerObjRW())
        {
            Vector center;
            float const radius = watched->Cobject()->GetPhysicalRadiusR(center);
            double const dx = (double)center.x - s_ContactPlayerPos.x;
            double const dy = (double)center.y - s_ContactPlayerPos.y;
            double const dz = (double)center.z - s_ContactPlayerPos.z;
            Distance = (float)(sqrt(dz * dz + dy * dy + dx * dx) - radius);
            if (Distance < 0.0f)
            {
                Distance = 0.0f;
            }
        }
    }
    else if (Kind == CONTACT_PLAYER_WAYPOINT)
    {
        // A player waypoint.
        if (Index >= GetPlayerWaypointCount())
        {
            Distance = 0.0f;
        }
        else
        {
            PlayerWaypointRecord* const record = GetPlayerWaypoint(Index);
            double const dx = (double)record->Pos.x - s_ContactPlayerPos.x;
            double const dy = (double)record->Pos.y - s_ContactPlayerPos.y;
            double const dz = (double)record->Pos.z - s_ContactPlayerPos.z;
            Distance = (float)sqrt(dz * dz + dy * dy + dx * dx);
            if (record->ObjectID != 0)
            {
                // On an object -- the distance truncated and the object's physical radius taken
                // off.
                CClientGameobj* const gameobj = ClientObjDB_FindObject(record->ObjectID, 0);
                if (gameobj != nullptr)
                {
                    Distance = (float)(int)Distance;
                    Vector center;
                    float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                    Distance = (float)((double)Distance - radius);
                }
            }
        }
        if (s_ContactTargetListed == 0 && IsEntryTarget(this, s_ContactTargetID, true))
        {
            s_ContactTargetListed = 1;
        }
    }
    else if (Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        // A best-path waypoint; the latch first.
        if (s_ContactTargetListed == 0 && IsEntryTarget(this, s_ContactTargetID, true))
        {
            s_ContactTargetListed = 1;
        }
        if (Index >= BestPathGetWaypointCount())
        {
            Distance = 0.0f;
        }
        else
        {
            BestPathWaypoint* const waypoint = BestPathGetWaypoint(Index);
            Vector pos;
            unsigned system = 0;
            // No position, or not in the player's system -- 0, and the final clamp is skipped.
            if (!waypoint->ResolvePosition(&pos, &system))
            {
                Distance = 0.0f;
                return;
            }
            if (system != Universe::GetSystem(GetPlayerStarSystemID())->GetID())
            {
                Distance = 0.0f;
                return;
            }
            // The differences are stored as floats; z is multiplied by its unrounded self,
            // y and x are squared as floats.
            double const dx = (double)pos.x - s_ContactPlayerPos.x;
            double const dy = (double)pos.y - s_ContactPlayerPos.y;
            double const dz = (double)pos.z - s_ContactPlayerPos.z;
            float const dxF = (float)dx;
            float const dyF = (float)dy;
            float const dzF = (float)dz;
            Distance = (float)sqrt(dz * dzF + (double)dyF * dyF +
                                               (double)dxF * dxF);
            IObjRW* const resolved = waypoint->ResolveObject();
            if (resolved != nullptr)
            {
                Distance = (float)(int)Distance;
                Vector center;
                float const radius = resolved->Cobject()->GetPhysicalRadiusR(center);
                Distance = (float)((double)Distance - radius);
            }
        }
    }

    // Only an ordered "below zero" is clamped (NaN stays).
    if (Distance < 0.0f)
    {
        Distance = 0.0f;
    }
}

// Retail: 0x004d49b0
HUDContactEntry::HUDContactEntry(HUDContactEntry const& other)
    : Kind(other.Kind)
    , Distance(other.Distance)
    , ID(other.ID)
    , Index(other.Index)
    , WatchListed(other.WatchListed)
{
    // A fresh watcher on what the other one watches.
    Watcher.Set(other.Watcher.Target());
}

IObjRW* HUDContactEntry::Object() const
{
    return WatchedObject(Watcher);
}

// -------------------------------------------------------------------------------------------
// CHUD_ContactList
// -------------------------------------------------------------------------------------------

// Retail: 0x004cf390
CHUD_ContactList::CHUD_ContactList(INIReader& /*reader*/)
{
    // Create(nullptr, nullptr) is a direct (non-virtual) call. m_RowLabels is not written here
    // (Draw() zeroes it before any read).
    CHUDItem::m_Name = "ContactList";
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_ContactList");
    ClassName = "HUD_ContactList";

    m_ScrollPos = 0;
    m_RebuildTimer = s_RebuildSeconds;
    m_FilterMode = s_InitialFilter;
    m_Dirty = 0;
    m_LastPanelMode = NO_PANEL_MODE;
    m_Scanner = nullptr;

    // The player ship's scanner. A player that is not a ship gives a null ship, which faults
    // here.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        CShip const* const ship = AsShip(player->Cobject());
        m_Scanner = const_cast<CEquip*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    }

    m_HUDSmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");
    m_NameRefreshTimer = 0.0f;
    g_HUDContactListRefreshRequested = 0;
}

// Retail: 0x004cf5d0
CHUD_ContactList::~CHUD_ContactList()
{
    // Only the member and base destructors.
}

// Retail: 0x004cf6a0
bool CHUD_ContactList::Create(CWin3D* newParent, void* data)
{
    // Preload the 16 icon meshes into the Win3D model cache; the result is not looked at.
    for (int index = 0; index < CONTACT_LIST_ICON_COUNT; ++index)
        Win3DModelCachePreload(CONTACT_ICON_PATHS[index], nullptr);

    // The formation-list title, hidden.
    Vector const titlePos = {-0.189f, 0.043f, 0.0f};
    m_FormationTitle = CreateTextControl("FormationTitle", "PageHeader", &titlePos, nullptr, 0.269f,
                                         0.015f, 1.7f, IDS_FORMATION, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    m_FormationTitle->HideAndDeactivate();

    for (int index = 0; index < CONTACT_LIST_ROWS; ++index)
    {
        char controlName[0x100];
        _snprintf(controlName, sizeof(controlName), "ContactListRangeText%d", index);
        // The row's top stays unrounded for the range text and is rounded to float for the
        // name text.
        double const rowTop = (double)ROW_TOP -
                              (double)index * (double)ROW_STEP;
        float const rowTopF = (float)rowTop;
        Vector const rangePos = {-0.126f, (float)(rowTop + RANGE_ROW_OFFSET), 0.0f};
        m_RangeTexts[index] = CreateTextControl(controlName, "HudSmall", &rangePos, nullptr, 0.043f,
                                                0.015f, 0.9f, NO_TEXT, FONT_ALIGN_CENTER,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_RangeTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);

        _snprintf(controlName, sizeof(controlName), "ContactListNameText%d", index);
        Vector const namePos = {-0.107f,
                                (float)((double)rowTopF + NAME_ROW_OFFSET),
                                0.0f};
        m_NameTexts[index] = CreateTextControl(controlName, "HudSmall", &namePos, nullptr,
                                               LABEL_SCALE, ROW_STEP, 0.9f, NO_TEXT,
                                               FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_NameTexts[index]->SetHomeOffset(namePos);
        m_NameTexts[index]->SetProperty(TEXT_PROP_CLICKABLE, 1, 0);
        m_NameTexts[index]->SetMaxLines(1);
    }

    Vector const iconHalf = {0.006f, 0.006f, 0.0f};
    for (int index = 0; index < CONTACT_LIST_ROWS; ++index)
    {
        char controlName[0x100];
        _snprintf(controlName, sizeof(controlName), "ContactListIcon%d", index);
        Vector const iconPos = {
            -0.17f,
            (float)((double)ICON_ROW_TOP -
                               (double)index * (double)ROW_STEP),
            0.0f};
        m_Icons[index] = CreateButtonControl(BUTTON_FLAG_ACTION, controlName,
                                             "Interface\\hud\\HUD_contactwaypoint.3db", nullptr,
                                             "ui_select_item", nullptr, &iconPos, nullptr,
                                             &iconHalf, IDS_BLANK, NO_TOOL_TIP, NO_COMMAND);
    }

    Vector const filterHalf = {0.014f, 0.014f, 0.0f};
    Vector const importantPos = {-0.128f, 0.024f, 0.0f};
    m_ImportantButton = CreateButtonControl(
        BUTTON_FLAG_ACTION, "ImportantFilterButton", "interface\\HUD\\HUD_contactimportant.3db",
        nullptr, "ui_filter_select", nullptr, &importantPos, nullptr, &filterHalf,
        IDS_TIP_IMPORTANT, NO_TOOL_TIP, NO_COMMAND);
    Vector const shipsPos = {-0.094f, 0.024f, 0.0f};
    m_ShipsButton = CreateButtonControl(BUTTON_FLAG_ACTION, "ShipsFilterButton",
                                        "interface\\HUD\\HUD_contactship.3db", nullptr,
                                        "ui_filter_select", nullptr, &shipsPos, nullptr,
                                        &filterHalf, IDS_TIP_SHIPS, NO_TOOL_TIP, NO_COMMAND);
    Vector const solarPos = {-0.06f, 0.024f, 0.0f};
    m_SolarButton = CreateButtonControl(BUTTON_FLAG_ACTION, "SolarFilterButton",
                                        "interface\\HUD\\HUD_contactstation.3db", nullptr,
                                        "ui_filter_select", nullptr, &solarPos, nullptr,
                                        &filterHalf, IDS_TIP_SOLARS, NO_TOOL_TIP, NO_COMMAND);
    Vector const lootPos = {-0.026f, 0.024f, 0.0f};
    m_LootButton = CreateButtonControl(BUTTON_FLAG_ACTION, "LootFilterButton",
                                       "interface\\HUD\\HUD_contactloot.3db", nullptr,
                                       "ui_filter_select", nullptr, &lootPos, nullptr, &filterHalf,
                                       IDS_TIP_LOOT, NO_TOOL_TIP, NO_COMMAND);
    Vector const allPos = {0.008f, 0.024f, 0.0f};
    m_AllButton = CreateButtonControl(BUTTON_FLAG_ACTION, "AllFilterButton",
                                      "interface\\HUD\\HUD_contactall.3db", nullptr,
                                      "ui_filter_select", nullptr, &allPos, nullptr, &filterHalf,
                                      IDS_TIP_ALL, NO_TOOL_TIP, NO_COMMAND);

    // The "all" button is hidden in single player.
    m_AllButton->SetProperty(WIN_PROP_HIDE, SinglePlayer() ? 1u : 0u, 0);

    // The scroll bar (range 0..5, page 8, vertical).
    Vector const scrollPos3 = {-0.267f, -0.234f, -1.0f};
    m_Scroll = CreateUIScroll("ContactListScroll", &scrollPos3, 0.016f, 0.118f, 0, 5, CONTACT_LIST_ROWS,
                              WIN_VERTICAL);

    SetOffset(-0.323f, -0.241f, -1.0f);
    SetPosition(&Placement.translation);
    SetHiddenWithChildren(true);

    // Previous / next contact.
    RegisterEvent(USER_NEXT_TARGET);
    RegisterEvent(USER_PREV_TARGET);

    for (int kind = 0; kind < CONTACT_LIST_ICON_COUNT; ++kind)
    {
        m_Tiles[kind] = FindButtonMontageTile(std::string(CONTACT_ICON_PATHS[kind]));
    }
    m_ChatTile = FindButtonMontageTile(std::string(CONTACT_CHAT_ICON_PATH));

    return CWin3D::Create(newParent, data);
}

// Switch between the formation title and filter buttons. A mode change forces a rebuild.
// Retail: 0x004d0170
void CHUD_ContactList::Render(CSpaceCamera* /*camera*/, float /*deltaSeconds*/)
{
    int const mode = g_HUDTargetPanel->GetMode(false);
    if (mode != TARGET_PANEL_CONTACT_LIST && mode != TARGET_PANEL_FORMATION)
    {
        m_LastPanelMode = NO_PANEL_MODE;
        HideAndDeactivate();
        return;
    }
    ShowAndActivate();
    if (mode == m_LastPanelMode)
    {
        return;
    }
    m_LastPanelMode = mode;
    m_Dirty = 1;
    if (mode == TARGET_PANEL_FORMATION)
    {
        // The formation list -- no filter buttons, the title shown.
        m_ImportantButton->HideAndDeactivate();
        m_ShipsButton->HideAndDeactivate();
        m_SolarButton->HideAndDeactivate();
        m_AllButton->HideAndDeactivate();
        m_LootButton->HideAndDeactivate();
        m_FormationTitle->ShowAndActivate();
        return;
    }
    m_ImportantButton->ShowAndActivate();
    m_ShipsButton->ShowAndActivate();
    m_SolarButton->ShowAndActivate();
    m_LootButton->ShowAndActivate();
    m_AllButton->ShowAndActivate();
    m_FormationTitle->HideAndDeactivate();
}

// Retail: 0x004d3db0
void CHUD_ContactList::Update()
{
    if (!HUDIsMousePickBlocked())
    {
        CWin3D::Update();
    }
}

// Retail: 0x004d3dd0
void CHUD_ContactList::UpdateInactive()
{
    int const mode = g_HUDTargetPanel->GetMode(false);
    if ((mode == TARGET_PANEL_CONTACT_LIST || mode == TARGET_PANEL_FORMATION) && GetClientMouseCursorDrawFlag() != 0 &&
        GetPlayerObjRW() != nullptr && !IsLetterboxVisible())
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

// Row clicks select the scrolled entry. Double clicks also choose the panel view
// and bypass the normal mouse-pick check.
// Retail: 0x004cfdf0
intptr_t CHUD_ContactList::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    // Nothing goes on to CWinControl's handler.
    if (msg == WIN_NOTIFY_CLICK)
    {
        // A click -- a filter button, or a row.
        if (HUDIsMousePickBlocked())
        {
            return 0;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_ImportantButton))
        {
            m_FilterMode = CONTACT_FILTER_IMPORTANT;
            m_Dirty = 1;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_ShipsButton))
        {
            m_FilterMode = CONTACT_FILTER_SHIPS;
            m_Dirty = 1;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_SolarButton))
        {
            m_FilterMode = CONTACT_FILTER_SOLARS;
            m_Dirty = 1;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_AllButton))
        {
            m_FilterMode = CONTACT_FILTER_ALL;
            m_Dirty = 1;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_LootButton))
        {
            m_FilterMode = CONTACT_FILTER_LOOT;
            m_Dirty = 1;
            return 1;
        }
        for (int row = 0; row < CONTACT_LIST_ROWS; ++row)
        {
            if (param2 == reinterpret_cast<uintptr_t>(m_Icons[row]) ||
                param2 == reinterpret_cast<uintptr_t>(m_RangeTexts[row]) ||
                param2 == reinterpret_cast<uintptr_t>(m_NameTexts[row]))
            {
                SelectEntry((int)m_ScrollPos + row);
                PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
                return 1;
            }
        }
        return 0;
    }
    if (msg == WIN_NOTIFY_DOUBLE_CLICK)
    {
        // A double click on a row -- select it and open the target view (with [TargetPanel]
        // always_show_wireframe the contact list stays). No pick test here.
        for (int row = 0; row < CONTACT_LIST_ROWS; ++row)
        {
            if (param2 != reinterpret_cast<uintptr_t>(m_Icons[row]) &&
                param2 != reinterpret_cast<uintptr_t>(m_RangeTexts[row]) &&
                param2 != reinterpret_cast<uintptr_t>(m_NameTexts[row]))
                continue;

            SelectEntry((int)m_ScrollPos + row);
            g_HUDTargetPanel->SetMode(g_TargetPanelAlwaysWireframe ? TARGET_PANEL_CONTACT_LIST
                                                                   : TARGET_PANEL_TARGET);
            PlayOrRewindUISoundSlot(UI_SOUND_SELECT_ITEM);
            return 1;
        }
        return 0;
    }
    if (msg == WIN_NOTIFY_SCROLL_VALUE)
    {
        if (!HUDIsMousePickBlocked() && param2 == reinterpret_cast<uintptr_t>(m_Scroll))
        {
            m_ScrollPos = (unsigned)param3;
        }
        return 0;
    }
    return 0;
}

// Resolve waypoint rows through their source lists. Other rows target the stored object ID.
// Retail: 0x004cffa0
void CHUD_ContactList::SelectEntry(int index)
{
    int const count = (int)m_Contacts.size();
    if (count <= 0 || index >= count)
    {
        return;
    }
    std::list<HUDContactEntry>::iterator it = m_Contacts.begin();
    while (index != 0)
    {
        ++it;
        --index;
        if (it == m_Contacts.end())
        {
            return;
        }
    }
    HUDContactEntry& entry = *it;
    if (entry.Kind == CONTACT_PLAYER_WAYPOINT)
    {
        CHUD_Waypoint::SelectPlayerWaypoint(entry.Index);
        return;
    }
    if (entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        CHUD_Waypoint::SelectBestPath(entry.Index);
        return;
    }
    // Target the object, unless it is the player.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && player->GetID() == entry.ID)
    {
        return;
    }
    SpaceSendSetTarget(entry.ID, SUBOBJ_ID_NONE);
}

// Cycle from the current target, wrapping past the player's own row. Both directions
// start at the first row when the target is missing.
// Retail: 0x004d3e30
bool CHUD_ContactList::OnEvent(unsigned msgID)
{
    if (HUDIsMousePickBlocked())
    {
        return false;
    }
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr || static_cast<CClientGameobj*>(player)->GetManagerKind() != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CShip const* const ship = AsShip(InlineCObjectOf(player));
    if (ship == nullptr)
    {
        return false;
    }
    int const count = (int)m_Contacts.size();
    if (count == 0)
    {
        return false;
    }

    // The row the player's target is on.
    IObjRW* const target = ship->GetTarget();
    if (target != nullptr)
    {
        unsigned const targetID = target->GetID();
        int found = 0;
        std::list<HUDContactEntry>::iterator it = m_Contacts.begin();
        for (; it != m_Contacts.end(); ++it, ++found)
        {
            if (IsEntryTarget(&*it, targetID, true))
            {
                break;
            }
        }
        if (it != m_Contacts.end())
        {
            if (msgID == USER_PREV_TARGET)
            {
                // The previous row, wrapping; a row that is the player is stepped over once
                // more.
                int row = found - 1;
                if (row < 0)
                {
                    row = count - 1;
                }
                std::list<HUDContactEntry>::iterator walk = m_Contacts.begin();
                for (int step = row; step != 0 && walk != m_Contacts.end(); --step)
                {
                    ++walk;
                }
                if (walk->ID == player->GetID())
                {
                    --row;
                    if (row < 0)
                    {
                        row = count - 1;
                    }
                }
                SelectEntry(row);
                return true;
            }
            if (msgID != USER_NEXT_TARGET)
                return false;

            // The next row, the same way.
            int row = found + 1;
            if (row >= count)
            {
                row = 0;
            }
            std::list<HUDContactEntry>::iterator walk = m_Contacts.begin();
            for (int step = row; step != 0 && walk != m_Contacts.end(); --step)
            {
                ++walk;
            }
            if (walk->ID == player->GetID())
            {
                ++row;
                if (row >= count)
                {
                    row = 0;
                }
            }
            SelectEntry(row);
            return true;
        }
    }

    // No target, or not listed -- the first row.
    SelectEntry(0);
    return true;
}

// Choose the icon for a watched or otherwise unlisted object. The first matching type wins.
// Retail: 0x004d3fd0
int CHUD_ContactList::ClassifyContact(CSimple const* object)
{
    if (object == nullptr)
    {
        return CONTACT_NONE;
    }
    unsigned const typeBits = object->GetType();
    if (IsObjectClass(object, CObject::CLASS_SHIP))
    {
        CShip const* const ship = static_cast<CShip const*>(object);
        if (ship->IsPlayer())
        {
            return OtherPlayerKind(ship);
        }
        if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
        {
            return CONTACT_FREIGHTER;
        }
        if (IsNomadEqObj(object))
        {
            return CONTACT_NOMAD;
        }
        if ((typeBits & OBJ_TRANSPORT) != 0)
        {
            return CONTACT_TRANSPORT;
        }
        return (typeBits & OBJ_CAPITAL) != 0 ? CONTACT_BATTLESHIP : CONTACT_SHIP;
    }
    if ((typeBits & OBJ_TRADELANE_RING) != 0)
    {
        return CONTACT_TRADE_LANE;
    }
    if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
    {
        return CONTACT_PLANET;
    }
    if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
    {
        return CONTACT_JUMP_GATE;
    }
    if ((typeBits & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
    {
        return CONTACT_STATION;
    }
    if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
    {
        return CONTACT_WEAPON_PLATFORM;
    }
    if ((typeBits & OBJ_DESTROYABLE_DEPOT) != 0)
    {
        return CONTACT_LOOTABLE_DEPOT;
    }
    return (typeBits & OBJ_LOOT) != 0 ? CONTACT_LOOT : CONTACT_NONE;
}

// Retail: 0x004d0250
void CHUD_ContactList::AddShipEntry(CShip const* ship, CClientGameobj* gameobj)
{
    unsigned const typeBits = ship->GetType();
    if (gameobj == nullptr)
    {
        return;
    }
    int kind = CONTACT_SHIP;
    if (ship->IsPlayer())
    {
        kind = OtherPlayerKind(ship);
    }
    else if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
    {
        kind = CONTACT_FREIGHTER;
    }
    else if (IsNomadEqObj(ship))
    {
        kind = CONTACT_NOMAD;
    }
    else if ((typeBits & OBJ_TRANSPORT) != 0)
    {
        kind = CONTACT_TRANSPORT;
    }
    else if ((typeBits & OBJ_CAPITAL) != 0)
    {
        kind = CONTACT_BATTLESHIP;
    }
    m_Contacts.push_back(HUDContactEntry(kind, gameobj, 0.0f, 0, 0));
}

// Merge filtered contacts with the watch list and any missing target. Preserve formation
// order and sort other lists by distance.
// Retail: 0x004d0490
void CHUD_ContactList::RebuildContacts()
{
    if (ShouldSkipLocalServerTick())
    {
        return;
    }
    m_Contacts.clear();

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    CShip const* const playerShip = AsShip(InlineCObjectOf(player));
    if (playerShip == nullptr)
    {
        return;
    }

    s_ContactPlayerPos = player->GetPosition();
    Vector const playerPos = s_ContactPlayerPos;
    s_ContactTargetID = 0;
    s_ContactTargetListed = 0;
    unsigned excludeID = 0;

    // With the "important" / "all" filter, the target's id and the id of the first best-path
    // point's object (which is left out of the list).
    if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
    {
        IObjRW* const target = playerShip->GetTarget();
        if (target != nullptr)
        {
            CSimple const* const targetSimple = AsSimple(target->Cobject());
            s_ContactTargetID = targetSimple->GetID();    // no test of the narrowing
        }
        if (BestPathGetWaypointCount() > 0)
        {
            BestPathWaypoint* const first = BestPathGetWaypoint(0);
            if (first != nullptr)
            {
                IObjRW* const resolved = first->ResolveObject();
                if (resolved != nullptr)
                {
                    excludeID = resolved->GetID();
                }
            }
        }
    }

    // The scanner's range; under g_DefaultRadarRange it limits the search.
    float range = g_DefaultRadarRange;
    if (m_Scanner != nullptr)
    {
        range = static_cast<CEScanner const*>(m_Scanner)->GetRadarRange();
    }
    bool limited = false;
    float rangeLimit = UNLIMITED_RANGE;
    if (range < g_DefaultRadarRange)                  // ordered compare
    {
        rangeLimit = range;
        limited = true;
    }
    float const rangeSq = (float)((double)range * range);

    int const panelMode = g_HUDTargetPanel->GetMode(false);
    if (panelMode == TARGET_PANEL_FORMATION)
    {
        AddFormationContacts(playerShip);
    }
    else
    {
        AddShipContacts(player, playerPos, rangeSq, excludeID);

        AddLootContacts(playerPos, limited, rangeLimit, excludeID);

        AddSolarContacts(playerPos, limited, rangeLimit, excludeID);

        AddWaypointContacts();
    }

    AddWatchListContacts(excludeID);

    // The player's target when nothing above listed it.
    if (g_HUDTargetPanel->GetMode(false) != TARGET_PANEL_FORMATION &&
        (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL))
    {
        IObjRW* const target = playerShip->GetTarget();
        if (target != nullptr && s_ContactTargetListed == 0)
        {
            CSimple const* const simple = AsSimple(target->Cobject());
            int const kind = ClassifyContact(simple);
            if (kind >= 0)
            {
                CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->GetID(), 0);
                if (gameobj != nullptr)
                {
                    m_Contacts.push_back(HUDContactEntry(kind, gameobj, 0.0f, 0, 0));
                }
            }
        }
    }

    // Outside the formation list, nearest first. std::list::sort is stable.
    if (g_HUDTargetPanel->GetMode(false) != TARGET_PANEL_FORMATION)
    {
        m_Contacts.sort([](HUDContactEntry const& left, HUDContactEntry const& right)
                      { return left.Distance < right.Distance; });
    }
}

// Use the leader and follower slots in single player, and group order in multiplayer.
void CHUD_ContactList::AddFormationContacts(CShip const* playerShip)
{
    // The formation list.
    if (SinglePlayer())
    {
        // The ship's formation leader, then the leader's followers.
        IObjRW* const leader =
            WatchedObject(playerShip->GetFormationLeader());
        if (leader != nullptr)
        {
            CShip const* const leaderShip = AsShip(leader->Cobject());
            if (leaderShip != nullptr)
            {
                AddShipEntry(leaderShip, ClientObjDB_FindObject(leader->GetID(), (int)ClientGameobjKind::SHIP));
                int const followerCount = (int)leaderShip->GetFormationFollowerSlots().size();
                for (int follower = 0; follower < followerCount; ++follower)
                {
                    // The watchers of the follower array.
                    IObjRW* const followerRw = leaderShip->GetFormationFollowerSlots()[follower].Get();
                    if (followerRw == nullptr)
                    {
                        continue;
                    }
                    CClientGameobj* const gameobj =
                        ClientObjDB_FindObject(followerRw->GetID(), (int)ClientGameobjKind::SHIP);
                    if (gameobj == nullptr)
                    {
                        continue;
                    }
                    CShip const* const followerShip = AsShip(gameobj->Cobject());
                    if (followerShip != nullptr)
                    {
                        AddShipEntry(followerShip, gameobj);
                    }
                }
            }
        }
    }
    else
    {
        // Multiplayer: the group member ids. Without a formation leader the list is shown only
        // when the player heads the group.
        int const memberCount = (int)GetFormationMemberCount();
        bool show = true;
        if (WatchedObject(playerShip->GetFormationLeader()) ==
            nullptr)
        {
            show = memberCount != 0 && GetFormationMemberID(0) == playerShip->GetID();
        }
        if (show)
        {
            for (int member = 0; member < memberCount; ++member)
            {
                unsigned const memberID = GetFormationMemberID((unsigned)member);
                if (memberID == 0)
                {
                    continue;
                }
                CClientGameobj* const gameobj = ClientObjDB_FindObject(memberID, (int)ClientGameobjKind::SHIP);
                if (gameobj == nullptr)
                {
                    continue;
                }
                CShip const* const memberShip = AsShip(gameobj->Cobject());
                if (memberShip != nullptr)
                {
                    AddShipEntry(memberShip, gameobj);
                }
            }
        }
    }
}

// NPC ships need a faction and must be in scanner range. Other players can appear beyond it.
void CHUD_ContactList::AddShipContacts(IObjRW* player, Vector const& playerPos, float rangeSq, unsigned excludeID)
{
    // Ships (filters important, ships, all).
    if ((m_FilterMode == CONTACT_FILTER_IMPORTANT && s_ImportantShowsShips) ||
        m_FilterMode == CONTACT_FILTER_SHIPS || m_FilterMode == CONTACT_FILTER_ALL)
    {
        int const shipKind = (int)ClientGameobjKind::SHIP;
        for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&shipKind); gameobj != nullptr;
             gameobj = gameobj->GetListNext())
        {
            CShip const* const ship = AsShip(gameobj->Cobject());
            if (ship == nullptr)
            {
                continue;
            }
            // Only a cloak factor at or above 1 (ordered) is skipped.
            if (ship->GetCloakPercentage() >= 1.0f)
            {
                continue;
            }
            if (ship->GetID() == excludeID)
            {
                continue;
            }
            // Within scanner range (float differences, y, z, x squared), or else another
            // player's ship at any range.
            float const dx = (float)((double)ship->GetPosition().x - playerPos.x);
            float const dy = (float)((double)ship->GetPosition().y - playerPos.y);
            float const dz = (float)((double)ship->GetPosition().z - playerPos.z);
            IObjRW* const gameobjRw = gameobj;
            bool inRange = false;
            if (gameobjRw != player)
            {
                double const distSq = (double)dy * dy + (double)dz * dz +
                                      (double)dx * dx;
                inRange = distSq < rangeSq;
            }
            if (!inRange && (!ship->IsPlayer() || gameobjRw == player))
            {
                continue;
            }

            int const attitude = gameobj->GetCachedAttitude();
            if (!ship->IsPlayer())
            {
                // An NPC needs a faction.
                int const vibe = (int)ship->GetVibe();
                unsigned group = 0;
                if (Reputation::Vibe::GetAffiliation(vibe, group, false) != 0 ||
                    group == NO_AFFILIATION)
                {
                    continue;
                }
            }
            unsigned const typeBits = ship->GetType();
            if (ship->IsPlayer())
            {
                // Other players show under Important, Ships and All.
                bool const playersShown =
                    m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL ||
                    m_FilterMode == CONTACT_FILTER_SHIPS;
                if (!playersShown)
                {
                    continue;
                }
                m_Contacts.push_back(HUDContactEntry(OtherPlayerKind(ship), gameobjRw, 0.0f, 0, 0));
                continue;
            }
            int kind = CONTACT_SHIP;
            if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
            {
                kind = CONTACT_FREIGHTER;
            }
            else if ((typeBits & OBJ_TRANSPORT) != 0)
            {
                kind = CONTACT_TRANSPORT;
            }
            else if ((typeBits & OBJ_CAPITAL) != 0)
            {
                kind = CONTACT_BATTLESHIP;
            }
            else if (IsNomadEqObj(ship))
            {
                kind = CONTACT_NOMAD;
            }
            // A hostile always (a freighter or a fighter only while its key allows it), any
            // other attitude with the "ships" or "all" filter.
            bool hostileShown = attitude == ATTITUDE_HOSTILE;
            if (kind == CONTACT_FREIGHTER && !s_ImportantShowsHostileFreighters)
            {
                hostileShown = false;
            }
            if (kind == CONTACT_SHIP && !s_ImportantShowsHostileFighters)
            {
                hostileShown = false;
            }
            if (hostileShown || m_FilterMode == CONTACT_FILTER_SHIPS || m_FilterMode == CONTACT_FILTER_ALL)
            {
                m_Contacts.push_back(HUDContactEntry(kind, gameobjRw, 0.0f, 0, 0));
            }
        }
    }
}

// Limited scanners measure to the surface. Otherwise use the loot position and a 14 km limit.
void CHUD_ContactList::AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID)
{
    // Loot (filters loot, all).
    if (m_FilterMode == CONTACT_FILTER_LOOT || m_FilterMode == CONTACT_FILTER_ALL)
    {
        int const lootKind = (int)ClientGameobjKind::LOOT;
        for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&lootKind); gameobj != nullptr;
             gameobj = gameobj->GetListNext())
        {
            if (gameobj->GetID() == excludeID)
            {
                continue;
            }
            if (limited)
            {
                // |distance to the physical sphere| against the scanner range (x, y, z).
                Vector center;
                float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                float const dx = (float)((double)center.x - playerPos.x);
                float const dy = (float)((double)center.y - playerPos.y);
                float const dz = (float)((double)center.z - playerPos.z);
                double const gap = fabs(sqrt((double)dx * dx + (double)dy * dy +
                                             (double)dz * dz) - radius);
                if (gap > rangeLimit)
                {
                    continue;
                }
            }
            else
            {
                Vector const& pos = gameobj->GetPosition();
                float const dx = (float)((double)pos.x - playerPos.x);
                float const dy = (float)((double)pos.y - playerPos.y);
                float const dz = (float)((double)pos.z - playerPos.z);
                double const distSq = (double)dx * dx + (double)dy * dy +
                                      (double)dz * dz;
                if (distSq > NEAR_RANGE_SQ)
                {
                    continue;
                }
            }
            m_Contacts.push_back(HUDContactEntry(CONTACT_LOOT, gameobj, 0.0f, 0, 0));
        }
    }
}

// Check large solars separately from the spatial query. The two passes differ in
// distance precision and in which filters include depots.
void CHUD_ContactList::AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID)
{
    // Solars and everything else near (every filter but "ships").
    if ((m_FilterMode == CONTACT_FILTER_IMPORTANT && s_ImportantShowsSolars) ||
        m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL ||
        m_FilterMode == CONTACT_FILTER_LOOT)
    {
        bool const solarsShown = m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL;

        // The large solars.
        size_t largeIt = 0;
        for (CClientGameobj* gameobj = ClientObjDB_LargeSolarFirst(&largeIt); gameobj != nullptr;
             gameobj = ClientObjDB_LargeSolarNext(&largeIt))
        {
            CObject* const object = InlineCObjectOf(gameobj);
            CEqObj const* eqObj = nullptr;
            CSolar const* solar = nullptr;
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
            {
                eqObj = static_cast<CEqObj const*>(object);
                if (eqObj->GetCloakPercentage() >= 1.0f)
                {
                    continue;
                }
                if (IsObjectClass(object, CObject::CLASS_SOLAR))
                {
                    solar = static_cast<CSolar const*>(object);
                    if (!solar->GetParentNickname().IsEmpty())
                    {
                        continue;
                    }
                }
            }
            // The id is read through the solar pointer, null for a large entry that is not
            // a solar (it faults there).
            if (solar->GetID() == excludeID)
            {
                continue;
            }
            unsigned char nearbyHostile = 0;
            if (limited)
            {
                Vector center;
                float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                float const dx = (float)((double)center.x - playerPos.x);
                float const dy = (float)((double)center.y - playerPos.y);
                float const dz = (float)((double)center.z - playerPos.z);
                double const gap = fabs(sqrt((double)dx * dx + (double)dy * dy +
                                             (double)dz * dz) - radius);
                if (gap > rangeLimit)
                {
                    continue;
                }
            }
            int const attitude = gameobj->GetCachedAttitude();
            float const dx = (float)((double)eqObj->GetPosition().x - playerPos.x);
            float const dy = (float)((double)eqObj->GetPosition().y - playerPos.y);
            float const dz = (float)((double)eqObj->GetPosition().z - playerPos.z);
            double const distSq = (double)dx * dx + (double)dy * dy +
                                  (double)dz * dz;
            // A hostile close by is shown under "important".
            if (attitude == ATTITUDE_HOSTILE && m_FilterMode == CONTACT_FILTER_IMPORTANT &&
                distSq < NEAR_RANGE_SQ)
            {
                nearbyHostile = 1;
            }
            bool const shown = solarsShown || nearbyHostile != 0;
            unsigned const typeBits = eqObj->GetType();
            if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
            {
                if (HUDIsUnvisitedSolar(eqObj))
                {
                    continue;
                }
                if ((typeBits & OBJ_TRADELANE_RING) != 0)
                {
                    if (!(distSq < NEAR_RANGE_SQ) || !shown)
                    {
                        continue;
                    }
                    m_Contacts.push_back(HUDContactEntry(CONTACT_TRADE_LANE, gameobj, 0.0f, 0, 0));
                }
                else if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
                {
                    if (shown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_PLANET, gameobj, 0.0f, 0, 0));
                    }
                }
                else if ((typeBits & OBJ_CAPITAL) != 0)
                {
                    continue;
                }
                else if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
                {
                    if (shown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_JUMP_GATE, gameobj, 0.0f, 0, 0));
                    }
                }
                else if (shown)
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_STATION, gameobj, 0.0f, 0, 0));
                }
                continue;
            }
            if (!(distSq < NEAR_RANGE_SQ))
            {
                continue;
            }
            if (IsNomadEqObj(eqObj) && m_FilterMode != CONTACT_FILTER_LOOT)
            {
                if (attitude == ATTITUDE_HOSTILE || solarsShown)
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_NOMAD, gameobj, 0.0f, 0, 0));
                }
                continue;
            }
            if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
            {
                if (!HUDIsUnvisitedSolar(eqObj) && shown)
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_WEAPON_PLATFORM, gameobj, 0.0f, 0, 0));
                }
                continue;
            }
            if ((typeBits & OBJ_DESTROYABLE_DEPOT) == 0)
                continue;

            if (!HUDIsUnvisitedSolar(eqObj) && shown)
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_LOOTABLE_DEPOT, gameobj, 0.0f, 0, 0));
            }
        }

        // Everything within s_SolarQueryRadius (14000) of the player in the object DB's spatial
        // bucket (OBJ_SOLAR_NO_WAYPOINT_MASK), large solars left out. A system with no solar
        // has no bucket and adds nothing here.
        ISpatialPartition* const spatial =
            GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
        Geometry::Sphere query;
        query.center = playerPos;
        query.radius = s_SolarQueryRadius;
        SpatialQueryResult result;
        result.Capacity = (unsigned)_countof(result.Items);
        result.Count = 0;
        if (spatial != nullptr && SpatialFill(spatial, &query, &result) != 0 && result.Count != 0)
        {
            for (unsigned item = 0; item < result.Count; ++item)
            {
                CClientGameobj* const gameobj = static_cast<CClientGameobj*>(result.Items[item]);
                if (IsLargeSolarCandidate(gameobj))
                {
                    continue;
                }
                if (gameobj->GetID() == excludeID)
                {
                    continue;
                }
                CObject const* const object = gameobj->Cobject();
                CEqObj const* eqObj = nullptr;
                if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
                {
                    if (static_cast<CEqObj const*>(object)->GetCloakPercentage() >= 1.0f)
                    {
                        continue;
                    }
                    eqObj = static_cast<CEqObj const*>(object);
                }
                CSimple const* const simple = AsSimple(gameobj->Cobject());
                if (simple == nullptr)
                {
                    continue;
                }
                if (eqObj != nullptr && IsObjectClass(eqObj, CObject::CLASS_SOLAR) &&
                    !static_cast<CSolar const*>(eqObj)->GetParentNickname().IsEmpty())
                {
                    continue;
                }
                if (limited)
                {
                    // The differences are not rounded to float here.
                    Vector center;
                    float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
                    double const dx = (double)center.x - playerPos.x;
                    double const dy = (double)center.y - playerPos.y;
                    double const dz = (double)center.z - playerPos.z;
                    double const gap = fabs(sqrt(dx * dx + dy * dy + dz * dz) - radius);
                    if (gap > rangeLimit)
                    {
                        continue;
                    }
                }
                int const attitude = gameobj->GetCachedAttitude();
                double const dx = (double)simple->GetPosition().x - playerPos.x;
                double const dy = (double)simple->GetPosition().y - playerPos.y;
                double const dz = (double)simple->GetPosition().z - playerPos.z;
                double const distSq = dx * dx + dy * dy + dz * dz;
                unsigned char nearbyHostile = 0;
                if (attitude == ATTITUDE_HOSTILE && m_FilterMode == CONTACT_FILTER_IMPORTANT &&
                    distSq < NEAR_RANGE_SQ)
                {
                    nearbyHostile = 1;
                }
                bool const shown = solarsShown || nearbyHostile != 0;
                unsigned const typeBits = simple->GetType();
                if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
                {
                    if (HUDIsUnvisitedSolar(simple))
                    {
                        continue;
                    }
                    if ((typeBits & OBJ_TRADELANE_RING) != 0)
                    {
                        if (!(distSq < NEAR_RANGE_SQ) || !shown)
                        {
                            continue;
                        }
                        m_Contacts.push_back(HUDContactEntry(CONTACT_TRADE_LANE, gameobj, 0.0f, 0, 0));
                    }
                    else if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
                    {
                        if (shown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_PLANET, gameobj, 0.0f, 0, 0));
                        }
                    }
                    else if ((typeBits & OBJ_CAPITAL) != 0)
                    {
                        continue;
                    }
                    else if ((typeBits & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
                    {
                        if (shown)
                        {
                            m_Contacts.push_back(HUDContactEntry(CONTACT_JUMP_GATE, gameobj, 0.0f, 0, 0));
                        }
                    }
                    else if (shown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_STATION, gameobj, 0.0f, 0, 0));
                    }
                    continue;
                }
                if (!(distSq < NEAR_RANGE_SQ))
                {
                    continue;
                }
                if (IsNomadEqObj(simple) && m_FilterMode != CONTACT_FILTER_LOOT)
                {
                    if (attitude == ATTITUDE_HOSTILE || solarsShown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_NOMAD, gameobj, 0.0f, 0, 0));
                    }
                    continue;
                }
                if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
                {
                    if (!HUDIsUnvisitedSolar(simple) && shown)
                    {
                        m_Contacts.push_back(HUDContactEntry(CONTACT_WEAPON_PLATFORM, gameobj, 0.0f, 0, 0));
                    }
                    continue;
                }
                if ((typeBits & OBJ_DESTROYABLE_DEPOT) == 0)
                    continue;

                // Here the loot and "all" filters show it (the large-solar pass above
                // uses solars / all).
                if (!HUDIsUnvisitedSolar(simple) &&
                    (m_FilterMode == CONTACT_FILTER_LOOT || m_FilterMode == CONTACT_FILTER_ALL || nearbyHostile != 0))
                {
                    m_Contacts.push_back(HUDContactEntry(CONTACT_LOOTABLE_DEPOT, gameobj, 0.0f, 0, 0));
                }
            }
        }
    }
}

// Search for the first local player waypoint, but consider only the first best-path point.
void CHUD_ContactList::AddWaypointContacts()
{
    // The waypoints (filters important, all).
    if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
    {
        // The first player waypoint in the current system.
        int const waypointCount = GetPlayerWaypointCount();
        for (int waypoint = 0; waypoint < waypointCount; ++waypoint)
        {
            PlayerWaypointRecord* const record = GetPlayerWaypoint(waypoint);
            if (record != nullptr && record->SystemID == GetPlayerStarSystemID())
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_PLAYER_WAYPOINT, nullptr, 0.0f, 0, waypoint));
                break;
            }
        }
        // The first best-path point: on an object, or at a position in this system.
        int pathCount = BestPathGetWaypointCount();
        if (pathCount > 1)
        {
            pathCount = 1;
        }
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        for (int point = 0; point < pathCount; ++point)
        {
            BestPathWaypoint* const waypoint = BestPathGetWaypoint(point);
            if (waypoint->ResolveObject() != nullptr)
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_BEST_PATH_WAYPOINT, nullptr, 0.0f, 0, point));
                continue;
            }
            Vector pos;
            unsigned pointSystem = 0;
            if (waypoint->ResolvePosition(&pos, &pointSystem) &&
                pointSystem == system->GetID())
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_BEST_PATH_WAYPOINT, nullptr, 0.0f, 0, point));
            }
        }
    }
}

// Mark existing rows before appending missing contacts. Prune expired watchers after the walk.
void CHUD_ContactList::AddWatchListContacts(unsigned excludeID)
{
    // The client watch list -- rows the filter allows; one already listed only gets its
    // watch-list byte.
    unsigned char deadWatcher = 0;
    std::list<BaseWatcher> const& watchList = GameobjWatchList();
    for (std::list<BaseWatcher>::const_iterator watchIt = watchList.begin(); watchIt != watchList.end();
         ++watchIt)
    {
        IObjRW* const watched = WatchedObject(*watchIt);
        if (watched == nullptr)
        {
            deadWatcher = 1;
            continue;
        }
        CSimple const* const simple = AsSimple(watched->Cobject());
        if (simple == nullptr || simple->GetID() == excludeID)
        {
            continue;
        }
        int const kind = ClassifyContact(simple);
        if (kind < 0)
        {
            continue;
        }
        bool allowed = true;
        if (m_FilterMode == CONTACT_FILTER_LOOT)
        {
            allowed = kind == CONTACT_LOOT;
        }
        else if (m_FilterMode == CONTACT_FILTER_SHIPS)
        {
            allowed = kind == CONTACT_SHIP || kind == CONTACT_BATTLESHIP ||
                       kind == CONTACT_FREIGHTER || kind == CONTACT_TRANSPORT ||
                       kind == CONTACT_NOMAD;
        }
        else if (m_FilterMode == CONTACT_FILTER_SOLARS)
        {
            allowed = kind == CONTACT_PLANET || kind == CONTACT_STATION ||
                       kind == CONTACT_JUMP_GATE || kind == CONTACT_TRADE_LANE ||
                       kind == CONTACT_WEAPON_PLATFORM || kind == CONTACT_LOOTABLE_DEPOT;
        }
        if (!allowed)
        {
            continue;
        }
        bool listed = false;
        for (std::list<HUDContactEntry>::iterator it = m_Contacts.begin(); it != m_Contacts.end(); ++it)
        {
            if (it->Object() == watched)
            {
                it->WatchListed = 1;
                listed = true;
                break;
            }
        }
        if (!listed)
        {
            m_Contacts.push_back(HUDContactEntry(kind, watched, 0.0f, 0, 0));
            m_Contacts.back().WatchListed = 1;
        }
    }
    if (deadWatcher != 0)
    {
        GameobjWatchListRemove(nullptr);
    }
}

// Rebuild on demand or at the configured interval. Between rebuilds a scroll change
// still requires a full row layout.
// Retail: 0x004d24b0
void CHUD_ContactList::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_HUD) == 0 ||
        GetClientMouseCursorDrawFlag() == 0 || GetPlayerObjRW() == nullptr || IsLetterboxVisible())
    {
        return;
    }
    if (g_HUDContactListRefreshRequested != 0)
    {
        m_Dirty = 1;
        g_HUDContactListRefreshRequested = 0;
    }

    m_NameRefreshTimer = (float)(GetClientFrameTimeCapped() + m_NameRefreshTimer);
    for (int row = 0; row < CONTACT_LIST_ROWS; ++row)
    {
        m_RowLabels[row] = nullptr;
    }

    // The selected filter button is highlighted.
    m_ImportantButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_IMPORTANT ? 1 : 0, 0);
    m_ShipsButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_SHIPS ? 1 : 0, 0);
    m_SolarButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_SOLARS ? 1 : 0, 0);
    m_AllButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_ALL ? 1 : 0, 0);
    m_LootButton->SetProperty(WIN_PROP_LIT, m_FilterMode == CONTACT_FILTER_LOOT ? 1 : 0, 0);

    // Rebuild every s_RebuildSeconds, or when dirty. The sum stays unrounded for the
    // compare and the subtraction; a NaN falls to the dirty test.
    bool rebuilt = false;
    double const timer = GetClientFrameTimeCapped() + m_RebuildTimer;
    m_RebuildTimer = (float)timer;
    if (timer >= s_RebuildSeconds || m_Dirty != 0)
    {
        double const left = timer - s_RebuildSeconds;
        m_RebuildTimer = (float)left;
        if (left < 0.0)
        {
            m_RebuildTimer = 0.0f;
        }
        RebuildContacts();
        m_Dirty = 0;
        rebuilt = true;
    }

    unsigned playerTargetID = 0;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        CShip const* const ship = AsShip(player->Cobject());
        if (ship != nullptr)
        {
            IObjRW* const target = ship->GetTarget();
            if (target != nullptr)
            {
                playerTargetID = target->GetID();
            }
        }
    }

    // The first visible row, clamped (unsigned) to Count - 8.
    unsigned const count = (unsigned)m_Contacts.size();
    unsigned maxTop = 0;
    if (count > CONTACT_LIST_ROWS)
    {
        maxTop = count - CONTACT_LIST_ROWS;
    }
    if (m_ScrollPos > maxTop)
    {
        m_ScrollPos = maxTop;
    }
    std::list<HUDContactEntry>::iterator it = m_Contacts.begin();
    for (unsigned step = 0; step != m_ScrollPos; ++step)
    {
        if (it == m_Contacts.end())
        {
            break;
        }
        ++it;
    }

    if (s_ContactListLastScroll == (int)m_ScrollPos && !rebuilt)
    {
        // The same rows as last time -- labels, icons and colours only.
        int row = 0;
        while (it != m_Contacts.end())
        {
            if (!RefreshRow(row, *it, player, playerTargetID))
            {
                ++it;
                continue;
            }
            ++row;
            if (row >= CONTACT_LIST_ROWS)
            {
                break;
            }
            ++it;
        }

        SwapRowLabels();
        CWinControl::Draw();
        SwapRowLabels();
        PostDraw();
        return;
    }

    // Lay the rows out again.
    s_ContactListLastScroll = (int)m_ScrollPos;
    bool refreshNames = false;
    if (m_NameRefreshTimer > NAME_REFRESH_SECONDS)
    {
        m_NameRefreshTimer = 0.0f;
        refreshNames = true;
    }

    int row = 0;
    while (it != m_Contacts.end())
    {
        if (!LayOutRow(row, *it, player, playerTargetID, refreshNames))
        {
            ++it;
            continue;
        }
        ++row;
        if (row >= CONTACT_LIST_ROWS)
        {
            break;
        }
        ++it;
    }

    // The rows past the end are hidden.
    for (int hidden = row; hidden < CONTACT_LIST_ROWS; ++hidden)
    {
        m_RangeTexts[hidden]->HideAndDeactivate();
        m_NameTexts[hidden]->HideAndDeactivate();
        m_Icons[hidden]->HideAndDeactivate();
    }

    m_Scroll->SetProperty(SCROLL_PROP_SET_RANGE, 0, (uintptr_t)((int)m_Contacts.size() - 1));

    SwapRowLabels();
    CWinControl::Draw();
    SwapRowLabels();
    PostDraw();
}

// Reuse the current layout. A rejected entry leaves the row free for the next contact.
bool CHUD_ContactList::RefreshRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID)
{
    // One row of the unchanged-rows pass: its label, icon and colour. False when the row is
    // dropped (its object is gone, or a white NPC ship without a faction): the list is
    // marked dirty.
    IObjRW* const obj = entry.Object();
    if (obj == nullptr)
    {
        if (entry.Kind != CONTACT_PLAYER_WAYPOINT && entry.Kind != CONTACT_BEST_PATH_WAYPOINT)
        {
            m_Dirty = 1;
            return false;
        }
    }
    else
    {
        CClientGameobj* const gameobj = static_cast<CClientGameobj*>(obj);
        if (gameobj->HasValidHUDLabel())
        {
            m_RowLabels[row] = gameobj->GetHUDLabel();
        }
    }

    unsigned char const target =
        IsEntryTarget(&entry, playerTargetID, m_FilterMode != CONTACT_FILTER_ALL) ? 1 : 0;
    char const* path = CONTACT_ICON_PATHS[entry.Kind];
    ButtonMontageTile* tile = m_Tiles[entry.Kind];
    if (obj != nullptr && HUDCommIsWatchedObjectID(obj->GetID()))
    {
        tile = m_ChatTile;
        path = CONTACT_CHAT_ICON_PATH;
    }
    char meshPath[0x100];
    m_Icons[row]->SetProperty(WIN_PROP_GET_MESH_PATH, reinterpret_cast<uintptr_t>(meshPath), sizeof(meshPath));
    if (strcmp(meshPath, path) != 0)
    {
        m_Icons[row]->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(path), 0);
        m_Icons[row]->MontageTile = tile;
    }

    // Waypoints violet, the rest by reputation; a white NPC ship with no faction marks
    // the list dirty and is not shown.
    ColorRGBA8 colour = g_NNPaletteCyan;
    if (entry.Kind == CONTACT_PLAYER_WAYPOINT || entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        colour = g_NNPaletteViolet;
    }
    else
    {
        ColorRGBA8 repColour = {0, 0, 0, 0};
        HUDReputationColor(&repColour, player, entry.Object());
        colour = repColour;
        if (colour.r == g_NNPaletteWhite.r && colour.g == g_NNPaletteWhite.g &&
            colour.b == g_NNPaletteWhite.b)
        {
            CShip const* const ship = AsShip(obj->Cobject());
            if (ship != nullptr && !ship->IsPlayer())
            {
                int const vibe = (int)ship->GetVibe();
                unsigned group = 0;
                if (Reputation::Vibe::GetAffiliation(vibe, group, false) != 0 ||
                    group == NO_AFFILIATION)
                {
                    m_Dirty = 1;
                    return false;
                }
            }
        }
    }
    if (target != 0)
    {
        colour = g_NNPaletteAmber;
    }
    else
    {
        Vector ray;
        Win3DCursorRay(&ray);
        if ((m_Icons[row]->HitTest(&ray) || m_RangeTexts[row]->HitTest(&ray) ||
             m_NameTexts[row]->HitTest(&ray)) &&
            !HUDIsMousePickBlocked())
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlendFrom(&pulsed, colour);
            colour = pulsed;
        }
    }
    m_Icons[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
    m_RangeTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
    m_NameTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
    return true;
}

// Assign the row controls to a contact and borrow its cached label when available.
bool CHUD_ContactList::LayOutRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID,
                                 bool refreshNames)
{
    // One row of the layout pass: shown, range, name, icon, colour, tooltip. False when the
    // row is not shown (its object is gone -- the list is marked dirty -- or SetRowName
    // drops it).
    m_Icons[row]->ShowAndActivate();
    m_RangeTexts[row]->ShowAndActivate();
    m_NameTexts[row]->ShowAndActivate();

    IObjRW* const obj = entry.Object();
    if (obj == nullptr && entry.Kind != CONTACT_PLAYER_WAYPOINT &&
        entry.Kind != CONTACT_BEST_PATH_WAYPOINT)
    {
        m_Dirty = 1;
        return false;
    }

    SetRowRange(row, entry);

    // The name.
    wchar_t name[ROW_NAME_CHARS];
    name[0] = 0;
    if (!SetRowName(row, entry, obj, player, refreshNames, name))
    {
        return false;
    }

    // The name text -- other players' names in PlayerName, dropped a little; everything
    // else in HudSmall at the rest offset.
    CNNTextControl* const nameText = m_NameTexts[row];
    if (entry.Kind == CONTACT_OTHER_PLAYER || entry.Kind == CONTACT_GROUP_MEMBER)
    {
        if (m_RowLabels[row] == nullptr)
        {
            nameText->SetFont(m_PlayerNameFont);
        }
        nameText->RestoreHomeOffset();
        nameText->Offset.y = (float)((double)nameText->Offset.y - g_PlayerNameDrop);
    }
    else
    {
        if (m_RowLabels[row] == nullptr)
        {
            nameText->SetFont(m_HUDSmallFont);
        }
        nameText->RestoreHomeOffset();
    }
    nameText->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&nameText->Offset), 0);
    if (m_RowLabels[row] == nullptr)
    {
        m_NameTexts[row]->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(name), 0);
    }

    unsigned char const target = IsEntryTarget(&entry, playerTargetID, m_FilterMode != CONTACT_FILTER_ALL) ? 1 : 0;
    ButtonMontageTile* tile = m_Tiles[entry.Kind];
    char const* path = CONTACT_ICON_PATHS[entry.Kind];
    if (obj != nullptr && HUDCommIsWatchedObjectID(obj->GetID()))
    {
        tile = m_ChatTile;
        path = CONTACT_CHAT_ICON_PATH;
    }
    char meshPath[0x100];
    m_Icons[row]->SetProperty(WIN_PROP_GET_MESH_PATH, reinterpret_cast<uintptr_t>(meshPath), sizeof(meshPath));
    if (strcmp(meshPath, path) != 0)
    {
        m_Icons[row]->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(path), 0);
        m_Icons[row]->MontageTile = tile;
    }

    // The colour (no faction test in this pass).
    ColorRGBA8 colour = g_NNPaletteCyan;
    if (entry.Kind == CONTACT_PLAYER_WAYPOINT || entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        colour = g_NNPaletteViolet;
    }
    else
    {
        ColorRGBA8 repColour = {0, 0, 0, 0};
        HUDReputationColor(&repColour, player, entry.Object());
        colour = repColour;
    }
    if (target != 0)
    {
        colour = g_NNPaletteAmber;
    }
    else
    {
        Vector ray;
        Win3DCursorRayThroughEngine(&ray, s_ContactListMath);
        if ((m_Icons[row]->HitTest(&ray) || m_RangeTexts[row]->HitTest(&ray) ||
             m_NameTexts[row]->HitTest(&ray)) &&
            !HUDIsMousePickBlocked())
        {
            ColorRGBA8 pulsed = {0, 0, 0, 0};
            NNUIPulseBlendFrom(&pulsed, colour);
            colour = pulsed;
        }
    }
    m_Icons[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
    m_RangeTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
    m_NameTexts[row]->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
    m_Icons[row]->SetProperty(WIN_PROP_TOOL_TIP, CONTACT_TOOLTIP_IDS[entry.Kind], 0);
    return true;
}

// Truncate to whole metres before choosing units and decimal precision.
void CHUD_ContactList::SetRowRange(int row, HUDContactEntry const& entry)
{
    // The range text -- metres under s_RangeMetresLimit (2000), "N.NK" under
    // s_RangeDecimalLimit (10000), "NK" under s_RangeFarLimit (999999), else IDS_RANGE_FAR.
    int const metres = (int)entry.Distance;
    char rangeText[0x2000];
    CNNTextControl* const rangeControl = m_RangeTexts[row];
    if (metres < s_RangeMetresLimit)
    {
        _snprintf(rangeText, sizeof(rangeText), "%d", metres);
        rangeControl->SetNumberText(rangeText);
    }
    else if (metres < s_RangeDecimalLimit)
    {
        _snprintf(rangeText, sizeof(rangeText), "%d.%dK", metres / METRES_PER_KILOMETRE,
                  (metres % METRES_PER_KILOMETRE) / (METRES_PER_KILOMETRE / 10));
        rangeControl->SetNumberText(rangeText);
    }
    else if (metres < s_RangeFarLimit)
    {
        _snprintf(rangeText, sizeof(rangeText), "%dK", metres / METRES_PER_KILOMETRE);
        rangeControl->SetNumberText(rangeText);
    }
    else
    {
        m_RangeTexts[row]->SetProperty(TEXT_PROP_SET_IDS, IDS_RANGE_FAR, 0);
    }
}

// Use the object's cached label or fill the name buffer. Periodic refreshes
// bypass the cache only for trade lane rings.
bool CHUD_ContactList::SetRowName(int row, HUDContactEntry const& entry, IObjRW* obj, IObjRW* player, bool refreshNames,
                                  wchar_t* name)
{
    // name (ROW_NAME_CHARS characters, empty on entry) and the row's label. False when the row is not
    // shown (a nameless NPC ship or a ship-like nomad).
    CClientGameobj* const gameobj = static_cast<CClientGameobj*>(obj);
    // The name.
    unsigned char named = 0;
    bool skipRow = false;
    CShip const* labelShip = nullptr;  // the ship label path
    bool simpleLabel = false;         // the HudSmall label path
    if (obj == nullptr)
    {
        if (entry.Kind == CONTACT_PLAYER_WAYPOINT)
        {
            // "waypoint N" (IDS_CONTACT_PLAYER_WAYPOINT_N as the format), or IDS_WAYPOINT.
            if (entry.Index < GetPlayerWaypointCount())
            {
                PlayerWaypointRecord* const record = GetPlayerWaypoint(entry.Index);
                wchar_t format[0x40];
                GetIDsStringWWithRawFallback(IDS_CONTACT_PLAYER_WAYPOINT_N, format, _countof(format));
                swprintf(name, ROW_NAME_CHARS, format, record->AutoID);
            }
            else
            {
                GetIDsStringWWithRawFallback(IDS_WAYPOINT, name, ROW_NAME_CHARS - 1);
            }
        }
        else if (entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
        {
            GetIDsStringWWithRawFallback(IDS_MISSION_WAYPOINT, name, ROW_NAME_CHARS - 1);
        }
        else
        {
            wcscat(name, L"???");
        }
    }
    else if (gameobj->HasValidHUDLabel() &&
             !(refreshNames && entry.Kind == CONTACT_TRADE_LANE))
    {
        // The object's label is still good ("???" is still appended).
        m_RowLabels[row] = gameobj->GetHUDLabel();
        wcscat(name, L"???");
    }
    else
    {
        CObject const* const object = obj->Cobject();
        CShip const* const ship = AsShip(object);
        if (ship != nullptr)
        {
            // A ship. Cobject() is called a second time to narrow it to a CSimple.
            CSimple const* const simple = AsSimple(obj->Cobject());
            int const vibe = (int)ship->GetVibe();
            bool ownPlayer = false;
            if (!ship->IsPlayer() && entry.WatchListed == 0)
            {
                // An NPC -- faction short name, then the pilot's FmtStr name, or else the
                // ship type's name.
                unsigned shortName = 0;
                unsigned group = 0;
                if (Reputation::Vibe::GetAffiliation(vibe, group, false) == 0)
                {
                    shortName = Reputation::GetShortName(group);
                }
                FmtStr nameA;
                FmtStr nameB;
                wchar_t const* display = nullptr;
                if (Reputation::Vibe::GetName(vibe, nameA, nameB, display) == 0 &&
                    nameA.GetMadLibID() == 0 && nameB.GetMadLibID() != 0)
                {
                    if (IsShortNameShown(shortName))
                    {
                        wchar_t faction[0x80];
                        IDsInto(shortName, faction, _countof(faction));
                        wcscat(name, faction);
                        wcscat(name, L" - ");
                    }
                    wchar_t pilot[0xff];
                    nameB.Sprintf(pilot, _countof(pilot));
                    wcscat(name, pilot);
                    named = 1;
                }
                else
                {
                    if (IsShortNameShown(shortName))
                    {
                        wchar_t faction[0x80];
                        IDsInto(shortName, faction, _countof(faction));
                        wcscat(name, faction);
                        if (wcslen(name) == 1 && name[0] == L' ')
                        {
                            name[0] = 0;
                        }
                        else
                        {
                            named = 1;
                        }
                    }
                    if (simple != nullptr)
                    {
                        if (named != 0)
                        {
                            wcscat(name, L" - ");
                        }
                        wchar_t typeName[0x80];
                        IDsInto(GetObjectIDsName(simple), typeName, _countof(typeName));
                        wcscat(name, typeName);
                    }
                }
            }
            else
            {
                // A player (or a watched NPC); the faction short name only for one on the
                // watch list, or for every player with s_AllPlayersShowFaction.
                if (entry.WatchListed != 0 || s_AllPlayersShowFaction)
                {
                    unsigned group = 0;
                    if (Reputation::Vibe::GetAffiliation(vibe, group, false) == 0)
                    {
                        unsigned const shortName = Reputation::GetShortName(group);
                        if (IsShortNameShown(shortName))
                        {
                            wchar_t faction[0x80];
                            IDsInto(shortName, faction, _countof(faction));
                            wcscat(name, faction);
                            if (wcslen(name) == 1 && name[0] == L' ')
                            {
                                name[0] = 0;
                            }
                            else
                            {
                                wcscat(name, L" - ");
                                named = 1;
                            }
                        }
                    }
                }
                if (player != nullptr && entry.ID == player->GetID())
                {
                    wcscat(name, GetPlayerCharacterName());
                    ownPlayer = true;
                }
                else
                {
                    FmtStr nameA;
                    FmtStr nameB;
                    wchar_t const* display = nullptr;
                    if (Reputation::Vibe::GetName(vibe, nameA, nameB, display) == 0)
                    {
                        wcscat(name, display);
                        named = 1;
                    }
                }
            }
            if (ownPlayer || named != 0)
            {
                labelShip = ship;
            }
        }

        if (labelShip == nullptr)
        {
            // Not a ship, or a ship without a name.
            int const kind = entry.Kind;
            if (kind == CONTACT_SHIP || kind == CONTACT_FREIGHTER || kind == CONTACT_TRANSPORT)
            {
                skipRow = true;
            }
            else
            {
                CSimple const* const simple = AsSimple(obj->Cobject());
                if (simple == nullptr)
                {
                    if (named == 0)
                    {
                        wcscat(name, L"???");
                    }
                }
                else if (kind == CONTACT_NOMAD && (simple->GetType() & OBJ_SHIP_MASK) != 0)
                {
                    skipRow = true;
                }
                else if (HUDIsUnvisitedSolar(simple))
                {
                    // An unvisited solar shows its type only.
                    wchar_t typeName[0x80];
                    IDsInto(HUDObjectTypeIDs(simple), typeName, _countof(typeName));
                    wcscat(name, typeName);
                }
                else
                {
                    if ((simple->GetType() & OBJ_TRADELANE_RING) != 0)
                    {
                        // A trade lane ring -- the location caption.
                        HUDWideText caption;
                        caption.Text = nullptr;
                        caption.Capacity = 0;
                        if (HUDBuildObjectCaption(simple, &caption, CAPTION_LOCATION, false))
                        {
                            wcscpy(name, caption.Text);
                        }
                        else
                        {
                            wchar_t idsName[0x80];
                            IDsInto(GetObjectIDsName(simple), idsName, _countof(idsName));
                            wcscat(name, idsName);
                        }
                        if (caption.Text != nullptr)
                        {
                            free(caption.Text);
                            caption.Text = nullptr;
                            caption.Capacity = 0;
                        }
                    }
                    else
                    {
                        wchar_t idsName[0x80];
                        IDsInto(GetObjectIDsName(simple), idsName, _countof(idsName));
                        wcscat(name, idsName);
                    }
                    simpleLabel = true;
                }
            }
        }
    }
    if (skipRow)
    {
        return false;
    }
    if (labelShip != nullptr)
    {
        m_RowLabels[row] = ApplyRowLabel(gameobj, labelShip->IsPlayer() ? m_PlayerNameFont
                                                                           : m_HUDSmallFont,
                                       name);
    }
    else if (simpleLabel)
    {
        m_RowLabels[row] = ApplyRowLabel(gameobj, m_HUDSmallFont, name);
    }
    return true;
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_ContactList> s_HUDContactListFactory("ContactList");
} // namespace
