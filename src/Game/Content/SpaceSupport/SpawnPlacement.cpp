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

namespace
{
    const unsigned int ANY_OBJECT_TYPE = 0xffffffff;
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
                             "When a player arrives (launch, jump, end of a trade lane), cruising "
                             "formations appear at least this far away.")
            .AtLeast(0.0),
        DecompExtended::Double("NpcSpawn", "arrival_radius_max", &s_ArrivalRadiusMax, 1875.0,
                             DecompExtended::SIDE_SERVER, "m",
                             "When a player arrives (launch, jump, end of a trade lane), cruising "
                             "formations appear at most this far away. Values below "
                             "arrival_radius_min count as equal to it.")
            .AtLeast(0.0),
        DecompExtended::Double("NpcSpawn", "spawn_radius", &s_SpawnRadius, 2500.0,
                             DecompExtended::SIDE_SERVER, "m",
                             "Distance from the player (plus up to 50 m) at which cruising and "
                             "buzzing formations appear (arrival = cruise or buzz in encounter "
                             "files). They never appear closer. When a player arrives, "
                             "arrival_radius_min and arrival_radius_max apply to cruising "
                             "formations instead.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "other_player_exclusion_radius",
                            &s_OtherPlayerExclusionRadius, 2500.0f, DecompExtended::SIDE_SERVER,
                            "m",
                            "Cruising, buzzing and launching formations do not appear within this "
                            "distance of other players.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "patrol_path_step", &s_PatrolPathStep, 200.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "15 positions along a patrol path, starting near the player, are "
                            "checked for a free place where a patrol can appear. This is the "
                            "distance between two of them.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "patrol_path_min_distance", &s_PatrolPathMinDistance,
                            2500.0f, DecompExtended::SIDE_SERVER, "m",
                            "Smallest distance from the player at which a patrol appears on its "
                            "patrol path. When a player arrives (launch, jump, end of a trade "
                            "lane), it is 200 m instead. Keep it below 14 times patrol_path_step, "
                            "because no checked position is farther away.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "tradelane_arrival_offset", &s_TradeLaneArrivalOffset,
                            3750.0f, DecompExtended::SIDE_SERVER, "m",
                            "Formations in a trade lane appear this far along the lane from the "
                            "ring where they enter it. In zones ahead of the player they appear "
                            "at the ring."),
        DecompExtended::Int("NpcSpawn", "tradelane_entry_min_distance", &s_TradeLaneEntryDistance,
                          5000, DecompExtended::SIDE_SERVER, "m",
                          "Formations enter a trade lane only at rings farther than this from the "
                          "player.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "cruise_band_height", &s_CruiseBandHeight, 500.0f,
                            DecompExtended::SIDE_SERVER, "m",
                            "Cruising formations appear and fly at most half this height above or "
                            "below the player.")
            .AtLeast(0.0),
        DecompExtended::Float("NpcSpawn", "cruise_destination_radius", &s_CruiseDestinationRadius,
                            2000.0f, DecompExtended::SIDE_SERVER, "m",
                            "Largest horizontal distance from the player to the point that a new "
                            "cruising formation flies to.")
            .AtLeast(0.0),
        DecompExtended::Bool("NpcSpawn", "spawn_height_band", &s_SpawnHeightBand, true,
                           DecompExtended::SIDE_SERVER,
                           "Cruising and buzzing formations appear at about the height of the "
                           "player. false: at any height."),
        DecompExtended::Bool("NpcSpawn", "destination_near_player", &s_DestinationAroundLookFrom,
                           true, DecompExtended::SIDE_SERVER,
                           "Cruising and buzzing formations fly to a point near the player. "
                           "false: they fly to a point near the place where they appear."),
    };

    DecompExtended::Registration s_NpcSpawnKeysRegistration(NPC_SPAWN_KEYS,
                                                           UpdateArrivalRadiusSpan);
    // 300 m, squared, added to the squared radius of a ship.
    const float OBJECT_CLEARANCE_SQ = 90000.0f;
    // For each axis.
    const float SEGMENT_END_TOLERANCE_SQ = 0.01f;
    // 3500 m, squared.
    const float DOCK_LAUNCH_DISTANCE_SQ = 12250000.0f;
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
    const Vector ANYWHERE = {0.0f, 0.0f, 0.0f};
    constexpr float NO_RANGE_LIMIT = -1.0f;

    std::set<SpaceZoneID> s_ReportedPathlessZones;

    // Logs each zone once.
    void LogPathlessPatrolZone(const CSystemInfo* system, const SystemZone* zone, const char* problem)
    {
        if (!s_ReportedPathlessZones.insert(zone->ZoneID).second)
            return;
        char systemName[0x40] = "";
        const StarSystemID systemID = system->GetSystemID();
        pub::GetSystemNickname(systemName, sizeof(systemName), systemID);
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: System %s: zone 0x%08x has a patrol_path encounter but %s; "
                "its formations are not placed on a path\n",
                __FILE__, __LINE__, systemName, (unsigned int)zone->ZoneID, problem);
    }

    void AddOtherPlayerSpheres(CSystemInfo* system, const SpawnRequest* request,
                               std::vector<SpacePopExclusionSphere>* spheres)
    {
        const std::vector<CContentPlayerState*>* players = system->GetPlayers();
        for (const CContentPlayerState* player : *players)
        {
            const CContentPlayerShip* ship = player->GetShipObject();
            if (ship == nullptr || ship->SpaceObjID == request->PlayerShip->SpaceObjID)
                continue;
            Vector position;
            ship->GetPosition(&position);
            const SpacePopExclusionSphere sphere = {position.x, position.y, position.z,
                                                    s_OtherPlayerExclusionRadius};
            spheres->push_back(sphere);
        }
    }

    // Keeps 300 m from the centre of every ship and more from large ones.
    // Retail: 0x06f61350
    bool IsClearOfObjects(const Vector& position, const CSystemInfo* system)
    {
        const StarSystemID systemID = system->GetSystemID();
        const unsigned int MAX_SHIPS = 64;
        WorldObjectID ids[MAX_SHIPS];
        unsigned int count;
        pub::System::ScanObjects(systemID, ids, MAX_SHIPS, position, OBJECT_SCAN_RADIUS, OBJ_SHIP_MASK, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            float radius;
            Vector center;
            if (pub::SpaceObj::GetRadius(ids[index], radius, center) != 0)
                continue;
            const float radiusSq = radius * radius;
            const double dx = (double)position.x - center.x;
            const double dy = (double)position.y - center.y;
            const double dz = (double)position.z - center.z;
            const double distanceSq = (dz * dz + dx * dx) + dy * dy;
            if ((double)radiusSq + OBJECT_CLEARANCE_SQ > distanceSq)
                return false;
        }
        return true;
    }

    const int SPHERE_GRID_SIDE = 16;
    const int SPHERE_POINT_COUNT = SPHERE_GRID_SIDE * SPHERE_GRID_SIDE;
    // 11.25 and 22.5 degrees.
    constexpr float SPHERE_POLAR_STEP = PI_FLOAT / 16.0f;
    constexpr double SPHERE_AZIMUTH_STEP = PI_FLOAT / 8.0;

    // SPHERE_POINT_COUNT points on the sphere.
    // Retail: 0x06f61570
    void GetSpherePoints(const Vector& center, float radius, Vector* out)
    {
        static Vector directions[SPHERE_POINT_COUNT];
        static bool directionsBuilt = false;
        if (!directionsBuilt)
        {
            for (int polar = 0; polar < SPHERE_GRID_SIDE; ++polar)
            {
                const double polarAngle = polar * (double)SPHERE_POLAR_STEP;
                const double sinPolar = std::sin(polarAngle);
                const float cosPolar = (float)std::cos(polarAngle);
                for (int azimuth = 0; azimuth < SPHERE_GRID_SIDE; ++azimuth)
                {
                    const double azimuthAngle = azimuth * SPHERE_AZIMUTH_STEP;
                    Vector& direction = directions[azimuth * SPHERE_GRID_SIDE + polar];
                    direction = {(float)(std::cos(azimuthAngle) * sinPolar),
                                 (float)(std::sin(azimuthAngle) * sinPolar), cosPolar};
                }
            }
            directionsBuilt = true;
        }
        for (int index = 0; index < SPHERE_POINT_COUNT; ++index)
        {
            const double r = radius;
            const float y = (float)(r * directions[index].y);
            const float z = (float)(r * directions[index].z);
            out[index].x = (float)(r * directions[index].x + center.x);
            out[index].y = y + center.y;
            out[index].z = z + center.z;
        }
    }

    bool IsAtSegmentEnd(const Vector& point, const Vector& end)
    {
        const double dx = (double)point.x - end.x;
        const double dy = (double)point.y - end.y;
        const double dz = (double)point.z - end.z;
        return dx * dx <= SEGMENT_END_TOLERANCE_SQ && dy * dy <= SEGMENT_END_TOLERANCE_SQ &&
               dz * dz <= SEGMENT_END_TOLERANCE_SQ;
    }

    // zone can be null. No zone is farther than NO_ZONE_DISTANCE_LIMIT.
    bool IsNearZone(const SystemZone* zone, float maxDistance, const Vector& position)
    {
        if (zone == nullptr || maxDistance == NO_ZONE_DISTANCE_LIMIT)
            return true;
        return pub::Zone::GetDistance(zone->ZoneID, position) <= maxDistance;
    }

    // Always true while the solar detection is off.
    bool HasNoObjectNear(const Vector& position, const CSystemInfo* system)
    {
        if (!SpacePopGetSolarDetection())
            return true;
        constexpr unsigned int MAX_NEARBY_OBJECTS = 32;
        const StarSystemID systemID = system->GetSystemID();
        WorldObjectID ids[MAX_NEARBY_OBJECTS];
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
    bool FindSegmentSpawnPoint(const std::vector<SpacePopExclusionSphere>& spheres,
                               const SystemZone* zone, float maxZoneDistance,
                               const Vector& position, const Vector& segmentStart,
                               const Vector& segmentEnd, Vector* outPosition, Vector* outTarget,
                               int* outDirection, const CSystemInfo* system)
    {
        Vector closest;
        DistanceSquaredToSegment(position, segmentStart, segmentEnd, &closest);
        const Vector delta = segmentEnd - segmentStart;
        const double invLength = 1.0 / std::sqrt(
            ((double)delta.x * delta.x + (double)delta.y * delta.y) +
            (double)delta.z * delta.z);
        Vector step;
        step.x = (float)(delta.x * invLength);
        step.y = (float)(delta.y * invLength);
        step.z = (float)(delta.z * invLength);

        Vector oppositeTarget;
        if (RandomIndex(2) != 0)
        {
            step *= s_PatrolPathStep;
            *outDirection = -1;
            *outTarget = segmentStart;
            oppositeTarget = segmentEnd;
        }
        else
        {
            step *= -s_PatrolPathStep;
            *outDirection = 1;
            *outTarget = segmentEnd;
            oppositeTarget = segmentStart;
        }

        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1)
            {
                *outTarget = oppositeTarget;
                step = -step;
                *outDirection = -*outDirection;
            }
            for (int stepIndex = 0; stepIndex < SEGMENT_STEP_COUNT; ++stepIndex)
            {
                Vector offset;
                offset.x = (float)((double)step.x * stepIndex);
                offset.y = (float)((double)step.y * stepIndex);
                offset.z = (float)((double)step.z * stepIndex);
                *outPosition = offset + closest;

                Vector onSegment;
                DistanceSquaredToSegment(*outPosition, segmentStart, segmentEnd, &onSegment);
                if (IsAtSegmentEnd(onSegment, segmentStart) || IsAtSegmentEnd(onSegment, segmentEnd))
                    break;

                if (IsOutsideSpheres(*outPosition, spheres) &&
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
    bool DrawDestination(const Vector& spawnPosition, const Vector& lookFrom,
                         float cylinderRadius, float cylinderHeight, const CSystemInfo* system,
                         Vector* out)
    {
        const Vector& around = s_DestinationAroundLookFrom ? lookFrom : spawnPosition;
        for (int draw = 0; draw <= DESTINATION_DRAW_LIMIT; ++draw)
        {
            const Vector offset = RandomInsideCylinder(cylinderRadius, cylinderHeight);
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
    bool FindSphereSpawnPoint(const std::vector<SpacePopExclusionSphere>& spheres,
                              const SystemZone* zone, float maxZoneDistance,
                              const Vector& center, float radius, const Vector& lookFrom,
                              float cylinderRadius, float cylinderHeight, Vector* outPosition,
                              Vector* outDestination, const CSystemInfo* system)
    {
        Vector points[SPHERE_POINT_COUNT];
        GetSpherePoints(center, radius, points);
        std::vector<Vector> candidates;
        candidates.reserve(SPHERE_POINT_COUNT);
        const double halfHeight = cylinderHeight * 0.5;
        const double maxHeight = lookFrom.y + halfHeight;
        for (const Vector& point : points)
        {
            if (s_SpawnHeightBand && (point.y > maxHeight || lookFrom.y - halfHeight > point.y))
                continue;
            if (IsOutsideSpheres(point, spheres))
                candidates.push_back(point);
        }

        while (!candidates.empty())
        {
            const double scaled = std::floor(
                RandomUnit() * (double)(long long)(candidates.size() - 1) + 0.5);
            const size_t pick = (size_t)(int)scaled;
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
    bool FindLaneEntryRings(const std::vector<TradeLaneRing>& rings, int index,
                            int direction, const Vector& position, int* outRing,
                            int* outPrevRing)
    {
        const int count = (int)rings.size();
        for (; index >= 0 && index < count; index += direction)
        {
            const int previous = index - direction;
            if (previous < 0 || previous >= count)
                continue;
            const Vector& ringPosition = rings[(size_t)index].Position;
            const double dx = (double)ringPosition.x - position.x;
            const double dy = (double)ringPosition.y - position.y;
            const double dz = (double)ringPosition.z - position.z;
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
    bool PickLaneEntry(CSystemInfo* system, const std::vector<TradeLaneRing>& rings,
                       const SpawnRequest* request, bool isInLaneZone, int* outRing,
                       int* outPrevRing)
    {
        const Vector& position = request->Placement.Position;
        int nearest = -1;
        float nearestDistanceSq = -1.0f;
        int index = 0;
        for (std::vector<TradeLaneRing>::const_iterator ring = rings.begin(); ring != rings.end();
             ++ring, ++index)
        {
            const double dx = (double)position.x - ring->Position.x;
            const double dy = (double)position.y - ring->Position.y;
            const double dz = (double)position.z - ring->Position.z;
            const double distanceSq = (dz * dz + dy * dy) + dx * dx;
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

        const bool isEndRing = nearest == 0 || nearest == (int)rings.size() - 1;
        const bool middle =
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
        const Vector end = *outPrevRing > *outRing ? rings.back().Position : rings.front().Position;

        constexpr float LANE_END_RADIUS = 4000.0f;
        constexpr float VIEW_ANGLE_DEGREES = 70.0f;
        float nearestPlayerSq;
        const bool isEndVisible =
            system->IsPlayerShipNear(end, LANE_END_RADIUS, &nearestPlayerSq) ||
            system->IsSeenByPlayerShip(end, LANE_END_RADIUS, VIEW_ANGLE_DEGREES) ||
            system->IsNearPlayerTradeLaneEndRing(end, LANE_END_RADIUS);
        return isEndVisible != middle;
    }

    std::vector<std::vector<TradeLaneRing>>::iterator
    PickLane(std::vector<std::vector<TradeLaneRing>>* lanes)
    {
        return lanes->begin() + PickIndex((int)lanes->size());
    }

    // Looks for a ring near the player whose lane has no traffic there. *outRingID is 0 when
    // there is none.
    // Retail: 0x06f62f50
    void PickTradeLaneArrival(CSystemInfo* system, const SystemZone* zone, const SpawnRequest* request,
                              WorldObjectID* outRingID, WorldObjectID* outNextRingID,
                              Vector* outPosition, Matrix* outOrientation, float offset)
    {
        constexpr float LANE_SEARCH_RADIUS = 5000.0f;
        constexpr double LANE_TRAFFIC_CLEARANCE = 15000.0;
        constexpr float LANE_END_COOLDOWN = 7.0f;  // seconds
        constexpr float LANE_SIDE_OFFSET = 255.0f;  // metres along the y axis of the ring

        *outRingID = NO_OBJECT_ID;
        std::vector<std::vector<TradeLaneRing>> lanes;
        system->FindTradeLaneRingListsNear(request->Placement.Position, LANE_SEARCH_RADIUS, &lanes);
        const bool inLaneZone =
            zone != nullptr && zone->Tradelane && request->ZoneList == SPAWN_ZONES_AT_SHIP;
        if (inLaneZone)
        {
            // Only lanes that start in the zone.
            lanes.erase(std::remove_if(lanes.begin(), lanes.end(),
                                       [zone](const std::vector<TradeLaneRing>& lane)
                                       {
                                           return pub::Zone::ClassifyPoint(
                                                      zone->ZoneID, lane.front().Position) >
                                                  (float)ZONE_CLASSIFY_INSIDE;
                                       }),
                        lanes.end());
        }

        while (!lanes.empty())
        {
            const std::vector<std::vector<TradeLaneRing>>::iterator lane = PickLane(&lanes);
            int ringIndex;
            int prevRingIndex;
            if (!PickLaneEntry(system, *lane, request, inLaneZone, &ringIndex, &prevRingIndex))
            {
                lanes.erase(lane);
                continue;
            }

            const std::vector<TradeLaneRing>& rings = *lane;
            Vector ringPosition;
            Matrix ringOrientation;
            pub::SpaceObj::GetLocation(rings[(size_t)ringIndex].ObjectID, ringPosition,
                                       ringOrientation);
            *outRingID = rings[(size_t)ringIndex].ObjectID;
            Vector prevPosition;
            Matrix prevOrientation;
            pub::SpaceObj::GetLocation(rings[(size_t)prevRingIndex].ObjectID,
                                       prevPosition, prevOrientation);
            const Vector laneDirection = prevPosition - ringPosition;
            *outNextRingID = rings[(size_t)prevRingIndex].ObjectID;

            // Counted from the end that the ships come from.
            const int ringsBehind = prevRingIndex < ringIndex
                                        ? ringIndex
                                        : (int)rings.size() - 1 - ringIndex;
            const bool nearLaneEnd = ringsBehind == 1 || ringsBehind == 2;

            const Matrix ringMatrix = ringOrientation;
            const double dot = ((double)laneDirection.x * ringOrientation.e[0][2] +
                                (double)laneDirection.y * ringOrientation.e[1][2]) +
                               (double)laneDirection.z * ringOrientation.e[2][2];
            const bool forward = dot < 0.0;
            const int direction = forward ? 1 : -1;

            const Vector onAxis = {0.0f, 0.0f, forward ? -offset : offset};
            const Vector axisPoint = RotateVector(ringMatrix, onAxis) + ringPosition;

            // The time is negative when no ship has left the lane yet.
            const float leaveTime = (float)system->GetTimeSinceLaneLeave(direction, *outRingID);
            const bool isCoolingDown =
                nearLaneEnd && leaveTime < LANE_END_COOLDOWN && leaveTime >= 0.0f;
            float shipDistance = 0.0f;
            const bool hasTraffic =
                system->GetLaneShipDistance(direction, *outRingID, axisPoint, &shipDistance) &&
                std::fabs((double)shipDistance) <= LANE_TRAFFIC_CLEARANCE;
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
            const Vector besideAxis = {0.0f, forward ? LANE_SIDE_OFFSET : -LANE_SIDE_OFFSET,
                                       onAxis.z};
            *outPosition = RotateVector(ringMatrix, besideAxis) + ringPosition;
            return;
        }
        *outNextRingID = NO_OBJECT_ID;
        *outRingID = NO_OBJECT_ID;
    }

    Vector UnitDirection(const Vector& v)
    {
        const double inverse = 1.0 / LengthX87(v);
        Vector result = {(float)(v.x * inverse), (float)(v.y * inverse), (float)(v.z * inverse)};
        return result;
    }

    Vector FormationRight(const Vector& forward)
    {
        const double y0 = (double)forward.y * 0.0f;
        Vector right = {(float)(forward.z - y0),
                        (float)((double)forward.x * 0.0f - (double)forward.z * 0.0f),
                        (float)(y0 - forward.x)};
        return right;
    }

    Vector FormationUp(const Vector& right, const Vector& forward)
    {
        Vector up;
        up.x = (float)((double)forward.y * right.z - (double)forward.z * right.y);
        up.y = (float)((double)forward.z * right.x - (double)forward.x * right.z);
        up.z = (float)((double)forward.x * right.y - (double)forward.y * right.x);
        return UnitDirection(up);
    }

    Matrix BuildColumnMatrix(const Vector& right, const Vector& up, const Vector& forward)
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

    void SetBlocksOrientation(std::list<ContentNpcShipParams>* blocks, const Matrix& orientation)
    {
        for (ContentNpcShipParams& block : *blocks)
        {
            block.Orientation = orientation;
        }
    }

    // Retail: 0x06f65d20
    bool PlaceOnTradeLane(const SpawnRequest* request, CSystemInfo* system, const SystemZone* zone,
                          SpawnPlan* plan, std::list<ContentNpcShipParams>* blocks)
    {
        const float offset =
            request->ZoneList == SPAWN_ZONES_AHEAD ? 0.0f : s_TradeLaneArrivalOffset;
        WorldObjectID ringID;
        WorldObjectID nextRingID;
        Vector position;
        Matrix orientation;
        PickTradeLaneArrival(system, zone, request, &ringID, &nextRingID, &position, &orientation,
                             offset);
        if (ringID == NO_OBJECT_ID)
            return false;

        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(ringID, ringPosition, ringOrientation);
        if (!IsOutsideSpheres(ringPosition, request->ExclusionSpheres))
            return false;

        plan->RingID = ringID;
        plan->NextRingID = nextRingID;
        plan->Kind = SPAWN_PLAN_TRADELANE;
        ContentNpcShipParams& leader = blocks->front();
        leader.Position = position;
        leader.Orientation = orientation;

        const RefHandle<CObjListInstantTradelane> tradeLane = MakeRef<CObjListInstantTradelane>();
        tradeLane->SetLane(ringID, offset, nextRingID);
        leader.Directives.emplace_front(tradeLane);
        return true;
    }

    // Only a single ship can launch from a dock. On a heartbeat, a ship that uses moors
    // launches at least 3500 m from the player, any other ship within DOCK_SEARCH_RANGE, and one
    // that cannot use berths only from a jump object. For an arriving player only ships that use
    // moors launch, at most 3500 m away and not from rings or gates.
    // Retail: 0x06f65900
    bool PlaceAtDock(const SpawnRequest* request, CSystemInfo* system,
                     const ArrivalFlags* methods, SpawnPlan* plan,
                     ReputationGroupID faction, const std::list<ContentNpcShipParams>* blocks)
    {
        constexpr float DOCK_SEARCH_RANGE = 2700.0f;
        constexpr float MOORING_DOCK_SEARCH_RANGE = 4000.0f;
        constexpr int DOCK_TARGET_PICKS = 3;

        if (blocks->size() != 1)
            return false;

        const bool* method = methods->data();
        unsigned int mask = (method[ARRIVAL_OBJECT_STATION] ? OBJ_STATION : 0u) |
                            (method[ARRIVAL_OBJECT_CAPITAL] ? OBJ_CAPITAL : 0u) |
                            (method[ARRIVAL_OBJECT_JUMP_GATE] ? OBJ_JUMP_GATE : 0u) |
                            (method[ARRIVAL_OBJECT_DOCKING_RING] ? OBJ_DOCKING_RING : 0u);
        const ContentNpcShipParams& block = blocks->front();
        if (request->Arrival)
            mask &= ~(OBJ_DOCKING_RING | OBJ_JUMP_MASK);

        const std::vector<unsigned int>& classes = block.ClassIDs;
        const bool usesMoors = Contains(classes, ID_CAN_USE_SMALL_MOORS) ||
                               Contains(classes, ID_CAN_USE_MEDIUM_MOORS) ||
                               Contains(classes, ID_CAN_USE_LARGE_MOORS);
        plan->DockTarget = NO_OBJECT_ID;
        if (!usesMoors)
        {
            if (request->Arrival)
                return false;
            if (!Contains(classes, ID_CAN_USE_BERTHS) &&
                (mask & OBJ_JUMP_MASK) == 0)
                return false;
        }
        const float range = usesMoors ? MOORING_DOCK_SEARCH_RANGE : DOCK_SEARCH_RANGE;

        std::vector<SpacePopExclusionSphere> spheres(request->ExclusionSpheres.begin(),
                                                     request->ExclusionSpheres.end());
        AddOtherPlayerSpheres(system, request, &spheres);
        const Vector& from = request->Placement.Position;
        for (int attempt = 0; attempt < DOCK_TARGET_PICKS; ++attempt)
        {
            plan->DockTarget = system->PickDockTarget(classes, faction,
                                                      plan->DockTarget, from, range, mask);
            if (!IsSetID(plan->DockTarget))
                continue;
            Vector position;
            Matrix orientation;
            pub::SpaceObj::GetLocation(plan->DockTarget, position, orientation);
            if (!IsOutsideSpheres(position, spheres))
                continue;

            const double dx = (double)position.x - from.x;
            const double dy = (double)position.y - from.y;
            const double dz = (double)position.z - from.z;
            const double distanceSq = (dz * dz + dy * dy) + dx * dx;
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

    // Where a cruising formation appears and where it flies to.
    struct CruiseRoute
    {
        Vector Start;
        Vector Destination;
    };

    // On a segment of the zone's patrol path. Sets the path, its direction and its next point
    // in the plan.
    bool FindPathCruiseRoute(const SpawnRequest* request, CSystemInfo* system,
                             const SystemZone* zone, double zoneCreationDistance,
                             std::vector<SpacePopExclusionSphere>* spheres, SpawnPlan* plan,
                             CruiseRoute* outRoute)
    {
        // Metres, for an arriving player.
        constexpr float ARRIVAL_PATROL_PATH_EXCLUSION = 200.0f;

        // A path that does not pass through the zone has no segment in it.
        if (zone == nullptr)
            return false;
        PatrolPath* const path = zone->GetPath();
        if (path == nullptr)
        {
            LogPathlessPatrolZone(system, zone, "no path_label");
            return false;
        }
        std::vector<PatrolPathSegment> segments;
        path->GetZoneSegments(zone->ZoneID, &segments);
        if (segments.empty())
        {
            LogPathlessPatrolZone(system, zone, "its path has no segment in it");
            return false;
        }

        const Vector& requestPosition = request->Placement.Position;
        const SpacePopExclusionSphere around = {
            requestPosition.x, requestPosition.y, requestPosition.z,
            request->Arrival ? ARRIVAL_PATROL_PATH_EXCLUSION : s_PatrolPathMinDistance};
        spheres->push_back(around);
        const PatrolPathSegment& segment = segments[RandomIndex((int)segments.size())];
        if (!FindSegmentSpawnPoint(*spheres, zone, (float)zoneCreationDistance, requestPosition,
                                   path->Points[(size_t)segment.FirstPoint],
                                   path->Points[(size_t)segment.SecondPoint],
                                   &outRoute->Start, &outRoute->Destination,
                                   &plan->PathDirection, system))
            return false;
        plan->Path = path;
        plan->PathTargetPoint = plan->PathDirection == 1 ? segment.SecondPoint : segment.FirstPoint;
        return true;
    }

    // On a sphere around the player, outside the smallest distance to him.
    bool FindSphereCruiseRoute(const SpawnRequest* request, CSystemInfo* system,
                               const SystemZone* zone, double zoneCreationDistance,
                               std::vector<SpacePopExclusionSphere>* spheres,
                               CruiseRoute* outRoute)
    {
        // The formation appears around the place where the player is after the first time, and
        // flies to the place where he is after the second.
        constexpr float CRUISE_CENTER_LEAD_SECONDS = 5.0f;
        constexpr float CRUISE_LOOK_LEAD_SECONDS = 7.0f;

        const Vector& requestPosition = request->Placement.Position;
        Vector center;
        Vector lookFrom;
        float radius;
        float minDistance;
        if (request->Arrival)
        {
            radius = (float)(RandomUnit() * s_ArrivalRadiusSpan +
                             s_ArrivalRadiusMin);
            center = requestPosition;
            lookFrom = requestPosition;
            minDistance = (float)s_ArrivalRadiusMin;
        }
        else
        {
            radius = (float)(RandomUnit() * SPAWN_RADIUS_JITTER + s_SpawnRadius);
            center = requestPosition + request->Velocity * CRUISE_CENTER_LEAD_SECONDS;
            lookFrom = requestPosition + request->Velocity * CRUISE_LOOK_LEAD_SECONDS;
            minDistance = (float)s_SpawnRadius;
        }
        const SpacePopExclusionSphere around = {requestPosition.x, requestPosition.y,
                                                requestPosition.z, minDistance};
        spheres->push_back(around);
        return FindSphereSpawnPoint(*spheres, zone, (float)zoneCreationDistance, center, radius,
                                    lookFrom, s_CruiseDestinationRadius, s_CruiseBandHeight,
                                    &outRoute->Start, &outRoute->Destination, system);
    }

    // Level and with the nose towards the destination.
    Matrix GetCruiseOrientation(const CruiseRoute& route)
    {
        const Vector delta = route.Start - route.Destination;
        const double invLength = 1.0 / std::sqrt(
            ((double)delta.x * delta.x + (double)delta.z * delta.z) +
            (double)delta.y * delta.y);
        Vector forward;
        forward.x = (float)(delta.x * invLength);
        forward.y = (float)(delta.y * invLength);
        forward.z = (float)(delta.z * invLength);
        const double y0 = (double)forward.y * 0.0f;
        const double rightX = forward.z - y0;
        const double rightY = (double)forward.x * 0.0f - (double)forward.z * 0.0f;
        const double rightZ = y0 - forward.x;
        const float invRight = (float)(
            1.0 / std::sqrt((rightX * rightX + rightY * rightY) + rightZ * rightZ));
        const Vector right = {(float)(rightX * invRight), (float)(rightY * invRight),
                              (float)(rightZ * invRight)};
        const Vector up = FormationUp(right, forward);
        return BuildColumnMatrix(right, up, forward);
    }

    // A patrol path leader appears on the path of the zone, any other formation on a sphere
    // around the player. The leader gets a flight to the destination.
    // Retail: 0x06f64800
    bool PlaceCruising(const SpawnRequest* request, CSystemInfo* system, const SystemZone* zone,
                       double zoneCreationDistance, SpawnPlan* plan,
                       std::list<ContentNpcShipParams>* blocks)
    {
        // For a patrol path and for any other flight.
        constexpr float PATH_GOTO_RANGE = 500.0f;
        constexpr float CRUISE_GOTO_RANGE = 100.0f;

        std::vector<SpacePopExclusionSphere> spheres;
        AddOtherPlayerSpheres(system, request, &spheres);
        spheres.insert(spheres.end(), request->ExclusionSpheres.begin(), request->ExclusionSpheres.end());

        CruiseRoute route;
        const bool pathLeader = blocks->front().GuideDesc->Type == GUIDE_TYPE_PATROL_PATH;
        const bool found =
            pathLeader ? FindPathCruiseRoute(request, system, zone, zoneCreationDistance, &spheres,
                                             plan, &route)
                       : FindSphereCruiseRoute(request, system, zone, zoneCreationDistance,
                                               &spheres, &route);
        if (!found)
            return false;

        plan->Position = route.Start;
        plan->Kind = SPAWN_PLAN_CRUISE;
        plan->Destination = route.Destination;
        blocks->front().Position = route.Start;
        SetBlocksOrientation(blocks, GetCruiseOrientation(route));

        const RefHandle<CObjListGotoVec> gotoVec = MakeRef<CObjListGotoVec>();
        gotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        const float range = pathLeader ? PATH_GOTO_RANGE : CRUISE_GOTO_RANGE;
        gotoVec->SetDestination(route.Destination, range, -1.0f, NO_OBJECT_ID, false, false);
        gotoVec->Op.FlyThrough = 1;
        blocks->front().Directives.emplace_front(gotoVec);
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
    bool PlaceBuzzing(const SpawnRequest* request, CSystemInfo* system, const SystemZone* zone,
                      double zoneCreationDistance, SpawnPlan* plan,
                      std::list<ContentNpcShipParams>* blocks)
    {
        const Vector velocity = request->Velocity;
        std::vector<SpacePopExclusionSphere> spheres;
        spheres.insert(spheres.end(), request->ExclusionSpheres.begin(), request->ExclusionSpheres.end());
        AddOtherPlayerSpheres(system, request, &spheres);

        const Vector& requestPosition = request->Placement.Position;
        const float speedSq = (float)(
            ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
            (double)velocity.z * velocity.z);
        const double speed = FastLength(speedSq);
        Vector center;
        Vector lookFrom;
        float radius;
        if (speed <= BUZZ_SLOW_SPEED)
        {
            center = requestPosition;
            lookFrom = requestPosition;
            radius = (float)(RandomUnit() * SPAWN_RADIUS_JITTER + s_SpawnRadius);
        }
        else
        {
            // The point behind the player gives the direction even on a vertical path.
            const Vector direction = UnitDirection(velocity);
            const float aheadDistance = (float)(speed * BUZZ_LEAD_SECONDS + s_SpawnRadius);
            center = requestPosition + direction * aheadDistance;
            lookFrom = requestPosition - direction * BUZZ_REAR_DISTANCE;
            const Vector trackDirection = UnitDirection(center - lookFrom);
            const Vector right = FormationRight(trackDirection);
            if (right.x == 0.0 && right.y == 0.0 && right.z == 0.0)
            {
                // A vertical path has no right axis.
                center = requestPosition;
                radius = (float)(RandomUnit() * SPAWN_RADIUS_JITTER + s_SpawnRadius);
            }
            else
            {
                const Vector up = FormationUp(UnitDirection(right), trackDirection);
                center += up * BUZZ_TRACK_HEIGHT;
                radius = BUZZ_SPHERE_RADIUS;
            }
        }
        if (!request->Arrival)
        {
            const SpacePopExclusionSphere around = {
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

        const Vector forward = UnitDirection(spawnPosition - destination);
        const Vector right = UnitDirection(FormationRight(forward));
        const Vector up = FormationUp(right, forward);
        SetBlocksOrientation(blocks, BuildColumnMatrix(right, up, forward));

        leader.Position += up * BUZZ_LEADER_RISE;

        const RefHandle<CObjListGotoVec> gotoVec = MakeRef<CObjListGotoVec>();
        gotoVec->SetDestination(destination, BUZZ_GOTO_RANGE, -1.0f, NO_OBJECT_ID, false, false);
        gotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
        gotoVec->Op.FlyThrough = 1;
        leader.Directives.emplace_front(gotoVec);
        return true;
    }
} // namespace

// Tries the arrival methods of the formation in random order. One failed launch rules out all
// docks.
// Retail: 0x06f65f10
bool __cdecl PlaceSpawnFormation(const SpawnRequest* request, CSystemInfo* system,
                                 const SystemZone* zone, double zoneCreationDistance,
                                 ArrivalFlags methods, SpawnPlan* plan,
                                 ReputationGroupID faction,
                                 std::list<ContentNpcShipParams>* blocks)
{
    if (request->Arrival)
    {
        // Arriving ships can cruise in or, without a patrol path, buzz the player, but do not
        // come out of a trade lane.
        methods[ARRIVAL_CRUISE] = true;
        const CGuideDescBase* desc = blocks->front().GuideDesc;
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

namespace
{
    WorldObjectID PickLeaderDockTarget(CSystemInfo* system, const ContentNpcShipParams* leader,
                                       WorldObjectID excludeID, const Vector& position,
                                       float range)
    {
        const unsigned int mask = OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                                  OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING;
        const ReputationGroupID affiliation = leader->ReputationHandle->GetAffiliation();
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
    PathPointRange GetTargetRange(const SpawnPlan& plan, bool ahead)
    {
        const int lastPoint = (int)plan.Path->Points.size() - 1;
        if ((plan.Path->Usage & PATH_USAGE_TRADE) == 0)
            return {0, lastPoint};
        const bool isForward = plan.PathDirection == 1;
        if (isForward == ahead)
            return {plan.PathTargetPoint, lastPoint};
        return {0, plan.PathTargetPoint};
    }

    // 0 for a target that is not found.
    struct GuideTargets
    {
        WorldObjectID Origin = NO_OBJECT_ID;
        WorldObjectID Destination = NO_OBJECT_ID;
    };

    GuideTargets PickTargetsFromDock(CSystemInfo* system, const SpawnPlan& plan,
                                     const ContentNpcShipParams* leader, bool wander)
    {
        GuideTargets targets;
        targets.Origin = plan.DockTarget;
        targets.Destination = wander ? plan.DockTarget
                                     : PickLeaderDockTarget(system, leader, plan.DockTarget,
                                                            ANYWHERE, NO_RANGE_LIMIT);
        return targets;
    }

    // A destination near anchor, or near the far end of a lane that has an end near it.
    WorldObjectID PickDestinationBeyondLane(CSystemInfo* system, const TradeLane* lane,
                                            const Vector& anchor, WorldObjectID originID,
                                            const ContentNpcShipParams* leader)
    {
        std::vector<TradeLane*> nearbyLanes;
        system->FindTradeLanesNear(anchor, TARGET_SEARCH_RANGE, &nearbyLanes);
        const bool oneLane = nearbyLanes.size() == 1;
        if (RandomUnit() < NEAR_TARGET_CHANCE || oneLane)
        {
            const WorldObjectID target =
                PickLeaderDockTarget(system, leader, originID, anchor, TARGET_SEARCH_RANGE);
            if (target != NO_OBJECT_ID)
                return target;
        }

        nearbyLanes.erase(std::remove(nearbyLanes.begin(), nearbyLanes.end(), lane),
                          nearbyLanes.end());
        while (!nearbyLanes.empty())
        {
            const int pick = RandomIndex((int)nearbyLanes.size());
            const TradeLane* other = nearbyLanes[(size_t)pick];
            nearbyLanes.erase(nearbyLanes.begin() + pick);
            const Vector toStart = other->StartPosition - anchor;
            const Vector toEnd = other->EndPosition - anchor;
            const double startSq = ((double)toStart.z * toStart.z +
                                    (double)toStart.y * toStart.y) +
                                   (double)toStart.x * toStart.x;
            const double endSq = ((double)toEnd.z * toEnd.z +
                                  (double)toEnd.y * toEnd.y) +
                                 (double)toEnd.x * toEnd.x;
            const Vector& farEnd = endSq > startSq ? other->EndPosition : other->StartPosition;
            const WorldObjectID target =
                PickLeaderDockTarget(system, leader, originID, farEnd, TARGET_SEARCH_RANGE);
            if (target != NO_OBJECT_ID)
                return target;
        }
        return PickLeaderDockTarget(system, leader, originID, ANYWHERE, NO_RANGE_LIMIT);
    }

    GuideTargets PickTargetsFromTradeLane(CSystemInfo* system, const SpawnPlan& plan,
                                          const ContentNpcShipParams* leader, bool wander)
    {
        TradeLane* lane;
        system->FindTradeLaneByRing(plan.RingID, &lane);

        const bool toLastRing =
            system->GetTradeLaneRingOrder(plan.RingID, plan.NextRingID) == 1;
        const Vector& ahead = toLastRing ? lane->EndPosition : lane->StartPosition;
        const Vector& behind = toLastRing ? lane->StartPosition : lane->EndPosition;

        GuideTargets targets;
        targets.Origin =
            PickLeaderDockTarget(system, leader, NO_OBJECT_ID, behind, TARGET_SEARCH_RANGE);
        if (wander)
        {
            if (targets.Origin == NO_OBJECT_ID)
                targets.Origin = PickLeaderDockTarget(system, leader, NO_OBJECT_ID, ANYWHERE,
                                                      NO_RANGE_LIMIT);
            targets.Destination = targets.Origin;
            return targets;
        }
        targets.Destination = PickDestinationBeyondLane(system, lane, ahead, targets.Origin, leader);
        if (targets.Origin == NO_OBJECT_ID)
            targets.Origin = PickLeaderDockTarget(system, leader, targets.Destination, ANYWHERE,
                                                  NO_RANGE_LIMIT);
        return targets;
    }

    // plan->PathEndPoint gets a point of the destination; it stays as it is when the path has no
    // usable dock.
    GuideTargets PickTargetsOnPath(CSystemInfo* system, SpawnPlan* plan,
                                   const ContentNpcShipParams& leader)
    {
        constexpr float SECOND_TARGET_MIN_DISTANCE_SQ = 5000.0f;  // about 71 m
        PatrolPath* path = plan->Path;
        const ReputationGroupID affiliation = leader.ReputationHandle->GetAffiliation();
        const PathPointRange range = GetTargetRange(*plan, true);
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
            plan->PathEndPoint = points[RandomIndex((int)points.size())];

        PathPointRange originRange = GetTargetRange(*plan, false);
        if (path->Loop)
            originRange = {plan->PathTargetPoint, plan->PathEndPoint};
        targets.Origin = system->PickPathDockTarget(
            leader.ClassIDs, affiliation, targets.Destination, path, originRange.First,
            originRange.Last, SECOND_TARGET_MIN_DISTANCE_SQ, ANY_OBJECT_TYPE);
        if (targets.Origin == NO_OBJECT_ID)
            targets.Origin = targets.Destination;
        return targets;
    }

    GuideTargets PickTargetsAnywhere(CSystemInfo* system, const ContentNpcShipParams* leader)
    {
        GuideTargets targets;
        if (RandomUnit() < NEAR_TARGET_CHANCE)
            targets.Destination = PickLeaderDockTarget(system, leader, NO_OBJECT_ID,
                                                       leader->Position, TARGET_SEARCH_RANGE);
        if (targets.Destination == NO_OBJECT_ID)
            targets.Destination =
                PickLeaderDockTarget(system, leader, NO_OBJECT_ID, ANYWHERE, NO_RANGE_LIMIT);
        targets.Origin =
            PickLeaderDockTarget(system, leader, targets.Destination, ANYWHERE, NO_RANGE_LIMIT);
        return targets;
    }

    GuideTargets PickGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                  const ContentNpcShipParams* leader, bool wander)
    {
        if (plan->Kind == SPAWN_PLAN_DOCK)
            return PickTargetsFromDock(system, *plan, leader, wander);
        if (plan->Kind == SPAWN_PLAN_TRADELANE)
            return PickTargetsFromTradeLane(system, *plan, leader, wander);

        GuideTargets targets = plan->Path != nullptr ? PickTargetsOnPath(system, plan, *leader)
                                                     : PickTargetsAnywhere(system, leader);
        if (wander && targets.Origin == NO_OBJECT_ID)
            targets.Origin = targets.Destination;
        else if (wander && targets.Destination == NO_OBJECT_ID)
            targets.Destination = targets.Origin;
        return targets;
    }
} // namespace

// A ship from a dock starts there, one from a trade lane goes on from the end of the lane, and
// one on a patrol path stays on the path. plan->PathEndPoint gets the point of the destination.
// Retail: 0x06f63cc0
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   const ContentNpcShipParams* leader)
{
    CGuideDesc* desc = static_cast<CGuideDesc*>(leader->GuideDesc.Get());
    const GuideTargets targets =
        PickGuideTargets(system, plan, leader, desc->Type == GUIDE_TYPE_WANDER);
    desc->SetTargets(targets.Origin, targets.Destination,
                     leader->ReputationHandle->GetReputation());
}
