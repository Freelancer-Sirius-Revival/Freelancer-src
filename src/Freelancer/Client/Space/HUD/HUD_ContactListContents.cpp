// Which objects the contact list contains.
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
#include "Common/Fonts/FontString.h"
#include "Core/FrameTimer.h"
#include "HUD_Core.h"
#include "HUDTarget.h"
#include "HUD_Waypoint.h"
#include "Space/PlayerGroup.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Interface/Win3D.h"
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

// Variables and helpers local to this file.
namespace
{
    float s_SolarQueryRadius = 14000.0f;
    bool s_ImportantShowsShips = true;
    bool s_ImportantShowsSolars = true;
    bool s_ImportantShowsHostileFreighters = true;
    bool s_ImportantShowsHostileFighters = true;

    const DecompExtended::Key CONTENTS_KEYS[] = {
        DecompExtended::Float("ContactList", "solar_range", &s_SolarQueryRadius, 14000.0f,
                            DecompExtended::SIDE_CLIENT, "m",
                            "Range of stations, planets, jump gates and other solars that are "
                            "not large. Lane rings, platforms, depots and nomads keep 14000 m. "
                            "Multiplayer advantage: solars listed at a longer range.")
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
    };

    DecompExtended::Registration s_ContentsKeysRegistration(CONTENTS_KEYS);

    // The rows contain the target of the player. Otherwise RebuildContacts adds it.
    bool s_ContactTargetListed = false;
    WorldObjectID s_ContactTargetID = NO_OBJECT_ID;
    Vector s_ContactPlayerPos = {0.0f, 0.0f, 0.0f};

    float const UNLIMITED_RANGE = 1.0e30f;
    float const NEAR_RANGE = 14000.0f;
    float const NEAR_RANGE_SQ = NEAR_RANGE * NEAR_RANGE;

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
        PlayerGroupID const group = ship->GroupID;
        if (group != NO_PLAYER_GROUP_ID)
        {
            IObjRW* const player = GetPlayerObjRW();
            CShip const* const playerShip = HUDShipOfObjRw(player);
            if (playerShip != nullptr && playerShip->GroupID == group)
            {
                return CONTACT_GROUP_MEMBER;
            }
        }
        return CONTACT_OTHER_PLAYER;
    }

    // Meters from the player, for an object to its surface. 0 for an index outside of the list.
    float PlayerWaypointDistance(int index)
    {
        if (index >= GetPlayerWaypointCount())
        {
            return 0.0f;
        }
        PlayerWaypointRecord const* const record = GetPlayerWaypoint(index);
        float distance = (float)LengthX87(record->Pos - s_ContactPlayerPos);
        if (record->ObjectID == NO_OBJECT_ID)
        {
            return distance;
        }
        CClientGameobj const* const gameobj = ClientObjDB_FindObject(record->ObjectID, ANY_GAMEOBJ_KIND);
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
        BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
        Vector pos;
        StarSystemID system = NO_SYSTEM_ID;
        if (!waypoint->ResolvePosition(&pos, &system))
        {
            return 0.0f;
        }
        if (system != Universe::GetSystem(GetPlayerStarSystemID())->GetID())
        {
            return 0.0f;
        }
        float distance = (float)LengthX87(pos - s_ContactPlayerPos);
        IObjRW const* const resolved = waypoint->ResolveObject();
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
    bool IsSurfaceBeyond(CClientGameobj const* gameobj, Vector const& pos, float rangeLimit)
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

    WorldObjectID FirstBestPathObjectID()
    {
        if (BestPathGetWaypointCount() <= 0)
        {
            return NO_OBJECT_ID;
        }
        BestPathWaypoint const* const first = BestPathGetWaypoint(0);
        if (first == nullptr)
        {
            return NO_OBJECT_ID;
        }
        IObjRW const* const resolved = first->ResolveObject();
        return resolved != nullptr ? resolved->GetID() : NO_OBJECT_ID;
    }
} // namespace

// The row shows the target. A waypoint row also counts when CHUD_Waypoint lies at its
// position, and with byObject when its object is the target.
// Retail: 0x004d4120
bool IsEntryTarget(HUDContactEntry const* entry, WorldObjectID targetID, bool byObject)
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
        PlayerWaypointRecord const* const record = GetPlayerWaypoint(index);
        if (CHUD_Waypoint::GetInstance()->IsWaypointAt(&record->Pos))
        {
            return true;
        }
        return byObject && record->ObjectID != NO_OBJECT_ID && record->ObjectID == targetID;
    }
    if (entry->Kind != CONTACT_BEST_PATH_WAYPOINT)
        return false;

    int const index = entry->Index;
    if (index >= BestPathGetWaypointCount())
    {
        return false;
    }
    BestPathWaypoint const* const waypoint = BestPathGetWaypoint(index);
    Vector pos;
    StarSystemID system = NO_SYSTEM_ID;
    if (waypoint->ResolvePosition(&pos, &system) &&
        CHUD_Waypoint::GetInstance()->IsWaypointAt(&pos))
    {
        return true;
    }
    IObjRW const* const object = waypoint->ResolveObject();
    return byObject && object != nullptr && object->GetID() == targetID;
}

// Sets the distance for the sort, from the player to the surface of the object, and notes when
// this is the target.
// Retail: 0x004cf030
HUDContactEntry::HUDContactEntry(ContactKind kind, IObjRW const* obj, int index)
    : Kind(kind)
    , Distance(0.0f)
    , ID(NO_OBJECT_ID)
    , Index(index)
    , WatchListed(false)
{
    Watcher.Set(obj);

    IObjRW const* const watched = Object();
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
            Distance = (float)(LengthX87(center - s_ContactPlayerPos) - radius);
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
void CHUD_ContactList::AddShipEntry(CShip const* ship, CClientGameobj const* gameobj)
{
    if (gameobj != nullptr)
        m_Contacts.push_back(HUDContactEntry(ClassifyContact(ship), gameobj));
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
    CShip const* const playerShip = HUDShipOfObjRw(player);
    if (playerShip == nullptr)
    {
        return;
    }

    s_ContactPlayerPos = player->GetPosition();
    Vector const playerPos = s_ContactPlayerPos;
    s_ContactTargetID = NO_OBJECT_ID;
    s_ContactTargetListed = false;
    WorldObjectID excludeID = NO_OBJECT_ID;

    // The object at the first waypoint of the route is left out; the waypoint has a row of its
    // own.
    if (m_FilterMode == CONTACT_FILTER_IMPORTANT || m_FilterMode == CONTACT_FILTER_ALL)
    {
        IObjRW const* const target = playerShip->GetTarget();
        if (target != nullptr)
            s_ContactTargetID = target->GetID();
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
    IObjRW const* const target = playerShip->GetTarget();
    if (target == nullptr || s_ContactTargetListed)
    {
        return;
    }
    CSimple const* const simple = ObjectCast<CSimple>(target->Cobject(), CObject::CLASS_SIMPLE);
    ContactKind const kind = ClassifyContact(simple);
    if (kind == CONTACT_NONE)
    {
        return;
    }
    CClientGameobj const* const gameobj = ClientObjDB_FindObject(simple->GetID(), ANY_GAMEOBJ_KIND);
    if (gameobj != nullptr)
    {
        m_Contacts.push_back(HUDContactEntry(kind, gameobj));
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

// A player with wingmen and without a leader is the leader.
void CHUD_ContactList::AddLeaderAndFollowers(CShip const* playerShip)
{
    IObjRW* leader = WatchedObject(playerShip->GetFormationLeader());
    if (leader == nullptr && !playerShip->GetFormationFollowerSlots().empty())
    {
        leader = GetPlayerObjRW();
    }
    if (leader == nullptr)
    {
        return;
    }
    CShip const* const leaderShip = HUDShipOfObjRw(leader);
    if (leaderShip == nullptr)
    {
        return;
    }
    AddShipEntry(leaderShip, ClientObjDB_FindObject(leader->GetID(), ClientGameobjKind::SHIP));
    int const followerCount = (int)leaderShip->GetFormationFollowerSlots().size();
    for (int follower = 0; follower < followerCount; ++follower)
    {
        IObjRW const* const followerRw = leaderShip->GetFormationFollowerSlots()[follower].Get();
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
        WorldObjectID const memberID = GetFormationMemberID((unsigned)member);
        if (memberID != NO_OBJECT_ID)
        {
            AddShipByID(memberID);
        }
    }
}

void CHUD_ContactList::AddShipByID(WorldObjectID shipID)
{
    CClientGameobj* const gameobj = ClientObjDB_FindObject(shipID, ClientGameobjKind::SHIP);
    if (gameobj == nullptr)
    {
        return;
    }
    CShip const* const ship = HUDShipOfObjRw(gameobj);
    if (ship != nullptr)
    {
        AddShipEntry(ship, gameobj);
    }
}

// NPC ships need a faction and must be in the range of the scanner. Players are listed at any
// distance.
void CHUD_ContactList::AddShipContacts(IObjRW const* player, Vector const& playerPos, float rangeSq, WorldObjectID excludeID)
{
    if (!((m_FilterMode == CONTACT_FILTER_IMPORTANT && s_ImportantShowsShips) ||
          m_FilterMode == CONTACT_FILTER_SHIPS || m_FilterMode == CONTACT_FILTER_ALL))
    {
        return;
    }
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(ClientGameobjKind::SHIP); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
    {
        CShip const* const ship = HUDShipOfObjRw(gameobj);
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
        IObjRW const* const gameobjRw = gameobj;
        bool inRange = false;
        if (gameobjRw != player)
        {
            inRange = LengthSquaredX87(ship->GetPosition() - playerPos) < rangeSq;
        }
        if (!inRange && (!ship->IsPlayer() || gameobjRw == player))
        {
            continue;
        }

        AttitudeClass const attitude = gameobj->GetCachedAttitude();
        if (!ship->IsPlayer())
        {
            int const vibe = (int)ship->GetVibe();
            ReputationGroupID group = NO_AFFILIATION;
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
            m_Contacts.push_back(HUDContactEntry(OtherPlayerKind(ship), gameobjRw));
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
            m_Contacts.push_back(HUDContactEntry(kind, gameobjRw));
        }
    }
}

// Up to the limit of the scanner, measured to the surface, or else 14 km.
void CHUD_ContactList::AddLootContacts(Vector const& playerPos, bool limited, float rangeLimit, WorldObjectID excludeID)
{
    if (m_FilterMode != CONTACT_FILTER_LOOT && m_FilterMode != CONTACT_FILTER_ALL)
    {
        return;
    }
    for (CClientGameobj const* gameobj = ClientObjDB_GetKindHead(ClientGameobjKind::LOOT); gameobj != nullptr;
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
        m_Contacts.push_back(HUDContactEntry(CONTACT_LOOT, gameobj));
    }
}

// The large solars come from a list of their own, because the spatial query does not reach their
// centers.
void CHUD_ContactList::AddSolarContacts(Vector const& playerPos, bool limited, float rangeLimit, WorldObjectID excludeID)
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
                                      WorldObjectID excludeID)
{
    size_t largeIt = 0;
    for (CClientGameobj* gameobj = ClientObjDB_LargeSolarFirst(&largeIt); gameobj != nullptr;
         gameobj = ClientObjDB_LargeSolarNext(&largeIt))
    {
        CSolar const* const solar = ObjectCast<CSolar>(CObjectOfObjRW(gameobj), CObject::CLASS_SOLAR);
        if (solar == nullptr || solar->GetID() == excludeID)
            continue;
        if (solar->GetCloakPercentage() >= 1.0f || !solar->GetParentNickname().IsEmpty())
            continue;
        if (limited && IsSurfaceBeyond(gameobj, playerPos, rangeLimit))
        {
            continue;
        }
        double const distSq = LengthSquaredX87(solar->GetPosition() - playerPos);
        AddSolarByType(solar, gameobj, distSq, m_FilterMode == CONTACT_FILTER_SOLARS || m_FilterMode == CONTACT_FILTER_ALL);
    }
}

// Within s_SolarQueryRadius of the player, without the large solars.
void CHUD_ContactList::AddNearbySolars(Vector const& playerPos, bool limited, float rangeLimit,
                                       WorldObjectID excludeID)
{
    // Null in a system without solars.
    ISpatialPartition* const spatial =
        GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
    Geometry::Sphere query;
    query.center = playerPos;
    query.radius = s_SolarQueryRadius;
    SpatialQueryResult result;
    if (spatial == nullptr || SpatialFill(spatial, &query, &result) == 0)
    {
        return;
    }
    for (unsigned item = 0; item < result.Count; ++item)
    {
        CClientGameobj* const gameobj = static_cast<CClientGameobj*>(result.Items[item]);
        if (ClientObjDB_CountsAsLargeSolar(gameobj))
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
        CSimple const* const simple = ObjectCast<CSimple>(object, CObject::CLASS_SIMPLE);
        if (simple == nullptr)
        {
            continue;
        }
        if (eqObj != nullptr && IsObjectClass(eqObj, CObject::CLASS_SOLAR) &&
            !static_cast<CSolar const*>(eqObj)->GetParentNickname().IsEmpty())
        {
            continue;
        }
        if (limited && IsSurfaceBeyond(gameobj, playerPos, rangeLimit))
        {
            continue;
        }
        double const distSq = LengthSquaredX87(simple->GetPosition() - playerPos);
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
            if (distSq >= NEAR_RANGE_SQ || !shown)
            {
                return;
            }
            m_Contacts.push_back(HUDContactEntry(CONTACT_TRADE_LANE, gameobj));
        }
        else if ((typeBits & (OBJ_MOON | OBJ_PLANET)) != 0)
        {
            if (shown)
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_PLANET, gameobj));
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
                m_Contacts.push_back(HUDContactEntry(CONTACT_JUMP_GATE, gameobj));
            }
        }
        else if (shown)
        {
            m_Contacts.push_back(HUDContactEntry(CONTACT_STATION, gameobj));
        }
        return;
    }
    if (distSq >= NEAR_RANGE_SQ)
    {
        return;
    }
    if (IsNomadEqObj(simple) && m_FilterMode != CONTACT_FILTER_LOOT)
    {
        if (attitude == ATTITUDE_HOSTILE || solarsShown)
        {
            m_Contacts.push_back(HUDContactEntry(CONTACT_NOMAD, gameobj));
        }
        return;
    }
    if ((typeBits & (OBJ_SATELLITE | OBJ_WEAPONS_PLATFORM | OBJ_MISSION_SATELLITE)) != 0)
    {
        if (!HUDIsUnvisitedSolar(simple) && shown)
        {
            m_Contacts.push_back(HUDContactEntry(CONTACT_WEAPON_PLATFORM, gameobj));
        }
        return;
    }
    if ((typeBits & OBJ_DESTROYABLE_DEPOT) == 0)
        return;

    if (!HUDIsUnvisitedSolar(simple) && (depotsShown || nearbyHostile))
    {
        m_Contacts.push_back(HUDContactEntry(CONTACT_LOOTABLE_DEPOT, gameobj));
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
            PlayerWaypointRecord const* const record = GetPlayerWaypoint(waypoint);
            if (record != nullptr && record->SystemID == GetPlayerStarSystemID())
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_PLAYER_WAYPOINT, nullptr, waypoint));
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
            BestPathWaypoint const* const waypoint = BestPathGetWaypoint(point);
            if (waypoint->ResolveObject() != nullptr)
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_BEST_PATH_WAYPOINT, nullptr, point));
                continue;
            }
            Vector pos;
            StarSystemID pointSystem = NO_SYSTEM_ID;
            if (waypoint->ResolvePosition(&pos, &pointSystem) &&
                pointSystem == system->GetID())
            {
                m_Contacts.push_back(HUDContactEntry(CONTACT_BEST_PATH_WAYPOINT, nullptr, point));
            }
        }
    }
}

// Rows that are there already are only marked. Watchers without an object are removed.
void CHUD_ContactList::AddWatchListContacts(WorldObjectID excludeID)
{
    bool deadWatcher = false;
    std::list<BaseWatcher> const& watchList = GameobjWatchList();
    for (BaseWatcher const& watcher : watchList)
    {
        IObjRW const* const watched = WatchedObject(watcher);
        if (watched == nullptr)
        {
            deadWatcher = true;
            continue;
        }
        CSimple const* const simple = ObjectCast<CSimple>(watched->Cobject(), CObject::CLASS_SIMPLE);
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
            m_Contacts.push_back(HUDContactEntry(kind, watched));
            m_Contacts.back().WatchListed = true;
        }
    }
    if (deadWatcher)
    {
        GameobjWatchListRemove(nullptr);
    }
}
