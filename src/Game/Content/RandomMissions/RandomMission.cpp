// The random mission data (CRandomMissionData and its base CRmMissionDataBase) and the
// random mission loader (CRandomMissionLoader) declared in RandomMission.h, with the loader's
// helpers and factory.
//
// Retail: Content.dll.

#include "RandomMission.h"

#include "Bases/BaseDB.h"
#include "Core/ContentInternal.h"
#include "Core/IDLists.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "NPCs/FactionProps.h"
#include "RandomMissionDB.h"
#include "RandomMissionGen.h"
#include "RandomMissionOffer.h"
#include "SpaceSupport/GateLocks.h"
#include "Universe/SystemConnections.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Common/WeightedVector.h"
#include "X86Math/X86Math.h"
#include "Common/DecompExtended.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <set>
#include <vector>

// Constants local to this file.
namespace
{
    // Room for the zone ids of one pub::System::InZones query.
    constexpr unsigned int ZONE_QUERY_CAPACITY = 0x100;

    // Units of the zone search range spent on each step of the search: a search around a
    // point, entering a trade lane, using a jump.
    constexpr float ZONE_SEARCH_RANGE_COST = 10.0f;
    constexpr float TRADE_LANE_RANGE_COST = 10.0f;
    constexpr float JUMP_RANGE_COST = 45.0f;
} // namespace

// Types and helpers local to this file.
namespace
{
    // Metres per unit of the zone search range.
    float s_RmZoneRangeScale = 300.0f;
    // The groups never picked as a random mission's enemies, nicknames separated by commas
    // ([RandomMission] excluded_enemy_groups).
    char s_RmExcludedEnemyGroups[0x200] = "fc_n_grp";

    const DecompExtended::Key RANDOM_MISSION_ZONE_KEYS[] = {
        DecompExtended::Float("RandomMission", "zone_range_scale", &s_RmZoneRangeScale, 300.0f,
                            DecompExtended::SIDE_SERVER, "m per range unit",
                            "Metres per unit of the range (90, plus 30 per other player in "
                            "multiplayer, at most 300) within which a random mission looks for "
                            "objective zones near the base, along trade lanes and through jumps.")
            .AtLeast(1.0),
        DecompExtended::Text("RandomMission", "excluded_enemy_groups", s_RmExcludedEnemyGroups,
                           "fc_n_grp", DecompExtended::SIDE_SERVER,
                           "Groups, by nickname, that a random mission never picks as the enemy "
                           "from the zone populations.")
            .List(),
    };

    DecompExtended::Registration s_RandomMissionZoneKeysRegistration(RANDOM_MISSION_ZONE_KEYS);

    // Whether groupID is one of s_RmExcludedEnemyGroups.
    bool IsExcludedEnemyGroup(unsigned int groupID)
    {
        char name[0x40];
        char const* cursor = s_RmExcludedEnemyGroups;
        while ((cursor = DecompExtended::NextListItem(cursor, name, sizeof(name))) != nullptr)
        {
            unsigned int excludedID = NO_AFFILIATION;
            pub::Reputation::GetReputationGroup(excludedID, name);
            if (excludedID == groupID)
                return true;
        }
        return false;
    }

    // The factions and jump objects already reported by PickObjectiveZone and
    // CollectZonesThroughJumps.
    std::set<unsigned int> s_ReportedFactionsWithoutProps;
    std::set<unsigned int> s_ReportedJumpsWithoutSystem;

    // Collects every zone of a system for PickEnemyGroup; the reader is unused.
    struct CRmZoneEnumerator : public pub::System::CZoneEnumerator
    {
        std::vector<unsigned int> Zones;

        void OnZone(unsigned int const* zoneID, INIReader* /*Reader*/) override
        {
            Zones.push_back(*zoneID);
        }
    };

    // The zone filter of the three CollectZones functions: every zone of the InZones result
    // that system knows and whose mission_type is lawful or unlawful is appended once.
    void CollectMissionZones(CSystemInfo* system, Vector const& position, float radius,
                             std::vector<unsigned int>* outZones)
    {
        unsigned int zoneIDs[ZONE_QUERY_CAPACITY];
        unsigned int count = 0;
        pub::System::InZones(system->GetSystemID(), position, radius, zoneIDs,
                             ZONE_QUERY_CAPACITY, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            SystemZone* zone = system->FindZone(zoneIDs[index]);
            if (zone != nullptr && (zone->Lawful || zone->Unlawful))
                AppendUnique(outZones, zoneIDs[index]);
        }
    }

    // The population filter run twice by PickEnemyGroup: every populating group outside
    // [RandomMission] excluded_enemy_groups that offerGroup feels at or below -0.2 (greater and
    // unordered skip) is appended once.
    void CollectHostileGroups(unsigned int zoneID, int offerGroup,
                              std::vector<unsigned int>* outGroups)
    {
        WeightedVector<unsigned int> const* population = nullptr;
        pub::Zone::GetPopulation(zoneID, population);
        unsigned int const offerGroupID = (unsigned int)offerGroup;
        for (std::vector<std::pair<unsigned int, float>>::const_iterator it =
                 population->Items.begin();
             it != population->Items.end(); ++it)
        {
            if (IsExcludedEnemyGroup(it->first))
                continue;
            // 0 when GetReputation fails (-4, unknown group).
            float feeling = 0.0f;
            pub::Reputation::GetReputation(offerGroupID, it->first, feeling);
            if (feeling < -0.2f || feeling == -0.2f)
                AppendUnique(outGroups, it->first);
        }
    }

    // The random pick of PickObjectiveZone and PickEnemyGroup (signed division).
    unsigned int PickRandomID(std::vector<unsigned int> const& ids)
    {
        int const count = (int)ids.size();
        int index = 0;
        if (count - 1 != 0)
            index = RandomIndex(count);
        return ids[index];
    }
} // namespace

// =======================================================================================
// CRandomMissionData
// =======================================================================================

// Always returns true; *outMission is null when new fails.
// Retail: 0x06ef0600
bool CRandomMissionData::Create(CRandomMissionData** outMission)
{
    *outMission = new (std::nothrow) CRandomMissionData();
    return true;
}

// Make the objective zone available again before releasing the offers.
// Retail: 0x06ef06d0
CRandomMissionData::~CRandomMissionData()
{
    if (ObjectiveZone != 0)
    {
        std::vector<unsigned int>::iterator it =
            std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), ObjectiveZone);
        if (it != g_RmObjectiveZones.end())
            g_RmObjectiveZones.erase(it);
    }
    for (std::list<CRmOffer*>::iterator it = Offers.begin(); it != Offers.end(); ++it)
        (*it)->Release();
}

// Save the seed so FinalizeMission can repeat the tree walk on load.
// Retail: 0x06ef0810
void CRandomMissionData::Save(FILE* file)
{
    CRmMissionDataBase::Save(file);
    fprintf(file, "enemy_group = %u\n", EnemyGroup);
    fprintf(file, "dest_sys = %u\n", DestSys);
    fprintf(file, "objective_pos = %g,%g,%g\n", (double)ObjectivePos.x,
            (double)ObjectivePos.y, (double)ObjectivePos.z);
    fprintf(file, "objective_zone = %u\n", ObjectiveZone);
    fprintf(file, "random_seed = %u\n", RandomSeed);
    fprintf(file, "\n");
}

// The position is saved as floating point but read back as integers. The zone is
// appended once.
// Retail: 0x06ef0890
void CRandomMissionData::LoadValue(INIReader* reader)
{
    CRmMissionDataBase::LoadValue(reader);
    if (reader->IsValue("enemy_group"))
    {
        EnemyGroup = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("dest_sys"))
    {
        DestSys = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("objective_pos"))
    {
        ObjectivePos = {(float)reader->GetValueInt(0),
                        (float)reader->GetValueInt(1),
                        (float)reader->GetValueInt(2)};
        return;
    }
    if (reader->IsValue("objective_zone"))
    {
        ObjectiveZone = (unsigned int)reader->GetValueInt(0);
        AppendUnique(&g_RmObjectiveZones, ObjectiveZone);
        return;
    }
    if (reader->IsValue("random_seed"))
        RandomSeed = (unsigned int)reader->GetValueInt(0);
}

// =======================================================================================
// CRandomMissionLoader
// =======================================================================================

// The argument is not read (Load passes 1, CreateMission 0). srand(randomSeed)
// makes the tree walk repeat the saved mission. 2 when the offer list is still empty, else 0.
// Retail: 0x06ef09c0
int CRandomMissionLoader::FinalizeMission(int /*param1*/)
{
    int result = RM_CREATE_OK;
    RmOfferQuery query;
    query.OfferGroup = m_Mission->OfferGroup;
    query.EnemyGroup = m_Mission->EnemyGroup;
    query.Reward = m_Mission->Reward;
    query.RepReward = m_Mission->RepReward;
    query.RepHit = m_Mission->RepHit;
    query.OfferBase = m_Mission->OfferBase;
    query.Difficulty = m_Mission->Difficulty;
    query.ObjectiveZone = m_Mission->ObjectiveZone;
    query.ObjectivePos = m_Mission->ObjectivePos;
    query.PlayerID = m_Mission->PlayerID;
    query.DestSys = m_Mission->DestSys;

    RmRef<CRmOffer> offer;
    std::srand(m_Mission->RandomSeed);
    if (g_RandomMissionGenerator->BuildOffer(&query, offer.GetAddress(), &m_Mission->TreePath))
    {
        m_Mission->Offers.push_back(offer.Get());
        offer->AddRef();
        m_Mission->Description = offer->Text;
    }

    if (m_Mission->Offers.empty())
        result = RM_CREATE_NO_OFFER;
    return result;
}

// *outMission gets the new mission without an AddRef; a failed allocation gives null and
// false.
// Retail: 0x06ef0b00
bool CRandomMissionLoader::Load(INIReader* reader, CRandomMissionData** outMission,
                                unsigned int playerID)
{
    bool loaded = false;
    INIReader::State savedState;
    reader->GetState(savedState);
    reader->Reset();

    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
    CRandomMissionData::Create(&m_Mission);
    if (m_Mission == nullptr)
    {
        reader->SetState(savedState);
        *outMission = nullptr;
        return false;
    }
    m_Mission->PlayerID = playerID;

    while (reader->ReadHeader())
    {
        if (!reader->IsHeader("RandomMission"))
            continue;
        while (reader->ReadValue())
            m_Mission->LoadValue(reader);
        loaded = FinalizeMission(1) == RM_CREATE_OK;
    }

    reader->SetState(savedState);
    *outMission = m_Mission;
    return loaded;
}

// The title uses the system of the loader's own mission (m_Mission), not the argument's.
// OfferID and OfferKind are not written.
// Retail: 0x06ef0be0
void CRandomMissionLoader::GetOfferDescription(CRandomMissionData const* mission,
                                               MissionVendorOfferDescription* outDescription)
{
    outDescription->BaseID = mission->OfferBase;
    // The mission classes follow the RmMissionType values in order.
    outDescription->MissionClass =
        (unsigned int)mission->Offers.front()->Type + MISSION_CLASS_DESTROY;

    outDescription->Title.BeginMadLib(0x734);
    outDescription->Title.AppendSystem(m_Mission->DestSys);
    outDescription->Title.EndMadLib();

    outDescription->Description.BeginMadLib(0x72a);
    // GetGroupName always writes the name id.
    unsigned int groupNameID = 0;
    pub::Reputation::GetGroupName((unsigned int)mission->OfferGroup, groupNameID);
    outDescription->Description.AppendString(groupNameID);
    outDescription->Description.EndMadLib();

    outDescription->Briefing = mission->Description;
    outDescription->Reward = (unsigned int)mission->Reward;
    outDescription->Filter = mission->PlayerID;
}

// The route is walked one connection at a time; a missing hop or a gate locked for the
// player or everybody blocks it.
// Retail: 0x06ef0c90
bool CRandomMissionLoader::IsRouteBlocked(unsigned int fromSystem, unsigned int toSystem,
                                          unsigned int playerID)
{
    if (fromSystem == toSystem)
        return false;
    if (fromSystem == 0 || toSystem == 0 || playerID == 0)
        return true;

    bool blocked = false;
    std::vector<unsigned int> lockedGates;
    CollectContentGateLocks(playerID, lockedGates);
    unsigned int current = fromSystem;
    while (current != toSystem)
    {
        unsigned int const connection =
            GetNextHopConnectionObject(current, toSystem, m_Mission->JumpPref);
        if (connection == 0)
        {
            blocked = true;
            break;
        }
        if (std::find(lockedGates.begin(), lockedGates.end(), connection) != lockedGates.end())
        {
            blocked = true;
            break;
        }
        GetConnectionGotoSystem(current, connection, &current);
    }
    return blocked;
}

// Check the loader's mission. Only a blocked route writes the reason and rejection code.
// Retail: 0x06ef0dc0
bool CRandomMissionLoader::CanAccept(CRandomMissionData const* /*mission*/, FmtStr* outReason,
                                     int* outCode)
{
    bool blocked = false;
    unsigned int offerSystem = 0;
    pub::GetSystem(offerSystem, m_Mission->OfferBase);
    if (offerSystem == m_Mission->DestSys)
        return !blocked;

    blocked = IsRouteBlocked(offerSystem, m_Mission->DestSys, m_Mission->PlayerID);
    if (blocked)
    {
        outReason->BeginMadLib(0x740);
        outReason->EndMadLib();
        *outCode = 2;
    }
    return !blocked;
}

// Returns on range <= 0 and unordered.
// Retail: 0x06ef0e30
void CRandomMissionLoader::CollectZonesInRange(unsigned int /*playerID*/, CSystemInfo* system,
                                               Vector const* position, float range,
                                               std::vector<unsigned int>* outZones)
{
    if (!(range > 0.0f))
        return;
    CollectMissionZones(system, *position, range * s_RmZoneRangeScale, outZones);
}

// Needs range > 10. For every trade lane within range * s_RmZoneRangeScale the nearer end is
// the entry and the other the exit; the exit is searched again with the range left (the
// recursion also runs when it is <= 0 and returns at once).
// Retail: 0x06ef0f20
void CRandomMissionLoader::CollectZonesAlongTradeLanes(unsigned int playerID,
                                                       CSystemInfo* system,
                                                       Vector const* position, float range,
                                                       std::vector<unsigned int>* outZones)
{
    if (!(range > TRADE_LANE_RANGE_COST))
        return;

    std::vector<TradeLane*> lanes;
    system->FindTradeLanesNear(position, range * s_RmZoneRangeScale, &lanes);
    for (std::vector<TradeLane*>::iterator laneIt = lanes.begin(); laneIt != lanes.end();
         ++laneIt)
    {
        TradeLane const* lane = *laneIt;
        Vector const& start = lane->StartPosition;
        Vector const& end = lane->EndPosition;
        // Each difference is stored as a float; the sums of squares (z, y, x order) are
        // stored as floats too.
        float const startDx = start.x - position->x;
        float const startDy = start.y - position->y;
        float const startDz = start.z - position->z;
        float const startDistSq = (float)(
            (double)startDz * startDz + (double)startDy * startDy +
            (double)startDx * startDx);
        float const endDx = end.x - position->x;
        float const endDy = end.y - position->y;
        float const endDz = end.z - position->z;
        float const endDistSq = (float)(
            (double)endDz * endDz + (double)endDy * endDy +
            (double)endDx * endDx);


        // The start only when strictly nearer; unordered takes the end branch.
        float distance = 0.0f;
        Vector exit;
        if (startDistSq < endDistSq)
        {
            ContentMathEngine()->Sqrt(distance, startDistSq);
            exit = end;
        }
        else
        {
            ContentMathEngine()->Sqrt(distance, endDistSq);
            exit = start;
        }

        if (!(distance > 0.0f))
            continue;
        double const remaining = (double)range -
                                 (double)distance / s_RmZoneRangeScale - TRADE_LANE_RANGE_COST;
        if (!(remaining > 0.0))
            continue;

        // The recursion gets the float, the compare uses the unrounded value.
        double const exitRangeExact = remaining - ZONE_SEARCH_RANGE_COST;
        float const exitRange = (float)exitRangeExact;
        if (exitRangeExact > 0.0)
            CollectMissionZones(system, exit, exitRange * s_RmZoneRangeScale, outZones);

        CollectZonesAlongTradeLanes(playerID, system, &exit, exitRange, outZones);
        CollectZonesThroughJumps(playerID, system, &exit, exitRange, outZones);
    }
}

// Needs range > 45. For every usable jump the far system is loaded and its jump back
// (ObjectID == GotoObject) is the arrival point, searched again with the range left.
// Retail: 0x06ef1240
void CRandomMissionLoader::CollectZonesThroughJumps(unsigned int playerID, CSystemInfo* system,
                                                    Vector const* position, float range,
                                                    std::vector<unsigned int>* outZones)
{
    if (!(range > JUMP_RANGE_COST))
        return;

    // Never used.
    std::list<unsigned int> unusedList;

    // The coordinate of an arrival point not found yet.
    constexpr float NO_ARRIVAL = 1e10f;

    // The offering faction's jump preference (PickObjectiveZone has made sure the faction has
    // props); 0 = any jump type.
    unsigned int offerGroupID = (unsigned int)m_Mission->OfferGroup;
    int const jumpPreference = GetFactionProps(&offerGroupID)->JumpPreference;

    for (unsigned int jumpIndex = 0; jumpIndex < system->GetJumps().size(); ++jumpIndex)
    {
        SystemJump const jump = system->GetJumps()[jumpIndex];

        float const dx = position->x - jump.Position.x;
        float const dy = position->y - jump.Position.y;
        float const dz = position->z - jump.Position.z;
        double const distanceExact =
            std::sqrt((double)dz * dz + (double)dy * dy +
                      (double)dx * dx);
        float const distance = (float)distanceExact;
        if (!(distanceExact > 0.0))
            continue;
        if (jumpPreference != 0 && jumpPreference != jump.Type)
            continue;

        double const remainingExact = (double)range -
                                      (double)distance / s_RmZoneRangeScale - JUMP_RANGE_COST;
        float const remaining = (float)remainingExact;
        if (!(remainingExact > 0.0))
            continue;

        // The gate locked for this player or for everybody.
        if (IsContentGateLocked(&playerID, &jump.GotoObject))
            continue;

        // A jump whose goto names a system with no record leads nowhere.
        CSystemInfo* target = FindSystemInfo(&jump.GotoSystem);
        if (target == nullptr)
        {
            if (s_ReportedJumpsWithoutSystem.insert(jump.ObjectID).second)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: Jump object 0x%08x names goto system 0x%08x, which "
                        "does not exist; random missions do not search through it\n",
                        __FILE__, __LINE__, jump.ObjectID, jump.GotoSystem);
            }
            continue;
        }
        RegisterRmDestSystem(target->GetSystemID());

        bool found = false;
        Vector arrival = {NO_ARRIVAL, NO_ARRIVAL, NO_ARRIVAL};
        for (unsigned int backIndex = 0; backIndex < target->GetJumps().size(); ++backIndex)
        {
            if (target->GetJumps()[backIndex].ObjectID == jump.GotoObject)
            {
                arrival = target->GetJumps()[backIndex].Position;
                found = true;
                break;
            }
        }
        if (!found)
            continue;
        // Equal skips, unordered goes on.
        if (arrival.x == NO_ARRIVAL || arrival.y == NO_ARRIVAL || arrival.z == NO_ARRIVAL)
            continue;

        double const arrivalRangeExact = (double)remaining - ZONE_SEARCH_RANGE_COST;
        float const arrivalRange = (float)arrivalRangeExact;
        if (arrivalRangeExact > 0.0)
            CollectMissionZones(target, arrival, arrivalRange * s_RmZoneRangeScale, outZones);

        CollectZonesAlongTradeLanes(playerID, target, &arrival, arrivalRange, outZones);
        CollectZonesThroughJumps(playerID, target, &arrival, arrivalRange, outZones);
    }
}

// A candidate survives when it is not already an objective and the offering
// faction's Legality matches the zone's mission_type. 0 when none
// survives or the picked zone's route is blocked.
// Retail: 0x06ef15b0
unsigned int CRandomMissionLoader::PickObjectiveZone(unsigned int playerID, CSystemInfo* system,
                                                     Vector const* position, float range)
{
    RegisterRmDestSystem(system->GetSystemID());
    std::vector<unsigned int> zones;
    unsigned int picked = 0;

    // The zone search reads the offering faction's [FactionProps] (jump preference,
    // legality); a faction with none gets no objective zone.
    unsigned int offerGroup = (unsigned int)m_Mission->OfferGroup;
    if (GetFactionProps(&offerGroup) == nullptr)
    {
        if (s_ReportedFactionsWithoutProps.insert(offerGroup).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: faction_prop.ini has no [FactionProps] for faction "
                    "0x%08x; its random missions are not offered\n",
                    __FILE__, __LINE__, offerGroup);
        }
        return picked;
    }

    float const searchRange = range - ZONE_SEARCH_RANGE_COST;
    CollectZonesInRange(playerID, system, position, searchRange, &zones);
    CollectZonesAlongTradeLanes(playerID, system, position, searchRange, &zones);
    CollectZonesThroughJumps(playerID, system, position, searchRange, &zones);

    std::vector<unsigned int>::iterator it = zones.begin();
    while (it != zones.end())
    {
        unsigned int zoneSystemID = pub::Zone::GetSystem(*it);
        SystemZone* zone = FindSystemInfo(&zoneSystemID)->FindZone(*it);
        bool keep = false;
        if (std::find(g_RmObjectiveZones.begin(), g_RmObjectiveZones.end(), *it) ==
            g_RmObjectiveZones.end())
        {
            // The props (known to exist, see above) are looked up twice.
            unsigned int offerGroupID = (unsigned int)m_Mission->OfferGroup;
            if (GetFactionProps(&offerGroupID)->Legality == FACTION_LEGALITY_LAWFUL &&
                zone->Lawful)
                keep = true;
            else if (GetFactionProps(&offerGroupID)->Legality == FACTION_LEGALITY_UNLAWFUL &&
                     zone->Unlawful)
                keep = true;
        }
        if (keep)
            ++it;
        else
            it = zones.erase(it);
    }

    if (!zones.empty())
    {
        picked = PickRandomID(zones);
        if (IsRouteBlocked(system->GetSystemID(), pub::Zone::GetSystem(picked), playerID))
            picked = 0;
    }
    return picked;
}

// Hostile groups of the zones within 7500, else of every zone
// of the system; -1 when there is none.
// Retail: 0x06ef1810
unsigned int CRandomMissionLoader::PickEnemyGroup(CSystemInfo* system, Vector const* position,
                                                  int offerGroup)
{
    RegisterRmDestSystem(system->GetSystemID());
    std::vector<unsigned int> groups;

    // Radius around the objective searched for hostile populations first.
    constexpr float ENEMY_SEARCH_RADIUS = 7500.0f;

    unsigned int zoneIDs[ZONE_QUERY_CAPACITY];
    unsigned int count = 0;
    pub::System::InZones(system->GetSystemID(), *position, ENEMY_SEARCH_RADIUS, zoneIDs,
                         ZONE_QUERY_CAPACITY, count);
    for (unsigned int index = 0; index < count; ++index)
        CollectHostileGroups(zoneIDs[index], offerGroup, &groups);

    if (groups.empty())
    {
        CRmZoneEnumerator enumerator;
        unsigned int systemID = system->GetSystemID();
        pub::System::EnumerateZones(systemID, enumerator);
        for (std::vector<unsigned int>::iterator it = enumerator.Zones.begin();
             it != enumerator.Zones.end(); ++it)
        {
            CollectHostileGroups(*it, offerGroup, &groups);
        }
    }

    if (groups.empty())
        return NO_AFFILIATION;
    return PickRandomID(groups);
}

// A failed allocation of the mission gives RM_CREATE_NO_OFFER and a null *outMission. The
// search starts at the dock object of the offering base (which must exist) in
// the player's system with range 90, in multiplayer 90 + 30 per other player there, at most
// 300 (<= and unordered keep it). No zone, or a player without a system record, gives
// RM_CREATE_NO_OBJECTIVE, no enemy group RM_CREATE_NO_ENEMY_GROUP, else FinalizeMission's
// result. *outMission is the mission in every other case (no AddRef).
// Retail: 0x06ef1c70
int CRandomMissionLoader::CreateMission(RmMissionRequest const* request,
                                        CRandomMissionData** outMission)
{
    int const noObjective = RM_CREATE_NO_OBJECTIVE;
    // The rep_reward and rep_hit of every new random mission.
    constexpr float REP_REWARD = 0.15f;
    constexpr float REP_HIT = -0.15f;
    // The zone search range around the offering base: the single player value, raised per
    // other player in the system in multiplayer up to the maximum.
    constexpr float BASE_SEARCH_RANGE = 90.0f;
    constexpr float SEARCH_RANGE_PER_OTHER_PLAYER = 30.0f;
    constexpr float MAX_SEARCH_RANGE = 300.0f;
    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
    CRandomMissionData::Create(&m_Mission);
    if (m_Mission == nullptr)
    {
        *outMission = nullptr;
        return RM_CREATE_NO_OFFER;
    }
    m_Mission->RandomSeed = (unsigned int)std::rand();
    std::srand(m_Mission->RandomSeed);
    m_Mission->PlayerID = request->PlayerID;
    m_Mission->OfferBase = request->OfferBase;
    m_Mission->OfferGroup = request->OfferGroup;
    m_Mission->Difficulty = request->Difficulty;
    m_Mission->Reward = (int)RmDifficultyToMoney(m_Mission->Difficulty);
    m_Mission->RepReward = REP_REWARD;
    m_Mission->RepHit = REP_HIT;

    // Zero when the base has no dock object.
    Vector dockPosition = {};
    FindContentBaseInfo(&m_Mission->OfferBase)->FindDockObject(&dockPosition);

    // The requesting player must have a state. Between two systems it has no system record and
    // no zone to search.
    CSystemInfo* system = FindContentPlayerState(m_Mission->PlayerID)->GetSystemRecord();
    if (system == nullptr)
    {
        *outMission = m_Mission;
        return noObjective;
    }
    RegisterRmDestSystem(system->GetSystemID());

    float range = BASE_SEARCH_RANGE;
    if (!pub::SinglePlayer())
    {
        // The players in the system; a null begin counts 0.
        int const otherPlayers = (int)(
            FindContentPlayerState(m_Mission->PlayerID)->GetSystemRecord()->GetPlayers()->size()) - 1;
        double scaled = (double)otherPlayers * SEARCH_RANGE_PER_OTHER_PLAYER + BASE_SEARCH_RANGE;
        if (scaled > MAX_SEARCH_RANGE)
            scaled = MAX_SEARCH_RANGE;
        range = (float)scaled;
    }

    unsigned int const zone = PickObjectiveZone(m_Mission->PlayerID, system, &dockPosition, range);
    if (zone == 0)
    {
        *outMission = m_Mission;
        return noObjective;
    }

    AppendUnique(&g_RmObjectiveZones, zone);
    m_Mission->DestSys = pub::Zone::GetSystem(zone);
    CSystemInfo* destSystem = FindSystemInfo(&m_Mission->DestSys);
    m_Mission->ObjectiveZone = zone;
    m_Mission->ObjectivePos = pub::Zone::GetPos(zone);
    m_Mission->EnemyGroup = PickEnemyGroup(destSystem, &m_Mission->ObjectivePos, m_Mission->OfferGroup);
    if (m_Mission->EnemyGroup == NO_AFFILIATION)
    {
        unsigned int baseSystemID = 0;
        pub::GetSystem(baseSystemID, m_Mission->OfferBase);
        CSystemInfo* baseSystem = FindSystemInfo(&baseSystemID);
        if (baseSystem == nullptr)
        {
            m_Mission->EnemyGroup = NO_AFFILIATION;
        }
        else
        {
            Vector origin = {0.0f, 0.0f, 0.0f};
            m_Mission->EnemyGroup = PickEnemyGroup(baseSystem, &origin, m_Mission->OfferGroup);
        }
    }

    if (m_Mission->EnemyGroup != NO_AFFILIATION)
    {
        int const result = FinalizeMission(0);
        *outMission = m_Mission;
        return result;
    }
    *outMission = m_Mission;
    return RM_CREATE_NO_ENEMY_GROUP;
}

// =======================================================================================
// CRmMissionDataBase
// =======================================================================================

// Retail: 0x06ef0570
CRmMissionDataBase::~CRmMissionDataBase()
{
}

// Retail: 0x06f4d390
void CRmMissionDataBase::Save(FILE* file)
{
    fprintf(file, "offer_group = %d\n", OfferGroup);
    fprintf(file, "offer_base = %u\n", OfferBase);
    fprintf(file, "offer_ids = %d\n", OfferIDs);
    fprintf(file, "reward = %d\n", Reward);
    fprintf(file, "rep_reward = %g\n", (double)RepReward);
    fprintf(file, "rep_hit = %g\n", (double)RepHit);
    fprintf(file, "difficulty = %g\n", (double)Difficulty);
    fprintf(file, "jump_pref = %d\n", JumpPref);
}

// Retail: 0x06f4d420
void CRmMissionDataBase::LoadValue(INIReader* reader)
{
    if (reader->IsValue("offer_group"))
    {
        OfferGroup = reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("offer_base"))
    {
        OfferBase = (unsigned int)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("offer_ids"))
    {
        OfferIDs = reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("reward"))
    {
        Reward = reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("rep_reward"))
    {
        RepReward = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("rep_hit"))
    {
        RepHit = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("difficulty"))
    {
        Difficulty = reader->GetValueFloat(0);
        return;
    }
    if (reader->IsValue("jump_pref"))
        JumpPref = reader->GetValueInt(0);
}

// =======================================================================================
// CRandomMissionLoader factory and dtor
// =======================================================================================

// Returns true even when new fails.
// Retail: 0x06f4d220
bool __cdecl CreateRandomMissionLoader(char const* /*MissionType*/,
                                       CRandomMissionLoader** outLoader)
{
    *outLoader = new (std::nothrow) CRandomMissionLoader();
    return true;
}

// The mission is released through its ref-counted interface.
// Retail: 0x06f4d280
CRandomMissionLoader::~CRandomMissionLoader()
{
    if (m_Mission != nullptr)
    {
        m_Mission->Release();
        m_Mission = nullptr;
    }
}

// Empty.
// Retail: 0x06ebf6f0
void CRandomMissionLoader::ReleaseMission(CRandomMissionData* /*Mission*/)
{
}
