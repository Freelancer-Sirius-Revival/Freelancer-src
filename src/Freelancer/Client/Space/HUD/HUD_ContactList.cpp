// The contact list and the formation list: rows of icon, range and name, a scroll bar and filter
// buttons.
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
#include "Core/Widescreen.h"   // decomp-only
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
#include "Math/VectorX87.h"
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

bool g_HUDContactListRefreshRequested = false;

float g_DefaultRadarRange = 2500.0f;

double g_PlayerNameDrop = 0.004;

// Helpers local to this file.
namespace
{
    // Constants local to this file.
    // No list mode, and no layout yet.
    int const NO_PANEL_MODE = -1;
    int const NOT_LAID_OUT = -1;
    int const ROW_NAME_CHARS = 0x100;
    int const METRES_PER_KILOMETRE = 1000;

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
                            "Range of stations, planets, jump gates and other solars that are "
                            "not large. Lane rings, platforms, depots and nomads keep 14000 m. "
                            "Multiplayer advantage: solars listed at a longer range.")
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

    // The rows contain the target of the player. Otherwise RebuildContacts adds it.
    bool s_ContactTargetListed = false;
    unsigned s_ContactTargetID = 0;
    Vector s_ContactPlayerPos = {0.0f, 0.0f, 0.0f};
    // Scroll position of the last layout.
    int s_ContactListLastScroll = NOT_LAID_OUT;

    // Indexed by ContactKind.
    char const* const CONTACT_ICON_PATHS[CONTACT_LIST_ICON_COUNT] = {
        "interface\\HUD\\HUD_contactship.3db",
        "interface\\HUD\\HUD_contactplanet.3db",
        "interface\\HUD\\HUD_contactstation.3db",
        "interface\\HUD\\HUD_contactwaypoint.3db",
        "interface\\HUD\\HUD_contactwaypoint.3db",
        "interface\\HUD\\HUD_contactbattleship.3db",
        "interface\\HUD\\HUD_contactjumpgate.3db",
        "interface\\HUD\\HUD_contacttradelane.3db",
        "interface\\HUD\\HUD_contactfrieghter.3db",
        "interface\\HUD\\HUD_contacttransport.3db",
        "interface\\HUD\\HUD_contactnomad.3db",
        "interface\\HUD\\HUD_contactloot.3db",
        "interface\\HUD\\HUD_contactweaponplat.3db",
        "interface\\HUD\\HUD_contactlootabledepot.3db",
        "interface\\HUD\\HUD_contactotherplayers.3db",
        "interface\\HUD\\HUD_contactgroup.3db",
    };
    // For an object that speaks in the comm window.
    char const* const CONTACT_CHAT_ICON_PATH = "interface\\HUD\\HUD_chat.3db";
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

    CWatchable const* WatchableOf(IObjRW* obj)
    {
        return obj;
    }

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

    CShip const* AsShip(CObject const* object)
    {
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
        {
            return nullptr;
        }
        return static_cast<CShip const*>(object);
    }

    CSimple const* AsSimple(CObject const* object)
    {
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
        {
            return nullptr;
        }
        return static_cast<CSimple const*>(object);
    }

    bool IsNomadEqObj(CObject const* object)
    {
        if (!IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        {
            return false;
        }
        Archetype::CEqObjArchetype const* const arch = static_cast<Archetype::CEqObjArchetype const*>(object->GetArchetype());
        return arch != nullptr && arch->Nomad;
    }

    // Another player: member of the player's group or not.
    ContactKind OtherPlayerKind(CShip const* ship)
    {
        unsigned const group = ship->GroupID;
        if (group != 0)
        {
            IObjRW* const player = GetPlayerObjRW();
            CShip const* const playerShip = player != nullptr ? AsShip(InlineCObjectOf(player)) : nullptr;
            if (playerShip != nullptr && playerShip->GroupID == group)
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

    // An empty string when the text is missing.
    void IDsInto(unsigned ids, wchar_t* buf, int chars)
    {
        if (GetIDsStringWWithRawFallback(ids, buf, chars) == 0)
        {
            buf[0] = 0;
        }
    }

    // The row shows the target. A waypoint row also counts when CHUD_Waypoint lies at its
    // position, and with byObject when its object is the target.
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
        IObjRW* const object = waypoint->ResolveObject();
        return byObject && object != nullptr && object->GetID() == targetID;
    }

    // Its radius is above g_LargeSolarRadius and it is no trade lane ring.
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

    // Makes the label of the object. A name that is too wide loses characters at the end, in name
    // too.
    FontString* ApplyRowLabel(CClientGameobj* gameobj, IFont* font, wchar_t* name)
    {
        gameobj->SetHUDLabelValid(true);
        FontString* const label = gameobj->GetHUDLabel();
        label->SetFont(font);
        label->SetScale(LABEL_SCALE, -1.0f);
        IFont* const measure = label->FontIface;
        int size[2] = {0, 0};
        measure->MeasureString(size, name, -1);
        // Decomp-only: the limit follows the height on a wide screen, as the rest of the
        // interface. Freelancer 1.1 uses the width.
        float const limit = (float)(
            WidescreenEquivalentSurfaceWidth() * LABEL_WIDTH_SCALE * LABEL_WIDTH_FACTOR);
        while ((float)(unsigned)size[0] > limit)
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

    // Meters from the player, for an object to its surface. 0 for an index outside of the list.
    float PlayerWaypointDistance(int index)
    {
        if (index >= GetPlayerWaypointCount())
        {
            return 0.0f;
        }
        PlayerWaypointRecord* const record = GetPlayerWaypoint(index);
        double const dx = (double)record->Pos.x - s_ContactPlayerPos.x;
        double const dy = (double)record->Pos.y - s_ContactPlayerPos.y;
        double const dz = (double)record->Pos.z - s_ContactPlayerPos.z;
        float distance = (float)sqrt(dz * dz + dy * dy + dx * dx);
        if (record->ObjectID == 0)
        {
            return distance;
        }
        CClientGameobj* const gameobj = ClientObjDB_FindObject(record->ObjectID, ANY_GAMEOBJ_KIND);
        if (gameobj == nullptr)
        {
            return distance;
        }
        distance = (float)(int)distance;
        Vector center;
        float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
        return distance - radius;
    }

    // Meters from the player, for an object to its surface. 0 for an index outside of the path,
    // without a position or in another system.
    float BestPathPointDistance(int index)
    {
        if (index >= BestPathGetWaypointCount())
        {
            return 0.0f;
        }
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(index);
        Vector pos;
        unsigned system = 0;
        if (!waypoint->ResolvePosition(&pos, &system))
        {
            return 0.0f;
        }
        if (system != Universe::GetSystem(GetPlayerStarSystemID())->GetID())
        {
            return 0.0f;
        }
        double const dx = (double)pos.x - s_ContactPlayerPos.x;
        double const dy = (double)pos.y - s_ContactPlayerPos.y;
        double const dz = (double)pos.z - s_ContactPlayerPos.z;
        float const dxF = (float)dx;
        float const dyF = (float)dy;
        float const dzF = (float)dz;
        float distance = (float)sqrt(dz * dzF + (double)dyF * dyF +
                                     (double)dxF * dxF);
        IObjRW* const resolved = waypoint->ResolveObject();
        if (resolved == nullptr)
        {
            return distance;
        }
        distance = (float)(int)distance;
        Vector center;
        float const radius = resolved->Cobject()->GetPhysicalRadiusR(center);
        return distance - radius;
    }

    // The surface of the object is farther away than rangeLimit.
    bool IsSurfaceBeyond(CClientGameobj* gameobj, Vector const& pos, float rangeLimit)
    {
        Vector center;
        float const radius = gameobj->Cobject()->GetPhysicalRadiusR(center);
        return fabs(LengthX87(center - pos) - radius) > rangeLimit;
    }

    ContactKind NPCShipKind(CShip const* ship)
    {
        unsigned const typeBits = ship->GetType();
        if ((typeBits & (OBJ_FREIGHTER | OBJ_MINING)) != 0)
        {
            return CONTACT_FREIGHTER;
        }
        if ((typeBits & OBJ_TRANSPORT) != 0)
        {
            return CONTACT_TRANSPORT;
        }
        if ((typeBits & OBJ_CAPITAL) != 0)
        {
            return CONTACT_BATTLESHIP;
        }
        return IsNomadEqObj(ship) ? CONTACT_NOMAD : CONTACT_SHIP;
    }

    unsigned FirstBestPathObjectID()
    {
        if (BestPathGetWaypointCount() <= 0)
        {
            return 0;
        }
        BestPathWaypoint* const first = BestPathGetWaypoint(0);
        if (first == nullptr)
        {
            return 0;
        }
        IObjRW* const resolved = first->ResolveObject();
        return resolved != nullptr ? resolved->GetID() : 0;
    }

    unsigned ShipTargetID(IObjRW* player)
    {
        if (player == nullptr)
        {
            return 0;
        }
        CShip const* const ship = AsShip(player->Cobject());
        if (ship == nullptr)
        {
            return 0;
        }
        IObjRW* const target = ship->GetTarget();
        return target != nullptr ? target->GetID() : 0;
    }

    // The next row in this direction, from one end of the list to the other.
    int StepRow(int row, int direction, int count)
    {
        int const next = row + direction;
        if (next < 0)
        {
            return count - 1;
        }
        return next >= count ? 0 : next;
    }

    // False when there is nothing to show; a name of one space is then emptied.
    bool AppendFactionName(unsigned shortName, wchar_t* name)
    {
        if (!IsShortNameShown(shortName))
        {
            return false;
        }
        wchar_t faction[0x80];
        IDsInto(shortName, faction, _countof(faction));
        wcscat(name, faction);
        if (wcslen(name) == 1 && name[0] == L' ')
        {
            name[0] = 0;
            return false;
        }
        return true;
    }

    // "Waypoint N" for a waypoint of the player, "mission waypoint" for a point of the route.
    void AppendWaypointName(HUDContactEntry const& entry, wchar_t* name)
    {
        if (entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
        {
            GetIDsStringWWithRawFallback(IDS_MISSION_WAYPOINT, name, ROW_NAME_CHARS - 1);
            return;
        }
        if (entry.Kind != CONTACT_PLAYER_WAYPOINT)
        {
            wcscat(name, L"???");
            return;
        }
        if (entry.Index >= GetPlayerWaypointCount())
        {
            GetIDsStringWWithRawFallback(IDS_WAYPOINT, name, ROW_NAME_CHARS - 1);
            return;
        }
        PlayerWaypointRecord* const record = GetPlayerWaypoint(entry.Index);
        wchar_t format[0x40];
        GetIDsStringWWithRawFallback(IDS_CONTACT_PLAYER_WAYPOINT_N, format, _countof(format));
        swprintf(name, ROW_NAME_CHARS, format, record->AutoID);
    }

    // The faction, then the name of the pilot or else the type of the ship. False without a
    // faction and a pilot.
    bool AppendNPCShipName(CShip const* ship, wchar_t* name)
    {
        int const vibe = (int)ship->GetVibe();
        unsigned shortName = 0;
        unsigned group = 0;
        if (Reputation::Vibe::GetAffiliation(vibe, group, false) == VIBE_RESULT_OK)
        {
            shortName = Reputation::GetShortName(group);
        }
        FmtStr nameA;
        FmtStr nameB;
        wchar_t const* display = nullptr;
        if (Reputation::Vibe::GetName(vibe, nameA, nameB, display) == VIBE_RESULT_OK &&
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
            return true;
        }

        bool const named = AppendFactionName(shortName, name);
        if (named)
        {
            wcscat(name, L" - ");
        }
        wchar_t typeName[0x80];
        IDsInto(GetObjectIDsName(ship), typeName, _countof(typeName));
        wcscat(name, typeName);
        return named;
    }

    // A player, or an NPC on the watch list. The faction is added on the watch list, or for all
    // players with s_AllPlayersShowFaction. False when no name was found.
    bool AppendPlayerShipName(CShip const* ship, HUDContactEntry const& entry, IObjRW* player, wchar_t* name)
    {
        int const vibe = (int)ship->GetVibe();
        bool named = false;
        if (entry.WatchListed || s_AllPlayersShowFaction)
        {
            unsigned group = 0;
            if (Reputation::Vibe::GetAffiliation(vibe, group, false) == VIBE_RESULT_OK &&
                AppendFactionName(Reputation::GetShortName(group), name))
            {
                wcscat(name, L" - ");
                named = true;
            }
        }
        if (player != nullptr && entry.ID == player->GetID())
        {
            wcscat(name, GetPlayerCharacterName());
            return true;
        }
        FmtStr nameA;
        FmtStr nameB;
        wchar_t const* display = nullptr;
        if (Reputation::Vibe::GetName(vibe, nameA, nameB, display) == VIBE_RESULT_OK)
        {
            wcscat(name, display);
            named = true;
        }
        return named;
    }

    // The caption of the lane for a trade lane ring, otherwise the name of the object.
    void AppendObjectName(CSimple const* simple, wchar_t* name)
    {
        if ((simple->GetType() & OBJ_TRADELANE_RING) == 0)
        {
            wchar_t idsName[0x80];
            IDsInto(GetObjectIDsName(simple), idsName, _countof(idsName));
            wcscat(name, idsName);
            return;
        }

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
        }
    }
} // namespace

// Exchanges the labels of the rows with the strings of the name texts. Called before and after
// the drawing.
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

// Sets the distance for the sort, from the player to the surface of the object, and notes when
// this is the target.
// Retail: 0x004cf030
HUDContactEntry::HUDContactEntry(ContactKind kind, IObjRW* obj, float distance, unsigned id,
                                   int index)
    : Kind(kind)
    , Distance(distance)
    , ID(id)
    , Index(index)
    , WatchListed(false)
{
    Watcher.Set(WatchableOf(obj));

    IObjRW* const watched = Object();
    if (watched != nullptr)
    {
        ID = watched->GetID();
        if (s_ContactTargetID == ID)
        {
            s_ContactTargetListed = true;
        }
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
        Distance = PlayerWaypointDistance(Index);
        if (!s_ContactTargetListed && IsEntryTarget(this, s_ContactTargetID, true))
        {
            s_ContactTargetListed = true;
        }
    }
    else if (Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        if (!s_ContactTargetListed && IsEntryTarget(this, s_ContactTargetID, true))
        {
            s_ContactTargetListed = true;
        }
        Distance = BestPathPointDistance(Index);
    }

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
    Watcher.Set(other.Watcher.Target());
}

IObjRW* HUDContactEntry::Object() const
{
    return WatchedObject(Watcher);
}

// Retail: 0x004cf390
CHUD_ContactList::CHUD_ContactList(INIReader& /*reader*/)
{
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_ContactList");
    ClassName = "HUD_ContactList";

    m_ScrollPos = 0;
    m_RebuildTimer = s_RebuildSeconds;
    m_FilterMode = (ContactFilter)s_InitialFilter;
    m_Dirty = false;
    m_LastPanelMode = NO_PANEL_MODE;
    m_Scanner = nullptr;

    // Without a scanner the list uses g_DefaultRadarRange.
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        CShip const* const ship = AsShip(player->Cobject());
        if (ship != nullptr)
            m_Scanner = const_cast<CEquip*>(ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    }

    m_HUDSmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");
    m_NameRefreshTimer = 0.0f;
    g_HUDContactListRefreshRequested = false;
}

// Retail: 0x004cf5d0
CHUD_ContactList::~CHUD_ContactList()
{
}

// Retail: 0x004cf6a0
bool CHUD_ContactList::Create(CWin3D* newParent, void* data)
{
    // Loads the icons before their first use.
    for (int index = 0; index < CONTACT_LIST_ICON_COUNT; ++index)
        Win3DModelCachePreload(CONTACT_ICON_PATHS[index], nullptr);

    Vector const titlePos = {-0.189f, 0.043f, 0.0f};
    m_FormationTitle = CreateTextControl("FormationTitle", "PageHeader", &titlePos, nullptr, 0.269f,
                                         0.015f, 1.7f, IDS_FORMATION, FONT_ALIGN_CENTER,
                                         NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
    m_FormationTitle->HideAndDeactivate();

    for (int index = 0; index < CONTACT_LIST_ROWS; ++index)
    {
        char controlName[0x100];
        _snprintf(controlName, sizeof(controlName), "ContactListRangeText%d", index);
        float const rowTop = ROW_TOP - index * ROW_STEP;
        Vector const rangePos = {-0.126f, rowTop + RANGE_ROW_OFFSET, 0.0f};
        m_RangeTexts[index] = CreateTextControl(controlName, "HudSmall", &rangePos, nullptr, 0.043f,
                                                0.015f, 0.9f, NO_TEXT, FONT_ALIGN_CENTER,
                                                NO_TOOL_TIP, TEXT_ANCHOR_CENTER);
        m_RangeTexts[index]->SetClickable(true);

        _snprintf(controlName, sizeof(controlName), "ContactListNameText%d", index);
        Vector const namePos = {-0.107f, rowTop + NAME_ROW_OFFSET, 0.0f};
        m_NameTexts[index] = CreateTextControl(controlName, "HudSmall", &namePos, nullptr,
                                               LABEL_SCALE, ROW_STEP, 0.9f, NO_TEXT,
                                               FONT_ALIGN_START, NO_TOOL_TIP, TEXT_ANCHOR_TOP_LEFT);
        m_NameTexts[index]->SetHomeOffset(namePos);
        m_NameTexts[index]->SetClickable(true);
        m_NameTexts[index]->SetMaxLines(1);
    }

    Vector const iconHalf = {0.006f, 0.006f, 0.0f};
    for (int index = 0; index < CONTACT_LIST_ROWS; ++index)
    {
        char controlName[0x100];
        _snprintf(controlName, sizeof(controlName), "ContactListIcon%d", index);
        Vector const iconPos = {-0.17f, ICON_ROW_TOP - index * ROW_STEP, 0.0f};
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

    // Only in multiplayer.
    m_AllButton->SetVisible(!SinglePlayer());

    Vector const scrollPos3 = {-0.267f, -0.234f, -1.0f};
    m_Scroll = CreateUIScroll("ContactListScroll", &scrollPos3, 0.016f, 0.118f, 0, 5, CONTACT_LIST_ROWS,
                              WIN_VERTICAL);

    SetOffset(-0.323f, -0.241f, -1.0f);
    SetPosition(&Placement.translation);
    SetHiddenWithChildren(true);

    RegisterEvent(USER_NEXT_TARGET);
    RegisterEvent(USER_PREV_TARGET);

    for (int kind = 0; kind < CONTACT_LIST_ICON_COUNT; ++kind)
    {
        m_Tiles[kind] = FindButtonMontageTile(std::string(CONTACT_ICON_PATHS[kind]));
    }
    m_ChatTile = FindButtonMontageTile(std::string(CONTACT_CHAT_ICON_PATH));

    return CWin3D::Create(newParent, data);
}

// Shows the filter buttons, or the title of the formation list.
// Retail: 0x004d0170
void CHUD_ContactList::Render(CSpaceCamera* /*camera*/, float /*deltaSeconds*/)
{
    TargetPanelMode const mode = g_HUDTargetPanel->GetMode(false);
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
    m_Dirty = true;
    if (mode == TARGET_PANEL_FORMATION)
    {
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
    TargetPanelMode const mode = g_HUDTargetPanel->GetMode(false);
    if ((mode == TARGET_PANEL_CONTACT_LIST || mode == TARGET_PANEL_FORMATION) && GetClientMouseCursorDrawFlag() &&
        GetPlayerObjRW() != nullptr && !IsLetterboxVisible())
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

// A click on a filter button or a row. A double click on a row also opens the view of the target.
// Retail: 0x004cfdf0
intptr_t CHUD_ContactList::SetProperty(int msg, uintptr_t param2, uintptr_t param3)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (HUDIsMousePickBlocked())
        {
            return 0;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_ImportantButton))
        {
            m_FilterMode = CONTACT_FILTER_IMPORTANT;
            m_Dirty = true;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_ShipsButton))
        {
            m_FilterMode = CONTACT_FILTER_SHIPS;
            m_Dirty = true;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_SolarButton))
        {
            m_FilterMode = CONTACT_FILTER_SOLARS;
            m_Dirty = true;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_AllButton))
        {
            m_FilterMode = CONTACT_FILTER_ALL;
            m_Dirty = true;
            return 1;
        }
        if (param2 == reinterpret_cast<uintptr_t>(m_LootButton))
        {
            m_FilterMode = CONTACT_FILTER_LOOT;
            m_Dirty = true;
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
        // With g_TargetPanelAlwaysWireframe the contact list stays open.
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

// Selects the waypoint or the object of the row, but not the player.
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
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr && player->GetID() == entry.ID)
    {
        return;
    }
    SpaceSendSetTarget(entry.ID, SUBOBJ_ID_NONE);
}

// The next or previous row after the target, without the player's own row. The first row when
// there is no target.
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

    IObjRW* const target = ship->GetTarget();
    if (target == nullptr)
    {
        SelectEntry(0);
        return true;
    }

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
    if (it == m_Contacts.end())
    {
        SelectEntry(0);
        return true;
    }
    if (msgID != USER_PREV_TARGET && msgID != USER_NEXT_TARGET)
        return false;

    // The player's own row is stepped over.
    int const direction = msgID == USER_PREV_TARGET ? -1 : 1;
    int row = StepRow(found, direction, count);
    std::list<HUDContactEntry>::iterator walk = m_Contacts.begin();
    for (int step = row; step != 0 && walk != m_Contacts.end(); --step)
    {
        ++walk;
    }
    if (walk->ID == player->GetID())
    {
        row = StepRow(row, direction, count);
    }
    SelectEntry(row);
    return true;
}

// The first type that matches wins. CONTACT_NONE when the object has no kind.
// Retail: 0x004d3fd0
ContactKind CHUD_ContactList::ClassifyContact(CSimple const* object)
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
    ContactKind kind = CONTACT_SHIP;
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

// Collects the contacts of the filter, the watch list and the target. The formation list keeps
// its order, the others are sorted by distance.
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
    s_ContactTargetListed = false;
    unsigned excludeID = 0;

    // The object at the first waypoint of the route is left out; the waypoint has a row of its
    // own.
    if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
    {
        IObjRW* const target = playerShip->GetTarget();
        if (target != nullptr)
        {
            CSimple const* const targetSimple = AsSimple(target->Cobject());
            s_ContactTargetID = targetSimple->GetID();
        }
        excludeID = FirstBestPathObjectID();
    }

    // A scanner with a shorter range than g_DefaultRadarRange limits the list.
    float range = g_DefaultRadarRange;
    if (m_Scanner != nullptr)
    {
        range = static_cast<CEScanner const*>(m_Scanner)->GetRadarRange();
    }
    bool limited = false;
    float rangeLimit = UNLIMITED_RANGE;
    if (range < g_DefaultRadarRange)
    {
        rangeLimit = range;
        limited = true;
    }
    float const rangeSq = range * range;

    TargetPanelMode const panelMode = g_HUDTargetPanel->GetMode(false);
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

    if (panelMode != TARGET_PANEL_FORMATION &&
        (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL))
    {
        AddUnlistedTarget(playerShip);
    }

    if (panelMode != TARGET_PANEL_FORMATION)
    {
        m_Contacts.sort([](HUDContactEntry const& left, HUDContactEntry const& right)
                      { return left.Distance < right.Distance; });
    }
}

// The target has a row with every filter.
void CHUD_ContactList::AddUnlistedTarget(CShip const* playerShip)
{
    IObjRW* const target = playerShip->GetTarget();
    if (target == nullptr || s_ContactTargetListed)
    {
        return;
    }
    CSimple const* const simple = AsSimple(target->Cobject());
    ContactKind const kind = ClassifyContact(simple);
    if (kind == CONTACT_NONE)
    {
        return;
    }
    CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->GetID(), ANY_GAMEOBJ_KIND);
    if (gameobj != nullptr)
    {
        m_Contacts.push_back(HUDContactEntry(kind, gameobj, 0.0f, 0, 0));
    }
}

void CHUD_ContactList::AddFormationContacts(CShip const* playerShip)
{
    if (SinglePlayer())
    {
        AddLeaderAndFollowers(playerShip);
    }
    else
    {
        AddGroupMembers(playerShip);
    }
}

void CHUD_ContactList::AddLeaderAndFollowers(CShip const* playerShip)
{
    IObjRW* const leader = WatchedObject(playerShip->GetFormationLeader());
    if (leader == nullptr)
    {
        return;
    }
    CShip const* const leaderShip = AsShip(leader->Cobject());
    if (leaderShip == nullptr)
    {
        return;
    }
    AddShipEntry(leaderShip, ClientObjDB_FindObject(leader->GetID(), ClientGameobjKind::SHIP));
    int const followerCount = (int)leaderShip->GetFormationFollowerSlots().size();
    for (int follower = 0; follower < followerCount; ++follower)
    {
        IObjRW* const followerRw = leaderShip->GetFormationFollowerSlots()[follower].Get();
        if (followerRw != nullptr)
        {
            AddShipByID(followerRw->GetID());
        }
    }
}

// Without a formation leader only the head of the group sees the list.
void CHUD_ContactList::AddGroupMembers(CShip const* playerShip)
{
    int const memberCount = (int)GetFormationMemberCount();
    if (WatchedObject(playerShip->GetFormationLeader()) == nullptr &&
        (memberCount == 0 || GetFormationMemberID(0) != playerShip->GetID()))
    {
        return;
    }
    for (int member = 0; member < memberCount; ++member)
    {
        unsigned const memberID = GetFormationMemberID((unsigned)member);
        if (memberID != 0)
        {
            AddShipByID(memberID);
        }
    }
}

void CHUD_ContactList::AddShipByID(unsigned shipID)
{
    CClientGameobj* const gameobj = ClientObjDB_FindObject(shipID, ClientGameobjKind::SHIP);
    if (gameobj == nullptr)
    {
        return;
    }
    CShip const* const ship = AsShip(gameobj->Cobject());
    if (ship != nullptr)
    {
        AddShipEntry(ship, gameobj);
    }
}

// NPC ships need a faction and must be in the range of the scanner. Players are listed at any
// distance.
void CHUD_ContactList::AddShipContacts(IObjRW* player, Vector const& playerPos, float rangeSq, unsigned excludeID)
{
    if (!((m_FilterMode == CONTACT_FILTER_IMPORTANT && s_ImportantShowsShips) ||
          m_FilterMode == CONTACT_FILTER_SHIPS || m_FilterMode == CONTACT_FILTER_ALL))
    {
        return;
    }
    ClientGameobjKind const shipKind = ClientGameobjKind::SHIP;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&shipKind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        CShip const* const ship = AsShip(gameobj->Cobject());
        if (ship == nullptr)
        {
            continue;
        }
        if (ship->GetCloakPercentage() >= 1.0f)
        {
            continue;
        }
        if (ship->GetID() == excludeID)
        {
            continue;
        }
        // Players also outside of the range.
        Vector const offset = ship->GetPosition() - playerPos;
        IObjRW* const gameobjRw = gameobj;
        bool inRange = false;
        if (gameobjRw != player)
        {
            double const distSq = (double)offset.y * offset.y + (double)offset.z * offset.z +
                                  (double)offset.x * offset.x;
            inRange = distSq < rangeSq;
        }
        if (!inRange && (!ship->IsPlayer() || gameobjRw == player))
        {
            continue;
        }

        AttitudeClass const attitude = gameobj->GetCachedAttitude();
        if (!ship->IsPlayer())
        {
            int const vibe = (int)ship->GetVibe();
            unsigned group = 0;
            if (Reputation::Vibe::GetAffiliation(vibe, group, false) != VIBE_RESULT_OK ||
                group == NO_AFFILIATION)
            {
                continue;
            }
        }
        if (ship->IsPlayer())
        {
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
        ContactKind const kind = NPCShipKind(ship);
        // Hostile ships are shown with every filter for ships, freighters and fighters only when
        // their key allows it.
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

// Up to the limit of the scanner, measured to the surface, or else 14 km.
void CHUD_ContactList::AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID)
{
    if (m_FilterMode != CONTACT_FILTER_LOOT && m_FilterMode != CONTACT_FILTER_ALL)
    {
        return;
    }
    ClientGameobjKind const lootKind = ClientGameobjKind::LOOT;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&lootKind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        if (gameobj->GetID() == excludeID)
        {
            continue;
        }
        if (limited)
        {
            if (IsSurfaceBeyond(gameobj, playerPos, rangeLimit))
            {
                continue;
            }
        }
        else
        {
            if (LengthSquaredX87(gameobj->GetPosition() - playerPos) > NEAR_RANGE_SQ)
            {
                continue;
            }
        }
        m_Contacts.push_back(HUDContactEntry(CONTACT_LOOT, gameobj, 0.0f, 0, 0));
    }
}

// The large solars come from a list of their own, because the spatial query does not reach their
// centers.
void CHUD_ContactList::AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, unsigned excludeID)
{
    if (!((m_FilterMode == CONTACT_FILTER_IMPORTANT && s_ImportantShowsSolars) ||
          m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL ||
          m_FilterMode == CONTACT_FILTER_LOOT))
    {
        return;
    }
    AddLargeSolars(playerPos, limited, rangeLimit, excludeID);
    AddNearbySolars(playerPos, limited, rangeLimit, excludeID);
}

void CHUD_ContactList::AddLargeSolars(Vector const& playerPos, bool limited, float rangeLimit,
                                      unsigned excludeID)
{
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
        if (solar == nullptr || solar->GetID() == excludeID)
        {
            continue;
        }
        if (limited && IsSurfaceBeyond(gameobj, playerPos, rangeLimit))
        {
            continue;
        }
        double const distSq = LengthSquaredX87(eqObj->GetPosition() - playerPos);
        AddSolarByType(solar, gameobj, distSq, m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL);
    }
}

// Within s_SolarQueryRadius of the player, without the large solars.
void CHUD_ContactList::AddNearbySolars(Vector const& playerPos, bool limited, float rangeLimit,
                                       unsigned excludeID)
{
    // Null in a system without solars.
    ISpatialPartition* const spatial =
        GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    Geometry::Sphere query;
    query.center = playerPos;
    query.radius = s_SolarQueryRadius;
    SpatialQueryResult result;
    result.Capacity = (unsigned)_countof(result.Items);
    result.Count = 0;
    if (spatial == nullptr || SpatialFill(spatial, &query, &result) == 0)
    {
        return;
    }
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
        CSimple const* const simple = AsSimple(object);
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
        double const dx = (double)simple->GetPosition().x - playerPos.x;
        double const dy = (double)simple->GetPosition().y - playerPos.y;
        double const dz = (double)simple->GetPosition().z - playerPos.z;
        double const distSq = dx * dx + dy * dy + dz * dz;
        AddSolarByType(simple, gameobj, distSq, m_FilterMode == CONTACT_FILTER_LOOT || m_FilterMode == CONTACT_FILTER_ALL);
    }
}

// Adds a row when the filter shows this type. distSq is the square of the distance to the player.
void CHUD_ContactList::AddSolarByType(CSimple const* simple, CClientGameobj* gameobj, double distSq,
                                      bool depotsShown)
{
    bool const solarsShown = m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL;
    AttitudeClass const attitude = gameobj->GetCachedAttitude();
    // Hostile solars within 14 km are important.
    bool const nearbyHostile = attitude == ATTITUDE_HOSTILE && m_FilterMode == CONTACT_FILTER_IMPORTANT &&
                               distSq < NEAR_RANGE_SQ;
    bool const shown = solarsShown || nearbyHostile;
    unsigned const typeBits = simple->GetType();
    if ((typeBits & (OBJ_MOON | OBJ_PLANET | OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
    {
        if (HUDIsUnvisitedSolar(simple))
        {
            return;
        }
        if ((typeBits & OBJ_TRADELANE_RING) != 0)
        {
            if (!(distSq < NEAR_RANGE_SQ) || !shown)
            {
                return;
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
            return;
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
        return;
    }
    if (!(distSq < NEAR_RANGE_SQ))
    {
        return;
    }
    if (IsNomadEqObj(simple) && m_FilterMode != CONTACT_FILTER_LOOT)
    {
        if (attitude == ATTITUDE_HOSTILE || solarsShown)
        {
            m_Contacts.push_back(HUDContactEntry(CONTACT_NOMAD, gameobj, 0.0f, 0, 0));
        }
        return;
    }
    if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
    {
        if (!HUDIsUnvisitedSolar(simple) && shown)
        {
            m_Contacts.push_back(HUDContactEntry(CONTACT_WEAPON_PLATFORM, gameobj, 0.0f, 0, 0));
        }
        return;
    }
    if ((typeBits & OBJ_DESTROYABLE_DEPOT) == 0)
        return;

    if (!HUDIsUnvisitedSolar(simple) && (depotsShown || nearbyHostile))
    {
        m_Contacts.push_back(HUDContactEntry(CONTACT_LOOTABLE_DEPOT, gameobj, 0.0f, 0, 0));
    }
}

// The first waypoint of the player in this system and the first point of the route.
void CHUD_ContactList::AddWaypointContacts()
{
    if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
    {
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

// Rows that are there already are only marked. Watchers without an object are removed.
void CHUD_ContactList::AddWatchListContacts(unsigned excludeID)
{
    bool deadWatcher = false;
    std::list<BaseWatcher> const& watchList = GameobjWatchList();
    for (BaseWatcher const& watcher : watchList)
    {
        IObjRW* const watched = WatchedObject(watcher);
        if (watched == nullptr)
        {
            deadWatcher = true;
            continue;
        }
        CSimple const* const simple = AsSimple(watched->Cobject());
        if (simple == nullptr || simple->GetID() == excludeID)
        {
            continue;
        }
        ContactKind const kind = ClassifyContact(simple);
        if (kind == CONTACT_NONE)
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
        for (HUDContactEntry& entry : m_Contacts)
        {
            if (entry.Object() == watched)
            {
                entry.WatchListed = true;
                listed = true;
                break;
            }
        }
        if (!listed)
        {
            m_Contacts.push_back(HUDContactEntry(kind, watched, 0.0f, 0, 0));
            m_Contacts.back().WatchListed = true;
        }
    }
    if (deadWatcher)
    {
        GameobjWatchListRemove(nullptr);
    }
}

// Builds the list again when it is time. The rows are laid out again after that and after
// scrolling, otherwise only their icons and colors change.
// Retail: 0x004d24b0
void CHUD_ContactList::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_HUD) == 0 ||
        !GetClientMouseCursorDrawFlag() || GetPlayerObjRW() == nullptr || IsLetterboxVisible())
    {
        return;
    }
    if (g_HUDContactListRefreshRequested)
    {
        m_Dirty = true;
        g_HUDContactListRefreshRequested = false;
    }

    m_NameRefreshTimer = (float)(GetClientFrameTimeCapped() + m_NameRefreshTimer);
    for (int row = 0; row < CONTACT_LIST_ROWS; ++row)
    {
        m_RowLabels[row] = nullptr;
    }

    m_ImportantButton->SetLit(m_FilterMode == CONTACT_FILTER_IMPORTANT);
    m_ShipsButton->SetLit(m_FilterMode == CONTACT_FILTER_SHIPS);
    m_SolarButton->SetLit(m_FilterMode == CONTACT_FILTER_SOLARS);
    m_AllButton->SetLit(m_FilterMode == CONTACT_FILTER_ALL);
    m_LootButton->SetLit(m_FilterMode == CONTACT_FILTER_LOOT);

    bool const rebuilt = RebuildWhenDue();

    IObjRW* const player = GetPlayerObjRW();
    unsigned const playerTargetID = ShipTargetID(player);

    // The first visible row.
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

    for (int hidden = row; hidden < CONTACT_LIST_ROWS; ++hidden)
    {
        m_RangeTexts[hidden]->HideAndDeactivate();
        m_NameTexts[hidden]->HideAndDeactivate();
        m_Icons[hidden]->HideAndDeactivate();
    }

    m_Scroll->SetScrollRange(0, (int)m_Contacts.size() - 1);

    SwapRowLabels();
    CWinControl::Draw();
    SwapRowLabels();
    PostDraw();
}

// True when the list was built again.
bool CHUD_ContactList::RebuildWhenDue()
{
    double const timer = GetClientFrameTimeCapped() + m_RebuildTimer;
    m_RebuildTimer = (float)timer;
    if (!(timer >= s_RebuildSeconds) && !m_Dirty)
    {
        return false;
    }
    double const left = timer - s_RebuildSeconds;
    m_RebuildTimer = (float)left;
    if (left < 0.0)
    {
        m_RebuildTimer = 0.0f;
    }
    RebuildContacts();
    m_Dirty = false;
    return true;
}

// False when the object is gone or is a neutral NPC without a faction. The row then takes the
// next contact, and the list is built again in the next frame.
bool CHUD_ContactList::RefreshRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID)
{
    IObjRW* const obj = entry.Object();
    if (obj == nullptr)
    {
        if (entry.Kind != CONTACT_PLAYER_WAYPOINT && entry.Kind != CONTACT_BEST_PATH_WAYPOINT)
        {
            m_Dirty = true;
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

    bool const target =
        IsEntryTarget(&entry, playerTargetID, m_FilterMode != CONTACT_FILTER_ALL);
    SetRowIcon(row, entry.Kind, obj);

    ColorRGBA8 colour;
    if (entry.Kind == CONTACT_PLAYER_WAYPOINT || entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        colour = g_NNPaletteViolet;
    }
    else
    {
        ColorRGBA8 repColour = {0, 0, 0, 0};
        HUDReputationColor(&repColour, player, obj);
        colour = repColour;
        if (colour.r == g_NNPaletteWhite.r && colour.g == g_NNPaletteWhite.g &&
            colour.b == g_NNPaletteWhite.b)
        {
            CShip const* const ship = AsShip(obj->Cobject());
            if (ship != nullptr && !ship->IsPlayer())
            {
                int const vibe = (int)ship->GetVibe();
                unsigned group = 0;
                if (Reputation::Vibe::GetAffiliation(vibe, group, false) != VIBE_RESULT_OK ||
                    group == NO_AFFILIATION)
                {
                    m_Dirty = true;
                    return false;
                }
            }
        }
    }
    if (target)
    {
        colour = g_NNPaletteAmber;
    }
    else
    {
        Vector ray;
        Win3DCursorRay(&ray);
        PulseRowUnderCursor(row, ray, colour);
    }
    SetRowColour(row, colour);
    return true;
}

// False when the contact is not shown. The row then takes the next one.
bool CHUD_ContactList::LayOutRow(int row, HUDContactEntry& entry, IObjRW* player, unsigned playerTargetID,
                                 bool refreshNames)
{
    m_Icons[row]->ShowAndActivate();
    m_RangeTexts[row]->ShowAndActivate();
    m_NameTexts[row]->ShowAndActivate();

    IObjRW* const obj = entry.Object();
    if (obj == nullptr && entry.Kind != CONTACT_PLAYER_WAYPOINT &&
        entry.Kind != CONTACT_BEST_PATH_WAYPOINT)
    {
        m_Dirty = true;
        return false;
    }

    SetRowRange(row, entry);

    wchar_t name[ROW_NAME_CHARS];
    name[0] = 0;
    if (!SetRowName(row, entry, obj, player, refreshNames, name))
    {
        return false;
    }

    // Names of players have a font of their own and sit a little lower.
    CNNTextControl* const nameText = m_NameTexts[row];
    if (entry.Kind == CONTACT_OTHER_PLAYER || entry.Kind == CONTACT_GROUP_MEMBER)
    {
        if (m_RowLabels[row] == nullptr)
        {
            nameText->SetFont(m_PlayerNameFont);
        }
        nameText->RestoreHomeOffset();
        nameText->Offset.y = (float)(nameText->Offset.y - g_PlayerNameDrop);
    }
    else
    {
        if (m_RowLabels[row] == nullptr)
        {
            nameText->SetFont(m_HUDSmallFont);
        }
        nameText->RestoreHomeOffset();
    }
    nameText->SetOwnOffset(nameText->Offset);
    if (m_RowLabels[row] == nullptr)
    {
        m_NameTexts[row]->SetText(name);
    }

    bool const target = IsEntryTarget(&entry, playerTargetID, m_FilterMode != CONTACT_FILTER_ALL);
    SetRowIcon(row, entry.Kind, obj);

    ColorRGBA8 colour;
    if (entry.Kind == CONTACT_PLAYER_WAYPOINT || entry.Kind == CONTACT_BEST_PATH_WAYPOINT)
    {
        colour = g_NNPaletteViolet;
    }
    else
    {
        ColorRGBA8 repColour = {0, 0, 0, 0};
        HUDReputationColor(&repColour, player, obj);
        colour = repColour;
    }
    if (target)
    {
        colour = g_NNPaletteAmber;
    }
    else
    {
        Vector ray;
        Win3DCursorRay(&ray);
        PulseRowUnderCursor(row, ray, colour);
    }
    SetRowColour(row, colour);
    m_Icons[row]->SetToolTipIDs(CONTACT_TOOLTIP_IDS[entry.Kind]);
    return true;
}

// The chat icon while the object speaks in the comm window.
void CHUD_ContactList::SetRowIcon(int row, ContactKind kind, IObjRW* obj)
{
    ButtonMontageTile* tile = m_Tiles[kind];
    char const* path = CONTACT_ICON_PATHS[kind];
    if (obj != nullptr && HUDCommIsWatchedObjectID(obj->GetID()))
    {
        tile = m_ChatTile;
        path = CONTACT_CHAT_ICON_PATH;
    }
    if (strcmp(m_Icons[row]->GetMeshPath(), path) != 0)
    {
        m_Icons[row]->SetMesh(path, nullptr);
        m_Icons[row]->MontageTile = tile;
    }
}

// Pulses while the mouse is over the row.
void CHUD_ContactList::PulseRowUnderCursor(int row, Vector const& ray, ColorRGBA8& colour)
{
    if ((m_Icons[row]->HitTest(&ray) || m_RangeTexts[row]->HitTest(&ray) ||
         m_NameTexts[row]->HitTest(&ray)) &&
        !HUDIsMousePickBlocked())
    {
        ColorRGBA8 pulsed = {0, 0, 0, 0};
        NNUIPulseBlendFrom(&pulsed, colour);
        colour = pulsed;
    }
}

void CHUD_ContactList::SetRowColour(int row, ColorRGBA8 const& colour)
{
    m_Icons[row]->SetColourOverride(colour, true);
    m_RangeTexts[row]->SetColourOverride(colour, true);
    m_NameTexts[row]->SetColourOverride(colour, true);
}

// Meters, then kilometers with one decimal place, then whole kilometers.
void CHUD_ContactList::SetRowRange(int row, HUDContactEntry const& entry)
{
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
        m_RangeTexts[row]->SetTextIDs(IDS_RANGE_FAR);
    }
}

// Uses the label of the object or makes a new one. refreshNames renews the names of trade lane
// rings, which can change direction. False for a ship without a name.
bool CHUD_ContactList::SetRowName(int row, HUDContactEntry const& entry, IObjRW* obj, IObjRW* player, bool refreshNames,
                                  wchar_t* name)
{
    if (obj == nullptr)
    {
        AppendWaypointName(entry, name);
        return true;
    }

    CClientGameobj* const gameobj = static_cast<CClientGameobj*>(obj);
    if (gameobj->HasValidHUDLabel() &&
        !(refreshNames && entry.Kind == CONTACT_TRADE_LANE))
    {
        m_RowLabels[row] = gameobj->GetHUDLabel();
        wcscat(name, L"???");
        return true;
    }

    CObject const* const object = obj->Cobject();
    CShip const* const ship = AsShip(object);
    if (ship != nullptr)
    {
        bool const named = (!ship->IsPlayer() && !entry.WatchListed)
                               ? AppendNPCShipName(ship, name)
                               : AppendPlayerShipName(ship, entry, player, name);
        if (named)
        {
            m_RowLabels[row] = ApplyRowLabel(gameobj, ship->IsPlayer() ? m_PlayerNameFont : m_HUDSmallFont,
                                             name);
            return true;
        }
    }

    if (entry.Kind == CONTACT_SHIP || entry.Kind == CONTACT_FREIGHTER || entry.Kind == CONTACT_TRANSPORT)
    {
        return false;
    }
    CSimple const* const simple = AsSimple(object);
    if (simple == nullptr)
    {
        wcscat(name, L"???");
        return true;
    }
    if (entry.Kind == CONTACT_NOMAD && (simple->GetType() & OBJ_SHIP_MASK) != 0)
    {
        return false;
    }
    if (HUDIsUnvisitedSolar(simple))
    {
        wchar_t typeName[0x80];
        IDsInto(HUDObjectTypeIDs(simple), typeName, _countof(typeName));
        wcscat(name, typeName);
        return true;
    }
    AppendObjectName(simple, name);
    m_RowLabels[row] = ApplyRowLabel(gameobj, m_HUDSmallFont, name);
    return true;
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_ContactList> s_HUDContactListFactory("ContactList");
} // namespace
