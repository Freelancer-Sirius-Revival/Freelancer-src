// The SpacePop controller (the population of the zones around each player), with the
// population flags and the exclusion spheres. See SpacePop.h.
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

// Variables local to this file.
namespace
{
    unsigned int const MAX_ZONES_PER_QUERY = 20;
    unsigned int const MAX_SHIPS_PER_QUERY = 64;

    unsigned char s_SpacePopPopulationEnabled = 1;
    unsigned char s_SpacePopEncounterEnabled = 1;
    unsigned char s_SpacePopHostileClamp = 1;
    unsigned char s_SpacePopSolarDetection = 1;

    // The heartbeat interval of the SpacePop controller.
    float s_SpacePopHeartbeatInterval = 3.0f;
    // The reach from the population point within which population_additive zones are near
    // zones (CollectSpacePopZones).
    float s_NearZoneDistance = 2000.0f;
    // How far past a lane's end ring PopulateAtLaneEnd populates.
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
                            "Distance past a trade lane's end ring of the point that is "
                            "populated when a player enters the lane."),
    };

    DecompExtended::Registration s_SpacePopKeysRegistration(SPACE_POP_KEYS);

    // An exclusion sphere applies only in its system ([Fixes] population_sphere_per_system);
    // off, at its coordinates in every system.
    bool s_FixPopulationSpherePerSystem = true;

    const DecompExtended::Key POP_SPHERE_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "population_sphere_per_system",
                             &s_FixPopulationSpherePerSystem, true, DecompExtended::SIDE_SERVER,
                             "The original keeps random NPC traffic out of a 10 km sphere around "
                             "a random mission's targets at those coordinates in every system. "
                             "On, the sphere applies only in the mission's system: in "
                             "multiplayer, players in other systems near the same coordinates "
                             "get traffic again. Story missions' spheres apply everywhere "
                             "either way."),
    };

    DecompExtended::Registration s_PopSphereFixKeysRegistration(POP_SPHERE_FIX_KEYS);
} // namespace

unsigned int g_SpacePopControllerID = 0;

unsigned char g_SpacePopAttackClamp = 0;

// Retail: 0x06f63a80
SpawnRequest::SpawnRequest(bool inArrival, unsigned int inZoneList, unsigned int inControllerID,
                             CContentPlayerShip* inPlayerShip,
                             SpaceObjPlacement const& inPlacement, Vector const& inVelocity,
                             std::vector<SpacePopExclusionSphere> const* inExclusionSpheres)
    : Arrival(inArrival)
    , ZoneList(inZoneList)
    , ControllerID(inControllerID)
    , PlayerShip(inPlayerShip)
    , Placement(inPlacement)
    , Velocity(inVelocity)
{
    ExclusionSpheres = *inExclusionSpheres;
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
    Transform placementXform;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            placementXform.rotation.e[row][column] = Orientation.e[row][column];
    }
    placementXform.translation = Position;
    Vector source = *point;
    Vector result;
    ContentMathEngine()->TransformXform(result, placementXform, source);
    Vector out = result;
    return out;
}

// Types and helpers local to this file.
namespace
{
    // The hostile attitude -0.6f plus 0.01 in double, rounded to float: -0.59f.
    float const SPACE_POP_ATTITUDE_FLOOR =
        (float)((double)(-0.6f) + 0.01);

    // Retail: 0x06f5bb10
    float GetSpacePopAheadStep()
    {
        return 2500.0f;
    }

    // Each zone's share of the population. Weight = max density /
    // repop_time * the average repop_time (all float stores); the share is the weight over
    // the sum of weights (0 when the sum is 0). atShip zones count with their density,
    // nearObject zones with density * 0.6 truncated.
    // Retail: 0x06f5bb40
    void ComputeZoneShares(std::vector<SystemZone*> const* atShip,
                           std::vector<SystemZone*> const* nearObject,
                           std::vector<float>* outAtShipShares,
                           std::vector<float>* outNearShares)
    {
        float repopSum = 0.0f;
        unsigned int maxDensity = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            repopSum = (*it)->Population.RepopTime + repopSum;
            unsigned int const density = (*it)->Population.GetDensity();
            if (density > maxDensity)
                maxDensity = density;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            repopSum = (*it)->Population.RepopTime + repopSum;
            unsigned int const density = (unsigned int)(__int64)(
                (double)(*it)->Population.GetDensity() * (double)0.6f);
            if (density > maxDensity)
                maxDensity = density;
        }

        // The average repop time (0 without zones).
        unsigned int const count = (unsigned int)(atShip->size() + nearObject->size());
        float average = 0.0f;
        if (count != 0)
            average = (float)((double)repopSum / (double)count);

        std::vector<float> weights;
        weights.reserve(count);
        float weightSum = 0.0f;
        float const maxDensityF = (float)(double)maxDensity;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            float const weight = (float)((double)maxDensityF /
                (double)(*it)->Population.RepopTime * (double)average);
            weights.push_back(weight);
            weightSum = weight + weightSum;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            float const weight = (float)((double)maxDensityF /
                (double)(*it)->Population.RepopTime * (double)average);
            weights.insert(weights.end(), 1, weight);
            weightSum = weight + weightSum;
        }

        // The shares go to outAtShipShares until the atShip zones run out.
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

    // The SpacePop controller that CreateInstance("SpacePop") makes.
    class CSpacePop : public IDLL
    {
    public:
        explicit CSpacePop(unsigned int const* controllerID);
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // The arrival population around position.
        void PopulateAround(CSystemInfo* system, CContentPlayerShip* ship, Vector const* position);
        // PopulateAround s_LaneEndPopulateDistance beyond the lane ring *ringIndex (away
        // from its neighbour ring).
        void PopulateAtLaneEnd(CSystemInfo* system, TradeLane* lane, int const* ringIndex,
                               CContentPlayerShip* ship);
        // The heartbeat population around every player ship.
        void PopulatePlayers();
        // One encounter at most, from the first zone list that
        // yields one.
        void PopulateZones(CSystemInfo* system, CContentPlayerShip* ship,
                           SpaceObjPlacement const* placement, Vector const* velocity,
                           std::vector<SystemZone*> const* atShip,
                           std::vector<SystemZone*> const* nearObject,
                           std::vector<SystemZone*> const* ahead);
        // Fills the zones up to their share of the density budget.
        void PopulateArrival(CSystemInfo* system, CContentPlayerShip* ship,
                             SpaceObjPlacement const* placement,
                             std::vector<SystemZone*> const* atShip,
                             std::vector<SystemZone*> const* nearObject);

        // The original has a dword here that nothing writes or reads.
    };

    // Retail: 0x06f5a550
    CSpacePop::CSpacePop(unsigned int const* controllerID)
    {
        g_SpacePopControllerID = *controllerID;
        pub::Controller::SetHeartbeatInterval(g_SpacePopControllerID, s_SpacePopHeartbeatInterval);
    }

    // Populate an arrival point without the forward zones used on a heartbeat.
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

    // Populate beyond the exit ring in the direction away from its neighbour.
    // Retail: 0x06f5aee0
    void CSpacePop::PopulateAtLaneEnd(CSystemInfo* system, TradeLane* lane, int const* ringIndex,
                                      CContentPlayerShip* ship)
    {
        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(lane->Rings[*ringIndex].ObjectID, ringPosition, ringOrientation);
        // The neighbour ring -- the second for ring 0, else the previous one.
        unsigned int const otherID = *ringIndex == 0 ? lane->Rings[1].ObjectID
                                                     : lane->Rings[*ringIndex - 1].ObjectID;
        Vector otherPosition;
        Matrix otherOrientation;
        pub::SpaceObj::GetLocation(otherID, otherPosition, otherOrientation);

        // ringPosition + (ringPosition - otherPosition) / |.| * s_LaneEndPopulateDistance. dz is
        // stored as a float and squared as dz * float(dz); the x and y components are stored
        // after scaling, z is added unrounded.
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

    // Skip ships travelling in lanes. Only single player considers zones ahead of the ship.
    // Retail: 0x06f5b4e0
    void CSpacePop::PopulatePlayers()
    {
        // The player states in key order.
        std::map<unsigned int, std::unique_ptr<CContentPlayerState>>& states = GetContentPlayerStates();
        for (std::map<unsigned int, std::unique_ptr<CContentPlayerState>>::iterator it = states.begin();
             it != states.end(); ++it)
        {
            CContentPlayerState* state = it->second.get();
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
            // In multiplayer the zones ahead are dropped.
            if (!pub::SinglePlayer())
                ahead.clear();
            PopulateZones(system, ship, &placement, &linear, &atShip, &nearObject, &ahead);
        }
    }

    // Try the zones at the ship, nearby, then ahead. Stop after the first successful spawn.
    // Retail: 0x06f5b690
    void CSpacePop::PopulateZones(CSystemInfo* system, CContentPlayerShip* ship,
                                  SpaceObjPlacement const* placement, Vector const* velocity,
                                  std::vector<SystemZone*> const* atShip,
                                  std::vector<SystemZone*> const* nearObject,
                                  std::vector<SystemZone*> const* ahead)
    {
        // The largest density of the zones at the ship; a near zone takes over with its own
        // density when the maximum is below 0.6 of it (compared in floating point).
        unsigned int maxDensity = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            unsigned int const density = (*it)->Population.GetDensity();
            if (density > maxDensity)
                maxDensity = density;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            unsigned int const density = (*it)->Population.GetDensity();
            if (!((double)maxDensity >=
                  (double)density * (double)0.6f))
                maxDensity = density;
        }
        float const time = (float)GetContentGameTime();

        // The position must be outside every exclusion sphere of the system.
        std::vector<SpacePopExclusionSphere> const spheres =
            SpacePopSpheresOfSystem(system->GetSystemID());
        bool const all = true;
        bool const inside = false;
        if (!TestExclusionSpheres(&placement->Position, &spheres, &all, &inside))
            return;

        int spawned = 0;
        // The zones at the ship.
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin();
             it != atShip->end() && spawned == 0; ++it)
        {
            SpawnRequest request(false, SPAWN_ZONES_AT_SHIP, g_SpacePopControllerID, ship, *placement, *velocity,
                                  &spheres);
            float const scale = 1.0f;
            unsigned int const limit = maxDensity;
            spawned = (*it)->Population.Populate(&request, &time, &scale, &limit);
        }
        // The near zones.
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin();
             it != nearObject->end() && spawned == 0; ++it)
        {
            SpawnRequest request(false, SPAWN_ZONES_ADDITIVE, g_SpacePopControllerID, ship, *placement, *velocity,
                                  &spheres);
            float const scale = 1.0f;
            unsigned int const limit = maxDensity;
            spawned = (*it)->Population.Populate(&request, &time, &scale, &limit);
        }
        // The zones ahead, with a request 5000 ahead of the ship (identity orientation, no
        // velocity) and a third of each zone's own density.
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
                (double)(*it)->Population.GetDensity() * (double)0.33f);
            float const scale = 1.0f;
            spawned = (*it)->Population.Populate(&request, &time, &scale, &limit);
        }
    }

    // Divide the arrival budget among zones. Each attempt refreshes the player's hostile
    // contacts, even when it creates no ships.
    // Retail: 0x06f5beb0
    void CSpacePop::PopulateArrival(CSystemInfo* system, CContentPlayerShip* ship,
                                    SpaceObjPlacement const* placement,
                                    std::vector<SystemZone*> const* atShip,
                                    std::vector<SystemZone*> const* nearObject)
    {
        // The density budget -- the largest density at the ship or 0.6 * density (truncated)
        // of a near zone.
        unsigned int maxDensity = 0;
        for (std::vector<SystemZone*>::const_iterator it = atShip->begin(); it != atShip->end(); ++it)
        {
            unsigned int const density = (*it)->Population.GetDensity();
            if (density > maxDensity)
                maxDensity = density;
        }
        for (std::vector<SystemZone*>::const_iterator it = nearObject->begin(); it != nearObject->end(); ++it)
        {
            unsigned int const density = (unsigned int)(__int64)(
                (double)(*it)->Population.GetDensity() * (double)0.6f);
            if (density > maxDensity)
                maxDensity = density;
        }
        int budget = (int)maxDensity;
        // In multiplayer the NPC ships already within 9200 count against it.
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
            // The zones at the ship, then the near zones: each zone gets budget * its share
            // (-1 for a zero share), at least 1, filled by PopulateUpTo until a call creates
            // nothing or the count reaches it.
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

    // Heartbeats add traffic gradually. Launch and jump events fill the arrival area at once.
    // Entering a lane populates its far end before the player reaches it.
    void CSpacePop::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        using pub::Controller::Message;
        switch (messageID)
        {
        case Message::HEARTBEAT:
            if (s_SpacePopPopulationEnabled != 0)
                PopulatePlayers();
            break;
        case Message::SYSTEM_ENTER:
        {
            // The player state is not null-tested.
            if (s_SpacePopPopulationEnabled == 0)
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
            // Player launch; neither the state nor its ship is null-tested.
            if (s_SpacePopPopulationEnabled == 0)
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
            CSystemInfo* system = FindSystemInfo(&entered->SystemID);         // not null-tested
            if (system->FindShip(entered->ShipID) == nullptr)
                break;
            TradeLane* lane;
            system->FindTradeLaneByRing(&entered->EntranceRingID, &lane);
            // The original reads the lane without a test; here a ring that has no lane is
            // skipped.
            if (lane == nullptr)
                break;
            // The indices of both rings (the loop stops once both are known); -1 when a ring
            // is not on the lane.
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
            if (s_SpacePopPopulationEnabled == 0)
                break;
            CContentPlayerState* state = FindContentPlayerStateByShip(&entered->ShipID);
            if (state == nullptr)
                break;
            CContentPlayerShip* ship = state->GetShipObject();
            // The indices compare unsigned (-1 is largest).
            if ((unsigned int)entryIndex < (unsigned int)exitIndex)
            {
                if (s_SpacePopEncounterEnabled != 0)
                {
                    int const direction = 1;
                    system->SpawnTradeLaneAttack(ship, &direction, entryIndex, &lane);
                }
                int const lastRing = (int)lane->Rings.size() - 1;
                PopulateAtLaneEnd(system, lane, &lastRing, ship);
            }
            else
            {
                if (s_SpacePopEncounterEnabled != 0)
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

// Raise mutual attitudes between SpacePop and other ships when the attack clamp applies
// or the player is in a mission area.
// Retail: 0x06f5a5d0
void __cdecl SpacePopClampBlockAttitudes(CContentPlayerShip* playerShip,
                                         CContentNpcShipParams const* params)
{
    // Without the attack clamp only for a player in a random mission's area.
    if (g_SpacePopAttackClamp == 0)
    {
        unsigned int const shipID = playerShip->SpaceObjID;
        CContentPlayerState* state = FindContentPlayerStateByShip(&shipID);   // not null-tested
        if ((state->GetFlags() & PLAYER_FLAG_MISSION_AREA) == 0)
            return;
    }

    // Scan up to MAX_SHIPS_PER_QUERY ships with no distance limit.
    unsigned int const systemID = playerShip->GetSystem()->GetSystemID();
    unsigned int objects[MAX_SHIPS_PER_QUERY];
    unsigned int objectCount = 0;
    Vector origin = {0.0f, 0.0f, 0.0f};
    pub::System::ScanObjects(systemID, objects, MAX_SHIPS_PER_QUERY, origin, -1.0f,
                             OBJ_SHIP_MASK, objectCount);
    int const blockRep = params->ReputationHandle->GetReputation();

    for (unsigned int index = 0; index < objectCount; ++index)
    {
        // An NPC ship of the other side (SpacePop vs not), or -- for a SpacePop block -- a
        // player ship.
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

        // Both attitudes raised to at least SPACE_POP_ATTITUDE_FLOOR.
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

// Collect zones in order of priority. A zero density at the ship blocks the entire pass.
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

    // The zones within 10 of the position. Zones with a patrol path are
    // taken; of the others only the one with the smallest radius (0 for a trade lane zone)
    // survives -- the ids of the rest are zeroed so the later lists do not skip them.
    unsigned int atShipIDs[MAX_ZONES_PER_QUERY];
    unsigned int atShipCount = 0;
    pub::System::InZones(system->GetSystemID(), *position, 10.0f, atShipIDs,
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
    // The smallest zone goes to a random place of the list.
    if (best != -1)
    {
        SystemZone* bestZone = system->FindZone(atShipIDs[best]);
        int const count = (int)outAtShip->size();
        int const slot = RandomIndex(count + 1);
        outAtShip->insert(outAtShip->begin() + slot, 1, bestZone);
    }

    // A zone at the ship with density 0 blocks the population.
    *outBlocked = false;
    for (std::vector<SystemZone*>::iterator it = outAtShip->begin(); it != outAtShip->end(); ++it)
    {
        if ((*it)->Population.GetDensity() == 0)
        {
            *outBlocked = true;
            return;
        }
    }

    // The population_additive zones within s_NearZoneDistance that were not seen above.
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

    // The population_additive zones of the view frustum (70 x 55.4 degrees, 4000 deep) whose
    // surface is within 4000, not seen in either list above.
    Transform view;
    view.rotation = placement->Orientation;
    view.translation = placement->Position;
    unsigned int aheadIDs[MAX_ZONES_PER_QUERY];
    unsigned int aheadCount = 0;
    float const angleX = 1.2217305f;
    float const angleY = 0.9671219f;
    pub::System::InZones(system->GetSystemID(), view, angleX, angleY, 4000.0f, aheadIDs,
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
        // Skipped when farther than 4000 (or NaN).
        if (!(pub::Zone::GetDistance(aheadIDs[index], *position) <= 4000.0f))
            continue;
        if (zone->Unpopulated || !zone->Population.PopulationAdditive)
            continue;
        outAhead->push_back(zone);
    }
}

// Retail: 0x06f5a7a0
unsigned char __cdecl SpacePopGetHostileClamp()
{
    return s_SpacePopHostileClamp;
}

// The byte as passed.
// Retail: 0x06f5a7b0
void __cdecl SpacePopSetHostileClamp(unsigned char enabledByte)
{
    s_SpacePopHostileClamp = enabledByte;
}

// Stored only in single player.
// Retail: 0x06f5a7c0
void __cdecl SpacePopSetSolarDetection(unsigned char enabledByte)
{
    if (pub::SinglePlayer())
        s_SpacePopSolarDetection = enabledByte;
}

// The stored byte in single player, else 1.
// Retail: 0x06f5a7e0
unsigned char __cdecl SpacePopGetSolarDetection()
{
    if (!pub::SinglePlayer())
        return 1;
    return s_SpacePopSolarDetection;
}

// Retail: 0x06f5a800
void __cdecl SpacePopSetPopulationEnabled(unsigned char enabledByte)
{
    // Stores the argument byte without normalizing it.
    s_SpacePopPopulationEnabled = enabledByte;
}

// Retail: 0x06f5a810
unsigned char __cdecl SpacePopGetPopulationEnabled()
{
    return s_SpacePopPopulationEnabled;
}

// Retail: 0x06f5a820
void __cdecl SpacePopSetEncounterEnabled(unsigned char enabledByte)
{
    // Stores the argument byte without normalizing it.
    s_SpacePopEncounterEnabled = enabledByte;
}

// Retail: 0x06f5a830
unsigned char __cdecl SpacePopGetEncounterEnabled()
{
    return s_SpacePopEncounterEnabled;
}

void __cdecl SpacePopSetAttackClamp(unsigned char enabledByte)
{
    g_SpacePopAttackClamp = enabledByte;
}

// Each component stored as a float, z first.
// Retail: 0x06eeaee0
Vector __cdecl SubtractVectors(Vector const& a, Vector const& b)
{
    Vector result;
    result.z = a.z - b.z;
    result.y = a.y - b.y;
    result.x = a.x - b.x;
    return result;
}

// The fast inverse square root with one Newton step; returned unrounded in x87 precision, so
// double here.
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
    // Used by PopulateAround before any transform construction or encounter selection.
    std::vector<SpacePopExclusionSphere> const spheres = SpacePopSpheresOfSystem(systemID);
    Vector point = *position;
    for (size_t index = 0; index < spheres.size(); ++index)
    {
        SpacePopExclusionSphere const* sphere = &spheres[index];
        Vector center = {sphere->x, sphere->y, sphere->z};
        Vector const delta = SubtractVectors(center, point);
        // (z*z + y*y) + x*x, stored as float.
        float const square = (float)(
            ((double)delta.z * delta.z + (double)delta.y * delta.y) +
            (double)delta.x * delta.x);
        double const length = FastReciprocalSqrt(square) * square;
        // Only less excludes; equal and unordered go on to the next sphere.
        if (length < (double)sphere->Radius)
            return true;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    // The record test of SpacePopAddExclusionSphere and SpacePopRemoveExclusionSphere: each
    // coordinate within 0.01, then the radius within 1. With s_FixPopulationSpherePerSystem
    // the system has to match as well.
    bool SphereMatches(SpacePopExclusionSphere const& sphere, unsigned int systemID, float x,
                       float y, float z, float radius)
    {
        if (s_FixPopulationSpherePerSystem && sphere.SystemID != systemID)
            return false;
        double const deltaX = (double)sphere.x - (double)x;
        if (!(deltaX * deltaX <= (double)0.0001f))
            return false;
        double const deltaY = (double)sphere.y - (double)y;
        if (!(deltaY * deltaY <= (double)0.0001f))
            return false;
        double const deltaZ = (double)sphere.z - (double)z;
        if (!(deltaZ * deltaZ <= (double)0.0001f))
            return false;
        double const deltaRadius = (double)sphere.Radius - (double)radius;
        return deltaRadius < 1.0 && deltaRadius > -1.0;
    }
} // namespace

std::vector<SpacePopExclusionSphere> SpacePopSpheresOfSystem(unsigned int systemID)
{
    if (!s_FixPopulationSpherePerSystem)
        return g_SpacePopExclusionSpheres;
    std::vector<SpacePopExclusionSphere> spheres;
    for (size_t index = 0; index < g_SpacePopExclusionSpheres.size(); ++index)
    {
        SpacePopExclusionSphere const& sphere = g_SpacePopExclusionSpheres[index];
        if (sphere.SystemID == 0 || sphere.SystemID == systemID)
            spheres.push_back(sphere);
    }
    return spheres;
}

// Retail: 0x06f5a840
void __cdecl SpacePopAddExclusionSphere(unsigned int systemID, float x, float y, float z,
                                        float radius)
{
    // A matching sphere is kept and no second one is added.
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
    // Erase only the first matching record, shifting later
    // records one position left while keeping the allocation.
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
    // Keeps the backing allocation for reuse.
    g_SpacePopExclusionSpheres.clear();
}

IDLL* CreateSpacePop(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CSpacePop(&controllerID);
}
