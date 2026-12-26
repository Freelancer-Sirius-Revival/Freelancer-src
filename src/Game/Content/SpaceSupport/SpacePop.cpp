// The SpacePop controller creates the traffic of the zones around each player. Here are also
// the population flags and the exclusion spheres.
//
// Retail: Content.dll.

#include "SpacePop.h"

#include "Bases/BaseDB.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/RandomIndex.h"
#include "DockQueues.h"
#include "Bases/GenericScripts.h"
#include "NPCs/ContentNpcShip.h"
#include "RandomMissions/RandomMissionDB.h"
#include "SpacePaths.h"
#include "SpaceSupport.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <intrin.h>
#include <map>
#include <memory>
#include <new>
#include <vector>

std::vector<SpacePopExclusionSphere> g_SpacePopExclusionSpheres;

// Constants local to this file.
namespace
{
    // A near zone counts with this share of its density; a zone ahead of the ship is filled to
    // the second share of its own.
    constexpr float NEAR_ZONE_DENSITY_FACTOR = 0.6f;
    constexpr float AHEAD_ZONE_DENSITY_FACTOR = 0.33f;
    // A zone this near is at the ship.
    constexpr float AT_SHIP_ZONE_DISTANCE = 10.0f;
    // Metres. A zone ahead must be in the view frustum and its surface within the distance.
    constexpr float AHEAD_VIEW_DEPTH = 4000.0f;
    constexpr float AHEAD_ZONE_DISTANCE = 4000.0f;
    // Two spheres are the same within these tolerances.
    constexpr float SPHERE_POSITION_TOLERANCE_SQUARED = 0.0001f;
    constexpr double SPHERE_RADIUS_TOLERANCE = 1.0;
} // namespace

// Variables local to this file.
namespace
{
    const unsigned int MAX_ZONES_PER_QUERY = 20;
    const unsigned int MAX_SHIPS_PER_QUERY = 64;

    bool s_SpacePopPopulationEnabled = true;
    bool s_SpacePopEncounterEnabled = true;
    bool s_SpacePopHostileClamp = true;
    bool s_SpacePopSolarDetection = true;

    // Seconds.
    float s_SpacePopHeartbeatInterval = 3.0f;
    float s_NearZoneDistance = 2000.0f;
    // Metres past the last ring of a lane.
    float s_LaneEndPopulateDistance = 1200.0f;

    const DecompExtended::Key SPACE_POP_KEYS[] = {
        DecompExtended::Float("SpacePop", "heartbeat_interval", &s_SpacePopHeartbeatInterval, 3.0f,
                            DecompExtended::SIDE_SERVER, "s",
                            "Interval of the ambient population pass; the spawn chance per pass "
                            "stays the same, so a shorter interval spawns more often.")
            .AtLeast(0.1),
        DecompExtended::Float("SpacePop", "near_zone_distance", &s_NearZoneDistance, 2000.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance from a player (or from the point past a lane end) within "
                            "which population_additive zones spawn their encounters; at most 20 "
                            "such zones count.")
            .AtLeast(0.0),
        DecompExtended::Float("SpacePop", "lane_end_populate_distance", &s_LaneEndPopulateDistance,
                            1200.0f, DecompExtended::SIDE_SERVER, "m",
                            "When the player enters a trade lane, the server "
                            "populates an area this far beyond the exit ring."),
    };

    DecompExtended::Registration s_SpacePopKeysRegistration(SPACE_POP_KEYS);
} // namespace

unsigned int g_SpacePopControllerID = 0;

bool g_SpacePopAttackClamp = false;

// Retail: 0x06f63a80
SpawnRequest::SpawnRequest(bool arrival, SpawnZoneList zoneList, unsigned int controllerID,
                             CContentPlayerShip* playerShip,
                             const SpaceObjPlacement& placement, const Vector& velocity,
                             const std::vector<SpacePopExclusionSphere>& exclusionSpheres)
    : Arrival(arrival)
    , ZoneList(zoneList)
    , ControllerID(controllerID)
    , PlayerShip(playerShip)
    , Placement(placement)
    , Velocity(velocity)
{
    ExclusionSpheres = exclusionSpheres;
}

// Retail: 0x06f5be70
void SpaceObjPlacement::SetAt(const Vector& atPosition)
{
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            Orientation.e[row][column] = row == column ? 1.0f : 0.0f;
    }
    Position = atPosition;
}

// Retail: 0x06f5c6d0
Vector SpaceObjPlacement::TransformPoint(const Vector& point) const
{
    Transform placement;
    placement.rotation = Orientation;
    placement.translation = Position;
    return ::TransformPoint(placement, point);
}

// Types and helpers local to this file.
namespace
{
    // Just above hostile.
    const float SPACE_POP_ATTITUDE_FLOOR =
        (float)((double)REP_HOSTILE_THRESHOLD + 0.01);

    // Retail: 0x06f5bb10
    float GetSpacePopAheadStep()
    {
        return 2500.0f;
    }

    unsigned int GetDensityPart(const SystemZone* zone, float factor)
    {
        return (unsigned int)(__int64)((double)zone->Population.GetDensity() * (double)factor);
    }

    // The largest density of the zones at the ship; a near zone counts with a part of its
    // density.
    unsigned int GetMaxDensity(const std::vector<SystemZone*>& atShip,
                               const std::vector<SystemZone*>& nearObject)
    {
        unsigned int maxDensity = 0;
        for (const SystemZone* zone : atShip)
            maxDensity = (std::max)(maxDensity, zone->Population.GetDensity());
        for (const SystemZone* zone : nearObject)
            maxDensity = (std::max)(maxDensity, GetDensityPart(zone, NEAR_ZONE_DENSITY_FACTOR));
        return maxDensity;
    }

    // The share of each zone in the population: the shorter its repop_time, the larger. The
    // shares are 0 when no zone has a density.
    // Retail: 0x06f5bb40
    void ComputeZoneShares(const std::vector<SystemZone*>& atShip,
                           const std::vector<SystemZone*>& nearObject,
                           std::vector<float>* outAtShipShares,
                           std::vector<float>* outNearShares)
    {
        std::vector<SystemZone*> zones(atShip);
        zones.insert(zones.end(), nearObject.begin(), nearObject.end());
        if (zones.empty())
            return;

        float repopSum = 0.0f;
        for (const SystemZone* zone : zones)
            repopSum = zone->Population.RepopTime + repopSum;
        const float average = (float)((double)repopSum / (double)zones.size());

        std::vector<float> weights;
        float weightSum = 0.0f;
        const float maxDensity = (float)(double)GetMaxDensity(atShip, nearObject);
        for (const SystemZone* zone : zones)
        {
            const float weight = (float)((double)maxDensity /
                (double)zone->Population.RepopTime * (double)average);
            weights.push_back(weight);
            weightSum = weight + weightSum;
        }
        for (float& weight : weights)
            weight = weightSum != 0.0f ? weight / weightSum : 0.0f;
        outAtShipShares->assign(weights.begin(), weights.begin() + atShip.size());
        outNearShares->assign(weights.begin() + atShip.size(), weights.end());
    }

    class CSpacePop : public IDLL
    {
    public:
        explicit CSpacePop(unsigned int controllerID);
        void HandleMessage(pub::Controller::Message messageID, const void* parms) override;

        // Fills the zones around an arriving ship.
        void PopulateAround(CSystemInfo* system, CContentPlayerShip* ship, const Vector& position);
        // Fills the zones beyond the end ring ringIndex of the lane.
        void PopulateAtLaneEnd(CSystemInfo* system, const TradeLane* lane, int ringIndex,
                               CContentPlayerShip* ship);
        // Creates traffic around every player's ship.
        void PopulatePlayers();
        // Creates at most one encounter.
        void PopulateZones(const CSystemInfo* system, CContentPlayerShip* ship,
                           const SpaceObjPlacement* placement, const Vector& velocity,
                           const std::vector<SystemZone*>& atShip,
                           const std::vector<SystemZone*>& nearObject,
                           const std::vector<SystemZone*>& ahead);
        // Fills the zones up to their share.
        void PopulateArrival(const CSystemInfo* system, CContentPlayerShip* ship,
                             const SpaceObjPlacement* placement,
                             const std::vector<SystemZone*>& atShip,
                             const std::vector<SystemZone*>& nearObject);

    private:
        // Fills the area at the end of the lane.
        void OnTradelaneEnter(const pub::Controller::TradelaneMessage* entered);
    };

    // Retail: 0x06f5a550
    CSpacePop::CSpacePop(unsigned int controllerID)
    {
        g_SpacePopControllerID = controllerID;
        pub::Controller::SetHeartbeatInterval(g_SpacePopControllerID, s_SpacePopHeartbeatInterval);
    }

    // Retail: 0x06f5ac10
    void CSpacePop::PopulateAround(CSystemInfo* system, CContentPlayerShip* ship,
                                   const Vector& position)
    {
        if (SpacePopPositionIsExcluded(system->GetSystemID(), position))
            return;

        std::vector<SystemZone*> atShip;
        std::vector<SystemZone*> nearObject;
        std::vector<SystemZone*> ahead;
        SpaceObjPlacement placement;
        placement.SetAt(position);
        bool blocked;
        CollectSpacePopZones(system, &placement, &atShip, &nearObject, &ahead, &blocked);
        ahead.clear();
        if (!blocked)
            PopulateArrival(system, ship, &placement, atShip, nearObject);
    }

    // Retail: 0x06f5aee0
    void CSpacePop::PopulateAtLaneEnd(CSystemInfo* system, const TradeLane* lane, int ringIndex,
                                      CContentPlayerShip* ship)
    {
        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(lane->Rings[ringIndex].ObjectID, ringPosition, ringOrientation);
        const unsigned int otherID = ringIndex == 0 ? lane->Rings[1].ObjectID
                                                     : lane->Rings[ringIndex - 1].ObjectID;
        Vector otherPosition;
        Matrix otherOrientation;
        pub::SpaceObj::GetLocation(otherID, otherPosition, otherOrientation);

        const double deltaX = (double)ringPosition.x - (double)otherPosition.x;
        const double deltaY = (double)ringPosition.y - (double)otherPosition.y;
        const double deltaZ = (double)ringPosition.z - (double)otherPosition.z;
        const float deltaZStored = (float)deltaZ;
        const double lengthSq = deltaZ * (double)deltaZStored + deltaY * deltaY +
                                deltaX * deltaX;
        const float invLength = (float)(1.0 / std::sqrt(lengthSq));
        const float scaledX = (float)(
            (double)(float)(deltaX * invLength) * (double)s_LaneEndPopulateDistance);
        const float scaledY = (float)(deltaY * invLength * (double)s_LaneEndPopulateDistance);
        Vector target;
        target.x = (float)((double)scaledX + (double)ringPosition.x);
        target.y = (float)((double)scaledY + (double)ringPosition.y);
        target.z = (float)((double)deltaZStored * invLength * (double)s_LaneEndPopulateDistance +
                                      (double)ringPosition.z);
        PopulateAround(system, ship, target);
    }

    // Ships in a trade lane are skipped. Only single player uses the zones ahead of the ship.
    // Retail: 0x06f5b4e0
    void CSpacePop::PopulatePlayers()
    {
        const std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& states = GetContentPlayerStates();
        for (const auto& [playerID, player] : states)
        {
            const CContentPlayerState* state = player.get();
            CContentPlayerShip* ship = state->GetShipObject();
            if (ship == nullptr || ship->IsInTradeLane())
                continue;
            CSystemInfo* system = state->GetSystemRecord();
            SpaceObjPlacement placement;
            ship->GetPlacement(&placement);
            Vector linear;
            Vector angular;
            ship->GetMotion(linear, angular);
            std::vector<SystemZone*> atShip;
            std::vector<SystemZone*> nearObject;
            std::vector<SystemZone*> ahead;
            bool blocked;
            CollectSpacePopZones(system, &placement, &atShip, &nearObject, &ahead, &blocked);
            if (blocked)
                continue;
            if (!pub::SinglePlayer())
                ahead.clear();
            PopulateZones(system, ship, &placement, linear, atShip, nearObject, ahead);
        }
    }

    // Retail: 0x06f5b690
    void CSpacePop::PopulateZones(const CSystemInfo* system, CContentPlayerShip* ship,
                                  const SpaceObjPlacement* placement, const Vector& velocity,
                                  const std::vector<SystemZone*>& atShip,
                                  const std::vector<SystemZone*>& nearObject,
                                  const std::vector<SystemZone*>& ahead)
    {
        const std::vector<SpacePopExclusionSphere> spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        if (!TestExclusionSpheres(placement->Position, &spheres, true, false))
            return;

        // A near zone is compared with a part of its density, but then counts with all of it.
        unsigned int maxDensity = 0;
        for (SystemZone* zone : atShip)
            maxDensity = (std::max)(maxDensity, zone->Population.GetDensity());
        for (SystemZone* zone : nearObject)
        {
            const unsigned int density = zone->Population.GetDensity();
            if ((double)maxDensity < (double)density * (double)NEAR_ZONE_DENSITY_FACTOR)
                maxDensity = density;
        }
        const float time = (float)GetContentGameTime();
        constexpr float DENSITY_SCALE = 1.0f;

        const SpawnRequest atShipRequest(false, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship,
                                         *placement, velocity, spheres);
        for (SystemZone* zone : atShip)
        {
            if (zone->Population.Populate(&atShipRequest, time, DENSITY_SCALE, maxDensity) != 0)
                return;
        }

        const SpawnRequest nearRequest(false, SPAWN_ZONES_ADDITIVE, g_SpacePopControllerID, ship,
                                       *placement, velocity, spheres);
        for (SystemZone* zone : nearObject)
        {
            if (zone->Population.Populate(&nearRequest, time, DENSITY_SCALE, maxDensity) != 0)
                return;
        }

        // The encounter appears around a point 5000 m ahead of the ship.
        SpaceObjPlacement aheadPlacement;
        aheadPlacement.SetAt(placement->TransformPoint({0.0f, 0.0f, GetSpacePopAheadStep() * -2.0f}));
        const SpawnRequest aheadRequest(false, SPAWN_ZONES_AHEAD, g_SpacePopControllerID, ship,
                                        aheadPlacement, {0.0f, 0.0f, 0.0f}, spheres);
        for (SystemZone* zone : ahead)
        {
            const unsigned int limit = GetDensityPart(zone, AHEAD_ZONE_DENSITY_FACTOR);
            if (zone->Population.Populate(&aheadRequest, time, DENSITY_SCALE, limit) != 0)
                return;
        }
    }

    // Fills each zone up to its share of budget, but with at least one ship. Stops when all zones
    // together have budget ships. spawned counts them.
    void FillZones(const std::vector<SystemZone*>& zones, const std::vector<float>& shares,
                   const SpawnRequest& request, int budget, int* spawned)
    {
        const float time = (float)GetContentGameTime();
        for (size_t index = 0; index < zones.size() && *spawned < budget; ++index)
        {
            if (shares[index] <= 0.0f)
                continue;
            const float target = (std::max)((float)((double)budget * (double)shares[index]), 1.0f);
            const unsigned int limit = (unsigned int)(__int64)target;
            int count = 0;
            int created;
            do
            {
                created = zones[index]->Population.PopulateUpTo(&request, time, limit);
                count += created;
                // Also when no ship was created.
                request.PlayerShip->UpdateHostileContacts(0.0f);
            } while (created != 0 && (float)count < target);
            *spawned += count;
        }
    }

    // Retail: 0x06f5beb0
    void CSpacePop::PopulateArrival(const CSystemInfo* system, CContentPlayerShip* ship,
                                    const SpaceObjPlacement* placement,
                                    const std::vector<SystemZone*>& atShip,
                                    const std::vector<SystemZone*>& nearObject)
    {
        const std::vector<SpacePopExclusionSphere> spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        if (!TestExclusionSpheres(placement->Position, &spheres, true, false))
            return;

        int budget = (int)GetMaxDensity(atShip, nearObject);
        // In multiplayer the ships that are already there count.
        if (!pub::SinglePlayer())
        {
            const float noCone = 0.0f;
            budget -= CountNpcShipsNear(system, placement, g_EncounterDensityRadiusMP, noCone,
                                        nullptr);
        }

        std::vector<float> atShipShares;
        std::vector<float> nearShares;
        ComputeZoneShares(atShip, nearObject, &atShipShares, &nearShares);
        const SpawnRequest request(true, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement,
                                   {0.0f, 0.0f, 0.0f}, spheres);
        int spawned = 0;
        FillZones(atShip, atShipShares, request, budget, &spawned);
        FillZones(nearObject, nearShares, request, budget, &spawned);
    }

    void CSpacePop::OnTradelaneEnter(const pub::Controller::TradelaneMessage* entered)
    {
        if (!s_SpacePopPopulationEnabled)
            return;
        CSystemInfo* system = FindSystemInfo(entered->SystemID);
        if (system->FindShip(entered->ShipID) == nullptr)
            return;
        TradeLane* lane;
        system->FindTradeLaneByRing(entered->EntranceRingID, &lane);
        if (lane == nullptr)
            return;
        const CContentPlayerState* state = FindContentPlayerStateByShip(entered->ShipID);
        if (state == nullptr)
            return;
        CContentPlayerShip* ship = state->GetShipObject();

        // An unknown exit ring counts as ahead, and so does the entrance ring itself.
        const size_t entryIndex = FindRingIndex(lane->Rings, entered->EntranceRingID);
        const bool ahead = entryIndex <= FindRingIndex(lane->Rings, entered->ExitRingID);
        if (s_SpacePopEncounterEnabled)
            system->SpawnTradeLaneAttack(ship, ahead ? 1 : -1, (int)entryIndex, lane);
        PopulateAtLaneEnd(system, lane, ahead ? (int)lane->Rings.size() - 1 : 0, ship);
    }

    // A heartbeat adds traffic slowly; an arrival fills the area at once. When a ship enters a
    // lane, the area at the end of the lane is filled.
    void CSpacePop::HandleMessage(pub::Controller::Message messageID, const void* parms)
    {
        using pub::Controller::Message;
        switch (messageID)
        {
        case Message::HEARTBEAT:
            if (s_SpacePopPopulationEnabled)
                PopulatePlayers();
            break;
        case Message::SYSTEM_ENTER:
        {
            if (!s_SpacePopPopulationEnabled)
                break;
            const pub::Controller::SystemEnterMessage* const event =
                static_cast<const pub::Controller::SystemEnterMessage*>(parms);
            const CContentPlayerState* state = FindContentPlayerState(event->PlayerID);
            CContentPlayerShip* ship = state->GetShipObject();
            if (ship == nullptr || event->OtherSystemID == 0)
                break;
            PopulateAround(state->GetSystemRecord(), ship, event->Position);
            break;
        }
        case Message::SPACE_ENTER:
        {
            if (!s_SpacePopPopulationEnabled)
                break;
            const CContentPlayerState* state =
                FindContentPlayerState(static_cast<const pub::Controller::SpaceEnterMessage*>(parms)->PlayerID);
            Vector position;
            state->GetShipObject()->GetPosition(&position);
            PopulateAround(state->GetSystemRecord(), state->GetShipObject(), position);
            break;
        }
        case Message::TRADELANE_ENTER:
            OnTradelaneEnter(static_cast<const pub::Controller::TradelaneMessage*>(parms));
            break;
        default:
            break;
        }
    }
} // namespace

// Without the attack clamp it does this only for a player in a mission area.
// Retail: 0x06f5a5d0
void __cdecl SpacePopClampBlockAttitudes(const CContentPlayerShip* playerShip,
                                         const ContentNpcShipParams* params)
{
    if (!g_SpacePopAttackClamp)
    {
        const CContentPlayerState* state = FindContentPlayerStateByShip(playerShip->SpaceObjID);
        if ((state->GetFlags() & PLAYER_FLAG_MISSION_AREA) == 0)
            return;
    }

    // The scan has no distance limit.
    const unsigned int systemID = playerShip->GetSystem()->GetSystemID();
    unsigned int objects[MAX_SHIPS_PER_QUERY];
    unsigned int objectCount = 0;
    Vector origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(systemID, objects, MAX_SHIPS_PER_QUERY, origin, -1.0f,
                             OBJ_SHIP_MASK, objectCount);
    const int blockRep = params->ReputationHandle->GetReputation();

    for (unsigned int index = 0; index < objectCount; ++index)
    {
        // SpacePop ships and other ships are the two sides. A player's ship belongs to the
        // other side.
        bool otherSide = params->ControllerID == g_SpacePopControllerID;
        const CContentNpcShip* npc = playerShip->GetSystem()->FindSpaceObj(objects[index]);
        if (npc != nullptr)
        {
            otherSide = npc->IsSpacePopShip() != otherSide;
        }
        else if (FindContentPlayerStateByShip(objects[index]) == nullptr)
        {
            continue;
        }
        if (!otherSide)
            continue;

        int objectRep;
        pub::SpaceObj::GetRep(objects[index], objectRep);
        float attitude;
        pub::Reputation::GetAttitude(blockRep, objectRep, attitude);
        if (attitude < SPACE_POP_ATTITUDE_FLOOR)
            pub::Reputation::SetAttitude(blockRep, objectRep, SPACE_POP_ATTITUDE_FLOOR);
        pub::Reputation::GetAttitude(objectRep, blockRep, attitude);
        if (attitude < SPACE_POP_ATTITUDE_FLOOR)
            pub::Reputation::SetAttitude(objectRep, blockRep, SPACE_POP_ATTITUDE_FLOOR);
    }
}

// Helpers local to this file.
namespace
{
    std::vector<unsigned int> GetZoneIDsNear(unsigned int systemID, const Vector& position,
                                             float distance)
    {
        unsigned int ids[MAX_ZONES_PER_QUERY];
        unsigned int count = 0;
        pub::System::InZones(systemID, position, distance, ids, MAX_ZONES_PER_QUERY, count);
        return std::vector<unsigned int>(ids, ids + count);
    }

    bool IsAdditiveZone(const SystemZone& zone)
    {
        return !zone.Unpopulated && zone.Population.PopulationAdditive;
    }

    // Of the zones without a patrol path only the smallest one is used. It gets a random place in
    // the list. The ids of the others are cleared, so that the later lists can take them.
    void CollectZonesAtShip(CSystemInfo* system, std::vector<unsigned int>* ids,
                            std::vector<SystemZone*>* outZones)
    {
        unsigned int* best = nullptr;
        float bestRadius = 0.0f;
        for (unsigned int& id : *ids)
        {
            SystemZone* zone = system->FindZone(id);
            if (zone == nullptr || zone->Unpopulated)
                continue;
            if (zone->Path != nullptr)
            {
                outZones->push_back(zone);
                continue;
            }
            const float radius = zone->Tradelane ? 0.0f : pub::Zone::GetRadius(zone->ZoneID);
            if (best != nullptr && bestRadius <= radius)
            {
                id = 0;
                continue;
            }
            if (best != nullptr)
                *best = 0;
            best = &id;
            bestRadius = radius;
        }
        if (best == nullptr)
            return;
        const int slot = RandomIndex((int)outZones->size() + 1);
        outZones->insert(outZones->begin() + slot, system->FindZone(*best));
    }
} // namespace

// A zone at the ship with density 0 stops the population.
// Retail: 0x06f5b000
void __cdecl CollectSpacePopZones(CSystemInfo* system, const SpaceObjPlacement* placement,
                                  std::vector<SystemZone*>* outAtShip,
                                  std::vector<SystemZone*>* outNear,
                                  std::vector<SystemZone*>* outAhead, bool* outBlocked)
{
    outAtShip->clear();
    outNear->clear();
    outAhead->clear();
    const unsigned int systemID = system->GetSystemID();
    const Vector& position = placement->Position;

    std::vector<unsigned int> atShipIDs = GetZoneIDsNear(systemID, position, AT_SHIP_ZONE_DISTANCE);
    CollectZonesAtShip(system, &atShipIDs, outAtShip);
    *outBlocked = std::any_of(outAtShip->begin(), outAtShip->end(), [](SystemZone* zone)
                              { return zone->Population.GetDensity() == 0; });
    if (*outBlocked)
        return;

    const std::vector<unsigned int> nearIDs = GetZoneIDsNear(systemID, position, s_NearZoneDistance);
    for (unsigned int id : nearIDs)
    {
        SystemZone* zone = system->FindZone(id);
        if (!Contains(atShipIDs, id) && zone != nullptr && IsAdditiveZone(*zone))
            outNear->push_back(zone);
    }

    // The view frustum is 70 x 55.4 degrees.
    Transform view;
    view.rotation = placement->Orientation;
    view.translation = placement->Position;
    unsigned int aheadIDs[MAX_ZONES_PER_QUERY];
    unsigned int aheadCount = 0;
    const float angleX = 1.2217305f;
    const float angleY = 0.9671219f;
    pub::System::InZones(systemID, view, angleX, angleY, AHEAD_VIEW_DEPTH, aheadIDs,
                         MAX_ZONES_PER_QUERY, aheadCount);
    for (unsigned int index = 0; index < aheadCount; ++index)
    {
        const unsigned int id = aheadIDs[index];
        SystemZone* zone = system->FindZone(id);
        if (!Contains(atShipIDs, id) && !Contains(nearIDs, id) && zone != nullptr &&
            IsAdditiveZone(*zone) && pub::Zone::GetDistance(id, position) <= AHEAD_ZONE_DISTANCE)
            outAhead->push_back(zone);
    }
}

// Retail: 0x06f5a7a0
bool __cdecl SpacePopGetHostileClamp()
{
    return s_SpacePopHostileClamp;
}

// Retail: 0x06f5a7b0
void __cdecl SpacePopSetHostileClamp(bool enabled)
{
    s_SpacePopHostileClamp = enabled;
}

// Only in single player.
// Retail: 0x06f5a7c0
void __cdecl SpacePopSetSolarDetection(bool enabled)
{
    if (pub::SinglePlayer())
        s_SpacePopSolarDetection = enabled;
}

// Retail: 0x06f5a7e0
bool __cdecl SpacePopGetSolarDetection()
{
    if (!pub::SinglePlayer())
        return true;
    return s_SpacePopSolarDetection;
}

// Retail: 0x06f5a800
void __cdecl SpacePopSetPopulationEnabled(bool enabled)
{
    s_SpacePopPopulationEnabled = enabled;
}

// Retail: 0x06f5a810
bool __cdecl SpacePopGetPopulationEnabled()
{
    return s_SpacePopPopulationEnabled;
}

// Retail: 0x06f5a820
void __cdecl SpacePopSetEncounterEnabled(bool enabled)
{
    s_SpacePopEncounterEnabled = enabled;
}

// Retail: 0x06f5a830
bool __cdecl SpacePopGetEncounterEnabled()
{
    return s_SpacePopEncounterEnabled;
}

void __cdecl SpacePopSetAttackClamp(bool enabled)
{
    g_SpacePopAttackClamp = enabled;
}

bool __cdecl SpacePopPositionIsExcluded(unsigned int systemID, const Vector& position)
{
    for (const SpacePopExclusionSphere& sphere : SpacePopSpheresOfSystem(systemID))
    {
        const Vector center = {sphere.x, sphere.y, sphere.z};
        const Vector delta = center - position;
        const float square = (float)(
            ((double)delta.z * delta.z + (double)delta.y * delta.y) +
            (double)delta.x * delta.x);
        if (FastLength(square) < (double)sphere.Radius)
            return true;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    bool SphereMatches(const SpacePopExclusionSphere& sphere, unsigned int systemID, float x,
                       float y, float z, float radius)
    {
        if (sphere.SystemID != systemID)
            return false;
        const double deltaX = (double)sphere.x - (double)x;
        if (deltaX * deltaX > (double)SPHERE_POSITION_TOLERANCE_SQUARED)
            return false;
        const double deltaY = (double)sphere.y - (double)y;
        if (deltaY * deltaY > (double)SPHERE_POSITION_TOLERANCE_SQUARED)
            return false;
        const double deltaZ = (double)sphere.z - (double)z;
        if (deltaZ * deltaZ > (double)SPHERE_POSITION_TOLERANCE_SQUARED)
            return false;
        const double deltaRadius = (double)sphere.Radius - (double)radius;
        return deltaRadius < SPHERE_RADIUS_TOLERANCE && deltaRadius > -SPHERE_RADIUS_TOLERANCE;
    }

    std::vector<SpacePopExclusionSphere>::iterator FindSphere(unsigned int systemID, float x,
                                                              float y, float z, float radius)
    {
        return std::find_if(g_SpacePopExclusionSpheres.begin(), g_SpacePopExclusionSpheres.end(),
                            [=](const SpacePopExclusionSphere& sphere)
                            { return SphereMatches(sphere, systemID, x, y, z, radius); });
    }
} // namespace

std::vector<SpacePopExclusionSphere> SpacePopSpheresOfSystem(unsigned int systemID)
{
    std::vector<SpacePopExclusionSphere> spheres;
    for (const SpacePopExclusionSphere& sphere : g_SpacePopExclusionSpheres)
    {
        if (sphere.SystemID == EXCLUSION_SPHERE_ALL_SYSTEMS || sphere.SystemID == systemID)
            spheres.push_back(sphere);
    }
    return spheres;
}

// Retail: 0x06f5a840
void __cdecl SpacePopAddExclusionSphere(unsigned int systemID, float x, float y, float z,
                                        float radius)
{
    if (FindSphere(systemID, x, y, z, radius) == g_SpacePopExclusionSpheres.end())
        g_SpacePopExclusionSpheres.push_back({ x, y, z, radius, systemID });
}

// Retail: 0x06f5aaf0
void __cdecl SpacePopRemoveExclusionSphere(unsigned int systemID, float x, float y, float z,
                                           float radius)
{
    const std::vector<SpacePopExclusionSphere>::iterator sphere =
        FindSphere(systemID, x, y, z, radius);
    if (sphere != g_SpacePopExclusionSpheres.end())
        g_SpacePopExclusionSpheres.erase(sphere);
}

// Retail: 0x06f5abc0
void __cdecl SpacePopClearExclusionSpheres()
{
    g_SpacePopExclusionSpheres.clear();
}

IDLL* CreateSpacePop(const char* /*Name*/, unsigned int controllerID, const void* /*Parms*/)
{
    return new (std::nothrow) CSpacePop(controllerID);
}
