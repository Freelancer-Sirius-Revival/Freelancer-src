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

using pub::Controller::Message;
using pub::Controller::ReadMessage;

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
    unsigned int const MAX_ZONES_PER_QUERY = 20;
    unsigned int const MAX_SHIPS_PER_QUERY = 64;

    bool s_SpacePopPopulationEnabled = true;
    bool s_SpacePopEncounterEnabled = true;
    bool s_SpacePopHostileClamp = true;
    bool s_SpacePopSolarDetection = true;
    bool s_SpacePopAttackClamp = false;
    std::vector<SpacePopExclusionSphere> s_SpacePopExclusionSpheres;

    // While false, every point is outside every sphere.
    bool s_ExclusionSpheresActive = true;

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
        DecompExtended::Bool("NpcSpawn", "exclusion_spheres", &s_ExclusionSpheresActive, true,
                            DecompExtended::SIDE_SERVER,
                            "NPC spawns keep out of the exclusion spheres around players, "
                            "spawn points, missions and random-mission vignettes; false lets "
                            "them appear inside every such sphere."),
    };

    DecompExtended::Registration s_SpacePopKeysRegistration(SPACE_POP_KEYS);
} // namespace

ContentControllerID g_SpacePopControllerID = NO_CONTROLLER_ID;

// Retail: 0x06f63a80
SpawnRequest::SpawnRequest(bool arrival, SpawnZoneList zoneList, ContentControllerID controllerID,
                             CContentPlayerShip* playerShip,
                             SpaceObjPlacement const& placement, Vector const& velocity,
                             std::vector<SpacePopExclusionSphere> const& exclusionSpheres)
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
void SpaceObjPlacement::SetAt(Vector const& atPosition)
{
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            Orientation.e[row][column] = row == column ? 1.0f : 0.0f;
    }
    Position = atPosition;
}

// Retail: 0x06f5c6d0
Vector SpaceObjPlacement::TransformPoint(Vector const& point) const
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
    float const SPACE_POP_ATTITUDE_FLOOR =
        (float)((double)REP_HOSTILE_THRESHOLD + 0.01);

    // Retail: 0x06f5bb10
    float GetSpacePopAheadStep()
    {
        return 2500.0f;
    }

    unsigned int GetDensityPart(SystemZone const* zone, float factor)
    {
        return (unsigned int)(__int64)((double)zone->Population.GetDensity() * (double)factor);
    }

    // The largest density of the zones at the ship; a near zone counts with a part of its
    // density.
    unsigned int GetMaxDensity(std::vector<SystemZone*> const& atShip,
                               std::vector<SystemZone*> const& nearObject)
    {
        unsigned int maxDensity = 0;
        for (SystemZone const* zone : atShip)
            maxDensity = (std::max)(maxDensity, zone->Population.GetDensity());
        for (SystemZone const* zone : nearObject)
            maxDensity = (std::max)(maxDensity, GetDensityPart(zone, NEAR_ZONE_DENSITY_FACTOR));
        return maxDensity;
    }

    // The share of each zone in the population: the shorter its repop_time, the larger. The
    // shares are 0 when no zone has a density.
    // Retail: 0x06f5bb40
    void ComputeZoneShares(std::vector<SystemZone*> const& atShip,
                           std::vector<SystemZone*> const& nearObject,
                           std::vector<float>* outAtShipShares,
                           std::vector<float>* outNearShares)
    {
        std::vector<SystemZone*> zones(atShip);
        zones.insert(zones.end(), nearObject.begin(), nearObject.end());
        if (zones.empty())
            return;

        float repopSum = 0.0f;
        for (SystemZone const* zone : zones)
            repopSum = zone->Population.RepopTime + repopSum;
        float const average = (float)((double)repopSum / (double)zones.size());

        std::vector<float> weights;
        float weightSum = 0.0f;
        float const maxDensity = (float)(double)GetMaxDensity(atShip, nearObject);
        for (SystemZone const* zone : zones)
        {
            float const weight = (float)((double)maxDensity /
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
        explicit CSpacePop(ContentControllerID controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // Fills the zones around an arriving ship.
        void PopulateAround(CSystemInfo* system, CContentPlayerShip* ship, Vector const& position);
        // Fills the zones beyond the end ring ringIndex of the lane.
        void PopulateAtLaneEnd(CSystemInfo* system, TradeLane const* lane, int ringIndex,
                               CContentPlayerShip* ship);
        // Creates traffic around every player's ship.
        void PopulatePlayers();
        // Creates at most one encounter.
        void PopulateZones(CSystemInfo const* system, CContentPlayerShip* ship,
                           SpaceObjPlacement const* placement, Vector const& velocity,
                           std::vector<SystemZone*> const& atShip,
                           std::vector<SystemZone*> const& nearObject,
                           std::vector<SystemZone*> const& ahead);
        // Fills the zones up to their share.
        void PopulateArrival(CSystemInfo const* system, CContentPlayerShip* ship,
                             SpaceObjPlacement const* placement,
                             std::vector<SystemZone*> const& atShip,
                             std::vector<SystemZone*> const& nearObject);

    private:
        // Fills the area at the end of the lane.
        void OnTradelaneEnter(pub::Controller::TradelaneMessage const& entered);
    };

    // Retail: 0x06f5a550
    CSpacePop::CSpacePop(ContentControllerID controllerID)
    {
        g_SpacePopControllerID = controllerID;
        pub::Controller::SetHeartbeatInterval(g_SpacePopControllerID, s_SpacePopHeartbeatInterval);
    }

    // Retail: 0x06f5ac10
    void CSpacePop::PopulateAround(CSystemInfo* system, CContentPlayerShip* ship,
                                   Vector const& position)
    {
        if (!IsOutsideSpheres(position, SpacePopSpheresOfSystem(system->GetSystemID())))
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
    void CSpacePop::PopulateAtLaneEnd(CSystemInfo* system, TradeLane const* lane, int ringIndex,
                                      CContentPlayerShip* ship)
    {
        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(lane->Rings[ringIndex].ObjectID, ringPosition, ringOrientation);
        WorldObjectID const otherID = ringIndex == 0 ? lane->Rings[1].ObjectID
                                                     : lane->Rings[ringIndex - 1].ObjectID;
        Vector otherPosition;
        Matrix otherOrientation;
        pub::SpaceObj::GetLocation(otherID, otherPosition, otherOrientation);

        double const deltaX = (double)ringPosition.x - (double)otherPosition.x;
        double const deltaY = (double)ringPosition.y - (double)otherPosition.y;
        double const deltaZ = (double)ringPosition.z - (double)otherPosition.z;
        float const deltaZStored = (float)deltaZ;
        double const lengthSq = deltaZ * (double)deltaZStored + deltaY * deltaY +
                                deltaX * deltaX;
        float const invLength = (float)(1.0 / std::sqrt(lengthSq));
        float const scaledX = (float)(
            (double)(float)(deltaX * invLength) * (double)s_LaneEndPopulateDistance);
        float const scaledY = (float)(deltaY * invLength * (double)s_LaneEndPopulateDistance);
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
        std::map<GameClientID, std::unique_ptr<CContentPlayerState>> const& states = GetContentPlayerStates();
        for (auto const& [playerID, player] : states)
        {
            CContentPlayerState const* state = player.get();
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
    void CSpacePop::PopulateZones(CSystemInfo const* system, CContentPlayerShip* ship,
                                  SpaceObjPlacement const* placement, Vector const& velocity,
                                  std::vector<SystemZone*> const& atShip,
                                  std::vector<SystemZone*> const& nearObject,
                                  std::vector<SystemZone*> const& ahead)
    {
        std::vector<SpacePopExclusionSphere> const spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        if (!IsOutsideSpheres(placement->Position, spheres))
            return;

        // A near zone is compared with a part of its density, but then counts with all of it.
        unsigned int maxDensity = 0;
        for (SystemZone* zone : atShip)
            maxDensity = (std::max)(maxDensity, zone->Population.GetDensity());
        for (SystemZone* zone : nearObject)
        {
            unsigned int const density = zone->Population.GetDensity();
            if ((double)maxDensity < (double)density * (double)NEAR_ZONE_DENSITY_FACTOR)
                maxDensity = density;
        }
        float const time = (float)GetContentGameTime();
        constexpr float DENSITY_SCALE = 1.0f;

        SpawnRequest const atShipRequest(false, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship,
                                         *placement, velocity, spheres);
        for (SystemZone* zone : atShip)
        {
            if (zone->Population.Populate(&atShipRequest, time, DENSITY_SCALE, maxDensity) != 0)
                return;
        }

        SpawnRequest const nearRequest(false, SPAWN_ZONES_ADDITIVE, g_SpacePopControllerID, ship,
                                       *placement, velocity, spheres);
        for (SystemZone* zone : nearObject)
        {
            if (zone->Population.Populate(&nearRequest, time, DENSITY_SCALE, maxDensity) != 0)
                return;
        }

        // The encounter appears around a point 5000 m ahead of the ship.
        SpaceObjPlacement aheadPlacement;
        aheadPlacement.SetAt(placement->TransformPoint({0.0f, 0.0f, GetSpacePopAheadStep() * -2.0f}));
        SpawnRequest const aheadRequest(false, SPAWN_ZONES_AHEAD, g_SpacePopControllerID, ship,
                                        aheadPlacement, {0.0f, 0.0f, 0.0f}, spheres);
        for (SystemZone* zone : ahead)
        {
            unsigned int const limit = GetDensityPart(zone, AHEAD_ZONE_DENSITY_FACTOR);
            if (zone->Population.Populate(&aheadRequest, time, DENSITY_SCALE, limit) != 0)
                return;
        }
    }

    // Fills each zone up to its share of budget, but with at least one ship. Stops when all zones
    // together have budget ships. spawned counts them.
    void FillZones(std::vector<SystemZone*> const& zones, std::vector<float> const& shares,
                   SpawnRequest const& request, int budget, int* spawned)
    {
        float const time = (float)GetContentGameTime();
        for (size_t index = 0; index < zones.size() && *spawned < budget; ++index)
        {
            if (shares[index] <= 0.0f)
                continue;
            float const target = (std::max)((float)((double)budget * (double)shares[index]), 1.0f);
            unsigned int const limit = (unsigned int)(__int64)target;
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
    void CSpacePop::PopulateArrival(CSystemInfo const* system, CContentPlayerShip* ship,
                                    SpaceObjPlacement const* placement,
                                    std::vector<SystemZone*> const& atShip,
                                    std::vector<SystemZone*> const& nearObject)
    {
        std::vector<SpacePopExclusionSphere> const spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        if (!IsOutsideSpheres(placement->Position, spheres))
            return;

        int budget = (int)GetMaxDensity(atShip, nearObject);
        // In multiplayer the ships that are already there count.
        if (!pub::SinglePlayer())
        {
            float const noCone = 0.0f;
            budget -= CountNpcShipsNear(system, placement, g_EncounterDensityRadiusMP, noCone,
                                        nullptr);
        }

        std::vector<float> atShipShares;
        std::vector<float> nearShares;
        ComputeZoneShares(atShip, nearObject, &atShipShares, &nearShares);
        SpawnRequest const request(true, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement,
                                   {0.0f, 0.0f, 0.0f}, spheres);
        int spawned = 0;
        FillZones(atShip, atShipShares, request, budget, &spawned);
        FillZones(nearObject, nearShares, request, budget, &spawned);
    }

    void CSpacePop::OnTradelaneEnter(pub::Controller::TradelaneMessage const& entered)
    {
        if (!s_SpacePopPopulationEnabled)
            return;
        CSystemInfo* system = FindSystemInfo(entered.SystemID);
        if (system->FindShip(entered.ShipID) == nullptr)
            return;
        TradeLane* lane;
        system->FindTradeLaneByRing(entered.EntranceRingID, &lane);
        if (lane == nullptr)
            return;
        CContentPlayerState const* state = FindContentPlayerStateByShip(entered.ShipID);
        if (state == nullptr)
            return;
        CContentPlayerShip* ship = state->GetShipObject();

        // An unknown exit ring counts as ahead, and so does the entrance ring itself.
        size_t const entryIndex = FindRingIndex(lane->Rings, entered.EntranceRingID);
        bool const ahead = entryIndex <= FindRingIndex(lane->Rings, entered.ExitRingID);
        if (s_SpacePopEncounterEnabled)
            system->SpawnTradeLaneAttack(ship, ahead ? 1 : -1, (int)entryIndex, lane);
        PopulateAtLaneEnd(system, lane, ahead ? (int)lane->Rings.size() - 1 : 0, ship);
    }

    // A heartbeat adds traffic slowly; an arrival fills the area at once. When a ship enters a
    // lane, the area at the end of the lane is filled.
    void CSpacePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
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
            pub::Controller::SystemEnterMessage const& event = ReadMessage<Message::SYSTEM_ENTER>(parms);
            CContentPlayerState const* state = FindContentPlayerState(event.PlayerID);
            CContentPlayerShip* ship = state->GetShipObject();
            if (ship == nullptr || event.OtherSystemID == NO_SYSTEM_ID)
                break;
            PopulateAround(state->GetSystemRecord(), ship, event.Position);
            break;
        }
        case Message::SPACE_ENTER:
        {
            if (!s_SpacePopPopulationEnabled)
                break;
            CContentPlayerState const* state =
                FindContentPlayerState(ReadMessage<Message::SPACE_ENTER>(parms).PlayerID);
            Vector position;
            state->GetShipObject()->GetPosition(&position);
            PopulateAround(state->GetSystemRecord(), state->GetShipObject(), position);
            break;
        }
        case Message::TRADELANE_ENTER:
            OnTradelaneEnter(ReadMessage<Message::TRADELANE_ENTER>(parms));
            break;
        default:
            break;
        }
    }
} // namespace

// Without the attack clamp it does this only for a player in a mission area.
// Retail: 0x06f5a5d0
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip const* playerShip,
                                         ContentNpcShipParams const* params)
{
    if (!s_SpacePopAttackClamp)
    {
        CContentPlayerState const* state = FindContentPlayerStateByShip(playerShip->SpaceObjID);
        if ((state->GetFlags() & PLAYER_FLAG_MISSION_AREA) == 0)
            return;
    }

    // The scan has no distance limit.
    StarSystemID const systemID = playerShip->GetSystem()->GetSystemID();
    WorldObjectID objects[MAX_SHIPS_PER_QUERY];
    unsigned int objectCount = 0;
    Vector origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(systemID, objects, MAX_SHIPS_PER_QUERY, origin, -1.0f,
                             OBJ_SHIP_MASK, objectCount);
    int const blockRep = params->ReputationHandle->GetReputation();

    for (unsigned int index = 0; index < objectCount; ++index)
    {
        // SpacePop ships and other ships are the two sides. A player's ship belongs to the
        // other side.
        bool otherSide = params->ControllerID == g_SpacePopControllerID;
        CContentNpcShip const* npc = playerShip->GetSystem()->FindSpaceObj(objects[index]);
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
    std::vector<SpaceZoneID> GetZoneIDsNear(StarSystemID systemID, Vector const& position,
                                             float distance)
    {
        SpaceZoneID ids[MAX_ZONES_PER_QUERY];
        unsigned int count = 0;
        pub::System::InZones(systemID, position, distance, ids, MAX_ZONES_PER_QUERY, count);
        return std::vector<SpaceZoneID>(ids, ids + count);
    }

    bool IsAdditiveZone(SystemZone const& zone)
    {
        return !zone.Unpopulated && zone.Population.PopulationAdditive;
    }

    // Of the zones without a patrol path only the smallest one is used. It gets a random place in
    // the list. The ids of the others are cleared, so that the later lists can take them.
    void CollectZonesAtShip(CSystemInfo* system, std::vector<SpaceZoneID>* ids,
                            std::vector<SystemZone*>* outZones)
    {
        SpaceZoneID* best = nullptr;
        float bestRadius = 0.0f;
        for (SpaceZoneID& id : *ids)
        {
            SystemZone* zone = system->FindZone(id);
            if (zone == nullptr || zone->Unpopulated)
                continue;
            if (zone->Path != nullptr)
            {
                outZones->push_back(zone);
                continue;
            }
            float const radius = zone->Tradelane ? 0.0f : pub::Zone::GetRadius(zone->ZoneID);
            if (best != nullptr && bestRadius <= radius)
            {
                id = NO_ZONE_ID;
                continue;
            }
            if (best != nullptr)
                *best = NO_ZONE_ID;
            best = &id;
            bestRadius = radius;
        }
        if (best == nullptr)
            return;
        int const slot = RandomIndex((int)outZones->size() + 1);
        outZones->insert(outZones->begin() + slot, system->FindZone(*best));
    }
} // namespace

// A zone at the ship with density 0 stops the population.
// Retail: 0x06f5b000
void __cdecl CollectSpacePopZones(CSystemInfo* system, SpaceObjPlacement const* placement,
                                  std::vector<SystemZone*>* outAtShip,
                                  std::vector<SystemZone*>* outNear,
                                  std::vector<SystemZone*>* outAhead, bool* outBlocked)
{
    outAtShip->clear();
    outNear->clear();
    outAhead->clear();
    StarSystemID const systemID = system->GetSystemID();
    Vector const& position = placement->Position;

    std::vector<SpaceZoneID> atShipIDs = GetZoneIDsNear(systemID, position, AT_SHIP_ZONE_DISTANCE);
    CollectZonesAtShip(system, &atShipIDs, outAtShip);
    *outBlocked = std::any_of(outAtShip->begin(), outAtShip->end(), [](SystemZone* zone)
                              { return zone->Population.GetDensity() == 0; });
    if (*outBlocked)
        return;

    std::vector<SpaceZoneID> const nearIDs = GetZoneIDsNear(systemID, position, s_NearZoneDistance);
    for (SpaceZoneID id : nearIDs)
    {
        SystemZone* zone = system->FindZone(id);
        if (!Contains(atShipIDs, id) && zone != nullptr && IsAdditiveZone(*zone))
            outNear->push_back(zone);
    }

    // The view frustum is 70 x 55.4 degrees.
    Transform view;
    view.rotation = placement->Orientation;
    view.translation = placement->Position;
    SpaceZoneID aheadIDs[MAX_ZONES_PER_QUERY];
    unsigned int aheadCount = 0;
    float const angleX = 1.2217305f;
    float const angleY = 0.9671219f;
    pub::System::InZones(systemID, view, angleX, angleY, AHEAD_VIEW_DEPTH, aheadIDs,
                         MAX_ZONES_PER_QUERY, aheadCount);
    for (unsigned int index = 0; index < aheadCount; ++index)
    {
        SpaceZoneID const id = aheadIDs[index];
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
    s_SpacePopAttackClamp = enabled;
}

bool SpacePopGetAttackClamp()
{
    return s_SpacePopAttackClamp;
}

// Retail: 0x06f616e0
bool IsOutsideSpheres(Vector const& position, std::vector<SpacePopExclusionSphere> const& spheres)
{
    if (!s_ExclusionSpheresActive)
        return true;
    for (SpacePopExclusionSphere const& sphere : spheres)
    {
        double const dx = (double)position.x - sphere.x;
        double const dy = (double)position.y - sphere.y;
        double const dz = (double)position.z - sphere.z;
        if (FastLength(dz * dz + dy * dy + dx * dx) < sphere.Radius)
            return false;
    }
    return true;
}

// Helpers local to this file.
namespace
{
    bool SphereMatches(SpacePopExclusionSphere const& sphere, StarSystemID systemID, float x,
                       float y, float z, float radius)
    {
        if (sphere.SystemID != systemID)
            return false;
        double const deltaX = (double)sphere.x - (double)x;
        if (deltaX * deltaX > (double)SPHERE_POSITION_TOLERANCE_SQUARED)
            return false;
        double const deltaY = (double)sphere.y - (double)y;
        if (deltaY * deltaY > (double)SPHERE_POSITION_TOLERANCE_SQUARED)
            return false;
        double const deltaZ = (double)sphere.z - (double)z;
        if (deltaZ * deltaZ > (double)SPHERE_POSITION_TOLERANCE_SQUARED)
            return false;
        double const deltaRadius = (double)sphere.Radius - (double)radius;
        return deltaRadius < SPHERE_RADIUS_TOLERANCE && deltaRadius > -SPHERE_RADIUS_TOLERANCE;
    }

    std::vector<SpacePopExclusionSphere>::iterator FindSphere(StarSystemID systemID, float x,
                                                              float y, float z, float radius)
    {
        return std::find_if(s_SpacePopExclusionSpheres.begin(), s_SpacePopExclusionSpheres.end(),
                            [=](SpacePopExclusionSphere const& sphere)
                            { return SphereMatches(sphere, systemID, x, y, z, radius); });
    }
} // namespace

std::vector<SpacePopExclusionSphere> SpacePopSpheresOfSystem(StarSystemID systemID)
{
    std::vector<SpacePopExclusionSphere> spheres;
    for (SpacePopExclusionSphere const& sphere : s_SpacePopExclusionSpheres)
    {
        if (sphere.SystemID == EXCLUSION_SPHERE_ALL_SYSTEMS || sphere.SystemID == systemID)
            spheres.push_back(sphere);
    }
    return spheres;
}

// Retail: 0x06f5a840
void __cdecl SpacePopAddExclusionSphere(StarSystemID systemID, float x, float y, float z,
                                        float radius)
{
    if (FindSphere(systemID, x, y, z, radius) == s_SpacePopExclusionSpheres.end())
        s_SpacePopExclusionSpheres.push_back({ x, y, z, radius, systemID });
}

// Retail: 0x06f5aaf0
void __cdecl SpacePopRemoveExclusionSphere(StarSystemID systemID, float x, float y, float z,
                                           float radius)
{
    std::vector<SpacePopExclusionSphere>::iterator const sphere =
        FindSphere(systemID, x, y, z, radius);
    if (sphere != s_SpacePopExclusionSpheres.end())
        s_SpacePopExclusionSpheres.erase(sphere);
}

// Retail: 0x06f5abc0
void __cdecl SpacePopClearExclusionSpheres()
{
    s_SpacePopExclusionSpheres.clear();
}

IDLL* CreateSpacePop(char const* /*Name*/, ContentControllerID controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CSpacePop(controllerID);
}
