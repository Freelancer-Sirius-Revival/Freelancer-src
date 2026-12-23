// The placement of an encounter: where the ships of a new formation appear, and where the guide
// of their leader sends them.
//
// Retail: Content.dll.

#include "SpawnPlacement.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/IDLists.h"
#include "Core/StaticIDs.h"
#include "Core/RandomIndex.h"
#include "DockQueues.h"
#include "Guides/Guides.h"
#include "Missions/MissionObjList.h"
#include "NPCs/ContentNpcShip.h"
#include "Encounters/EncounterParameters.h"
#include "Encounters/PatrolPath.h"
#include "SpacePop.h"
#include "SpacePaths.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Common/CmnMisc.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"
#include "Math/VectorX87.h"
#include "DACOM/DACOM.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <set>
#include <utility>

// Helpers local to this file.
namespace
{
    unsigned int const NO_OBJECT_ID = 0;
    unsigned int const ANY_OBJECT_TYPE = 0xffffffff;
    // Metres. Ships leave the lane at a ring farther than this from the player.
    int s_TradeLaneEntryDistance = 5000;
    // Metres. Arriving ships appear this far from the player, but never nearer than the
    // minimum.
    double s_ArrivalRadiusMin = 100.0;
    double s_ArrivalRadiusMax = 1875.0;
    double s_ArrivalRadiusSpan = 1775.0;
    // Metres. Other ships appear about this far from the player, but not nearer.
    double s_SpawnRadius = 2500.0;
    // No ships appear this near to another player.
    float s_OtherPlayerExclusionRadius = 2500.0f;
    float s_PatrolPathStep = 200.0f;
    // No patrol appears this near to the player, unless he arrives.
    float s_PatrolPathMinDistance = 2500.0f;
    // Metres in front of the ring.
    float s_TradeLaneArrivalOffset = 3750.0f;
    // Cruising ships appear within half the band height of the level they look from, and fly to
    // a point within the radius.
    float s_CruiseBandHeight = 500.0f;
    float s_CruiseDestinationRadius = 2000.0f;
    bool s_SpawnHeightBand = true;
    // Else around the spawn point.
    bool s_DestinationAroundLookFrom = true;

    void UpdateArrivalRadiusSpan()
    {
        s_ArrivalRadiusSpan = s_ArrivalRadiusMax - s_ArrivalRadiusMin;
        if (s_ArrivalRadiusSpan < 0.0)
            s_ArrivalRadiusSpan = 0.0;
    }

    const DecompExtended::Key NPC_SPAWN_KEYS[] = {
        DecompExtended::Double("NpcSpawn", "arrival_radius_min", &s_ArrivalRadiusMin, 100.0,
                             DecompExtended::SIDE_SERVER, "m",
                             "Nearest distance from the player at which an arriving cruise "
                             "formation appears; also the sphere around the player that no "
                             "arrival may enter.")
            .AtLeast(0.0),
        DecompExtended::Double("NpcSpawn", "arrival_radius_max", &s_ArrivalRadiusMax, 1875.0,
                             DecompExtended::SIDE_SERVER, "m",
                             "Farthest distance from the player at which an arriving cruise "
                             "formation appears; below arrival_radius_min it counts as equal.")
            .AtLeast(0.0),
        DecompExtended::Double("NpcSpawn", "spawn_radius", &s_SpawnRadius, 2500.0,
                             DecompExtended::SIDE_SERVER, "m",
                             "Distance from the player (plus up to 50 m) at which cruising and "
                             "buzzing formations appear; also the sphere around the player they "
                             "may not appear in.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "other_player_exclusion_radius",
                            &s_OtherPlayerExclusionRadius, 2500.0f, DecompExtended::SIDE_SERVER,
                            "m",
                            "Distance from every other player's ship within which cruising, "
                            "buzzing and launching formations do not appear.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "patrol_path_step", &s_PatrolPathStep, 200.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Distance between the 15 positions checked along "
                            "a patrol path when placing a patrol_path leader.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "patrol_path_min_distance", &s_PatrolPathMinDistance,
                            2500.0f, DecompExtended::SIDE_SERVER, "m",
                            "Nearest distance from the player at which a patrol_path leader that "
                            "is not arriving appears on its path; keep it below 14 times "
                            "patrol_path_step.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "tradelane_arrival_offset", &s_TradeLaneArrivalOffset,
                            3750.0f, DecompExtended::SIDE_SERVER, "m",
                            "Distance along the lane from the first ring to the formation spawn "
                            "point. Formations in zones ahead of the player start at the ring."),
        DecompExtended::Int("NpcSpawn", "tradelane_entry_min_distance", &s_TradeLaneEntryDistance,
                          5000, DecompExtended::SIDE_SERVER, "m",
                          "Minimum distance from the spawn point "
                          "to the entry ring for an arriving "
                          "formation. The game skips closer rings.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "cruise_band_height", &s_CruiseBandHeight, 500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Height of the band around the player's height in which cruising "
                            "formations appear, and of the cylinder their destination lies in.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "cruise_destination_radius", &s_CruiseDestinationRadius,
                            2000.0f, DecompExtended::SIDE_SERVER, "m",
                            "Maximum horizontal distance from the player to the "
                            "destination of a newly spawned cruise formation.")
            .AtLeast(0.0),
        DecompExtended::Bool("NpcSpawn", "spawn_height_band", &s_SpawnHeightBand, true,
                           DecompExtended::SIDE_SERVER,
                           "Cruising and buzzing formations appear only within a height band "
                           "around the player; false lets them appear anywhere on their "
                           "sphere."),
        DecompExtended::Bool("NpcSpawn", "destination_near_player", &s_DestinationAroundLookFrom,
                           true, DecompExtended::SIDE_SERVER,
                           "Cruising and buzzing formations fly to a point near the player; "
                           "false makes them fly to a point near where they appear."),
    };

    DecompExtended::Registration s_NpcSpawnKeysRegistration(NPC_SPAWN_KEYS,
                                                           UpdateArrivalRadiusSpan);
    // 300 m, squared, added to the squared radius of a ship.
    float const OBJECT_CLEARANCE_SQ = 90000.0f;
    // For each axis.
    float const SEGMENT_END_TOLERANCE_SQ = 0.01f;
    // 3500 m, squared.
    float const DOCK_LAUNCH_DISTANCE_SQ = 12250000.0f;
    float const RAND_SCALE = 1.0f / 32768.0f;
    constexpr float OBJECT_SCAN_RADIUS = 300.0f;
    // No ship or solar may be this near to a spawn point or a destination. Tested only while
    // the solar detection is on.
    constexpr float SPAWN_POINT_SCAN_RADIUS = 200.0f;
    constexpr float NO_ZONE_DISTANCE_LIMIT = -1.0f;
    // ClassifyPoint gives at most this for a point in the zone or on its surface.
    constexpr double ZONE_CLASSIFY_INSIDE = 1.0;
    constexpr int SEGMENT_STEP_COUNT = 15;
    constexpr int DESTINATION_DRAW_LIMIT = 3;
    constexpr double SPAWN_RADIUS_JITTER = 50.0;
    constexpr float TARGET_SEARCH_RANGE = 20000.0f;
    constexpr double NEAR_TARGET_CHANCE = 0.5;
    // Together these find a dock target anywhere in the system.
    Vector const ANYWHERE = {0.0f, 0.0f, 0.0f};
    constexpr float NO_RANGE_LIMIT = -1.0f;

    std::set<unsigned int> s_ReportedPathlessZones;

    // Logs each zone once.
    void LogPathlessPatrolZone(CSystemInfo* system, SystemZone const* zone, char const* problem)
    {
        if (!s_ReportedPathlessZones.insert(zone->ZoneID).second)
            return;
        char systemName[0x40] = "";
        unsigned int const systemID = system->GetSystemID();
        pub::GetSystemNickname(systemName, sizeof(systemName), systemID);
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: System %s: zone 0x%08x has a patrol_path encounter but %s; "
                "its formations are not placed on a path\n",
                __FILE__, __LINE__, systemName, zone->ZoneID, problem);
    }

    Vector Subtract(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // Retail: 0x06f0bb80
    Vector Add(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x + b.x;
        out.y = a.y + b.y;
        out.z = a.z + b.z;
        return out;
    }

    // Retail: 0x06f60760
    Vector Scale(Vector const& v, float factor)
    {
        Vector out;
        out.x = factor * v.x;
        out.y = factor * v.y;
        out.z = factor * v.z;
        return out;
    }

    void AddOtherPlayerSpheres(CSystemInfo* system, SpawnRequest const* request,
                               std::vector<SpacePopExclusionSphere>* spheres)
    {
        std::vector<CContentPlayerState*>* players = system->GetPlayers();
        for (CContentPlayerState* player : *players)
        {
            CContentPlayerShip* ship = player->GetShipObject();
            if (ship == nullptr || ship->SpaceObjID == request->PlayerShip->SpaceObjID)
                continue;
            Vector position;
            ship->GetPosition(&position);
            SpacePopExclusionSphere const sphere = {position.x, position.y, position.z,
                                                    s_OtherPlayerExclusionRadius};
            spheres->push_back(sphere);
        }
    }

    // The list holds a reference of its own.
    void AddLeaderDirective(ContentNpcShipParams* leader, CObjListDirective* directive)
    {
        leader->Directives.Items.push_front(directive);
        directive->AddRef();
    }

    // Keeps 300 m from the centre of every ship and more from large ones.
    // Retail: 0x06f61350
    bool IsClearOfObjects(Vector const& position, CSystemInfo* system)
    {
        unsigned int const systemID = system->GetSystemID();
        unsigned int const MAX_SHIPS = 64;
        unsigned int ids[MAX_SHIPS];
        unsigned int count;
        pub::System::ScanObjects(systemID, ids, MAX_SHIPS, position, OBJECT_SCAN_RADIUS, OBJ_SHIP_MASK, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            float radius;
            Vector center;
            if (pub::SpaceObj::GetRadius(ids[index], radius, center) != 0)
                continue;
            float const radiusSq = radius * radius;
            double const dx = (double)position.x - center.x;
            double const dy = (double)position.y - center.y;
            double const dz = (double)position.z - center.z;
            double const distanceSq = (dz * dz + dx * dx) + dy * dy;
            if ((double)radiusSq + OBJECT_CLEARANCE_SQ > distanceSq)
                return false;
        }
        return true;
    }

    int const SPHERE_GRID_SIDE = 16;
    int const SPHERE_POINT_COUNT = SPHERE_GRID_SIDE * SPHERE_GRID_SIDE;
    // 11.25 and 22.5 degrees.
    constexpr float SPHERE_POLAR_STEP = PI_FLOAT / 16.0f;
    constexpr double SPHERE_AZIMUTH_STEP = PI_FLOAT / 8.0;

    // SPHERE_POINT_COUNT points on the sphere.
    // Retail: 0x06f61570
    void GetSpherePoints(Vector const& center, float radius, Vector* out)
    {
        static Vector directions[SPHERE_POINT_COUNT];
        static bool directionsBuilt = false;
        if (!directionsBuilt)
        {
            for (int polar = 0; polar < SPHERE_GRID_SIDE; ++polar)
            {
                double const polarAngle = polar * (double)SPHERE_POLAR_STEP;
                double const sinPolar = std::sin(polarAngle);
                float const cosPolar = (float)std::cos(polarAngle);
                for (int azimuth = 0; azimuth < SPHERE_GRID_SIDE; ++azimuth)
                {
                    double const azimuthAngle = azimuth * SPHERE_AZIMUTH_STEP;
                    Vector& direction = directions[azimuth * SPHERE_GRID_SIDE + polar];
                    direction = {(float)(std::cos(azimuthAngle) * sinPolar),
                                 (float)(std::sin(azimuthAngle) * sinPolar), cosPolar};
                }
            }
            directionsBuilt = true;
        }
        for (int index = 0; index < SPHERE_POINT_COUNT; ++index)
        {
            double const r = radius;
            float const y = (float)(r * directions[index].y);
            float const z = (float)(r * directions[index].z);
            out[index].x = (float)(r * directions[index].x + center.x);
            out[index].y = y + center.y;
            out[index].z = z + center.z;
        }
    }

    bool IsAtSegmentEnd(Vector const& point, Vector const& end)
    {
        double const dx = (double)point.x - end.x;
        double const dy = (double)point.y - end.y;
        double const dz = (double)point.z - end.z;
        return dx * dx <= SEGMENT_END_TOLERANCE_SQ && dy * dy <= SEGMENT_END_TOLERANCE_SQ &&
               dz * dz <= SEGMENT_END_TOLERANCE_SQ;
    }

    // zone can be null. No zone is farther than NO_ZONE_DISTANCE_LIMIT.
    bool IsNearZone(SystemZone const* zone, float maxDistance, Vector const& position)
    {
        if (zone == nullptr || maxDistance == NO_ZONE_DISTANCE_LIMIT)
            return true;
        return !(pub::Zone::GetDistance(zone->ZoneID, position) > maxDistance);
    }

    // Always true while the solar detection is off.
    bool HasNoObjectNear(Vector const& position, CSystemInfo* system)
    {
        if (!SpacePopGetSolarDetection())
            return true;
        constexpr unsigned int MAX_NEARBY_OBJECTS = 32;
        unsigned int const systemID = system->GetSystemID();
        unsigned int ids[MAX_NEARBY_OBJECTS];
        unsigned int count;
        pub::System::ScanObjects(systemID, ids, MAX_NEARBY_OBJECTS, position,
                                 SPAWN_POINT_SCAN_RADIUS,
                                 OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, count);
        return count == 0;
    }

    // Walks along the segment from the point nearest to position, in a random direction first
    // and then the other way. The point must be outside all spheres, near the zone, and have no
    // ship or solar near it.
    // *outTarget is the end the ships fly to, and *outDirection is 1 when that is segmentEnd.
    // Retail: 0x06f61800
    bool FindSegmentSpawnPoint(std::vector<SpacePopExclusionSphere> const& spheres,
                               SystemZone const* zone, float maxZoneDistance,
                               Vector const& position, Vector const& segmentStart,
                               Vector const& segmentEnd, Vector* outPosition, Vector* outTarget,
                               int* outDirection, CSystemInfo* system)
    {
        Vector closest;
        DistanceSquaredToSegment(position, segmentStart, segmentEnd, &closest);
        Vector const delta = Subtract(segmentEnd, segmentStart);
        double const invLength = 1.0 / std::sqrt(
            ((double)delta.x * delta.x + (double)delta.y * delta.y) +
            (double)delta.z * delta.z);
        Vector step;
        step.x = (float)(delta.x * invLength);
        step.y = (float)(delta.y * invLength);
        step.z = (float)(delta.z * invLength);

        Vector oppositeTarget;
        if (RandomIndex(2) != 0)
        {
            step = Scale(step, s_PatrolPathStep);
            *outDirection = -1;
            *outTarget = segmentStart;
            oppositeTarget = segmentEnd;
        }
        else
        {
            step = Scale(step, -s_PatrolPathStep);
            *outDirection = 1;
            *outTarget = segmentEnd;
            oppositeTarget = segmentStart;
        }

        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1)
            {
                *outTarget = oppositeTarget;
                step = Scale(step, -1.0f);
                *outDirection = -*outDirection;
            }
            for (int stepIndex = 0; stepIndex < SEGMENT_STEP_COUNT; ++stepIndex)
            {
                Vector offset;
                offset.x = (float)((double)step.x * stepIndex);
                offset.y = (float)((double)step.y * stepIndex);
                offset.z = (float)((double)step.z * stepIndex);
                *outPosition = Add(offset, closest);

                Vector onSegment;
                DistanceSquaredToSegment(*outPosition, segmentStart, segmentEnd, &onSegment);
                if (IsAtSegmentEnd(onSegment, segmentStart) || IsAtSegmentEnd(onSegment, segmentEnd))
                    break;

                if (TestExclusionSpheres(*outPosition, &spheres, true, false) &&
                    IsNearZone(zone, maxZoneDistance, *outPosition) &&
                    HasNoObjectNear(*outPosition, system) &&
                    IsClearOfObjects(*outPosition, system))
                    return true;
            }
        }
        return false;
    }

    // Draws a point near lookFrom, or near spawnPosition without destination_near_player, at
    // the height of spawnPosition. False when the limit is reached; the last draw does not count.
    bool DrawDestination(Vector const& spawnPosition, Vector const& lookFrom,
                         float cylinderRadius, float cylinderHeight, CSystemInfo* system,
                         Vector* out)
    {
        Vector const& around = s_DestinationAroundLookFrom ? lookFrom : spawnPosition;
        for (int draw = 0; draw <= DESTINATION_DRAW_LIMIT; ++draw)
        {
            Vector const offset = RandomInsideCylinder(cylinderRadius, cylinderHeight);
            out->x = around.x + offset.x;
            out->y = spawnPosition.y;
            out->z = around.z + offset.z;
            if (HasNoObjectNear(*out, system))
                return draw < DESTINATION_DRAW_LIMIT;
        }
        return false;
    }

    // Tries random points on the sphere. The point must be near the height of lookFrom, outside
    // all spheres and near the zone. *outDestination is a random point near lookFrom at the same
    // height, with a clear segment to the spawn point.
    // Retail: 0x06f61cb0
    bool FindSphereSpawnPoint(std::vector<SpacePopExclusionSphere> const& spheres,
                              SystemZone const* zone, float maxZoneDistance,
                              Vector const& center, float radius, Vector const& lookFrom,
                              float cylinderRadius, float cylinderHeight, Vector* outPosition,
                              Vector* outDestination, CSystemInfo* system)
    {
        Vector points[SPHERE_POINT_COUNT];
        GetSpherePoints(center, radius, points);
        std::vector<Vector> candidates;
        candidates.reserve(SPHERE_POINT_COUNT);
        double const halfHeight = cylinderHeight * 0.5;
        double const maxHeight = lookFrom.y + halfHeight;
        for (Vector const& point : points)
        {
            if (s_SpawnHeightBand && (point.y > maxHeight || lookFrom.y - halfHeight > point.y))
                continue;
            if (TestExclusionSpheres(point, &spheres, true, false))
                candidates.push_back(point);
        }

        while (!candidates.empty())
        {
            double const scaled = std::floor(
                (double)rand() * RAND_SCALE *
                    (double)(long long)(candidates.size() - 1) +
                0.5);
            size_t const pick = (size_t)(int)scaled;
            *outPosition = candidates[pick];
            candidates.erase(candidates.begin() + (std::ptrdiff_t)pick);
            if (!IsNearZone(zone, maxZoneDistance, *outPosition))
                continue;

            for (int attempt = 0; attempt < 2; ++attempt)
            {
                if (DrawDestination(*outPosition, lookFrom, cylinderRadius, cylinderHeight, system,
                                    outDestination) &&
                    IsSegmentClear(*outDestination, *outPosition, system) &&
                    IsClearOfObjects(*outPosition, system))
                    return true;
            }
        }
        return false;
    }

    // The first ring from index on that is farther than s_TradeLaneEntryDistance from
    // position and has a ring behind it. False when there is none.
    // Retail: 0x06f62950
    bool FindLaneEntryRings(std::vector<TradeLaneRing> const& rings, int index,
                            int direction, Vector const& position, int* outRing,
                            int* outPrevRing)
    {
        int const count = (int)rings.size();
        for (; index >= 0 && index < count; index += direction)
        {
            int const previous = index - direction;
            if (previous < 0 || previous >= count)
                continue;
            Vector const& ringPosition = rings[(size_t)index].Position;
            double const dx = (double)ringPosition.x - position.x;
            double const dy = (double)ringPosition.y - position.y;
            double const dz = (double)ringPosition.z - position.z;
            if ((double)s_TradeLaneEntryDistance < FastLength((dz * dz + dy * dy) + dx * dx))
            {
                *outRing = index;
                *outPrevRing = previous;
                return true;
            }
        }
        return false;
    }

    // The rings where the ships of the request enter the lane, looking from the ring nearest to
    // the player towards the far end of the lane. True when a player can see the end of the
    // lane they come from; for a player in the middle of the lane, or a request for other
    // zones, it is true when no player can see it.
    // Retail: 0x06f62ab0
    bool PickLaneEntry(CSystemInfo* system, std::vector<TradeLaneRing> const& rings,
                       SpawnRequest const* request, bool isInLaneZone, int* outRing,
                       int* outPrevRing)
    {
        Vector const& position = request->Placement.Position;
        int nearest = -1;
        float nearestDistanceSq = -1.0f;
        int index = 0;
        for (std::vector<TradeLaneRing>::const_iterator ring = rings.begin(); ring != rings.end();
             ++ring, ++index)
        {
            double const dx = (double)position.x - ring->Position.x;
            double const dy = (double)position.y - ring->Position.y;
            double const dz = (double)position.z - ring->Position.z;
            double const distanceSq = (dz * dz + dy * dy) + dx * dx;
            // The scan ends when the rings get farther away.
            if (nearestDistanceSq == -1.0f || (double)nearestDistanceSq > distanceSq)
            {
                nearest = index;
                nearestDistanceSq = (float)distanceSq;
            }
            else if ((double)nearestDistanceSq < distanceSq)
            {
                break;
            }
        }

        bool const isEndRing = nearest == 0 || nearest == (int)rings.size() - 1;
        bool const middle =
            request->ZoneList != SPAWN_ZONES_AT_SHIP || (isInLaneZone && !isEndRing);

        // From an end of the lane only the way to the other end, else both in random order.
        int direction = nearest == 0 ? 1 : -1;
        if (!isEndRing)
            direction = RandomIndex(2) == 1 ? 1 : -1;
        bool found = FindLaneEntryRings(rings, nearest, direction, position, outRing, outPrevRing);
        if (!found && !isEndRing)
            found = FindLaneEntryRings(rings, nearest, -direction, position, outRing, outPrevRing);
        if (!found)
            return false;
        Vector const end = *outPrevRing > *outRing ? rings.back().Position : rings.front().Position;

        constexpr float LANE_END_RADIUS = 4000.0f;
        constexpr float VIEW_ANGLE_DEGREES = 70.0f;
        float nearestPlayerSq;
        bool const isEndVisible =
            system->IsPlayerShipNear(end, LANE_END_RADIUS, &nearestPlayerSq) ||
            system->IsSeenByPlayerShip(end, LANE_END_RADIUS, VIEW_ANGLE_DEGREES) ||
            system->IsNearPlayerTradeLaneEndRing(end, LANE_END_RADIUS);
        return isEndVisible != middle;
    }

    std::vector<std::vector<TradeLaneRing>>::iterator
    PickLane(std::vector<std::vector<TradeLaneRing>>* lanes)
    {
        int const count = (int)lanes->size();
        int const pick = count - 1 == 0 ? 0 : RandomIndex(count);
        return lanes->begin() + pick;
    }

    // Looks for a ring near the player whose lane has no traffic there. *outRingID is 0 when
    // there is none.
    // Retail: 0x06f62f50
    void PickTradeLaneArrival(CSystemInfo* system, SystemZone* zone, SpawnRequest const* request,
                              unsigned int* outRingID, unsigned int* outNextRingID,
                              Vector* outPosition, Matrix* outOrientation, float offset)
    {
        constexpr float LANE_SEARCH_RADIUS = 5000.0f;
        constexpr double LANE_TRAFFIC_CLEARANCE = 15000.0;
        constexpr float LANE_END_COOLDOWN = 7.0f;  // seconds
        constexpr float LANE_SIDE_OFFSET = 255.0f;  // metres along the y axis of the ring

        *outRingID = 0;
        std::vector<std::vector<TradeLaneRing>> lanes;
        system->FindTradeLaneRingListsNear(request->Placement.Position, LANE_SEARCH_RADIUS, &lanes);
        bool const inLaneZone =
            zone != nullptr && zone->Tradelane && request->ZoneList == SPAWN_ZONES_AT_SHIP;
        if (inLaneZone)
        {
            // Only lanes that start in the zone.
            lanes.erase(std::remove_if(lanes.begin(), lanes.end(),
                                       [zone](std::vector<TradeLaneRing> const& lane)
                                       {
                                           return !(pub::Zone::ClassifyPoint(
                                                        zone->ZoneID, lane.front().Position) >
                                                    (float)ZONE_CLASSIFY_INSIDE);
                                       }),
                        lanes.end());
        }

        while (!lanes.empty())
        {
            std::vector<std::vector<TradeLaneRing>>::iterator const lane = PickLane(&lanes);
            int ringIndex;
            int prevRingIndex;
            if (!PickLaneEntry(system, *lane, request, inLaneZone, &ringIndex, &prevRingIndex))
            {
                lanes.erase(lane);
                continue;
            }

            std::vector<TradeLaneRing> const& rings = *lane;
            Vector ringPosition;
            Matrix ringOrientation;
            pub::SpaceObj::GetLocation(rings[(size_t)ringIndex].ObjectID, ringPosition,
                                       ringOrientation);
            *outRingID = rings[(size_t)ringIndex].ObjectID;
            Vector prevPosition;
            Matrix prevOrientation;
            pub::SpaceObj::GetLocation(rings[(size_t)prevRingIndex].ObjectID,
                                       prevPosition, prevOrientation);
            Vector const laneDirection = SubtractVectors(prevPosition, ringPosition);
            *outNextRingID = rings[(size_t)prevRingIndex].ObjectID;

            // Counted from the end that the ships come from.
            int const ringsBehind = prevRingIndex < ringIndex
                                        ? ringIndex
                                        : (int)rings.size() - 1 - ringIndex;
            bool const nearLaneEnd = ringsBehind == 1 || ringsBehind == 2;

            Matrix const ringMatrix = ringOrientation;
            double const dot = ((double)laneDirection.x * ringOrientation.e[0][2] +
                                (double)laneDirection.y * ringOrientation.e[1][2]) +
                               (double)laneDirection.z * ringOrientation.e[2][2];
            bool const forward = dot < 0.0;
            int const direction = forward ? 1 : -1;

            Vector const onAxis = {0.0f, 0.0f, forward ? -offset : offset};
            Vector const axisPoint = Add(RotateVector(ringMatrix, onAxis), ringPosition);

            // The time is negative when no ship has left the lane yet.
            float const leaveTime = (float)system->GetTimeSinceLaneLeave(direction, *outRingID);
            bool const isCoolingDown =
                nearLaneEnd && !(leaveTime >= LANE_END_COOLDOWN) && !(leaveTime < 0.0f);
            float shipDistance = 0.0f;
            bool const hasTraffic =
                system->GetLaneShipDistance(direction, *outRingID, axisPoint, &shipDistance) &&
                !(std::fabs((double)shipDistance) > LANE_TRAFFIC_CLEARANCE);
            if (hasTraffic || isCoolingDown)
            {
                lanes.erase(lane);
                continue;
            }

            *outOrientation = ringOrientation;
            if (!forward)
            {
                // Turned around, but the offset is in the axes of the ring.
                for (int row = 0; row < 3; ++row)
                {
                    outOrientation->e[row][0] = -ringOrientation.e[row][0];
                    outOrientation->e[row][2] = -ringOrientation.e[row][2];
                }
            }
            Vector const besideAxis = {0.0f, forward ? LANE_SIDE_OFFSET : -LANE_SIDE_OFFSET,
                                       onAxis.z};
            *outPosition = Add(RotateVector(ringMatrix, besideAxis), ringPosition);
            return;
        }
        *outNextRingID = 0;
        *outRingID = 0;
    }

    Vector UnitDirection(Vector const& v)
    {
        double const inverse = 1.0 / LengthX87(v);
        Vector result = {(float)(v.x * inverse), (float)(v.y * inverse), (float)(v.z * inverse)};
        return result;
    }

    Vector FormationRight(Vector const& forward)
    {
        double const y0 = (double)forward.y * 0.0f;
        Vector right = {(float)(forward.z - y0),
                        (float)((double)forward.x * 0.0f - (double)forward.z * 0.0f),
                        (float)(y0 - forward.x)};
        return right;
    }

    Vector FormationUp(Vector const& right, Vector const& forward)
    {
        Vector up;
        up.x = (float)((double)forward.y * right.z - (double)forward.z * right.y);
        up.y = (float)((double)forward.z * right.x - (double)forward.x * right.z);
        up.z = (float)((double)forward.x * right.y - (double)forward.y * right.x);
        return UnitDirection(up);
    }

    Matrix BuildColumnMatrix(Vector const& right, Vector const& up, Vector const& forward)
    {
        Matrix out;
        out.e[0][0] = right.x;
        out.e[0][1] = up.x;
        out.e[0][2] = forward.x;
        out.e[1][0] = right.y;
        out.e[1][1] = up.y;
        out.e[1][2] = forward.y;
        out.e[2][0] = right.z;
        out.e[2][1] = up.z;
        out.e[2][2] = forward.z;
        return out;
    }

    void SetBlocksOrientation(std::list<ContentNpcShipParams>* blocks, Matrix const& orientation)
    {
        for (ContentNpcShipParams& block : *blocks)
        {
            block.Orientation = orientation;
        }
    }

    // Retail: 0x06f65d20
    bool PlaceOnTradeLane(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                          SpawnPlan* plan, std::list<ContentNpcShipParams>* blocks)
    {
        float const offset =
            request->ZoneList == SPAWN_ZONES_AHEAD ? 0.0f : s_TradeLaneArrivalOffset;
        unsigned int ringID;
        unsigned int nextRingID;
        Vector position;
        Matrix orientation;
        PickTradeLaneArrival(system, zone, request, &ringID, &nextRingID, &position, &orientation,
                             offset);
        if (ringID == 0)
            return false;

        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(ringID, ringPosition, ringOrientation);
        if (!TestExclusionSpheres(ringPosition, &request->ExclusionSpheres, true, false))
            return false;

        plan->RingID = ringID;
        plan->NextRingID = nextRingID;
        plan->Kind = SPAWN_PLAN_TRADELANE;
        ContentNpcShipParams& leader = blocks->front();
        leader.Position = position;
        leader.Orientation = orientation;

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_INSTANT_TRADELANE, &directive.Pointer);
        static_cast<CObjListInstantTradelane*>(directive.Pointer)->SetLane(ringID, offset,
                                                                           nextRingID);
        AddLeaderDirective(&leader, directive);
        return true;
    }

    // Only a single ship can launch from a dock. On a heartbeat, a ship that uses moors
    // launches at least 3500 m from the player, any other ship within
    // g_EncounterPlacementRange, and one that cannot use berths only from a jump object. For an
    // arriving player only ships that use moors launch, at most 3500 m away and not from rings
    // or gates.
    // Retail: 0x06f65900
    bool PlaceAtDock(SpawnRequest const* request, CSystemInfo* system,
                     ArrivalFlags const* methods, SpawnPlan* plan,
                     unsigned int faction, std::list<ContentNpcShipParams>* blocks)
    {
        constexpr float MOORING_DOCK_SEARCH_RANGE = 4000.0f;
        constexpr int DOCK_TARGET_PICKS = 3;

        if (blocks->size() != 1)
            return false;

        bool const* method = methods->data();
        unsigned int mask = (method[ARRIVAL_OBJECT_STATION] ? OBJ_STATION : 0u) |
                            (method[ARRIVAL_OBJECT_CAPITAL] ? OBJ_CAPITAL : 0u) |
                            (method[ARRIVAL_OBJECT_JUMP_GATE] ? OBJ_JUMP_GATE : 0u) |
                            (method[ARRIVAL_OBJECT_DOCKING_RING] ? OBJ_DOCKING_RING : 0u);
        ContentNpcShipParams const& block = blocks->front();
        if (request->Arrival)
            mask &= ~(OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);

        std::vector<unsigned int> const& classes = block.ClassIDs;
        bool const usesMoors = Contains(classes, ID_CAN_USE_SMALL_MOORS) ||
                               Contains(classes, ID_CAN_USE_MEDIUM_MOORS) ||
                               Contains(classes, ID_CAN_USE_LARGE_MOORS);
        plan->DockTarget = 0;
        if (!usesMoors)
        {
            if (request->Arrival)
                return false;
            if (!Contains(classes, ID_CAN_USE_BERTHS) &&
                (mask & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
                return false;
        }
        float const range = usesMoors ? MOORING_DOCK_SEARCH_RANGE : g_EncounterPlacementRange;

        std::vector<SpacePopExclusionSphere> spheres(request->ExclusionSpheres.begin(),
                                                     request->ExclusionSpheres.end());
        AddOtherPlayerSpheres(system, request, &spheres);
        Vector const& from = request->Placement.Position;
        for (int attempt = 0; attempt < DOCK_TARGET_PICKS; ++attempt)
        {
            plan->DockTarget = system->PickDockTarget(classes, faction,
                                                      plan->DockTarget, from, range, mask);
            if (!IsSetID(plan->DockTarget))
                continue;
            Vector position;
            Matrix orientation;
            pub::SpaceObj::GetLocation(plan->DockTarget, position, orientation);
            if (!TestExclusionSpheres(position, &spheres, true, false))
                continue;

            double const dx = (double)position.x - from.x;
            double const dy = (double)position.y - from.y;
            double const dz = (double)position.z - from.z;
            double const distanceSq = (dz * dz + dy * dy) + dx * dx;
            bool isTooFarOrNear;
            if (!usesMoors)
                isTooFarOrNear = (double)range * range < distanceSq;
            else if (request->Arrival)
                isTooFarOrNear = distanceSq > DOCK_LAUNCH_DISTANCE_SQ;
            else
                isTooFarOrNear = distanceSq < DOCK_LAUNCH_DISTANCE_SQ;
            if (isTooFarOrNear)
                continue;
            plan->Kind = SPAWN_PLAN_DOCK;
            return true;
        }
        return false;
    }

    // A patrol path leader appears on the path of the zone, any other formation on a sphere
    // around the player. The leader gets a flight to the destination.
    // Retail: 0x06f64800
    bool PlaceCruising(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                       double zoneCreationDistance, SpawnPlan* plan,
                       std::list<ContentNpcShipParams>* blocks)
    {
        // Metres, for an arriving player.
        constexpr float ARRIVAL_PATROL_PATH_EXCLUSION = 200.0f;
        // The formation appears around the place where the player is after the first time, and
        // flies to the place where he is after the second.
        constexpr float CRUISE_CENTER_LEAD_SECONDS = 5.0f;
        constexpr float CRUISE_LOOK_LEAD_SECONDS = 7.0f;
        // For a patrol path and for any other flight.
        constexpr float PATH_GOTO_RANGE = 500.0f;
        constexpr float CRUISE_GOTO_RANGE = 100.0f;

        std::vector<SpacePopExclusionSphere> spheres;
        AddOtherPlayerSpheres(system, request, &spheres);
        spheres.insert(spheres.end(), request->ExclusionSpheres.begin(), request->ExclusionSpheres.end());

        Vector const& requestPosition = request->Placement.Position;
        Vector spawnPosition;
        Vector destination;
        bool found;
        bool const pathLeader = blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH;
        if (pathLeader)
        {
            // A path that does not pass through the zone has no segment in it.
            if (zone == nullptr)
                return false;
            PatrolPath* path = zone->GetPath();
            if (path == nullptr)
            {
                LogPathlessPatrolZone(system, zone, "no path_label");
                return false;
            }
            SpacePopExclusionSphere const around = {
                requestPosition.x, requestPosition.y, requestPosition.z,
                request->Arrival ? ARRIVAL_PATROL_PATH_EXCLUSION : s_PatrolPathMinDistance};
            spheres.push_back(around);
            std::vector<PatrolPathSegment> segments;
            path->GetZoneSegments(zone->ZoneID, &segments);
            if (segments.empty())
            {
                LogPathlessPatrolZone(system, zone, "its path has no segment in it");
                return false;
            }
            PatrolPathSegment const* segment =
                segments.data() + RandomIndex((int)segments.size());
            found = FindSegmentSpawnPoint(spheres, zone,
                                           (float)zoneCreationDistance,
                                           requestPosition,
                                           path->Points[(size_t)segment->FirstPoint],
                                           path->Points[(size_t)segment->SecondPoint],
                                           &spawnPosition, &destination, &plan->PathDirection,
                                           system);
            if (found)
            {
                plan->Path = path;
                plan->PathTargetPoint =
                    plan->PathDirection == 1 ? segment->SecondPoint : segment->FirstPoint;
            }
        }
        else
        {
            Vector center;
            Vector lookFrom;
            float radius;
            if (request->Arrival)
            {
                radius = (float)((double)rand() * RAND_SCALE * s_ArrivalRadiusSpan +
                                 s_ArrivalRadiusMin);
                center = requestPosition;
                lookFrom = requestPosition;
                SpacePopExclusionSphere const around = {
                    requestPosition.x, requestPosition.y, requestPosition.z,
                    (float)s_ArrivalRadiusMin};
                spheres.push_back(around);
            }
            else
            {
                radius = (float)((double)rand() * RAND_SCALE * SPAWN_RADIUS_JITTER + s_SpawnRadius);
                center = Add(requestPosition, Scale(request->Velocity, CRUISE_CENTER_LEAD_SECONDS));
                lookFrom = Add(requestPosition, Scale(request->Velocity, CRUISE_LOOK_LEAD_SECONDS));
                SpacePopExclusionSphere const around = {
                    requestPosition.x, requestPosition.y, requestPosition.z,
                    (float)s_SpawnRadius};
                spheres.push_back(around);
            }
            found = FindSphereSpawnPoint(spheres, zone,
                                         (float)zoneCreationDistance, center, radius,
                                         lookFrom, s_CruiseDestinationRadius, s_CruiseBandHeight,
                                         &spawnPosition, &destination,
                                         system);
        }
        if (!found)
            return false;

        plan->Position = spawnPosition;
        plan->Kind = SPAWN_PLAN_CRUISE;
        plan->Destination = destination;
        blocks->front().Position = spawnPosition;

        Vector const delta = SubtractVectors(spawnPosition, destination);
        double const invLength = 1.0 / std::sqrt(
            ((double)delta.x * delta.x + (double)delta.z * delta.z) +
            (double)delta.y * delta.y);
        Vector forward;
        forward.x = (float)(delta.x * invLength);
        forward.y = (float)(delta.y * invLength);
        forward.z = (float)(delta.z * invLength);
        double const y0 = (double)forward.y * 0.0f;
        double const rightX = forward.z - y0;
        double const rightY = (double)forward.x * 0.0f - (double)forward.z * 0.0f;
        double const rightZ = y0 - forward.x;
        float const invRight = (float)(
            1.0 / std::sqrt((rightX * rightX + rightY * rightY) + rightZ * rightZ));
        Vector right = {(float)(rightX * invRight), (float)(rightY * invRight),
                        (float)(rightZ * invRight)};
        Vector const up = FormationUp(right, forward);
        Matrix const orientation = BuildColumnMatrix(right, up, forward);
        SetBlocksOrientation(blocks, orientation);

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
        objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        float const range = blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH ? PATH_GOTO_RANGE : CRUISE_GOTO_RANGE;
        objListGotoVec->SetDestination(destination, range, -1.0f, 0, false, false);
        objListGotoVec->Op.FlyThrough = 1;
        AddLeaderDirective(&blocks->front(), directive);
        return true;
    }

    // Metres per second. A slower player can be approached from any side.
    constexpr double BUZZ_SLOW_SPEED = 5.0;
    // The centre is this many seconds and the spawn radius ahead of the player and above his
    // track. The formation looks from this far behind him.
    constexpr double BUZZ_LEAD_SECONDS = 2.5;
    constexpr float BUZZ_REAR_DISTANCE = 5000.0f;
    constexpr float BUZZ_TRACK_HEIGHT = 150.0f;
    constexpr float BUZZ_SPHERE_RADIUS = 45.0f;
    constexpr float BUZZ_DESTINATION_RADIUS = 50.0f;
    constexpr float BUZZ_DESTINATION_HEIGHT = 50.0f;
    // Above the place of the formation.
    constexpr float BUZZ_LEADER_RISE = 50.0f;
    constexpr float BUZZ_GOTO_RANGE = 401.0f;

    // The formation crosses the path of the player. When he is slow, it comes from any side.
    // Retail: 0x06f64fc0
    bool PlaceBuzzing(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                      double zoneCreationDistance, SpawnPlan* plan,
                      std::list<ContentNpcShipParams>* blocks)
    {
        Vector const velocity = request->Velocity;
        std::vector<SpacePopExclusionSphere> spheres;
        spheres.insert(spheres.end(), request->ExclusionSpheres.begin(), request->ExclusionSpheres.end());
        AddOtherPlayerSpheres(system, request, &spheres);

        Vector const& requestPosition = request->Placement.Position;
        float const speedSq = (float)(
            ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
            (double)velocity.z * velocity.z);
        double const speed = FastLength(speedSq);
        Vector center;
        Vector lookFrom;
        float radius;
        if (speed <= BUZZ_SLOW_SPEED)
        {
            center = requestPosition;
            lookFrom = requestPosition;
            radius = (float)((double)rand() * RAND_SCALE * SPAWN_RADIUS_JITTER + s_SpawnRadius);
        }
        else
        {
            // The point behind the player gives the direction even on a vertical path.
            Vector const direction = UnitDirection(velocity);
            float const aheadDistance = (float)(speed * BUZZ_LEAD_SECONDS + s_SpawnRadius);
            center = Add(requestPosition, Scale(direction, aheadDistance));
            lookFrom = SubtractVectors(requestPosition, Scale(direction, BUZZ_REAR_DISTANCE));
            Vector const trackDirection = UnitDirection(SubtractVectors(center, lookFrom));
            Vector const right = FormationRight(trackDirection);
            if (right.x == 0.0 && right.y == 0.0 && right.z == 0.0)
            {
                // A vertical path has no right axis.
                center = requestPosition;
                radius = (float)((double)rand() * RAND_SCALE * SPAWN_RADIUS_JITTER + s_SpawnRadius);
            }
            else
            {
                Vector const up = FormationUp(UnitDirection(right), trackDirection);
                center = Add(center, Scale(up, BUZZ_TRACK_HEIGHT));
                radius = BUZZ_SPHERE_RADIUS;
            }
        }
        if (!request->Arrival)
        {
            SpacePopExclusionSphere const around = {
                requestPosition.x, requestPosition.y, requestPosition.z, (float)s_SpawnRadius};
            spheres.push_back(around);
        }

        Vector spawnPosition;
        Vector destination;
        if (!FindSphereSpawnPoint(spheres, zone,
                                  (float)zoneCreationDistance, center, radius,
                                  lookFrom, BUZZ_DESTINATION_RADIUS, BUZZ_DESTINATION_HEIGHT, &spawnPosition, &destination, system))
        {
            return false;
        }

        plan->Position = spawnPosition;
        plan->Kind = SPAWN_PLAN_BUZZ;
        plan->Destination = destination;
        ContentNpcShipParams& leader = blocks->front();
        leader.Position = spawnPosition;

        Vector const forward = UnitDirection(SubtractVectors(spawnPosition, destination));
        Vector const right = UnitDirection(FormationRight(forward));
        Vector const up = FormationUp(right, forward);
        SetBlocksOrientation(blocks, BuildColumnMatrix(right, up, forward));

        leader.Position = Add(leader.Position, Scale(up, BUZZ_LEADER_RISE));

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
        objListGotoVec->SetDestination(destination, BUZZ_GOTO_RANGE, -1.0f, 0, false, false);
        objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        objListGotoVec->Op.FlyThrough = 1;
        AddLeaderDirective(&leader, directive);
        return true;
    }
} // namespace

// Tries the arrival methods of the formation in random order. One failed launch rules out all
// docks.
// Retail: 0x06f65f10
bool __cdecl PlaceSpawnFormation(SpawnRequest const* request, CSystemInfo* system,
                                 SystemZone* zone, double zoneCreationDistance,
                                 ArrivalFlags methods, SpawnPlan* plan,
                                 unsigned int faction,
                                 std::list<ContentNpcShipParams>* blocks)
{
    if (request->Arrival)
    {
        // Arriving ships can cruise in or, without a patrol path, buzz the player, but do not
        // come out of a trade lane.
        methods[ARRIVAL_CRUISE] = true;
        CGuideDescBase const* desc = blocks->front().GuideDesc;
        if (desc == nullptr || desc->Type != GUIDE_TYPE_PATROL_PATH)
        {
            methods[ARRIVAL_BUZZ] = true;
            methods[ARRIVAL_TRADELANE] = false;
        }
    }

    while (plan->Kind == SPAWN_PLAN_NONE)
    {
        // Slot 0 is no method, so it does not count as one that is left.
        size_t first = ARRIVAL_TRADELANE;
        while (first < methods.size() && !methods[first])
            ++first;
        if (first == methods.size())
            return false;

        // A method after disabled slots is picked more often.
        size_t pick = RandomIndex((int)methods.size());
        while (!methods[pick])
            pick = (pick + 1) % methods.size();
        switch (pick)
        {
        case ARRIVAL_TRADELANE:
            PlaceOnTradeLane(request, system, zone, plan, blocks);
            methods[ARRIVAL_TRADELANE] = false;
            break;
        case ARRIVAL_DOCK_ROLL:
        case ARRIVAL_OBJECT_DOCKING_RING:
        case ARRIVAL_OBJECT_JUMP_GATE:
        case ARRIVAL_OBJECT_STATION:
        case ARRIVAL_OBJECT_CAPITAL:
            PlaceAtDock(request, system, &methods, plan, faction, blocks);
            methods[ARRIVAL_OBJECT_CAPITAL] = false;
            methods[ARRIVAL_OBJECT_STATION] = false;
            methods[ARRIVAL_OBJECT_JUMP_GATE] = false;
            methods[ARRIVAL_OBJECT_DOCKING_RING] = false;
            methods[ARRIVAL_DOCK_ROLL] = false;
            break;
        case ARRIVAL_CRUISE:
            PlaceCruising(request, system, zone, zoneCreationDistance, plan, blocks);
            methods[ARRIVAL_CRUISE] = false;
            break;
        case ARRIVAL_BUZZ:
            PlaceBuzzing(request, system, zone, zoneCreationDistance, plan, blocks);
            methods[ARRIVAL_BUZZ] = false;
            break;
        default:
            // Slot 0: tries nothing.
            break;
        }
    }
    return plan->Kind != SPAWN_PLAN_NONE;
}

// Helpers local to this file.
namespace
{
    unsigned int PickLeaderDockTarget(CSystemInfo* system, ContentNpcShipParams* leader,
                                      unsigned int excludeID, Vector const& position,
                                      float range)
    {
        unsigned int const mask = OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                                  OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING;
        unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
        return system->PickDockTarget(leader->ClassIDs, affiliation, excludeID,
                                      position, range, mask);
    }

    // Points of a patrol path, with both ends.
    struct PathPointRange
    {
        int First;
        int Last;
    };

    // A trade path is cut in two at the point the ships fly to first. ahead takes the part that
    // lies in their direction, else the part behind them. Any other path is taken whole.
    PathPointRange GetTargetRange(SpawnPlan const& plan, bool ahead)
    {
        int const lastPoint = (int)plan.Path->Points.size() - 1;
        if ((plan.Path->Usage & PATH_USAGE_TRADE) == 0)
            return {0, lastPoint};
        bool const isForward = plan.PathDirection == 1;
        if (isForward == ahead)
            return {plan.PathTargetPoint, lastPoint};
        return {0, plan.PathTargetPoint};
    }

    // 0 for a target that is not found.
    struct GuideTargets
    {
        unsigned int Origin = 0;
        unsigned int Destination = 0;
    };

    GuideTargets PickTargetsFromDock(CSystemInfo* system, SpawnPlan const& plan,
                                     ContentNpcShipParams* leader, bool wander)
    {
        GuideTargets targets;
        targets.Origin = plan.DockTarget;
        targets.Destination = wander ? plan.DockTarget
                                     : PickLeaderDockTarget(system, leader, plan.DockTarget,
                                                            ANYWHERE, NO_RANGE_LIMIT);
        return targets;
    }

    // A destination near anchor, or near the far end of a lane that has an end near it.
    unsigned int PickDestinationBeyondLane(CSystemInfo* system, TradeLane const* lane,
                                           Vector const& anchor, unsigned int originID,
                                           ContentNpcShipParams* leader)
    {
        std::vector<TradeLane*> nearbyLanes;
        system->FindTradeLanesNear(anchor, TARGET_SEARCH_RANGE, &nearbyLanes);
        bool const oneLane = nearbyLanes.size() == 1;
        if ((double)rand() * RAND_SCALE < NEAR_TARGET_CHANCE || oneLane)
        {
            unsigned int const target =
                PickLeaderDockTarget(system, leader, originID, anchor, TARGET_SEARCH_RANGE);
            if (target != 0)
                return target;
        }

        nearbyLanes.erase(std::remove(nearbyLanes.begin(), nearbyLanes.end(), lane),
                          nearbyLanes.end());
        while (!nearbyLanes.empty())
        {
            int const pick = RandomIndex((int)nearbyLanes.size());
            TradeLane const* other = nearbyLanes[(size_t)pick];
            nearbyLanes.erase(nearbyLanes.begin() + pick);
            Vector const toStart = Subtract(other->StartPosition, anchor);
            Vector const toEnd = Subtract(other->EndPosition, anchor);
            double const startSq = ((double)toStart.z * toStart.z +
                                    (double)toStart.y * toStart.y) +
                                   (double)toStart.x * toStart.x;
            double const endSq = ((double)toEnd.z * toEnd.z +
                                  (double)toEnd.y * toEnd.y) +
                                 (double)toEnd.x * toEnd.x;
            Vector const& farEnd = endSq > startSq ? other->EndPosition : other->StartPosition;
            unsigned int const target =
                PickLeaderDockTarget(system, leader, originID, farEnd, TARGET_SEARCH_RANGE);
            if (target != 0)
                return target;
        }
        return PickLeaderDockTarget(system, leader, originID, ANYWHERE, NO_RANGE_LIMIT);
    }

    GuideTargets PickTargetsFromTradeLane(CSystemInfo* system, SpawnPlan const& plan,
                                          ContentNpcShipParams* leader, bool wander)
    {
        TradeLane* lane;
        system->FindTradeLaneByRing(plan.RingID, &lane);

        bool const toLastRing =
            system->GetTradeLaneRingOrder(plan.RingID, plan.NextRingID) == 1;
        Vector const& ahead = toLastRing ? lane->EndPosition : lane->StartPosition;
        Vector const& behind = toLastRing ? lane->StartPosition : lane->EndPosition;

        GuideTargets targets;
        targets.Origin =
            PickLeaderDockTarget(system, leader, NO_OBJECT_ID, behind, TARGET_SEARCH_RANGE);
        if (wander)
        {
            if (targets.Origin == 0)
                targets.Origin = PickLeaderDockTarget(system, leader, NO_OBJECT_ID, ANYWHERE,
                                                      NO_RANGE_LIMIT);
            targets.Destination = targets.Origin;
            return targets;
        }
        targets.Destination = PickDestinationBeyondLane(system, lane, ahead, targets.Origin, leader);
        if (targets.Origin == 0)
            targets.Origin = PickLeaderDockTarget(system, leader, targets.Destination, ANYWHERE,
                                                  NO_RANGE_LIMIT);
        return targets;
    }

    // plan->PathPoint gets a point of the destination; it stays as it is when the path has no
    // usable dock.
    GuideTargets PickTargetsOnPath(CSystemInfo* system, SpawnPlan* plan,
                                   ContentNpcShipParams const& leader)
    {
        constexpr float SECOND_TARGET_MIN_DISTANCE_SQ = 5000.0f;
        PatrolPath* path = plan->Path;
        unsigned int const affiliation = leader.ReputationHandle->GetAffiliation();
        PathPointRange const range = GetTargetRange(*plan, true);
        GuideTargets targets;
        targets.Destination = system->PickPathDockTarget(
            leader.ClassIDs, affiliation, NO_OBJECT_ID, path, range.First, range.Last,
            0.0f, ANY_OBJECT_TYPE);

        std::vector<int> points;
        path->GetObjectPointIndices(targets.Destination, &points);
        points.erase(std::remove_if(points.begin(), points.end(),
                                    [range](int point)
                                    { return point < range.First || point > range.Last; }),
                     points.end());
        if (!points.empty())
            plan->PathPoint = points[RandomIndex((int)points.size())];

        PathPointRange originRange = GetTargetRange(*plan, false);
        if (path->Loop)
            originRange = {plan->PathTargetPoint, plan->PathPoint};
        targets.Origin = system->PickPathDockTarget(
            leader.ClassIDs, affiliation, targets.Destination, path, originRange.First,
            originRange.Last, SECOND_TARGET_MIN_DISTANCE_SQ, ANY_OBJECT_TYPE);
        if (targets.Origin == 0)
            targets.Origin = targets.Destination;
        return targets;
    }

    GuideTargets PickTargetsAnywhere(CSystemInfo* system, ContentNpcShipParams* leader)
    {
        GuideTargets targets;
        if ((double)rand() * RAND_SCALE < NEAR_TARGET_CHANCE)
            targets.Destination = PickLeaderDockTarget(system, leader, NO_OBJECT_ID,
                                                       leader->Position, TARGET_SEARCH_RANGE);
        if (targets.Destination == 0)
            targets.Destination =
                PickLeaderDockTarget(system, leader, NO_OBJECT_ID, ANYWHERE, NO_RANGE_LIMIT);
        targets.Origin =
            PickLeaderDockTarget(system, leader, targets.Destination, ANYWHERE, NO_RANGE_LIMIT);
        return targets;
    }

    GuideTargets PickGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                  ContentNpcShipParams* leader, bool wander)
    {
        if (plan->Kind == SPAWN_PLAN_DOCK)
            return PickTargetsFromDock(system, *plan, leader, wander);
        if (plan->Kind == SPAWN_PLAN_TRADELANE)
            return PickTargetsFromTradeLane(system, *plan, leader, wander);

        GuideTargets targets = plan->Path != nullptr ? PickTargetsOnPath(system, plan, *leader)
                                                     : PickTargetsAnywhere(system, leader);
        if (wander && targets.Origin == 0)
            targets.Origin = targets.Destination;
        else if (wander && targets.Destination == 0)
            targets.Destination = targets.Origin;
        return targets;
    }
} // namespace

// A ship from a dock starts there, one from a trade lane goes on from the end of the lane, and
// one on a patrol path stays on the path. plan->PathPoint gets the point of the destination.
// Retail: 0x06f63cc0
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   ContentNpcShipParams* leader)
{
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader->GuideDesc.Pointer);
    GuideTargets const targets =
        PickGuideTargets(system, plan, leader, desc->Type == GUIDE_TYPE_WANDER);
    desc->SetTargets(targets.Origin, targets.Destination,
                     leader->ReputationHandle->GetReputation());
}
