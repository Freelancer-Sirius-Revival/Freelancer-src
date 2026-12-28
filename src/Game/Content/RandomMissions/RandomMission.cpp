// The data of a random mission and the loader that creates it for an offer or reads it from a
// saved game.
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
    constexpr unsigned int ZONE_QUERY_CAPACITY = 0x100;

    // The units of the search range that each step of the zone search uses up: a search around
    // a point, a trade lane, a jump.
    constexpr float ZONE_SEARCH_RANGE_COST = 10.0f;
    constexpr float TRADE_LANE_RANGE_COST = 10.0f;
    constexpr float JUMP_RANGE_COST = 45.0f;
} // namespace

// Types, variables and helpers local to this file.
namespace
{
    // The objective zones of the running missions. No new mission gets one of them.
    std::vector<SpaceZoneID> s_RmObjectiveZones;

    float s_RmZoneRangeScale = 300.0f;
    // The factions never picked as enemies, separated by commas ([RandomMission]
    // excluded_enemy_groups).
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

    bool IsExcludedEnemyGroup(ReputationGroupID groupID)
    {
        char name[0x40];
        char const* cursor = s_RmExcludedEnemyGroups;
        while ((cursor = DecompExtended::NextListItem(cursor, name, sizeof(name))) != nullptr)
        {
            ReputationGroupID excludedID = NO_AFFILIATION;
            pub::Reputation::GetReputationGroup(excludedID, name);
            if (excludedID == groupID)
                return true;
        }
        return false;
    }

    // The factions and jump objects already reported in the log.
    std::set<ReputationGroupID> s_ReportedFactionsWithoutProps;
    std::set<WorldObjectID> s_ReportedJumpsWithoutSystem;

    struct CRmZoneEnumerator : public pub::System::CZoneEnumerator
    {
        std::vector<SpaceZoneID> Zones;

        void OnZone(SpaceZoneID const* zoneID, INIReader* /*Reader*/) override
        {
            Zones.push_back(*zoneID);
        }
    };

    // Adds the zones around position whose mission_type is lawful or unlawful, each once.
    void CollectMissionZones(CSystemInfo* system, Vector const& position, float radius,
                             std::vector<SpaceZoneID>* outZones)
    {
        SpaceZoneID zoneIDs[ZONE_QUERY_CAPACITY];
        unsigned int count = 0;
        pub::System::InZones(system->GetSystemID(), position, radius, zoneIDs,
                             ZONE_QUERY_CAPACITY, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            SystemZone const* zone = system->FindZone(zoneIDs[index]);
            if (zone != nullptr && (zone->Lawful || zone->Unlawful))
                AppendUnique(outZones, zoneIDs[index]);
        }
    }

    // Adds the factions of the zone's population that are hostile to offerGroup, without the
    // excluded ones, each once.
    void CollectHostileGroups(SpaceZoneID zoneID, ReputationGroupID offerGroup,
                              std::vector<ReputationGroupID>* outGroups)
    {
        WeightedVector<ReputationGroupID> const* population = nullptr;
        pub::Zone::GetPopulation(zoneID, population);
        ReputationGroupID const offerGroupID = offerGroup;
        for (auto const& [groupID, weight] : population->Items)
        {
            if (IsExcludedEnemyGroup(groupID))
                continue;
            // Stays 0 for an unknown faction.
            float feeling = 0.0f;
            pub::Reputation::GetReputation(offerGroupID, groupID, feeling);
            if (feeling < REP_NEUTRAL_HOSTILE || feeling == REP_NEUTRAL_HOSTILE)
                AppendUnique(outGroups, groupID);
        }
    }

    // Does not call rand for a single id.
    template <typename IDType>
    IDType PickRandomID(std::vector<IDType> const& ids)
    {
        int const count = (int)ids.size();
        int index = 0;
        if (count - 1 != 0)
            index = RandomIndex(count);
        return ids[index];
    }
} // namespace

// *outMission is null when there is no memory; the result is always true.
// Retail: 0x06ef0600
bool CRandomMissionData::Create(CRandomMissionData** outMission)
{
    *outMission = new (std::nothrow) CRandomMissionData();
    return true;
}

// Other missions can use the objective zone again.
// Retail: 0x06ef06d0
CRandomMissionData::~CRandomMissionData()
{
    if (ObjectiveZone != NO_ZONE_ID)
    {
        std::vector<SpaceZoneID>::iterator it =
            std::find(s_RmObjectiveZones.begin(), s_RmObjectiveZones.end(), ObjectiveZone);
        if (it != s_RmObjectiveZones.end())
            s_RmObjectiveZones.erase(it);
    }
}

// FinalizeMission builds the same offer again from the seed.
// Retail: 0x06ef0810
void CRandomMissionData::Save(FILE* file)
{
    CRmMissionDataBase::Save(file);
    fprintf(file, "enemy_group = %u\n", (unsigned int)EnemyGroup);
    fprintf(file, "dest_sys = %u\n", (unsigned int)DestSys);
    fprintf(file, "objective_pos = %g,%g,%g\n", (double)ObjectivePos.x,
            (double)ObjectivePos.y, (double)ObjectivePos.z);
    fprintf(file, "objective_zone = %u\n", (unsigned int)ObjectiveZone);
    fprintf(file, "random_seed = %u\n", RandomSeed);
    fprintf(file, "\n");
}

// The position is read as whole numbers, although Save writes decimals.
// Retail: 0x06ef0890
void CRandomMissionData::LoadValue(INIReader* reader)
{
    CRmMissionDataBase::LoadValue(reader);
    if (reader->IsValue("enemy_group"))
    {
        EnemyGroup = (ReputationGroupID)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("dest_sys"))
    {
        DestSys = (StarSystemID)reader->GetValueInt(0);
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
        ObjectiveZone = (SpaceZoneID)reader->GetValueInt(0);
        AppendUnique(&s_RmObjectiveZones, ObjectiveZone);
        return;
    }
    if (reader->IsValue("random_seed"))
        RandomSeed = (unsigned int)reader->GetValueInt(0);
}

// The saved seed gives the same offer again when the mission is loaded. RM_CREATE_NO_OFFER when
// no offer fits.
// Retail: 0x06ef09c0
int CRandomMissionLoader::FinalizeMission()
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

    RefHandle<CRmOffer> offer;
    std::srand(m_Mission->RandomSeed);
    if (BuildRmOffer(&query, &offer, &m_Mission->TreePath))
    {
        m_Mission->Offers.push_back(offer);
        m_Mission->Description = offer->Text;
    }

    if (m_Mission->Offers.empty())
        result = RM_CREATE_NO_OFFER;
    return result;
}

// *outMission gets no reference of its own.
// Retail: 0x06ef0b00
bool CRandomMissionLoader::Load(INIReader* reader, CRandomMissionData** outMission,
                                GameClientID playerID)
{
    bool loaded = false;
    INIReader::State savedState;
    reader->GetState(savedState);
    reader->Reset();

    CRandomMissionData::Create(m_Mission.GetAddress());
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
        loaded = FinalizeMission() == RM_CREATE_OK;
    }

    reader->SetState(savedState);
    *outMission = m_Mission;
    return loaded;
}

// The title names the system of m_Mission, not of the argument.
// Retail: 0x06ef0be0
void CRandomMissionLoader::GetOfferDescription(CRandomMissionData const* mission,
                                               MissionVendorOfferDescription* outDescription)
{
    outDescription->BaseID = mission->OfferBase;
    // The mission classes have the order of RmMissionType.
    outDescription->MissionClass =
        (unsigned int)mission->Offers.front()->Type + MISSION_CLASS_DESTROY;

    outDescription->Title.BeginMadLib(0x734);
    outDescription->Title.AppendSystem(m_Mission->DestSys);

    outDescription->Description.BeginMadLib(0x72a);
    unsigned int groupNameID = 0;
    pub::Reputation::GetGroupName(mission->OfferGroup, groupNameID);
    outDescription->Description.AppendString(groupNameID);

    outDescription->Briefing = mission->Description;
    outDescription->Reward = (unsigned int)mission->Reward;
    outDescription->Filter = mission->PlayerID;
}

// Blocked when a connection is missing, or a gate is locked for the player or for everybody.
// Retail: 0x06ef0c90
bool CRandomMissionLoader::IsRouteBlocked(StarSystemID fromSystem, StarSystemID toSystem,
                                          GameClientID playerID) const
{
    if (fromSystem == toSystem)
        return false;
    if (fromSystem == NO_SYSTEM_ID || toSystem == NO_SYSTEM_ID || playerID == NO_CLIENT_ID)
        return true;

    bool blocked = false;
    std::vector<WorldObjectID> lockedGates;
    CollectContentGateLocks(playerID, lockedGates);
    StarSystemID current = fromSystem;
    while (current != toSystem)
    {
        WorldObjectID const connection =
            GetNextHopConnectionObject(current, toSystem, m_Mission->JumpPref);
        if (connection == NO_OBJECT_ID)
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

// Tests m_Mission. outReason and outCode are set only for a blocked route.
// Retail: 0x06ef0dc0
bool CRandomMissionLoader::CanAccept(CRandomMissionData const* /*mission*/, FmtStr* outReason,
                                     int* outCode)
{
    bool blocked = false;
    StarSystemID offerSystem = NO_SYSTEM_ID;
    pub::GetSystem(offerSystem, m_Mission->OfferBase);
    if (offerSystem == m_Mission->DestSys)
        return !blocked;

    blocked = IsRouteBlocked(offerSystem, m_Mission->DestSys, m_Mission->PlayerID);
    if (blocked)
    {
        outReason->BeginMadLib(0x740);
        *outCode = RM_REFUSAL_ROUTE_BLOCKED;
    }
    return !blocked;
}

// Does nothing without range.
// Retail: 0x06ef0e30
void CRandomMissionLoader::CollectZonesInRange(GameClientID /*playerID*/, CSystemInfo* system,
                                               Vector const& position, float range,
                                               std::vector<SpaceZoneID>* outZones)
{
    if (range <= 0.0f)
        return;
    CollectMissionZones(system, position, range * s_RmZoneRangeScale, outZones);
}

// Enters each trade lane nearby at its nearer end and searches again around its other end with
// the range that is left.
// Retail: 0x06ef0f20
void CRandomMissionLoader::CollectZonesAlongTradeLanes(GameClientID playerID,
                                                       CSystemInfo* system,
                                                       Vector const& position, float range,
                                                       std::vector<SpaceZoneID>* outZones)
{
    if (range <= TRADE_LANE_RANGE_COST)
        return;

    std::vector<TradeLane*> lanes;
    system->FindTradeLanesNear(position, range * s_RmZoneRangeScale, &lanes);
    for (TradeLane const* lane : lanes)
    {
        Vector const& start = lane->StartPosition;
        Vector const& end = lane->EndPosition;
        float const startDx = start.x - position.x;
        float const startDy = start.y - position.y;
        float const startDz = start.z - position.z;
        float const startDistSq = (float)(
            (double)startDz * startDz + (double)startDy * startDy +
            (double)startDx * startDx);
        float const endDx = end.x - position.x;
        float const endDy = end.y - position.y;
        float const endDz = end.z - position.z;
        float const endDistSq = (float)(
            (double)endDz * endDz + (double)endDy * endDy +
            (double)endDx * endDx);


        float distance = 0.0f;
        Vector exit;
        if (startDistSq < endDistSq)
        {
            distance = FastSqrt(startDistSq);
            exit = end;
        }
        else
        {
            distance = FastSqrt(endDistSq);
            exit = start;
        }

        if (distance <= 0.0f)
            continue;
        double const remaining = (double)range -
                                 (double)distance / s_RmZoneRangeScale - TRADE_LANE_RANGE_COST;
        if (remaining <= 0.0)
            continue;

        double const exitRangeExact = remaining - ZONE_SEARCH_RANGE_COST;
        float const exitRange = (float)exitRangeExact;
        if (exitRangeExact > 0.0)
            CollectMissionZones(system, exit, exitRange * s_RmZoneRangeScale, outZones);

        CollectZonesAlongTradeLanes(playerID, system, exit, exitRange, outZones);
        CollectZonesThroughJumps(playerID, system, exit, exitRange, outZones);
    }
}

// Searches again at the arrival point behind each usable jump with the range that is left.
// Retail: 0x06ef1240
void CRandomMissionLoader::CollectZonesThroughJumps(GameClientID playerID, CSystemInfo const* system,
                                                    Vector const& position, float range,
                                                    std::vector<SpaceZoneID>* outZones)
{
    if (range <= JUMP_RANGE_COST)
        return;

    // Marks an arrival point that was not found.
    constexpr float NO_ARRIVAL = 1e10f;

    // The jump type the offering faction prefers; 0 for any. PickObjectiveZone has tested the
    // props.
    ReputationGroupID offerGroupID = m_Mission->OfferGroup;
    FactionJumpPreference const jumpPreference = GetFactionProps(offerGroupID)->JumpPreference;

    for (unsigned int jumpIndex = 0; jumpIndex < system->GetJumps().size(); ++jumpIndex)
    {
        SystemJump const jump = system->GetJumps()[jumpIndex];

        float const dx = position.x - jump.Position.x;
        float const dy = position.y - jump.Position.y;
        float const dz = position.z - jump.Position.z;
        double const distanceExact =
            std::sqrt((double)dz * dz + (double)dy * dy +
                      (double)dx * dx);
        float const distance = (float)distanceExact;
        if (distanceExact <= 0.0)
            continue;
        if (jumpPreference != FACTION_JUMP_ANY && (int)jumpPreference != (int)jump.Type)
            continue;

        double const remainingExact = (double)range -
                                      (double)distance / s_RmZoneRangeScale - JUMP_RANGE_COST;
        float const remaining = (float)remainingExact;
        if (remainingExact <= 0.0)
            continue;

        if (IsContentGateLocked(playerID, jump.GotoObject))
            continue;

        // A mod can name a system that does not exist.
        CSystemInfo* target = FindSystemInfo(jump.GotoSystem);
        if (target == nullptr)
        {
            if (s_ReportedJumpsWithoutSystem.insert(jump.ObjectID).second)
            {
                g_Fdump(FDUMP_ERROR,
                        "%s(%d) : *** ERROR: Jump object 0x%08x names goto system 0x%08x, which "
                        "does not exist; random missions do not search through it\n",
                        __FILE__, __LINE__, (unsigned int)jump.ObjectID, (unsigned int)jump.GotoSystem);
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
        if (arrival.x == NO_ARRIVAL || arrival.y == NO_ARRIVAL || arrival.z == NO_ARRIVAL)
            continue;

        double const arrivalRangeExact = (double)remaining - ZONE_SEARCH_RANGE_COST;
        float const arrivalRange = (float)arrivalRangeExact;
        if (arrivalRangeExact > 0.0)
            CollectMissionZones(target, arrival, arrivalRange * s_RmZoneRangeScale, outZones);

        CollectZonesAlongTradeLanes(playerID, target, arrival, arrivalRange, outZones);
        CollectZonesThroughJumps(playerID, target, arrival, arrivalRange, outZones);
    }
}

// A random zone that no other mission uses and whose mission_type fits the legality of the
// offering faction. 0 when there is none, or when the way to the picked zone is blocked.
// Retail: 0x06ef15b0
SpaceZoneID CRandomMissionLoader::PickObjectiveZone(GameClientID playerID, CSystemInfo* system,
                                                    Vector const& position, float range)
{
    RegisterRmDestSystem(system->GetSystemID());
    std::vector<SpaceZoneID> zones;
    SpaceZoneID picked = NO_ZONE_ID;

    // A faction without [FactionProps] gets no zone.
    ReputationGroupID offerGroup = m_Mission->OfferGroup;
    if (GetFactionProps(offerGroup) == nullptr)
    {
        // A faction that does not exist is logged when the base is read.
        if (offerGroup != NO_AFFILIATION && s_ReportedFactionsWithoutProps.insert(offerGroup).second)
        {
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: faction_prop.ini has no [FactionProps] for faction "
                    "0x%08x; its random missions are not offered\n",
                    __FILE__, __LINE__, (unsigned int)offerGroup);
        }
        return picked;
    }

    float const searchRange = range - ZONE_SEARCH_RANGE_COST;
    CollectZonesInRange(playerID, system, position, searchRange, &zones);
    CollectZonesAlongTradeLanes(playerID, system, position, searchRange, &zones);
    CollectZonesThroughJumps(playerID, system, position, searchRange, &zones);

    std::vector<SpaceZoneID>::iterator it = zones.begin();
    while (it != zones.end())
    {
        SystemZone const* zone = FindSystemInfo(pub::Zone::GetSystem(*it))->FindZone(*it);
        bool keep = false;
        if (std::find(s_RmObjectiveZones.begin(), s_RmObjectiveZones.end(), *it) ==
            s_RmObjectiveZones.end())
        {
            ReputationGroupID offerGroupID = m_Mission->OfferGroup;
            if (GetFactionProps(offerGroupID)->Legality == FACTION_LEGALITY_LAWFUL && zone->Lawful)
                keep = true;
            else if (GetFactionProps(offerGroupID)->Legality == FACTION_LEGALITY_UNLAWFUL &&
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
            picked = NO_ZONE_ID;
    }
    return picked;
}

// Looks in the zones near the position first, then in the whole system. NO_AFFILIATION when no
// faction is hostile.
// Retail: 0x06ef1810
ReputationGroupID CRandomMissionLoader::PickEnemyGroup(CSystemInfo const* system,
                                                       Vector const& position,
                                                       ReputationGroupID offerGroup)
{
    RegisterRmDestSystem(system->GetSystemID());
    std::vector<ReputationGroupID> groups;

    constexpr float ENEMY_SEARCH_RADIUS = 7500.0f;

    SpaceZoneID zoneIDs[ZONE_QUERY_CAPACITY];
    unsigned int count = 0;
    pub::System::InZones(system->GetSystemID(), position, ENEMY_SEARCH_RADIUS, zoneIDs,
                         ZONE_QUERY_CAPACITY, count);
    for (unsigned int index = 0; index < count; ++index)
        CollectHostileGroups(zoneIDs[index], offerGroup, &groups);

    if (groups.empty())
    {
        CRmZoneEnumerator enumerator;
        StarSystemID systemID = system->GetSystemID();
        pub::System::EnumerateZones(systemID, enumerator);
        for (SpaceZoneID zoneID : enumerator.Zones)
        {
            CollectHostileGroups(zoneID, offerGroup, &groups);
        }
    }

    if (groups.empty())
        return NO_AFFILIATION;
    return PickRandomID(groups);
}

// Searches from the dock of the offering base in the player's system. In multiplayer the range
// grows with the number of players in the system. *outMission gets the mission also when the
// result is an error, without a reference of its own; it is null only when there is no memory.
// Retail: 0x06ef1c70
int CRandomMissionLoader::CreateMission(RmMissionRequest const* request,
                                        CRandomMissionData** outMission)
{
    int const noObjective = RM_CREATE_NO_OBJECTIVE;
    constexpr float REP_REWARD = 0.15f;
    constexpr float REP_HIT = -0.15f;
    // The range of the zone search, and how much each other player in the system adds in
    // multiplayer.
    constexpr float BASE_SEARCH_RANGE = 90.0f;
    constexpr float SEARCH_RANGE_PER_OTHER_PLAYER = 30.0f;
    constexpr float MAX_SEARCH_RANGE = 300.0f;
    CRandomMissionData::Create(m_Mission.GetAddress());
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

    // Stays 0 when the base has no dock.
    Vector dockPosition = {};
    FindContentBaseInfo(m_Mission->OfferBase)->FindDockObject(&dockPosition);

    // A player between two systems gets no mission.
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
        int const otherPlayers = (int)(
            FindContentPlayerState(m_Mission->PlayerID)->GetSystemRecord()->GetPlayers()->size()) - 1;
        double scaled = (double)otherPlayers * SEARCH_RANGE_PER_OTHER_PLAYER + BASE_SEARCH_RANGE;
        if (scaled > MAX_SEARCH_RANGE)
            scaled = MAX_SEARCH_RANGE;
        range = (float)scaled;
    }

    SpaceZoneID const zone = PickObjectiveZone(m_Mission->PlayerID, system, dockPosition, range);
    if (zone == NO_ZONE_ID)
    {
        *outMission = m_Mission;
        return noObjective;
    }

    AppendUnique(&s_RmObjectiveZones, zone);
    m_Mission->DestSys = pub::Zone::GetSystem(zone);
    CSystemInfo const* destSystem = FindSystemInfo(m_Mission->DestSys);
    m_Mission->ObjectiveZone = zone;
    m_Mission->ObjectivePos = pub::Zone::GetPos(zone);
    m_Mission->EnemyGroup = PickEnemyGroup(destSystem, m_Mission->ObjectivePos, m_Mission->OfferGroup);
    if (m_Mission->EnemyGroup == NO_AFFILIATION)
    {
        StarSystemID baseSystemID = NO_SYSTEM_ID;
        pub::GetSystem(baseSystemID, m_Mission->OfferBase);
        CSystemInfo const* baseSystem = FindSystemInfo(baseSystemID);
        if (baseSystem == nullptr)
        {
            m_Mission->EnemyGroup = NO_AFFILIATION;
        }
        else
        {
            Vector origin = {0.0f, 0.0f, 0.0f};
            m_Mission->EnemyGroup = PickEnemyGroup(baseSystem, origin, m_Mission->OfferGroup);
        }
    }

    if (m_Mission->EnemyGroup != NO_AFFILIATION)
    {
        int const result = FinalizeMission();
        *outMission = m_Mission;
        return result;
    }
    *outMission = m_Mission;
    return RM_CREATE_NO_ENEMY_GROUP;
}

// Retail: 0x06ef0570
CRmMissionDataBase::~CRmMissionDataBase()
{
}

// Retail: 0x06f4d390
void CRmMissionDataBase::Save(FILE* file)
{
    fprintf(file, "offer_group = %d\n", (int)OfferGroup);
    fprintf(file, "offer_base = %u\n", (unsigned int)OfferBase);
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
        OfferGroup = (ReputationGroupID)reader->GetValueInt(0);
        return;
    }
    if (reader->IsValue("offer_base"))
    {
        OfferBase = (UniverseBaseID)reader->GetValueInt(0);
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

// Always true; *outLoader is null when there is no memory.
// Retail: 0x06f4d220
bool __cdecl CreateRandomMissionLoader(char const* /*MissionType*/,
                                       CRandomMissionLoader** outLoader)
{
    *outLoader = new (std::nothrow) CRandomMissionLoader();
    return true;
}

// Retail: 0x06f4d280
CRandomMissionLoader::~CRandomMissionLoader()
{
}

// Retail: 0x06ebf6f0
void CRandomMissionLoader::ReleaseMission(CRandomMissionData* /*Mission*/)
{
}
