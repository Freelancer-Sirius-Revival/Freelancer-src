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
} // namespace

TradeLane::TradeLane()
{
    SetMatrixIdentity(&Placement.rotation);
    Placement.translation = {0.0f, 0.0f, 0.0f};
}

// Retail: 0x06f77e00
bool CSystemInfo::FindTradeLaneByRing(unsigned int const* ringID, TradeLane** outLane)
{
    std::map<unsigned int, TradeLane*>::iterator it = m_TradeLaneByRing.find(*ringID);
    if (it == m_TradeLaneByRing.end())
    {
        *outLane = nullptr;
        return false;
    }
    *outLane = it->second;
    return true;
}

// Retail: 0x06f77bd0
bool CSystemInfo::GetTradeLaneRingsByRing(unsigned int const* ringID,
                                          std::vector<TradeLaneRing>* outRings)
{
    std::map<unsigned int, TradeLane*>::iterator it = m_TradeLaneByRing.find(*ringID);
    if (it == m_TradeLaneByRing.end())
        return false;
    *outRings = it->second->Rings;
    return true;
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06f778b0
    void SetRingPlacement(Transform* out, Matrix const* orientation)
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                out->rotation.e[row][column] = orientation->e[row][column];
        }
        out->translation = {0.0f, 0.0f, 0.0f};
    }

    TradeLaneRing MakeLiveRing(unsigned int ringID)
    {
        Vector position;
        Matrix orientation;
        pub::SpaceObj::GetLocation(ringID, position, orientation);
        TradeLaneRing ring;
        SetRingPlacement(&ring.Placement, &orientation);
        ring.ObjectID = ringID;
        ring.Position = position;
        ring.Reputation = NO_AFFILIATION;
        return ring;
    }

    // True when the walk along next_ring or prev_ring comes back to a ring of the lane.
    bool ClosesLane(std::vector<TradeLaneRing> const& chain, unsigned int ringID)
    {
        for (TradeLaneRing const& ring : chain)
        {
            if (ring.ObjectID != ringID)
                continue;
            g_Fdump(FDUMP_ERROR,
                    "%s(%d) : *** ERROR: The next_ring and prev_ring keys of a trade lane lead "
                    "back to its ring 0x%08x; the lane ends there\n",
                    __FILE__, __LINE__, ringID);
            return true;
        }
        return false;
    }
} // namespace

// Retail: 0x06f77090
int CSystemInfo::RebuildTradeLanes()
{
    // The map points into m_TradeLanes.
    m_TradeLanes.clear();
    m_TradeLaneByRing.clear();

    unsigned int const RING_LIMIT = 1024;
    unsigned int rings[RING_LIMIT];
    unsigned int ringCount = 0;
    Vector origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(m_SystemID, rings, RING_LIMIT, origin, -1.0f, OBJ_TRADELANE_RING, ringCount);

    for (unsigned int index = 0; index < ringCount; ++index)
    {
        if (rings[index] == 0)
            continue;
        std::vector<TradeLaneRing> chain;
        chain.insert(chain.end(), MakeLiveRing(rings[index]));
        unsigned int next;
        unsigned int prev;
        pub::SpaceObj::GetTradelaneNextAndPrev(rings[index], next, prev);

        // Collects the next rings. A ring of a lane is not scanned again.
        while (next != 0 && !ClosesLane(chain, next))
        {
            chain.insert(chain.end(), 1, MakeLiveRing(next));
            unsigned int slot = index;
            for (; slot < ringCount; ++slot)
            {
                if (rings[slot] == next)
                {
                    rings[slot] = 0;
                    break;
                }
            }
            if (slot == ringCount)
            {
                for (int below = (int)index - 1; below >= 0; --below)
                {
                    if (rings[below] == next)
                        rings[below] = 0;
                }
            }
            unsigned int const current = next;
            pub::SpaceObj::GetTradelaneNextAndPrev(current, next, prev);
        }

        // Collects the previous rings.
        pub::SpaceObj::GetTradelaneNextAndPrev(rings[index], next, prev);
        while (prev != 0 && !ClosesLane(chain, prev))
        {
            chain.insert(chain.begin(), 1, MakeLiveRing(prev));
            for (int below = (int)index - 1; below >= 0; --below)
            {
                if (rings[below] == prev)
                    rings[below] = 0;
            }
            for (unsigned int slot = index; slot < ringCount; ++slot)
            {
                if (rings[slot] == prev)
                {
                    rings[slot] = 0;
                    break;
                }
            }
            unsigned int const current = prev;
            pub::SpaceObj::GetTradelaneNextAndPrev(current, next, prev);
        }

        TradeLane lane;
        lane.Rings = chain;
        lane.StartPosition = chain.front().Position;
        lane.Placement = chain.front().Placement;
        lane.EndPosition = chain.back().Position;
        m_TradeLanes.insert(m_TradeLanes.end(), 1, lane);
    }

    for (TradeLane& lane : m_TradeLanes)
    {
        unsigned int affiliation = NO_AFFILIATION;
        float laneMax = 0.0f;
        for (std::vector<TradeLaneRing>::size_type ringIndex = 0; ringIndex < lane.Rings.size();
             ++ringIndex)
        {
            TradeLaneRing const ring = lane.Rings[ringIndex];
            m_TradeLaneByRing[ring.ObjectID] = &lane;
            int rep = -1;
            pub::SpaceObj::GetSolarRep(ring.ObjectID, rep);
            pub::Reputation::GetAffiliation(rep, affiliation);

            TradeLaneRingCandidates found;
            found.RingIndex = (int)ringIndex;
            CollectRingCandidates(&ring, &ring.Position, &affiliation, &found);

            float ringMax = 0.0f;
            for (auto const& [zone, weight] : found.Candidates)
            {
                if (ringMax < weight)
                    ringMax = weight;
            }
            if (ringMax > laneMax)
                laneMax = ringMax;
            if (found.Candidates.empty())
                continue;

            TradeLaneRingCandidates entry;
            entry.RingIndex = found.RingIndex;
            entry.Candidates = found.Candidates;
            entry.MaxWeight = ringMax;
            lane.RingCandidates.insert(lane.RingCandidates.end(), 1, entry);
        }
        lane.MaxWeight = laneMax;
    }
    return (int)m_TradeLanes.size();
}

// Retail: 0x06f778e0
void CSystemInfo::CollectRingCandidates(TradeLaneRing const* /*Ring*/, Vector const* position,
                                        unsigned int const* affiliation,
                                        TradeLaneRingCandidates* out)
{
    std::vector<SystemZone*> atShip;
    std::vector<SystemZone*> nearObject;
    std::vector<SystemZone*> ahead;
    SpaceObjPlacement placement;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placement.Orientation.e[row][column] = row == column ? 1.0f : 0.0f;
    }
    placement.Position = *position;
    bool blocked;
    CollectSpacePopZones(this, &placement, &atShip, &nearObject, &ahead, &blocked);

    for (int pass = 0; pass < 2; ++pass)
    {
        std::vector<SystemZone*> const& zones = pass == 0 ? atShip : nearObject;
        for (SystemZone* zone : zones)
        {
            if (zone->Path == nullptr)
                continue;
            float hostileFrom;
            float hostileTo;
            GetHostileFactionShares(zone->GetPopulationFactions(), affiliation, &hostileFrom,
                                    &hostileTo);
            if (!(hostileTo > 0.0f))
                continue;
            float const weight = zone->GetTradelaneAttack();
            if (weight > 0.0f)
                out->Candidates.insert(out->Candidates.end(), 1,
                                       std::pair<SystemZone*, float>(zone, weight));
        }
    }
}

// Helpers local to this file.
namespace
{
    // *out can be the list that source was copied from.
    void CollectHostileFactions(WeightedVector<unsigned int> source, unsigned int affiliation,
                                WeightedVector<unsigned int>* out)
    {
        out->Items.clear();
        for (std::pair<unsigned int, float> const& faction : source.Items)
        {
            if ((GetFactionFeelingMask(faction.first, affiliation) & FEELING_HOSTILE) != 0)
                out->Items.push_back(faction);
        }
    }

    std::set<unsigned int> s_ReportedLaneAttackEncounters;

    // Once for each encounter.
    void ReportLaneAttackEncounter(int line, unsigned int encounterID, unsigned int ringID,
                                   char const* problem)
    {
        if (!s_ReportedLaneAttackEncounters.insert(encounterID).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: Encounter 0x%08x, picked for a lane attack at ring 0x%08x, "
                "%s; the attack is not spawned\n",
                __FILE__, line, encounterID, ringID, problem);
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
void CSystemInfo::SpawnTradeLaneAttack(CContentPlayerShip* playerShip, int const* direction,
                                       int entryIndex, TradeLane** lane)
{
    unsigned int shipID = playerShip->SpaceObjID;
    if ((FindContentPlayerStateByShip(&shipID)->GetFlags() & PLAYER_FLAG_MISSION_DEST_SYSTEM) != 0)
        return;

    constexpr double LANE_ATTACK_COOLDOWN_SECONDS = 180.0;
    TradeLane* const theLane = *lane;
    if (!(GetContentGameTime() - (double)theLane->LastAttackTime > LANE_ATTACK_COOLDOWN_SECONDS)
        && theLane->LastAttackTime != 0.0f)
        return;
    theLane->LastAttackTime = (float)GetContentGameTime();

    if (!((double)rand() * (1.0 / 32768.0) < (double)theLane->MaxWeight))
        return;

    // A destroyed ring has a relative health of 0.
    for (TradeLaneRing const& ring : theLane->Rings)
    {
        float health = 1.0f;
        pub::SpaceObj::GetRelativeHealth(ring.ObjectID, health);
        if (health == 0.0f)
            return;
    }

    // Picks a ring beyond the next one that has no player near it.
    std::vector<TradeLaneRingCandidates> candidates = theLane->RingCandidates;
    TradeLaneRingCandidates* selected = nullptr;
    float distanceSq = 0.0f;
    while (!candidates.empty() && selected == nullptr)
    {
        TradeLaneRingCandidates* pick = PickByWeight(
            candidates.data(), candidates.data() + candidates.size(),
            [](TradeLaneRingCandidates const& entry) { return entry.MaxWeight; });
        int const travel = *direction;
        if ((travel == TRADE_LANE_FORWARD && pick->RingIndex > entryIndex + 1)
            || (travel == TRADE_LANE_BACKWARD && pick->RingIndex < entryIndex - 1))
        {
            TradeLaneRing const ring = theLane->Rings[pick->RingIndex];
            float const radius = 5000.0f;
            if (!IsPlayerShipNear(&ring.Position, &radius, &distanceSq))
            {
                selected = pick;
                continue;
            }
        }
        candidates.erase(candidates.begin() + (pick - candidates.data()));
    }
    if (selected == nullptr)
        return;

    SystemZone* zone = PickByWeight(
        selected->Candidates.data(), selected->Candidates.data() + selected->Candidates.size(),
        [](std::pair<SystemZone*, float> const& entry) { return entry.second; })->first;

    std::vector<int> indices;
    indices.reserve(zone->Population.Encounters.size());

    // The owner of the ring.
    TradeLaneRing const ring = theLane->Rings[selected->RingIndex];
    int rep = -1;
    unsigned int affiliation = 0;
    pub::SpaceObj::GetSolarRep(ring.ObjectID, rep);
    pub::Reputation::GetAffiliation(rep, affiliation);

    for (int index = 0; (unsigned int)index < zone->Population.Encounters.size(); ++index)
    {
        WeightedVector<unsigned int> hostile(zone->Population.Encounters[index].Factions);
        CollectHostileFactions(hostile, affiliation, &hostile);
        if (!hostile.Items.empty())
            indices.push_back(index);
    }

    // The zone may have dropped the encounters that could attack the ring.
    if (indices.empty())
        return;
    int const count = (int)indices.size();
    int const picked = indices.data()[RandomIndex(count)];
    EncounterParameters const& encounter = zone->Population.Encounters[picked];
    unsigned int const encounterID = encounter.m_Nickname.ID;
    if (encounter.GetFormations().empty())
        return;
    EncounterFormation const* formation = encounter.GetFormations().data();

    WeightedVector<unsigned int> hostileFactions;
    CollectHostileFactions(formation->Factions, affiliation, &hostileFactions);

    RefHandle<CRandEncParams> params;
    CreateRandEncParamsByType(RAND_ENC_PARAMS_TL, &params.Pointer);
    CRandEncTLParams* attack = static_cast<CRandEncTLParams*>(params.Pointer);

    attack->TargetTradelane = ring.ObjectID;
    attack->TargetObjectID = ring.ObjectID;
    attack->GotoTargetID = ring.ObjectID;
    attack->Direction = *direction;
    attack->TargetZone = zone;

    std::pair<unsigned int, float>* const hostileEnd =
        hostileFactions.Items.data() + hostileFactions.Items.size();
    std::pair<unsigned int, float> const* const attacker = PickByWeight(
        hostileFactions.Items.data(), hostileEnd,
        [](std::pair<unsigned int, float> const& entry) { return entry.second; });
    if (attacker == hostileEnd)
    {
        ReportLaneAttackEncounter(__LINE__, encounterID, ring.ObjectID,
                                  "has no faction with a weight that can fly its first formation "
                                  "and is hostile to the ring's owner");
        return;
    }
    attack->AttackerRep = (int)attacker->first;

    // formation_by_class needs the faction that the encounter picked last.
    if (!formation->FormationByClass.IsEmpty() && GetFactionProps(&formation->Faction) == nullptr)
    {
        ReportLaneAttackEncounter(__LINE__, encounterID, ring.ObjectID,
                                  "has formation_by_class, but its first formation has no picked "
                                  "faction with [FactionProps]");
        return;
    }

    attack->System = this;
    attack->FormationsToSpawn = 1;
    RandEncPosition position;
    position.Position = {0.0f, 0.0f, (float)(*direction * s_LaneAttackerDistance)};
    position.Weight = 80.0f;
    attack->Positions.push_back(position);
    attack->ControllerID = g_SpacePopControllerID;

    for (int formed = 0; formed < attack->FormationsToSpawn; ++formed)
    {
        RandEncFormation entry;
        entry.Nickname.Clear();
        if (!formation->FormationByClass.IsEmpty())
            GetFactionProps(&formation->Faction)->GetFormation(&formation->FormationByClass.ID,
                                                               &entry.Nickname.ID);
        else
            entry.Nickname.ID = formation->Formation.ID;
        entry.FormationArch = FindFormation(&entry.Nickname.ID);
        entry.MinCount = 0;
        entry.MaxCount = 0;
        for (EncounterShip const& line : formation->Ships)
        {
            entry.MinCount += line.MinCount;
            entry.MaxCount += line.MaxCount;
            RandEncShipChoice choice;
            choice.ShipClasses = line.ShipClasses;
            choice.Weight = 1.0f;
            entry.ShipChoices.push_back(choice);
        }
        {
            RandEncFormation weighted(entry);
            weighted.Weight = 1.0f;
            attack->Formations.push_back(weighted);
        }
    }

    attack->Spawn(false);
}

// The ring must be known.
// Retail: 0x06f78110
void CSystemInfo::AddTradeLaneShip(unsigned int const* ringID, int const* direction,
                                   unsigned int const* shipID)
{
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    if (*direction == TRADE_LANE_FORWARD)
        theLane->ForwardShips.push_back(*shipID);
    else
        theLane->BackwardShips.push_back(*shipID);
}

// With ring 0 it searches all lanes. Once the ship is found, only the ships that travel forward
// are searched.
// Retail: 0x06f78dd0
void CSystemInfo::RemoveTradeLaneShip(unsigned int const* shipID, unsigned int const* ringID)
{
    // A client can send a ring that is in no lane.
    TradeLane* theLane = m_TradeLanes.data();
    if (*ringID != 0)
    {
        std::map<unsigned int, TradeLane*>::iterator const found = m_TradeLaneByRing.find(*ringID);
        if (found == m_TradeLaneByRing.end())
            return;
        theLane = found->second;
    }
    bool removed = false;
    while (theLane != m_TradeLanes.data() + m_TradeLanes.size())
    {
        std::vector<unsigned int>::iterator found =
            std::find(theLane->ForwardShips.begin(), theLane->ForwardShips.end(), *shipID);
        if (found != theLane->ForwardShips.end())
        {
            theLane->ForwardShips.erase(found);
            theLane->LastForwardLeaveTime = (float)GetContentGameTime();
            removed = true;
        }
        if (!removed)
        {
            found = std::find(theLane->BackwardShips.begin(), theLane->BackwardShips.end(), *shipID);
            if (found != theLane->BackwardShips.end())
            {
                theLane->BackwardShips.erase(found);
                theLane->LastBackwardLeaveTime = (float)GetContentGameTime();
                removed = true;
            }
        }
        if (*ringID != 0)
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
void CSystemInfo::FindTradeLanesNear(Vector const* position, float radius,
                                     std::vector<TradeLane*>* out)
{
    out->clear();

    if (radius == -1.0f)
    {
        for (TradeLane& lane : m_TradeLanes)
        {
            std::vector<TradeLane*>::iterator found = out->begin();
            while (found != out->end() && *found != &lane)
                ++found;
            if (found == out->end())
                out->push_back(&lane);
        }
        return;
    }

    float const radiusSquared = radius * radius;
    for (TradeLane& lane : m_TradeLanes)
    {
        Vector closest;
        double const distanceSq = DistanceSquaredToSegment(position, &lane.StartPosition,
                                                           &lane.EndPosition, &closest);
        if (!(distanceSq < (double)radiusSquared))
            continue;
        TradeLane* lanePtr = &lane;
        std::vector<TradeLane*>::iterator found = out->begin();
        while (found != out->end() && *found != lanePtr)
            ++found;
        if (found == out->end())
            out->insert(out->end(), 1, lanePtr);
    }
}

// Helpers local to this file.
namespace
{
    // Retail: 0x06f792c0
    bool SameFirstRing(std::vector<TradeLaneRing> const& list, TradeLane const& lane)
    {
        if (list.empty() || lane.Rings.empty())
            return false;
        return list.front().ObjectID == lane.Rings.front().ObjectID;
    }
} // namespace

// Retail: 0x06f76970
void CSystemInfo::FindTradeLaneRingListsNear(Vector const* position, float radius,
                                             std::vector<std::vector<TradeLaneRing>>* out)
{
    out->clear();

    if (radius == -1.0f)                          // every lane
    {
        for (TradeLane const& lane : m_TradeLanes)
        {
            std::vector<std::vector<TradeLaneRing>>::iterator found = out->begin();
            while (found != out->end() && !SameFirstRing(*found, lane))
                ++found;
            if (found == out->end())
                out->push_back(lane.Rings);
        }
        return;
    }

    float const radiusSquared = radius * radius;
    for (TradeLane const& lane : m_TradeLanes)
    {
        Vector closest;
        double const distanceSq = DistanceSquaredToSegment(position, &lane.StartPosition,
                                                           &lane.EndPosition, &closest);
        if (!(distanceSq < (double)radiusSquared))
            continue;
        std::vector<std::vector<TradeLaneRing>>::iterator found = out->begin();
        while (found != out->end() && !SameFirstRing(*found, lane))
            ++found;
        if (found == out->end())
            out->insert(out->end(), 1, lane.Rings);
    }
}

// Retail: 0x06f76b10
int CSystemInfo::BuildTradeLanes(std::map<unsigned int, TradeLaneRingInfo>* rings)
{
    m_TradeLanes.clear();

    while (!rings->empty())
    {
        std::map<unsigned int, TradeLaneRingInfo>::iterator it = rings->begin();
        TradeLane lane;

        lane.Rings.insert(lane.Rings.end(), MakeTradeLaneRing(it->second));
        lane.Placement.rotation = it->second.Placement.rotation;
        if (!IsSetID(it->second.PrevRing))
            lane.StartPosition = it->second.Position;
        if (!IsSetID(it->second.NextRing))
            lane.EndPosition = it->second.Position;

        unsigned int const firstID = it->second.ObjectID;
        unsigned int prevKey = it->second.PrevRing;
        unsigned int nextKey = it->second.NextRing;
        rings->erase(it);

        // The previous rings.
        unsigned int lastID = firstID;
        it = rings->find(prevKey);
        while (it != rings->end())
        {
            std::vector<TradeLaneRing>::iterator before = lane.Rings.begin();
            while (before != lane.Rings.end() && before->ObjectID != lastID)
                ++before;
            lane.Rings.insert(before, 1, MakeTradeLaneRing(it->second));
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
            std::vector<TradeLaneRing>::iterator after = lane.Rings.begin();
            while (after != lane.Rings.end() && after->ObjectID != lastID)
                ++after;
            lane.Rings.insert(after + 1, 1, MakeTradeLaneRing(it->second));
            if (!IsSetID(it->second.NextRing))
                lane.EndPosition = it->second.Position;
            lastID = nextKey;
            nextKey = it->second.NextRing;
            rings->erase(it);
            it = rings->find(nextKey);
        }

        m_TradeLanes.insert(m_TradeLanes.end(), 1, lane);
    }

    return (int)m_TradeLanes.size();
}

// Retail: 0x06f77b40
int CSystemInfo::GetTradeLaneRingOrder(unsigned int const* firstRing,
                                       unsigned int const* secondRing)
{
    if (*firstRing == 0 || *secondRing == 0)
        return 0;
    // *firstRing must be known.
    std::map<unsigned int, TradeLane*>::iterator found = m_TradeLaneByRing.find(*firstRing);
    TradeLane* theLane = found != m_TradeLaneByRing.end() ? found->second : nullptr;
    std::vector<TradeLaneRing> const& rings = theLane->Rings;
    size_t firstIndex = 0;
    while (firstIndex < rings.size() && rings[firstIndex].ObjectID != *firstRing)
        ++firstIndex;
    size_t secondIndex = 0;
    while (secondIndex < rings.size() && rings[secondIndex].ObjectID != *secondRing)
        ++secondIndex;
    return secondIndex == firstIndex + 1 ? 1 : -1;
}

// The ring must be known.
// Retail: 0x06f77e70
bool CSystemInfo::GetLaneShipDistance(int const* direction, unsigned int const* ringID,
                                      Vector const* position, float* outDistance)
{
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    std::vector<unsigned int> const& ships =
        *direction == TRADE_LANE_FORWARD ? theLane->ForwardShips : theLane->BackwardShips;
    if (ships.empty())
        return false;

    float nearestSq = -1.0f;
    Vector nearestPosition;
    for (unsigned int shipID : ships)
    {
        Vector shipPosition;
        Matrix orientation;
        pub::SpaceObj::GetLocation(shipID, shipPosition, orientation);
        float const dx = position->x - shipPosition.x;
        float const dy = position->y - shipPosition.y;
        float const dz = position->z - shipPosition.z;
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
    float const ax = position->x - nearestPosition.x;
    float const ay = position->y - nearestPosition.y;
    float const az = position->z - nearestPosition.z;
    // The z axis of the lane.
    double const zx = theLane->Placement.rotation.e[0][2];
    double const zy = theLane->Placement.rotation.e[1][2];
    double const zz = theLane->Placement.rotation.e[2][2];
    if (*direction == TRADE_LANE_FORWARD)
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
double CSystemInfo::GetTimeSinceLaneLeave(int const* direction, unsigned int const* ringID)
{
    // The ring must be known.
    TradeLane* theLane = m_TradeLaneByRing.find(*ringID)->second;
    float const leaveTime =
        *direction == TRADE_LANE_FORWARD ? theLane->LastForwardLeaveTime
                                         : theLane->LastBackwardLeaveTime;
    if (leaveTime == -1.0f)
        return -1.0f;
    return GetContentGameTime() - leaveTime;
}

// Retail: 0x06f67050
void TradeLaneRing::InitEmpty()
{
    ObjectID = 0;
    Position = {0.0f, 0.0f, 0.0f};
    SetMatrixIdentity(&Placement.rotation);
    Placement.translation = {0.0f, 0.0f, 0.0f};
    Reputation = NO_AFFILIATION;
}
