// The trade lanes of a system: building them from the rings, the ships in them and the attacks
// on them.
//
// Retail: Content.dll.

#include "SystemInfo.h"
#include "SystemZoneEnumerator.h"

#include "NPCs/Cargo.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Encounters/Formations.h"
#include "NPCs/FactionProps.h"
#include "SpaceSupport/SpacePop.h"
#include "Encounters/RandomEncounters.h"
#include "Core/ContentRef.h"
#include "Core/RandomIndex.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <utility>

size_t FindRingIndex(std::vector<TradeLaneRing> const& rings, WorldObjectID ringID)
{
    size_t index = 0;
    while (index < rings.size() && rings[index].ObjectID != ringID)
        ++index;
    return index;
}

// Helpers local to this file.
namespace
{
    TradeLaneRing MakeTradeLaneRing(TradeLaneRingInfo const& info)
    {
        TradeLaneRing ring;
        ring.ObjectID = info.ObjectID;
        ring.Position = info.Position;
        ring.Placement = info.Placement;
        ring.Reputation = info.Reputation;
        return ring;
    }

    // A radius of -1 stands for every lane.
    bool IsLaneNear(TradeLane const& lane, Vector const& position, float radius)
    {
        if (radius == -1.0f)
            return true;
        float const radiusSquared = radius * radius;
        Vector closest;
        return DistanceSquaredToSegment(position, lane.StartPosition, lane.EndPosition, &closest) <
               (double)radiusSquared;
    }
} // namespace

TradeLane::TradeLane()
{
    SetMatrixIdentity(&Placement.rotation);
    Placement.translation = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06f77e00
bool CSystemInfo::FindTradeLaneByRing(WorldObjectID ringID, TradeLane** outLane)
{
    std::map<WorldObjectID, TradeLane*>::iterator it = m_TradeLaneByRing.find(ringID);
    if (it == m_TradeLaneByRing.end())
    {
        *outLane = nullptr;
        return false;
    }
    *outLane = it->second;
    return true;
}

// Retail: 0x06f77bd0
bool CSystemInfo::GetTradeLaneRingsByRing(WorldObjectID ringID, std::vector<TradeLaneRing>* outRings)
{
    std::map<WorldObjectID, TradeLane*>::iterator it = m_TradeLaneByRing.find(ringID);
    if (it == m_TradeLaneByRing.end())
        return false;
    *outRings = it->second->Rings;
    return true;
}

// Helpers local to this file.
namespace
{
    TradeLaneRing MakeLiveRing(WorldObjectID ringID)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(ringID, position, orientation);
        TradeLaneRing ring;
        ring.Placement.rotation = orientation;
        ring.Placement.translation = {0.0f, 0.0f, 0.0f};
        ring.ObjectID = ringID;
        ring.Position = position;
        ring.Reputation = NO_AFFILIATION;
        return ring;
    }

    // True when the walk along next_ring or prev_ring comes back to a ring of the lane.
    bool ClosesLane(std::vector<TradeLaneRing> const& chain, WorldObjectID ringID)
    {
        if (FindRingIndex(chain, ringID) == chain.size())
            return false;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: The next_ring and prev_ring keys of a trade lane lead "
                "back to its ring 0x%08x; the lane ends there\n",
                __FILE__, __LINE__, (unsigned int)ringID);
        return true;
    }

    // The rings of the lane of ringID, from the first to the last. Sets the other rings of the
    // lane in scannedRings to 0.
    std::vector<TradeLaneRing> CollectLiveLane(WorldObjectID ringID,
                                               std::vector<WorldObjectID>* scannedRings)
    {
        std::vector<TradeLaneRing> chain;
        chain.push_back(MakeLiveRing(ringID));

        WorldObjectID next;
        WorldObjectID prev;
        pub::SpaceObj::GetTradelaneNextAndPrev(ringID, next, prev);
        while (next != NO_OBJECT_ID && !ClosesLane(chain, next))
        {
            chain.push_back(MakeLiveRing(next));
            std::replace(scannedRings->begin(), scannedRings->end(), next, NO_OBJECT_ID);
            WorldObjectID const current = next;
            pub::SpaceObj::GetTradelaneNextAndPrev(current, next, prev);
        }

        pub::SpaceObj::GetTradelaneNextAndPrev(ringID, next, prev);
        while (prev != NO_OBJECT_ID && !ClosesLane(chain, prev))
        {
            chain.insert(chain.begin(), MakeLiveRing(prev));
            std::replace(scannedRings->begin(), scannedRings->end(), prev, NO_OBJECT_ID);
            WorldObjectID const current = prev;
            pub::SpaceObj::GetTradelaneNextAndPrev(current, next, prev);
        }
        return chain;
    }
} // namespace

// Retail: 0x06f77090
int CSystemInfo::RebuildTradeLanes()
{
    // The map points into m_TradeLanes.
    m_TradeLanes.clear();
    m_TradeLaneByRing.clear();

    unsigned int const RING_LIMIT = 1024;
    std::vector<WorldObjectID> rings(RING_LIMIT);
    unsigned int ringCount = 0;
    Vector origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(m_SystemID, rings.data(), RING_LIMIT, origin, -1.0f,
                             OBJ_TRADELANE_RING, ringCount);
    rings.resize(ringCount);

    for (size_t index = 0; index < rings.size(); ++index)
    {
        if (rings[index] == NO_OBJECT_ID)
            continue;
        TradeLane lane;
        lane.Rings = CollectLiveLane(rings[index], &rings);
        lane.StartPosition = lane.Rings.front().Position;
        lane.Placement = lane.Rings.front().Placement;
        lane.EndPosition = lane.Rings.back().Position;
        m_TradeLanes.push_back(lane);
    }

    for (TradeLane& lane : m_TradeLanes)
    {
        ReputationGroupID affiliation = NO_AFFILIATION;
        for (size_t ringIndex = 0; ringIndex < lane.Rings.size(); ++ringIndex)
        {
            TradeLaneRing const& ring = lane.Rings[ringIndex];
            m_TradeLaneByRing[ring.ObjectID] = &lane;
            int rep = -1;
            pub::SpaceObj::GetSolarRep(ring.ObjectID, rep);
            pub::Reputation::GetAffiliation(rep, affiliation);

            TradeLaneRingCandidates found;
            found.RingIndex = (int)ringIndex;
            CollectRingCandidates(ring.Position, affiliation, &found);
            if (found.Candidates.empty())
                continue;
            for (auto const& [zone, weight] : found.Candidates)
                found.MaxWeight = (std::max)(found.MaxWeight, weight);
            lane.MaxWeight = (std::max)(lane.MaxWeight, found.MaxWeight);
            lane.RingCandidates.push_back(found);
        }
    }
    return (int)m_TradeLanes.size();
}

// Retail: 0x06f778e0
void CSystemInfo::CollectRingCandidates(Vector const& position, ReputationGroupID affiliation,
                                        TradeLaneRingCandidates* out)
{
    std::vector<SystemZone*> atShip;
    std::vector<SystemZone*> nearObject;
    std::vector<SystemZone*> ahead;
    SpaceObjPlacement placement;
    SetMatrixIdentity(&placement.Orientation);
    placement.Position = position;
    bool blocked;
    CollectSpacePopZones(this, &placement, &atShip, &nearObject, &ahead, &blocked);

    for (std::vector<SystemZone*> const* zones : {&atShip, &nearObject})
    {
        for (SystemZone* zone : *zones)
        {
            if (zone->Path == nullptr)
                continue;
            float hostileFrom;
            float hostileTo;
            GetHostileFactionShares(zone->GetPopulationFactions(), affiliation, &hostileFrom,
                                    &hostileTo);
            // Also true for NaN, from factions whose weights add up to 0.
            if (!(hostileTo > 0.0f))
                continue;
            float const weight = zone->GetTradelaneAttack();
            if (weight > 0.0f)
                out->Candidates.push_back(std::pair<SystemZone*, float>(zone, weight));
        }
    }
}

// Helpers local to this file.
namespace
{
    typedef std::pair<ReputationGroupID, float> WeightedFaction;

    std::vector<WeightedFaction> CollectHostileFactions(WeightedVector<ReputationGroupID> const& factions,
                                                        ReputationGroupID affiliation)
    {
        std::vector<WeightedFaction> hostile;
        for (WeightedFaction const& faction : factions.Items)
        {
            if ((GetFactionFeelingMask(faction.first, affiliation) & FEELING_HOSTILE) != 0)
                hostile.push_back(faction);
        }
        return hostile;
    }

    // A destroyed ring has a relative health of 0.
    bool HasDestroyedRing(TradeLane const& lane)
    {
        for (TradeLaneRing const& ring : lane.Rings)
        {
            float health = 1.0f;
            pub::SpaceObj::GetRelativeHealth(ring.ObjectID, health);
            if (health == 0.0f)
                return true;
        }
        return false;
    }

    // Draws a ring beyond the next one that has no player near it. False when there is none.
    bool PickAttackedRing(CSystemInfo* system, TradeLane const& lane, int direction, int entryIndex,
                          TradeLaneRingCandidates* out)
    {
        constexpr float PLAYER_FREE_RADIUS = 5000.0f;
        std::vector<TradeLaneRingCandidates> candidates = lane.RingCandidates;
        while (!candidates.empty())
        {
            std::vector<TradeLaneRingCandidates>::iterator const pick =
                PickByWeight(candidates, &TradeLaneRingCandidates::MaxWeight);
            bool const isAhead = direction == TRADE_LANE_FORWARD
                                     ? pick->RingIndex > entryIndex + 1
                                     : pick->RingIndex < entryIndex - 1;
            float distanceSq = 0.0f;
            if (isAhead &&
                !system->IsPlayerShipNear(lane.Rings[pick->RingIndex].Position, PLAYER_FREE_RADIUS, &distanceSq))
            {
                *out = *pick;
                return true;
            }
            candidates.erase(pick);
        }
        return false;
    }

    // Draws an encounter of the zone with a faction that is hostile to affiliation. Null when the
    // zone has dropped all of them.
    EncounterParameters const* PickAttackEncounter(SystemZone const& zone, ReputationGroupID affiliation)
    {
        std::vector<EncounterParameters const*> encounters;
        for (ZoneEncounter const& encounter : zone.Population.Encounters)
        {
            if (!CollectHostileFactions(encounter.Factions, affiliation).empty())
                encounters.push_back(&encounter);
        }
        if (encounters.empty())
            return nullptr;
        return encounters[RandomIndex((int)encounters.size())];
    }

    // formation_by_class takes the formation of the faction that the encounter picked last.
    RandEncFormation MakeAttackFormation(EncounterFormation const& formation)
    {
        RandEncFormation entry;
        entry.Nickname.Clear();
        if (!formation.FormationByClass.IsEmpty())
            GetFactionProps(formation.Faction)->GetFormation(formation.FormationByClass.ID,
                                                             &entry.Nickname.ID);
        else
            entry.Nickname.ID = formation.Formation.ID;
        entry.FormationArch = FindFormation(entry.Nickname.ID);
        entry.MinCount = 0;
        entry.MaxCount = 0;
        for (EncounterShip const& line : formation.Ships)
        {
            entry.MinCount += line.MinCount;
            entry.MaxCount += line.MaxCount;
            RandEncShipChoice choice;
            choice.ShipClasses = line.ShipClasses;
            choice.Weight = 1.0f;
            entry.ShipChoices.push_back(choice);
        }
        entry.Weight = 1.0f;
        return entry;
    }

    std::set<unsigned int> s_ReportedLaneAttackEncounters;

    // Once for each encounter.
    void ReportLaneAttackEncounter(int line, unsigned int encounterID, WorldObjectID ringID,
                                   char const* problem)
    {
        if (!s_ReportedLaneAttackEncounters.insert(encounterID).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Encounter 0x%08x, picked for a lane attack at ring 0x%08x, "
                "%s; the attack is not spawned\n",
                __FILE__, line, encounterID, (unsigned int)ringID, problem);
    }

    // Metres.
    int s_LaneAttackerDistance = 1400;

    const DecompExtended::Key TRADE_LANE_ATTACK_KEYS[] = {
        DecompExtended::Int("TradeLaneAttack", "attacker_distance", &s_LaneAttackerDistance, 1400,
                          DecompExtended::SIDE_SERVER, "m",
                          "Distance from the disrupted trade lane ring along its axis (the side "
                          "follows the player's travel direction) at which the lane attackers "
                          "appear.")
            .AtLeast(0.0),
    };

    DecompExtended::Registration s_TradeLaneAttackKeysRegistration(TRADE_LANE_ATTACK_KEYS);
} // namespace

// The time until the next attack also runs when the attack does not take place.
// Retail: 0x06f782e0
void CSystemInfo::SpawnTradeLaneAttack(CContentPlayerShip const* playerShip, int direction,
                                       int entryIndex, TradeLane* lane)
{
    WorldObjectID shipID = playerShip->SpaceObjID;
    if ((FindContentPlayerStateByShip(shipID)->GetFlags() & PLAYER_FLAG_MISSION_DEST_SYSTEM) != 0)
        return;

    constexpr double LANE_ATTACK_COOLDOWN_SECONDS = 180.0;
    if (GetContentGameTime() - (double)lane->LastAttackTime <= LANE_ATTACK_COOLDOWN_SECONDS
        && lane->LastAttackTime != 0.0f)
        return;
    lane->LastAttackTime = (float)GetContentGameTime();

    if ((double)rand() * (1.0 / 32768.0) >= (double)lane->MaxWeight)
        return;
    if (HasDestroyedRing(*lane))
        return;

    TradeLaneRingCandidates attacked;
    if (!PickAttackedRing(this, *lane, direction, entryIndex, &attacked))
        return;
    SystemZone* zone =
        PickByWeight(attacked.Candidates, &std::pair<SystemZone*, float>::second)->first;

    // The owner of the ring.
    WorldObjectID const ringID = lane->Rings[attacked.RingIndex].ObjectID;
    int rep = -1;
    ReputationGroupID affiliation = NO_AFFILIATION;
    pub::SpaceObj::GetSolarRep(ringID, rep);
    pub::Reputation::GetAffiliation(rep, affiliation);

    EncounterParameters const* encounter = PickAttackEncounter(*zone, affiliation);
    if (encounter == nullptr || encounter->GetFormations().empty())
        return;
    unsigned int const encounterID = encounter->GetNicknameID();
    EncounterFormation const& formation = encounter->GetFormations().front();

    std::vector<WeightedFaction> const hostileFactions =
        CollectHostileFactions(formation.Factions, affiliation);
    std::vector<WeightedFaction>::const_iterator const attacker =
        PickByWeight(hostileFactions, &WeightedFaction::second);
    if (attacker == hostileFactions.end())
    {
        ReportLaneAttackEncounter(__LINE__, encounterID, ringID,
                                  "has no faction with a weight that can fly its first formation "
                                  "and is hostile to the ring's owner");
        return;
    }
    if (!formation.FormationByClass.IsEmpty() && GetFactionProps(formation.Faction) == nullptr)
    {
        ReportLaneAttackEncounter(__LINE__, encounterID, ringID,
                                  "has formation_by_class, but its first formation has no picked "
                                  "faction with [FactionProps]");
        return;
    }

    RefHandle<CRandEncParams> params;
    CreateRandEncParamsByType(RAND_ENC_PARAMS_TL, params.GetAddress());
    CRandEncTLParams* attack = static_cast<CRandEncTLParams*>(params.Get());
    attack->System = this;
    attack->ControllerID = g_SpacePopControllerID;
    attack->TargetTradelane = ringID;
    attack->TargetObjectID = ringID;
    attack->GotoTargetID = ringID;
    attack->Direction = direction;
    attack->TargetZone = zone;
    attack->AttackerRep = attacker->first;
    attack->FormationsToSpawn = 1;
    attack->Formations.push_back(MakeAttackFormation(formation));
    RandEncPosition position;
    position.Position = {0.0f, 0.0f, (float)(direction * s_LaneAttackerDistance)};
    position.Weight = 80.0f;
    attack->Positions.push_back(position);
    attack->Spawn(false);
}

// The ring must be known.
// Retail: 0x06f78110
void CSystemInfo::AddTradeLaneShip(WorldObjectID ringID, int direction, WorldObjectID shipID)
{
    TradeLane* theLane = m_TradeLaneByRing.find(ringID)->second;
    if (direction == TRADE_LANE_FORWARD)
        theLane->ForwardShips.push_back(shipID);
    else
        theLane->BackwardShips.push_back(shipID);
}

// With ring 0 it searches all lanes. Once the ship is found, only the ships that travel forward
// are searched.
// Retail: 0x06f78dd0
void CSystemInfo::RemoveTradeLaneShip(WorldObjectID shipID, WorldObjectID ringID)
{
    // A client can send a ring that is in no lane.
    TradeLane* theLane = m_TradeLanes.data();
    if (ringID != NO_OBJECT_ID)
    {
        std::map<WorldObjectID, TradeLane*>::iterator const found = m_TradeLaneByRing.find(ringID);
        if (found == m_TradeLaneByRing.end())
            return;
        theLane = found->second;
    }
    bool removed = false;
    while (theLane != m_TradeLanes.data() + m_TradeLanes.size())
    {
        std::vector<WorldObjectID>::iterator found =
            std::find(theLane->ForwardShips.begin(), theLane->ForwardShips.end(), shipID);
        if (found != theLane->ForwardShips.end())
        {
            theLane->ForwardShips.erase(found);
            theLane->LastForwardLeaveTime = (float)GetContentGameTime();
            removed = true;
        }
        if (!removed)
        {
            found = std::find(theLane->BackwardShips.begin(), theLane->BackwardShips.end(), shipID);
            if (found != theLane->BackwardShips.end())
            {
                theLane->BackwardShips.erase(found);
                theLane->LastBackwardLeaveTime = (float)GetContentGameTime();
                removed = true;
            }
        }
        if (ringID != NO_OBJECT_ID)
            break;
        ++theLane;
    }
}

// Retail: 0x06f78ee0
std::vector<CContentPlayerState*>* CSystemInfo::GetPlayers()
{
    return &m_Players;
}

// Retail: 0x06f767c0
std::vector<TradeLane>* CSystemInfo::GetTradeLanes()
{
    return &m_TradeLanes;
}

// Retail: 0x06f767d0
void CSystemInfo::FindTradeLanesNear(Vector const& position, float radius,
                                     std::vector<TradeLane*>* out)
{
    out->clear();

    for (TradeLane& lane : m_TradeLanes)
    {
        if (IsLaneNear(lane, position, radius))
            out->push_back(&lane);
    }
}

// Retail: 0x06f76970
void CSystemInfo::FindTradeLaneRingListsNear(Vector const& position, float radius,
                                             std::vector<std::vector<TradeLaneRing>>* out)
{
    out->clear();
    for (TradeLane const& lane : m_TradeLanes)
    {
        if (IsLaneNear(lane, position, radius))
            out->push_back(lane.Rings);
    }
}

// Retail: 0x06f76b10
int CSystemInfo::BuildTradeLanes(std::map<WorldObjectID, TradeLaneRingInfo>* rings)
{
    m_TradeLanes.clear();

    while (!rings->empty())
    {
        std::map<WorldObjectID, TradeLaneRingInfo>::iterator it = rings->begin();
        TradeLane lane;

        lane.Rings.push_back(MakeTradeLaneRing(it->second));
        lane.Placement.rotation = it->second.Placement.rotation;
        if (!IsSetID(it->second.PrevRing))
            lane.StartPosition = it->second.Position;
        if (!IsSetID(it->second.NextRing))
            lane.EndPosition = it->second.Position;

        WorldObjectID const firstID = it->second.ObjectID;
        WorldObjectID prevKey = it->second.PrevRing;
        WorldObjectID nextKey = it->second.NextRing;
        rings->erase(it);

        // The previous rings.
        WorldObjectID lastID = firstID;
        it = rings->find(prevKey);
        while (it != rings->end())
        {
            size_t const next = FindRingIndex(lane.Rings, lastID);
            lane.Rings.insert(lane.Rings.begin() + next, MakeTradeLaneRing(it->second));
            if (!IsSetID(it->second.PrevRing))
                lane.StartPosition = it->second.Position;
            lastID = prevKey;
            prevKey = it->second.PrevRing;
            rings->erase(it);
            it = rings->find(prevKey);
        }

        // The next rings.
        lastID = firstID;
        it = rings->find(nextKey);
        while (it != rings->end())
        {
            size_t const previous = FindRingIndex(lane.Rings, lastID);
            lane.Rings.insert(lane.Rings.begin() + previous + 1, MakeTradeLaneRing(it->second));
            if (!IsSetID(it->second.NextRing))
                lane.EndPosition = it->second.Position;
            lastID = nextKey;
            nextKey = it->second.NextRing;
            rings->erase(it);
            it = rings->find(nextKey);
        }

        m_TradeLanes.push_back(lane);
    }

    return (int)m_TradeLanes.size();
}

// Retail: 0x06f77b40
int CSystemInfo::GetTradeLaneRingOrder(WorldObjectID firstRing, WorldObjectID secondRing) const
{
    if (firstRing == NO_OBJECT_ID || secondRing == NO_OBJECT_ID)
        return 0;
    // firstRing must be known.
    std::vector<TradeLaneRing> const& rings = m_TradeLaneByRing.find(firstRing)->second->Rings;
    return FindRingIndex(rings, secondRing) == FindRingIndex(rings, firstRing) + 1 ? 1 : -1;
}

// The ring must be known.
// Retail: 0x06f77e70
bool CSystemInfo::GetLaneShipDistance(int direction, WorldObjectID ringID,
                                      Vector const& position, float* outDistance)
{
    TradeLane const* theLane = m_TradeLaneByRing.find(ringID)->second;
    std::vector<WorldObjectID> const& ships =
        direction == TRADE_LANE_FORWARD ? theLane->ForwardShips : theLane->BackwardShips;
    if (ships.empty())
        return false;

    float nearestSq = -1.0f;
    Vector nearestPosition;
    for (WorldObjectID shipID : ships)
    {
        Vector shipPosition;
        Matrix orientation;
        pub::SpaceObj::GetLocation(shipID, shipPosition, orientation);
        float const dx = position.x - shipPosition.x;
        float const dy = position.y - shipPosition.y;
        float const dz = position.z - shipPosition.z;
        double const distanceSq = ((double)dz * dz + (double)dy * dy) +
                                  (double)dx * dx;
        if (nearestSq == -1.0f || distanceSq < (double)nearestSq)
        {
            nearestSq = (float)distanceSq;
            nearestPosition = shipPosition;
        }
    }

    float const distance = (float)std::sqrt((double)nearestSq);
    *outDistance = distance;
    float const ax = position.x - nearestPosition.x;
    float const ay = position.y - nearestPosition.y;
    float const az = position.z - nearestPosition.z;
    // The z axis of the lane.
    double const zx = theLane->Placement.rotation.e[0][2];
    double const zy = theLane->Placement.rotation.e[1][2];
    double const zz = theLane->Placement.rotation.e[2][2];
    if (direction == TRADE_LANE_FORWARD)
    {
        double const dot = (az * zz + ay * zy) + ax * zx;
        if (dot < 0.0)
            *outDistance = -distance;
    }
    else
    {
        double const dot = (az * zz + zy * ay) + zx * ax;
        if (dot > 0.0)
            *outDistance = -distance;
    }
    return true;
}

// Retail: 0x06f78070
double CSystemInfo::GetTimeSinceLaneLeave(int direction, WorldObjectID ringID) const
{
    // The ring must be known.
    TradeLane const* theLane = m_TradeLaneByRing.find(ringID)->second;
    float const leaveTime =
        direction == TRADE_LANE_FORWARD ? theLane->LastForwardLeaveTime
                                         : theLane->LastBackwardLeaveTime;
    if (leaveTime == -1.0f)
        return -1.0f;
    return GetContentGameTime() - leaveTime;
}

// Retail: 0x06f67050
void TradeLaneRing::InitEmpty()
{
    ObjectID = NO_OBJECT_ID;
    Position = {0.0f, 0.0f, 0.0f};
    SetMatrixIdentity(&Placement.rotation);
    Placement.translation = {0.0f, 0.0f, 0.0f};
    Reputation = NO_AFFILIATION;
}
