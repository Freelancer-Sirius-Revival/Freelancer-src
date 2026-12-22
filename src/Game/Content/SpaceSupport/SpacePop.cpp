// The SpacePop controller creates the traffic of the zones around each player. Here are also
// the population flags and the exclusion spheres.
//
// Retail: Content.dll.

#include "SpacePop.h"

#include "Bases/BaseDB.h"
#include "Core/StaticIDs.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/RandomIndex.h"
#include "DockQueues.h"
#include "Bases/GenericScripts.h"
#include "NPCs/ContentNpcShip.h"
#include "RandomMissions/RandomMissionDB.h"
#include "SpaceSupport.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "X86Math/X86Math.h"
#include "Decomp/BitCast.h"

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
    unsigned int const MAX_ZONES_PER_QUERY = 20;
    unsigned int const MAX_SHIPS_PER_QUERY = 64;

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
                             SpaceObjPlacement const& placement, Vector const& velocity,
                             std::vector<SpacePopExclusionSphere> const* exclusionSpheres)
    : Arrival(arrival)
    , ZoneList(zoneList)
    , ControllerID(controllerID)
    , PlayerShip(playerShip)
    , Placement(placement)
    , Velocity(velocity)
{
    ExclusionSpheres = *exclusionSpheres;
}

// Retail: 0x06f5be70
void SpaceObjPlacement::SetAt(Vector const* atPosition)
{
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            Orientation.e[row][column] = row == column ? 1.0f : 0.0f;
    }
    Position = *atPosition;
}

// Retail: 0x06f5c6d0
Vector SpaceObjPlacement::TransformPoint(Vector const* point) const
{
    Transform placement;
    placement.rotation = Orientation;
    placement.translation = Position;
    return ::TransformPoint(placement, *point);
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

    // The share of each zone in the population: the shorter its repop_time, the larger. The
    // shares are 0 when no zone has a density.
    // Retail: 0x06f5bb40
    void ComputeZoneShares(std::vector<SystemZone*> const* atShip,
                           std::vector<SystemZone*> const* nearObject,
                           std::vector<float>* outAtShipShares,
                           std::vector<float>* outNearShares)
    {
        float repopSum = 0.0f;
        unsigned int maxDensity = 0;
        for (SystemZone* zone : *atShip)
        {
            repopSum = zone->Population.RepopTime + repopSum;
            unsigned int const density = zone->Population.GetDensity();
            if (density > maxDensity)
                maxDensity = density;
        }
        for (SystemZone* zone : *nearObject)
        {
            repopSum = zone->Population.RepopTime + repopSum;
            unsigned int const density = (unsigned int)(__int64)(
                (double)zone->Population.GetDensity() * (double)NEAR_ZONE_DENSITY_FACTOR);
            if (density > maxDensity)
                maxDensity = density;
        }

        unsigned int const count = (unsigned int)(atShip->size() + nearObject->size());
        float average = 0.0f;
        if (count != 0)
            average = (float)((double)repopSum / (double)count);

        std::vector<float> weights;
        weights.reserve(count);
        float weightSum = 0.0f;
        float const maxDensityF = (float)(double)maxDensity;
        for (SystemZone* zone : *atShip)
        {
            float const weight = (float)((double)maxDensityF /
                (double)zone->Population.RepopTime * (double)average);
            weights.push_back(weight);
            weightSum = weight + weightSum;
        }
        for (SystemZone* zone : *nearObject)
        {
            float const weight = (float)((double)maxDensityF /
                (double)zone->Population.RepopTime * (double)average);
            weights.insert(weights.end(), 1, weight);
            weightSum = weight + weightSum;
        }

        std::vector<float>* out = outAtShipShares;
        for (std::vector<float>::size_type index = 0; index < weights.size(); ++index)
        {
            if (index == atShip->size())
                out = outNearShares;
            float share = 0.0f;
            if (weightSum != 0.0f)
                share = weights[index] / weightSum;
            out->insert(out->end(), 1, share);
        }
    }

    class CSpacePop : public IDLL
    {
    public:
        explicit CSpacePop(unsigned int const* controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // Fills the zones around an arriving ship.
        void PopulateAround(CSystemInfo* system, CContentPlayerShip* ship, Vector const* position);
        // Fills the zones beyond the end ring *ringIndex of the lane.
        void PopulateAtLaneEnd(CSystemInfo* system, TradeLane* lane, int const* ringIndex,
                               CContentPlayerShip* ship);
        // Creates traffic around every player's ship.
        void PopulatePlayers();
        // Creates at most one encounter.
        void PopulateZones(CSystemInfo* system, CContentPlayerShip* ship,
                           SpaceObjPlacement const* placement, Vector const* velocity,
                           std::vector<SystemZone*> const* atShip,
                           std::vector<SystemZone*> const* nearObject,
                           std::vector<SystemZone*> const* ahead);
        // Fills the zones up to their share.
        void PopulateArrival(CSystemInfo* system, CContentPlayerShip* ship,
                             SpaceObjPlacement const* placement,
                             std::vector<SystemZone*> const* atShip,
                             std::vector<SystemZone*> const* nearObject);
    };

    // Retail: 0x06f5a550
    CSpacePop::CSpacePop(unsigned int const* controllerID)
    {
        g_SpacePopControllerID = *controllerID;
        pub::Controller::SetHeartbeatInterval(g_SpacePopControllerID, s_SpacePopHeartbeatInterval);
    }

    // Retail: 0x06f5ac10
    void CSpacePop::PopulateAround(CSystemInfo* system, CContentPlayerShip* ship,
                                   Vector const* position)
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
            PopulateArrival(system, ship, &placement, &atShip, &nearObject);
    }

    // Retail: 0x06f5aee0
    void CSpacePop::PopulateAtLaneEnd(CSystemInfo* system, TradeLane* lane, int const* ringIndex,
                                      CContentPlayerShip* ship)
    {
        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(lane->Rings[*ringIndex].ObjectID, ringPosition, ringOrientation);
        unsigned int const otherID = *ringIndex == 0 ? lane->Rings[1].ObjectID
                                                     : lane->Rings[*ringIndex - 1].ObjectID;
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
        PopulateAround(system, ship, &target);
    }

    // Ships in a trade lane are skipped. Only single player uses the zones ahead of the ship.
    // Retail: 0x06f5b4e0
    void CSpacePop::PopulatePlayers()
    {
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& states = GetContentPlayerStates();
        for (auto const& [playerID, player] : states)
        {
            CContentPlayerState* state = player.get();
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
            PopulateZones(system, ship, &placement, &linear, &atShip, &nearObject, &ahead);
        }
    }

    // Retail: 0x06f5b690
    void CSpacePop::PopulateZones(CSystemInfo* system, CContentPlayerShip* ship,
                                  SpaceObjPlacement const* placement, Vector const* velocity,
                                  std::vector<SystemZone*> const* atShip,
                                  std::vector<SystemZone*> const* nearObject,
                                  std::vector<SystemZone*> const* ahead)
    {
        // The largest density at the ship, or the share of a near zone when that is larger.
        unsigned int maxDensity = 0;
        for (SystemZone* zone : *atShip)
        {
            unsigned int const density = zone->Population.GetDensity();
            if (density > maxDensity)
                maxDensity = density;
        }
        for (SystemZone* zone : *nearObject)
        {
            unsigned int const density = zone->Population.GetDensity();
            if (!((double)maxDensity >=
                  (double)density * (double)NEAR_ZONE_DENSITY_FACTOR))
                maxDensity = density;
        }
        float const time = (float)GetContentGameTime();

        std::vector<SpacePopExclusionSphere> const spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        bool const all = true;
        bool const inside = false;
        if (!TestExclusionSpheres(&placement->Position, &spheres, &all, &inside))
            return;

        int spawned = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin();
             it != atShip->end() && spawned == 0; ++it)
        {
            SpawnRequest request(false, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement, *velocity,
                                  &spheres);
            float const scale = 1.0f;
            unsigned int const limit = maxDensity;
            spawned = (*it)->Population.Populate(&request, &time, &scale, &limit);
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin();
             it != nearObject->end() && spawned == 0; ++it)
        {
            SpawnRequest request(false, SPAWN_ZONES_ADDITIVE, g_SpacePopControllerID, ship, *placement, *velocity,
                                  &spheres);
            float const scale = 1.0f;
            unsigned int const limit = maxDensity;
            spawned = (*it)->Population.Populate(&request, &time, &scale, &limit);
        }
        // The encounter appears around a point 5000 m ahead of the ship.
        for (std::vector<SystemZone*>::const_iterator it = ahead->begin();
             it != ahead->end() && spawned == 0; ++it)
        {
            Vector offset = {0.0f, 0.0f, GetSpacePopAheadStep() * -2.0f};
            Vector const aheadPoint = placement->TransformPoint(&offset);
            SpaceObjPlacement aheadPlacement;
            aheadPlacement.SetAt(&aheadPoint);
            Vector noVelocity = {0.0f, 0.0f, 0.0f};
            SpawnRequest request(false, SPAWN_ZONES_AHEAD, g_SpacePopControllerID, ship, aheadPlacement, noVelocity,
                                  &spheres);
            unsigned int const limit = (unsigned int)(__int64)(
                (double)(*it)->Population.GetDensity() * (double)AHEAD_ZONE_DENSITY_FACTOR);
            float const scale = 1.0f;
            spawned = (*it)->Population.Populate(&request, &time, &scale, &limit);
        }
    }

    // Updates the hostile contacts of the player after each try, even when no ship was created.
    // Retail: 0x06f5beb0
    void CSpacePop::PopulateArrival(CSystemInfo* system, CContentPlayerShip* ship,
                                    SpaceObjPlacement const* placement,
                                    std::vector<SystemZone*> const* atShip,
                                    std::vector<SystemZone*> const* nearObject)
    {
        // The largest density at the ship, or the share of a near zone when that is larger.
        unsigned int maxDensity = 0;
        for (SystemZone* zone : *atShip)
        {
            unsigned int const density = zone->Population.GetDensity();
            if (density > maxDensity)
                maxDensity = density;
        }
        for (SystemZone* zone : *nearObject)
        {
            unsigned int const density = (unsigned int)(__int64)(
                (double)zone->Population.GetDensity() * (double)NEAR_ZONE_DENSITY_FACTOR);
            if (density > maxDensity)
                maxDensity = density;
        }
        int budget = (int)maxDensity;
        // In multiplayer the ships that are already there count.
        if (!pub::SinglePlayer())
        {
            float const noCone = 0.0f;
            budget -= CountNpcShipsNear(system, placement, &g_EncounterDensityRadiusMP, &noCone,
                                        nullptr);
        }

        std::vector<float> atShipShares;
        std::vector<float> nearShares;
        ComputeZoneShares(atShip, nearObject, &atShipShares, &nearShares);
        float const time = (float)GetContentGameTime();

        std::vector<SpacePopExclusionSphere> const spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        bool const all = true;
        bool const inside = false;
        if (!TestExclusionSpheres(&placement->Position, &spheres, &all, &inside))
            return;

        Vector noVelocity = {0.0f, 0.0f, 0.0f};
        int spawned = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            // A zone with a share gets at least one ship.
            std::vector<SystemZone*> const* zones = pass == 0 ? atShip : nearObject;
            std::vector<float> const* shares = pass == 0 ? &atShipShares : &nearShares;
            for (std::vector<SystemZone*>::size_type index = 0;
                 !zones->empty() && index < zones->size() && spawned < budget; ++index)
            {
                SpawnRequest request(true, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement, noVelocity,
                                      &spheres);
                float const share = (*shares)[index];
                float target = (float)((double)budget *
                    (share == 0.0f ? -1.0 : (double)share));
                int count = 0;
                if (!(target > 0.0f))
                    continue;
                if (target < 1.0f)
                    target = 1.0f;
                unsigned int const limit = (unsigned int)(__int64)target;
                for (;;)
                {
                    unsigned int const maxCount = limit;
                    int const created = (*zones)[index]->Population.PopulateUpTo(&request, &time,
                                                                                &maxCount);
                    count += created;
                    if (ship != nullptr)
                        ship->UpdateHostileContacts(0.0f);
                    if (created == 0)
                        break;
                    if (!((float)count < target))
                        break;
                }
                spawned += count;
            }
        }
    }

    // A heartbeat adds traffic slowly; an arrival fills the area at once. When a ship enters a
    // lane, the area at the end of the lane is filled.
    void CSpacePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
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
            pub::Controller::SystemEnterMessage const* const event =
                static_cast<pub::Controller::SystemEnterMessage const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(event->PlayerID);
            CContentPlayerShip* ship = state->GetShipObject();
            if (ship == nullptr || event->OtherSystemID == 0)
                break;
            Vector position = event->Position;
            PopulateAround(state->GetSystemRecord(), ship, &position);
            break;
        }
        case Message::SPACE_ENTER:
        {
            if (!s_SpacePopPopulationEnabled)
                break;
            CContentPlayerState* state =
                FindContentPlayerState(static_cast<pub::Controller::SpaceEnterMessage const*>(parms)->PlayerID);
            Vector position;
            state->GetShipObject()->GetPosition(&position);
            PopulateAround(state->GetSystemRecord(), state->GetShipObject(), &position);
            break;
        }
        case Message::TRADELANE_ENTER:
        {
            pub::Controller::TradelaneMessage const* entered =
                static_cast<pub::Controller::TradelaneMessage const*>(parms);
            CSystemInfo* system = FindSystemInfo(&entered->SystemID);
            if (system->FindShip(entered->ShipID) == nullptr)
                break;
            TradeLane* lane;
            system->FindTradeLaneByRing(&entered->EntranceRingID, &lane);
            if (lane == nullptr)
                break;
            // -1 for a ring that is not in the lane.
            int entryIndex = -1;
            int exitIndex = -1;
            for (std::vector<TradeLaneRing>::size_type index = 0; index < lane->Rings.size(); ++index)
            {
                unsigned int const ringID = lane->Rings[index].ObjectID;
                if (ringID == entered->EntranceRingID)
                {
                    entryIndex = (int)index;
                    if (exitIndex != -1)
                        break;
                }
                else if (ringID == entered->ExitRingID)
                {
                    exitIndex = (int)index;
                    if (entryIndex != -1)
                        break;
                }
            }
            if (!s_SpacePopPopulationEnabled)
                break;
            CContentPlayerState* state = FindContentPlayerStateByShip(&entered->ShipID);
            if (state == nullptr)
                break;
            CContentPlayerShip* ship = state->GetShipObject();
            // An unknown exit ring counts as ahead.
            if ((unsigned int)entryIndex < (unsigned int)exitIndex)
            {
                if (s_SpacePopEncounterEnabled)
                {
                    int const direction = 1;
                    system->SpawnTradeLaneAttack(ship, &direction, entryIndex, &lane);
                }
                int const lastRing = (int)lane->Rings.size() - 1;
                PopulateAtLaneEnd(system, lane, &lastRing, ship);
            }
            else
            {
                if (s_SpacePopEncounterEnabled)
                {
                    int const direction = -1;
                    system->SpawnTradeLaneAttack(ship, &direction, entryIndex, &lane);
                }
                int const firstRing = 0;
                PopulateAtLaneEnd(system, lane, &firstRing, ship);
            }
            break;
        }
        default:
            break;
        }
    }
} // namespace

// Without the attack clamp it does this only for a player in a mission area.
// Retail: 0x06f5a5d0
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip* playerShip,
                                         CContentNpcShipParams const* params)
{
    if (!g_SpacePopAttackClamp)
    {
        unsigned int const shipID = playerShip->SpaceObjID;
        CContentPlayerState* state = FindContentPlayerStateByShip(&shipID);
        if ((state->GetFlags() & PLAYER_FLAG_MISSION_AREA) == 0)
            return;
    }

    // The scan has no distance limit.
    unsigned int const systemID = playerShip->GetSystem()->GetSystemID();
    unsigned int objects[MAX_SHIPS_PER_QUERY];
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
        CContentSpaceObj* object = playerShip->GetSystem()->FindSpaceObj(objects[index]);
        if (object != nullptr)
        {
            otherSide = static_cast<CContentNpcShip*>(object)->IsSpacePopShip() != otherSide;
        }
        else if (FindContentPlayerStateByShip(&objects[index]) == nullptr)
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
    Vector const* position = &placement->Position;

    // Of the zones without a patrol path only the smallest one is used. The ids of the others
    // are cleared, so that the later lists can take them.
    unsigned int atShipIDs[MAX_ZONES_PER_QUERY];
    unsigned int atShipCount = 0;
    pub::System::InZones(system->GetSystemID(), *position, AT_SHIP_ZONE_DISTANCE, atShipIDs,
                         MAX_ZONES_PER_QUERY, atShipCount);
    int best = -1;
    float bestRadius = -1.0f;
    for (unsigned int index = 0; index < atShipCount; ++index)
    {
        SystemZone* zone = system->FindZone(atShipIDs[index]);
        if (zone == nullptr || zone->Unpopulated)
            continue;
        if (zone->Path != nullptr)
        {
            outAtShip->push_back(zone);
            continue;
        }
        float const radius = zone->Tradelane ? 0.0f : pub::Zone::GetRadius(zone->ZoneID);
        if (bestRadius == -1.0f || bestRadius > radius)
        {
            if (best != -1)
                atShipIDs[best] = 0;
            bestRadius = radius;
            best = (int)index;
        }
        else
        {
            atShipIDs[index] = 0;
        }
    }
    if (best != -1)
    {
        SystemZone* bestZone = system->FindZone(atShipIDs[best]);
        int const count = (int)outAtShip->size();
        int const slot = RandomIndex(count + 1);
        outAtShip->insert(outAtShip->begin() + slot, 1, bestZone);
    }

    *outBlocked = false;
    for (SystemZone* zone : *outAtShip)
    {
        if (zone->Population.GetDensity() == 0)
        {
            *outBlocked = true;
            return;
        }
    }

    unsigned int nearIDs[MAX_ZONES_PER_QUERY];
    unsigned int nearCount = 0;
    pub::System::InZones(system->GetSystemID(), *position, s_NearZoneDistance, nearIDs,
                         MAX_ZONES_PER_QUERY, nearCount);
    for (unsigned int index = 0; index < nearCount; ++index)
    {
        bool seen = false;
        for (int other = 0; other < (int)atShipCount; ++other)
        {
            if (atShipIDs[other] == nearIDs[index])
            {
                seen = true;
                break;
            }
        }
        if (seen)
            continue;
        SystemZone* zone = system->FindZone(nearIDs[index]);
        if (zone != nullptr && !zone->Unpopulated && zone->Population.PopulationAdditive)
            outNear->insert(outNear->end(), 1, zone);
    }

    // The view frustum is 70 x 55.4 degrees.
    Transform view;
    view.rotation = placement->Orientation;
    view.translation = placement->Position;
    unsigned int aheadIDs[MAX_ZONES_PER_QUERY];
    unsigned int aheadCount = 0;
    float const angleX = 1.2217305f;
    float const angleY = 0.9671219f;
    pub::System::InZones(system->GetSystemID(), view, angleX, angleY, AHEAD_VIEW_DEPTH, aheadIDs,
                         MAX_ZONES_PER_QUERY, aheadCount);
    for (unsigned int index = 0; index < aheadCount; ++index)
    {
        bool seen = false;
        for (int other = 0; other < (int)atShipCount; ++other)
        {
            if (atShipIDs[other] == aheadIDs[index])
            {
                seen = true;
                break;
            }
        }
        for (int other = 0; !seen && other < (int)nearCount; ++other)
        {
            if (nearIDs[other] == aheadIDs[index])
                seen = true;
        }
        if (seen)
            continue;
        SystemZone* zone = system->FindZone(aheadIDs[index]);
        if (zone == nullptr)
            continue;
        if (!(pub::Zone::GetDistance(aheadIDs[index], *position) <= AHEAD_ZONE_DISTANCE))
            continue;
        if (zone->Unpopulated || !zone->Population.PopulationAdditive)
            continue;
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

// Retail: 0x06eeaee0
Vector __cdecl SubtractVectors(Vector const& a, Vector const& b)
{
    Vector result;
    result.z = a.z - b.z;
    result.y = a.y - b.y;
    result.x = a.x - b.x;
    return result;
}

// An estimate from one Newton step.
// Retail: 0x06f5aeb0
double __cdecl FastReciprocalSqrt(float value)
{
    int const bits = 0x5f3759df - (BitCast<int>(value) >> 1);
    float const guess = BitCast<float>(bits);
    double const step = 1.5f - (double)guess * guess * value * 0.5f;
    return step * guess;
}

bool __cdecl SpacePopPositionIsExcluded(unsigned int systemID, Vector const* position)
{
    std::vector<SpacePopExclusionSphere> const spheres = SpacePopSpheresOfSystem(systemID);
    Vector point = *position;
    for (size_t index = 0; index < spheres.size(); ++index)
    {
        SpacePopExclusionSphere const* sphere = &spheres[index];
        Vector center = {sphere->x, sphere->y, sphere->z};
        Vector const delta = SubtractVectors(center, point);
        float const square = (float)(
            ((double)delta.z * delta.z + (double)delta.y * delta.y) +
            (double)delta.x * delta.x);
        double const length = FastReciprocalSqrt(square) * square;
        if (length < (double)sphere->Radius)
            return true;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    bool SphereMatches(SpacePopExclusionSphere const& sphere, unsigned int systemID, float x,
                       float y, float z, float radius)
    {
        if (sphere.SystemID != systemID)
            return false;
        double const deltaX = (double)sphere.x - (double)x;
        if (!(deltaX * deltaX <= (double)SPHERE_POSITION_TOLERANCE_SQUARED))
            return false;
        double const deltaY = (double)sphere.y - (double)y;
        if (!(deltaY * deltaY <= (double)SPHERE_POSITION_TOLERANCE_SQUARED))
            return false;
        double const deltaZ = (double)sphere.z - (double)z;
        if (!(deltaZ * deltaZ <= (double)SPHERE_POSITION_TOLERANCE_SQUARED))
            return false;
        double const deltaRadius = (double)sphere.Radius - (double)radius;
        return deltaRadius < SPHERE_RADIUS_TOLERANCE && deltaRadius > -SPHERE_RADIUS_TOLERANCE;
    }
} // namespace

std::vector<SpacePopExclusionSphere> SpacePopSpheresOfSystem(unsigned int systemID)
{
    std::vector<SpacePopExclusionSphere> spheres;
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        SpacePopExclusionSphere const& sphere = g_SpacePopExclusionSpheres[index];
        if (sphere.SystemID == EXCLUSION_SPHERE_ALL_SYSTEMS || sphere.SystemID == systemID)
            spheres.push_back(sphere);
    }
    return spheres;
}

// Retail: 0x06f5a840
void __cdecl SpacePopAddExclusionSphere(unsigned int systemID, float x, float y, float z,
                                        float radius)
{
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        if (SphereMatches(g_SpacePopExclusionSpheres[index], systemID, x, y, z, radius))
            return;
    }

    SpacePopExclusionSphere sphere = { x, y, z, radius, systemID };
    g_SpacePopExclusionSpheres.push_back(sphere);
}

// Retail: 0x06f5aaf0
void __cdecl SpacePopRemoveExclusionSphere(unsigned int systemID, float x, float y, float z,
                                           float radius)
{
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        if (!SphereMatches(g_SpacePopExclusionSpheres[index], systemID, x, y, z, radius))
            continue;
        g_SpacePopExclusionSpheres.erase(g_SpacePopExclusionSpheres.begin() + index);
        return;
    }
}

// Retail: 0x06f5abc0
void __cdecl SpacePopClearExclusionSpheres()
{
    g_SpacePopExclusionSpheres.clear();
}

IDLL* CreateSpacePop(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CSpacePop(&controllerID);
}
