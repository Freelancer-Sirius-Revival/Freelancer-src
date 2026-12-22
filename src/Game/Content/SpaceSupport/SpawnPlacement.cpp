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
#include "Decomp/BitCast.h"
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
    int const NO_SHIP_REP = -1;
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
    // One more try always fails.
    constexpr unsigned int DESTINATION_DRAW_LIMIT = 3;
    constexpr double SPAWN_RADIUS_JITTER = 50.0;
    constexpr float TARGET_SEARCH_RANGE = 20000.0f;
    constexpr double NEAR_TARGET_CHANCE = 0.5;

    bool const TRUE_VALUE = true;
    bool const FALSE_VALUE = false;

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
    void AddLeaderDirective(CContentNpcShipParams* leader, CObjListDirective* directive)
    {
        leader->Directives.Items.push_front(directive);
        directive->AddRef();
    }

    // Keeps 300 m from the centre of every ship and more from large ones.
    // Retail: 0x06f61350
    bool IsClearOfObjects(Vector const* position, CSystemInfo* system)
    {
        unsigned int const systemID = system->GetSystemID();
        unsigned int const MAX_SHIPS = 64;
        unsigned int ids[MAX_SHIPS];
        unsigned int count;
        pub::System::ScanObjects(systemID, ids, MAX_SHIPS, *position, OBJECT_SCAN_RADIUS, OBJ_SHIP_MASK, count);
        for (unsigned int index = 0; index < count; ++index)
        {
            float radius;
            Vector center;
            if (pub::SpaceObj::GetRadius(ids[index], radius, center) != 0)
                continue;
            float const radiusSq = radius * radius;
            double const dx = (double)position->x - center.x;
            double const dy = (double)position->y - center.y;
            double const dz = (double)position->z - center.z;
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
    void GetSpherePoints(Vector const* center, float const* radius, Vector* out)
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
            double const r = *radius;
            float const y = (float)(r * directions[index].y);
            float const z = (float)(r * directions[index].z);
            out[index].x = (float)(r * directions[index].x + center->x);
            out[index].y = y + center->y;
            out[index].z = z + center->z;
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

    unsigned int const MAX_NEARBY_OBJECTS = 32;

    // Walks along the segment from the point nearest to position, in a random direction first
    // and then the other way. The point must be in all insideSpheres, outside all
    // outsideSpheres and avoidZones, near all nearZones, and have no ship or solar near it.
    // *outTarget is the end the ships fly to, and *outDirection is 1 when that is segmentEnd.
    // Retail: 0x06f61800
    bool FindSegmentSpawnPoint(std::vector<SpacePopExclusionSphere> const* outsideSpheres,
                               std::vector<SpacePopExclusionSphere> const* insideSpheres,
                               std::vector<SystemZone*> const* avoidZones,
                               std::vector<SystemZone*> const* nearZones, float maxZoneDistance,
                               Vector const* position, Vector const* segmentStart,
                               Vector const* segmentEnd, Vector* outPosition, Vector* outTarget,
                               int* outDirection, CSystemInfo* system)
    {
        Vector closest;
        DistanceSquaredToSegment(position, segmentStart, segmentEnd, &closest);
        Vector const delta = Subtract(*segmentEnd, *segmentStart);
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
            *outTarget = *segmentStart;
            oppositeTarget = *segmentEnd;
        }
        else
        {
            step = Scale(step, -s_PatrolPathStep);
            *outDirection = 1;
            *outTarget = *segmentEnd;
            oppositeTarget = *segmentStart;
        }

        bool found = false;
        for (int pass = 0; pass <= 2 && !found; ++pass)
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
                DistanceSquaredToSegment(outPosition, segmentStart, segmentEnd, &onSegment);
                if (IsAtSegmentEnd(onSegment, *segmentStart) || IsAtSegmentEnd(onSegment, *segmentEnd))
                    break;

                if (!TestExclusionSpheres(outPosition, insideSpheres, &TRUE_VALUE, &TRUE_VALUE))
                    continue;
                if (!TestExclusionSpheres(outPosition, outsideSpheres, &TRUE_VALUE, &FALSE_VALUE))
                    continue;

                bool zoneFailed = false;
                if (nearZones != nullptr)
                {
                    for (SystemZone* zone : *nearZones)
                    {
                        if (maxZoneDistance == NO_ZONE_DISTANCE_LIMIT)
                            continue;
                        if (pub::Zone::GetDistance(zone->ZoneID, *outPosition) > maxZoneDistance)
                        {
                            zoneFailed = true;
                            break;
                        }
                    }
                }
                if (zoneFailed)
                    continue;
                if (avoidZones != nullptr)
                {
                    for (SystemZone* zone : *avoidZones)
                    {
                        if (pub::Zone::ClassifyPoint(zone->ZoneID, *outPosition) <=
                            ZONE_CLASSIFY_INSIDE)
                        {
                            zoneFailed = true;
                            break;
                        }
                    }
                }
                if (zoneFailed)
                    continue;

                if (SpacePopGetSolarDetection())
                {
                    unsigned int const systemID = system->GetSystemID();
                    unsigned int ids[MAX_NEARBY_OBJECTS];
                    unsigned int count;
                    pub::System::ScanObjects(systemID, ids, MAX_NEARBY_OBJECTS, *outPosition, SPAWN_POINT_SCAN_RADIUS,
                                             OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, count);
                    if (count != 0)
                        continue;
                }
                if (IsClearOfObjects(outPosition, system))
                {
                    found = true;
                    break;
                }
            }
        }
        return found;
    }

    // Tries random points on the sphere. The point must be near the height of lookFrom, in all
    // insideSpheres, outside all outsideSpheres and near all nearZones. *outFrom is the
    // destination: a random point near lookFrom at the same height, with a clear segment to the
    // spawn point. avoidZones has no effect.
    // Retail: 0x06f61cb0
    bool FindSphereSpawnPoint(std::vector<SpacePopExclusionSphere> const* outsideSpheres,
                              std::vector<SpacePopExclusionSphere> const* insideSpheres,
                              std::vector<SystemZone*> const* avoidZones,
                              std::vector<SystemZone*> const* nearZones, float maxZoneDistance,
                              Vector center, float radius, Vector lookFrom, float cylinderRadius,
                              float cylinderHeight, Vector* outPosition, Vector* outFrom,
                              CSystemInfo* system)
    {
        Vector points[SPHERE_POINT_COUNT];
        GetSpherePoints(&center, &radius, points);
        std::vector<std::pair<unsigned int, unsigned int>> candidates;
        candidates.reserve(SPHERE_POINT_COUNT);
        double const halfHeight = cylinderHeight * 0.5;
        double const maxHeight = lookFrom.y + halfHeight;
        for (unsigned int azimuth = 0; azimuth < SPHERE_GRID_SIDE; ++azimuth)
        {
            for (unsigned int polar = 0; polar < SPHERE_GRID_SIDE; ++polar)
            {
                *outPosition = points[azimuth * SPHERE_GRID_SIDE + polar];
                bool fits = true;
                if (s_SpawnHeightBand)
                {
                    if (outPosition->y > maxHeight)
                        fits = false;
                    else if (lookFrom.y - halfHeight > outPosition->y)
                        fits = false;
                }
                if (!TestExclusionSpheres(outPosition, insideSpheres, &TRUE_VALUE, &TRUE_VALUE))
                    fits = false;
                if (TestExclusionSpheres(outPosition, outsideSpheres, &TRUE_VALUE, &FALSE_VALUE) && fits)
                    candidates.push_back(std::make_pair(azimuth, polar));
            }
        }

        bool found = false;
        while (!candidates.empty() && !found)
        {
            double const scaled = std::floor(
                (double)rand() * RAND_SCALE *
                    (double)(long long)(candidates.size() - 1) +
                0.5);
            size_t const pick = (size_t)(int)scaled;
            *outPosition = points[candidates[pick].first * SPHERE_GRID_SIDE +
                                  candidates[pick].second];
            candidates.erase(candidates.begin() + (std::ptrdiff_t)pick);

            bool zoneFailed = false;
            if (nearZones != nullptr)
            {
                for (SystemZone* zone : *nearZones)
                {
                    if (maxZoneDistance == NO_ZONE_DISTANCE_LIMIT)
                        continue;
                    if (pub::Zone::GetDistance(zone->ZoneID, *outPosition) > maxZoneDistance)
                    {
                        zoneFailed = true;
                        break;
                    }
                }
            }
            if (zoneFailed)
                continue;
            if (avoidZones != nullptr)
            {
                // A point in one of these zones is not rejected.
                for (SystemZone* zone : *avoidZones)
                {
                    if (pub::Zone::ClassifyPoint(zone->ZoneID, *outPosition) <=
                        ZONE_CLASSIFY_INSIDE)
                        break;
                }
            }

            for (int attempt = 1; attempt < 3 && !found; ++attempt)
            {
                unsigned int tries = 0;
                bool scanClear;
                do
                {
                    Vector const offset = RandomInsideCylinder(cylinderRadius, cylinderHeight);
                    Vector const around = s_DestinationAroundLookFrom ? lookFrom : *outPosition;
                    outFrom->x = around.x + offset.x;
                    outFrom->y = around.y + offset.y;
                    outFrom->z = around.z + offset.z;
                    outFrom->y = outPosition->y;
                    ++tries;
                    scanClear = true;
                    if (SpacePopGetSolarDetection())
                    {
                        unsigned int const systemID = system->GetSystemID();
                        unsigned int ids[MAX_NEARBY_OBJECTS];
                        unsigned int count;
                        pub::System::ScanObjects(systemID, ids, MAX_NEARBY_OBJECTS, *outFrom, SPAWN_POINT_SCAN_RADIUS,
                                                 OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK, count);
                        if (count != 0)
                            scanClear = false;
                    }
                } while (!scanClear && tries <= DESTINATION_DRAW_LIMIT);
                // The draw after the limit fails even when its scan is clear.
                if (scanClear && tries <= DESTINATION_DRAW_LIMIT && IsSegmentClear(outFrom, outPosition, system) &&
                    IsClearOfObjects(outPosition, system))
                {
                    found = true;
                }
            }
        }
        return found;
    }

    // The first ring from *index on that is farther than s_TradeLaneEntryDistance from
    // *position and has a ring behind it. False when there is none.
    // Retail: 0x06f62950
    bool FindLaneEntryRings(std::vector<TradeLaneRing> const* rings, int const* index,
                            int const* direction, Vector const* position, int* outRing,
                            int* outPrevRing)
    {
        unsigned int const count = (unsigned int)rings->size();
        int const current = *index;
        if ((unsigned int)current >= count)
        {
            *outRing = -1;
            *outPrevRing = -1;
            return false;
        }
        Vector const ringPosition = (*rings)[(size_t)current].Position;
        bool check = false;
        if (*direction == 1 && current != 0)
            check = true;
        else if (*direction == -1 && (unsigned int)current < count - 1)
            check = true;
        if (check)
        {
            double const dx = (double)ringPosition.x - position->x;
            double const dy = (double)ringPosition.y - position->y;
            double const dz = (double)ringPosition.z - position->z;
            double const lengthSq = (dz * dz + dy * dy) + dx * dx;
            float const lengthSqF = (float)lengthSq;
            int const bits = 0x5f3759df - (BitCast<int>(lengthSqF) >> 1);
            float const guess = BitCast<float>(bits);
            double const length =
                ((1.5f - (double)guess * guess * lengthSq * 0.5f) * guess) * lengthSq;
            if ((double)s_TradeLaneEntryDistance < length)
            {
                *outRing = current;
                *outPrevRing = current - *direction;
                return true;
            }
        }
        int const next = current + *direction;
        return FindLaneEntryRings(rings, &next, direction, position, outRing, outPrevRing);
    }

    // The rings where the ships of the request enter the lane, looking from the ring nearest to
    // the player towards the far end of the lane. True when a player can see the end of the
    // lane they come from; for a player in the middle of the lane, or a request for other
    // zones, it is true when no player can see it.
    // Retail: 0x06f62ab0
    bool PickLaneEntry(CSystemInfo* system, std::vector<TradeLaneRing> const* rings,
                       SpawnRequest const* request, bool const* isInLaneZone, int* outRing,
                       int* outPrevRing)
    {
        Vector const& position = request->Placement.Position;
        int nearest = -1;
        float nearestDistanceSq = -1.0f;
        int index = 0;
        for (std::vector<TradeLaneRing>::const_iterator ring = rings->begin(); ring != rings->end();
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

        int const lastRing = (int)rings->size() - 1;
        bool middle;
        if (request->ZoneList != SPAWN_ZONES_AT_SHIP)
            middle = true;
        else if (!*isInLaneZone || nearest == 0 || nearest == lastRing)
            middle = false;
        else
            middle = true;

        Vector end;
        if (nearest == 0)
        {
            int start = 0;
            int direction = 1;
            if (!FindLaneEntryRings(rings, &start, &direction, &position, outRing, outPrevRing))
                return false;
            end = rings->front().Position;
        }
        else if (nearest == lastRing)
        {
            int start = nearest;
            int direction = -1;
            if (!FindLaneEntryRings(rings, &start, &direction, &position, outRing, outPrevRing))
                return false;
            end = rings->back().Position;
        }
        else
        {
            int firstDirection;
            int secondDirection;
            if (RandomIndex(2) == 1)
            {
                firstDirection = 1;
                secondDirection = -1;
            }
            else
            {
                firstDirection = -1;
                secondDirection = 1;
            }
            int start = nearest;
            if (!FindLaneEntryRings(rings, &start, &firstDirection, &position, outRing, outPrevRing))
            {
                int secondStart = nearest;
                if (!FindLaneEntryRings(rings, &secondStart, &secondDirection, &position, outRing,
                                        outPrevRing))
                {
                    return false;
                }
            }
            end = *outPrevRing > *outRing ? rings->back().Position : rings->front().Position;
        }

        float radius = 4000.0f;
        float nearestPlayerSq;
        if (system->IsPlayerShipNear(&end, &radius, &nearestPlayerSq))
            return !middle;
        float maxDistance = 4000.0f;
        float coneAngle = 70.0f;
        if (system->IsSeenByPlayerShip(&end, &maxDistance, &coneAngle))
            return !middle;
        float objectRadius = 4000.0f;
        if (system->IsNearPlayerTradeLaneEndRing(&end, &objectRadius))
            return !middle;
        return middle;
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
                              Vector* outPosition, Matrix* outOrientation, float const* offset)
    {
        constexpr float LANE_SEARCH_RADIUS = 5000.0f;
        constexpr double LANE_TRAFFIC_CLEARANCE = 15000.0;
        constexpr float LANE_END_COOLDOWN = 7.0f;  // seconds
        constexpr float LANE_SIDE_OFFSET = 255.0f;  // metres along the y axis of the ring

        std::vector<std::vector<TradeLaneRing>> lanes;
        *outRingID = 0;
        bool inLaneZone;
        if (zone != nullptr && zone->Tradelane && request->ZoneList == SPAWN_ZONES_AT_SHIP)
        {
            inLaneZone = true;
            system->FindTradeLaneRingListsNear(&request->Placement.Position, LANE_SEARCH_RADIUS, &lanes);
            std::vector<std::vector<TradeLaneRing>>::iterator lane = lanes.begin();
            while (lane != lanes.end())
            {
                // Only lanes that start in the zone.
                if (!(pub::Zone::ClassifyPoint(zone->ZoneID, lane->front().Position) > (float)ZONE_CLASSIFY_INSIDE))
                    ++lane;
                else
                    lane = lanes.erase(lane);
            }
        }
        else
        {
            inLaneZone = false;
            system->FindTradeLaneRingListsNear(&request->Placement.Position, LANE_SEARCH_RADIUS, &lanes);
        }
        if (lanes.empty())
            return;

        for (;;)
        {
            if (lanes.empty())
            {
                *outNextRingID = 0;
                *outRingID = 0;
                return;
            }
            std::vector<std::vector<TradeLaneRing>>::iterator lane = PickLane(&lanes);
            int ringIndex;
            int prevRingIndex;
            while (!PickLaneEntry(system, &*lane, request, &inLaneZone, &ringIndex, &prevRingIndex))
            {
                lanes.erase(lane);
                if (lanes.empty())
                {
                    *outNextRingID = 0;
                    *outRingID = 0;
                    return;
                }
                lane = PickLane(&lanes);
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

            bool nearLaneEnd = false;
            if (prevRingIndex < ringIndex)
            {
                nearLaneEnd = ringIndex == 1 || ringIndex == 2;
            }
            else if (prevRingIndex > ringIndex)
            {
                int const count = (int)rings.size();
                nearLaneEnd = ringIndex == count - 2 || ringIndex == count - 3;
            }

            Matrix const ringMatrix = ringOrientation;
            double const dot = ((double)laneDirection.x * ringOrientation.e[0][2] +
                                (double)laneDirection.y * ringOrientation.e[1][2]) +
                               (double)laneDirection.z * ringOrientation.e[2][2];
            bool const forward = dot < 0.0;
            int const direction = forward ? 1 : -1;

            Vector local;
            local = {0.0f, 0.0f, forward ? -*offset : *offset};
            Vector const rotated = RotateVector(ringMatrix, local);
            Vector axisPoint;
            axisPoint.x = rotated.x + ringPosition.x;
            axisPoint.y = rotated.y + ringPosition.y;
            axisPoint.z = rotated.z + ringPosition.z;

            int leaveDirection = direction;
            float const leaveTime =
                (float)system->GetTimeSinceLaneLeave(&leaveDirection, outRingID);
            float shipDistance = 0.0f;
            int shipDirection = direction;
            bool reject = false;
            if (system->GetLaneShipDistance(&shipDirection, outRingID, &axisPoint, &shipDistance) &&
                !(std::fabs((double)shipDistance) > LANE_TRAFFIC_CLEARANCE))
            {
                reject = true;
            }
            // Negative when no ship has left the lane yet.
            else if (nearLaneEnd && !(leaveTime >= LANE_END_COOLDOWN) && !(leaveTime < 0.0f))
            {
                reject = true;
            }
            if (reject)
            {
                lanes.erase(lane);
                continue;
            }

            Vector localOffset;
            localOffset.x = 0.0f;
            if (forward)
            {
                localOffset.y = LANE_SIDE_OFFSET;
                localOffset.z = -*offset;
                *outOrientation = ringOrientation;
            }
            else
            {
                // Turned around, but the offset is in the axes of the ring.
                *outOrientation = ringOrientation;
                for (int row = 0; row < 3; ++row)
                {
                    outOrientation->e[row][0] = -ringOrientation.e[row][0];
                    outOrientation->e[row][2] = -ringOrientation.e[row][2];
                }
                localOffset.y = -LANE_SIDE_OFFSET;
                localOffset.z = *offset;
            }
            Vector const worldOffset = RotateVector(ringMatrix, localOffset);
            outPosition->x = worldOffset.x + ringPosition.x;
            outPosition->y = worldOffset.y + ringPosition.y;
            outPosition->z = worldOffset.z + ringPosition.z;
            return;
        }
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

    void SetBlocksOrientation(std::list<CContentNpcShipParams>* blocks, Matrix const& orientation)
    {
        for (CContentNpcShipParams& block : *blocks)
        {
            block.Orientation = orientation;
        }
    }

    // Retail: 0x06f65d20
    bool PlaceOnTradeLane(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                          SpawnPlan* plan, std::list<CContentNpcShipParams>* blocks)
    {
        float const offset =
            request->ZoneList == SPAWN_ZONES_AHEAD ? 0.0f : s_TradeLaneArrivalOffset;
        unsigned int ringID;
        unsigned int nextRingID;
        Vector position;
        Matrix orientation;
        PickTradeLaneArrival(system, zone, request, &ringID, &nextRingID, &position, &orientation,
                             &offset);
        if (ringID == 0)
            return false;

        Vector ringPosition;
        Matrix ringOrientation;
        pub::SpaceObj::GetLocation(ringID, ringPosition, ringOrientation);
        if (!TestExclusionSpheres(&ringPosition, &request->ExclusionSpheres, &TRUE_VALUE, &FALSE_VALUE))
            return false;

        plan->RingID = ringID;
        plan->NextRingID = nextRingID;
        plan->Kind = SPAWN_PLAN_TRADELANE;
        CContentNpcShipParams& leader = blocks->front();
        leader.Position = position;
        leader.Orientation = orientation;

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_INSTANT_TRADELANE, &directive.Pointer);
        static_cast<CObjListInstantTradelane*>(directive.Pointer)->SetLane(&ringID, offset,
                                                                           &nextRingID);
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
                     unsigned int faction, std::list<CContentNpcShipParams>* blocks)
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
        CContentNpcShipParams const& block = blocks->front();
        if (request->Arrival)
            mask &= ~(OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE);

        bool canLaunch = true;
        bool useEncounterRange = false;
        float range = 0.0f;
        std::vector<unsigned int> const& classes = block.ClassIDs;
        if (Contains(classes, ID_CAN_USE_SMALL_MOORS) || Contains(classes, ID_CAN_USE_MEDIUM_MOORS) ||
            Contains(classes, ID_CAN_USE_LARGE_MOORS))
        {
            range = MOORING_DOCK_SEARCH_RANGE;
            useEncounterRange = false;
        }
        else if (Contains(classes, ID_CAN_USE_BERTHS))
        {
            if (request->Arrival)
            {
                canLaunch = false;
            }
            else
            {
                range = g_EncounterPlacementRange;
                useEncounterRange = true;
            }
        }
        else if (request->Arrival || (mask & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) == 0)
        {
            canLaunch = false;
        }
        else
        {
            range = g_EncounterPlacementRange;
            useEncounterRange = true;
        }

        plan->DockTarget = 0;
        std::vector<SpacePopExclusionSphere> spheres;
        bool found = false;
        for (int attempt = 0; attempt < DOCK_TARGET_PICKS; ++attempt)
        {
            if (found || !canLaunch)
                break;
            plan->DockTarget = system->PickDockTarget(&block.ClassIDs, &NO_SHIP_REP, &faction,
                                                      &plan->DockTarget,
                                                      &request->Placement.Position, range,
                                                      &mask);
            if (!IsSetID(plan->DockTarget))
                continue;
            Vector position;
            Matrix orientation;
            pub::SpaceObj::GetLocation(plan->DockTarget, position, orientation);
            if (spheres.empty())
            {
                spheres.insert(spheres.end(), request->ExclusionSpheres.begin(), request->ExclusionSpheres.end());
                AddOtherPlayerSpheres(system, request, &spheres);
            }
            if (!TestExclusionSpheres(&position, &spheres, &TRUE_VALUE, &FALSE_VALUE))
                continue;

            Vector const& from = request->Placement.Position;
            double const dx = (double)position.x - from.x;
            double const dy = (double)position.y - from.y;
            double const dz = (double)position.z - from.z;
            double const distanceSq = (dz * dz + dy * dy) + dx * dx;
            if (useEncounterRange)
            {
                if ((double)g_EncounterPlacementRange * g_EncounterPlacementRange <
                    distanceSq)
                    continue;
            }
            else if (!request->Arrival)
            {
                if (distanceSq < DOCK_LAUNCH_DISTANCE_SQ)
                    continue;
            }
            else
            {
                if (distanceSq > DOCK_LAUNCH_DISTANCE_SQ)
                    continue;
            }
            plan->Kind = SPAWN_PLAN_DOCK;
            found = true;
        }
        return found;
    }

    // A patrol path leader appears on the path of the zone, any other formation on a sphere
    // around the player. The leader gets a flight to the destination.
    // Retail: 0x06f64800
    bool PlaceCruising(SpawnRequest const* request, CSystemInfo* system, SystemZone* zone,
                       double const* zoneCreationDistance, SpawnPlan* plan,
                       std::list<CContentNpcShipParams>* blocks)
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
        std::vector<SystemZone*> zones;
        if (zone != nullptr)
            zones.push_back(zone);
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
            found = FindSegmentSpawnPoint(&spheres, nullptr, nullptr, &zones,
                                           (float)(*zoneCreationDistance),
                                           &requestPosition,
                                           &path->Points[(size_t)segment->FirstPoint],
                                           &path->Points[(size_t)segment->SecondPoint],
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
                Vector ahead;
                ahead.x = request->Velocity.x * CRUISE_LOOK_LEAD_SECONDS;
                ahead.y = request->Velocity.y * CRUISE_LOOK_LEAD_SECONDS;
                ahead.z = request->Velocity.z * CRUISE_LOOK_LEAD_SECONDS;
                lookFrom = Add(requestPosition, ahead);
                SpacePopExclusionSphere const around = {
                    requestPosition.x, requestPosition.y, requestPosition.z,
                    (float)s_SpawnRadius};
                spheres.push_back(around);
            }
            found = FindSphereSpawnPoint(&spheres, nullptr, nullptr, &zones,
                                          (float)(*zoneCreationDistance), center, radius,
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
        objListGotoVec->SetDestination(&destination, range, -1.0f, 0, false, false);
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
                      double const* zoneCreationDistance, SpawnPlan* plan,
                      std::list<CContentNpcShipParams>* blocks)
    {
        Vector const velocity = request->Velocity;
        std::vector<SpacePopExclusionSphere> spheres;
        std::vector<SystemZone*> zones;
        zones.push_back(zone);
        spheres.insert(spheres.end(), request->ExclusionSpheres.begin(), request->ExclusionSpheres.end());
        AddOtherPlayerSpheres(system, request, &spheres);

        Vector const& requestPosition = request->Placement.Position;
        float const speedSq = (float)(
            ((double)velocity.x * velocity.x + (double)velocity.y * velocity.y) +
            (double)velocity.z * velocity.z);
        double const speed = FastReciprocalSqrt(speedSq) * speedSq;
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
        if (!FindSphereSpawnPoint(&spheres, nullptr, nullptr, &zones,
                                  (float)(*zoneCreationDistance), center, radius,
                                  lookFrom, BUZZ_DESTINATION_RADIUS, BUZZ_DESTINATION_HEIGHT, &spawnPosition, &destination, system))
        {
            return false;
        }

        plan->Position = spawnPosition;
        plan->Kind = SPAWN_PLAN_BUZZ;
        plan->Destination = destination;
        CContentNpcShipParams& leader = blocks->front();
        leader.Position = spawnPosition;

        Vector const forward = UnitDirection(SubtractVectors(spawnPosition, destination));
        Vector const right = UnitDirection(FormationRight(forward));
        Vector const up = FormationUp(right, forward);
        SetBlocksOrientation(blocks, BuildColumnMatrix(right, up, forward));

        leader.Position = Add(leader.Position, Scale(up, BUZZ_LEADER_RISE));

        RefHandle<CObjListDirective> directive;
        CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
        CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
        objListGotoVec->SetDestination(&destination, BUZZ_GOTO_RANGE, -1.0f, 0, false, false);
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
                                 SystemZone* zone, double const* zoneCreationDistance,
                                 ArrivalFlags methods, SpawnPlan* plan,
                                 unsigned int const* faction,
                                 std::list<CContentNpcShipParams>* blocks)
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
            PlaceAtDock(request, system, &methods, plan, *faction, blocks);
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
    unsigned int PickLeaderDockTarget(CSystemInfo* system, CContentNpcShipParams* leader,
                                      unsigned int const* excludeID, Vector const* position,
                                      float range)
    {
        unsigned int const mask = OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_STATION | OBJ_AIRLOCK_GATE |
                                  OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING;
        unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
        return system->PickDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &affiliation, excludeID,
                                      position, range, &mask);
    }

    // Drops the points outside first to last. -1 is not a wildcard here.
    void KeepPointsInRange(std::vector<int>* points, int first, int last)
    {
        std::vector<int>::iterator it = points->begin();
        while (it != points->end())
        {
            if (*it < first || *it > last)
                it = points->erase(it);
            else
                ++it;
        }
    }
} // namespace

// A ship from a dock starts there, one from a trade lane goes on from the end of the lane, and
// one on a patrol path stays on the path. plan->PathPoint gets the point of the first target.
// Retail: 0x06f63cc0
void __cdecl SetLeaderGuideTargets(CSystemInfo* system, SpawnPlan* plan,
                                   CContentNpcShipParams* leader)
{
    constexpr float SECOND_TARGET_MIN_DISTANCE_SQ = 5000.0f;

    CGuideDesc* desc = static_cast<CGuideDesc*>(leader->GuideDesc.Pointer);
    bool const wander = desc->Type == GUIDE_TYPE_WANDER;
    Vector origin = {0.0f, 0.0f, 0.0f};

    if (plan->Kind == SPAWN_PLAN_DOCK)
    {
        unsigned int dockTarget = plan->DockTarget;
        unsigned int target2 = 0;
        if (wander)
        {
            target2 = dockTarget;
        }
        else if (plan->Path != nullptr)
        {
            PatrolPath* path = plan->Path;
            int first = -1;
            int last = -1;
            if ((path->Usage & PATH_USAGE_TRADE) != 0)
            {
                if (plan->PathDirection == 1)
                {
                    first = plan->PathTargetPoint;
                }
                else
                {
                    first = 0;
                    last = plan->PathTargetPoint;
                }
            }
            unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
            target2 = system->PickPathDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &affiliation,
                                                 &dockTarget, path, first, last, 0.0f,
                                                 &ANY_OBJECT_TYPE);
            std::vector<int> points;
            path->GetObjectPointIndices(&target2, &points);
            KeepPointsInRange(&points, first, last);
            // PathPoint stays -1 without a point. A dock launch never has a path, so this
            // branch is not reached.
            if (!points.empty())
                plan->PathPoint = points.data()[RandomIndex((int)points.size())];
            if (target2 == 0)
                target2 = dockTarget;
        }
        else
        {
            target2 = PickLeaderDockTarget(system, leader, &dockTarget, &origin, -1.0f);
        }
        int const rep = leader->ReputationHandle->GetReputation();
        desc->SetTargets(&dockTarget, &target2, &rep);
        return;
    }

    if (plan->Kind == SPAWN_PLAN_TRADELANE)
    {
        unsigned int target2 = 0;
        unsigned int target1 = 0;
        TradeLane* lane;
        system->FindTradeLaneByRing(&plan->RingID, &lane);
        int const order = system->GetTradeLaneRingOrder(&plan->RingID, &plan->NextRingID);
        Vector anchor;
        if (order == -1)
        {
            anchor = lane->StartPosition;
            target2 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &lane->EndPosition,
                                           TARGET_SEARCH_RANGE);
        }
        else if (order == 0)
        {
            return;
        }
        else if (order == 1)
        {
            anchor = lane->EndPosition;
            target2 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &lane->StartPosition,
                                           TARGET_SEARCH_RANGE);
        }

        if (wander)
        {
            if (target2 == 0)
                target2 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &origin, -1.0f);
            target1 = target2;
        }
        else
        {
            std::vector<TradeLane*> nearbyLanes;
            system->FindTradeLanesNear(&anchor, TARGET_SEARCH_RANGE, &nearbyLanes);
            bool const oneLane = nearbyLanes.size() == 1;
            if ((double)rand() * RAND_SCALE < NEAR_TARGET_CHANCE || oneLane)
                target1 = PickLeaderDockTarget(system, leader, &target2, &anchor, TARGET_SEARCH_RANGE);
            std::vector<TradeLane*>::iterator own =
                std::find(nearbyLanes.begin(), nearbyLanes.end(), lane);
            if (own != nearbyLanes.end())
                nearbyLanes.erase(own);
            while (target1 == 0)
            {
                if (nearbyLanes.empty())
                {
                    target1 = PickLeaderDockTarget(system, leader, &target2, &origin, -1.0f);
                    break;
                }
                int const pick = RandomIndex((int)nearbyLanes.size());
                TradeLane* other = nearbyLanes[(size_t)pick];
                Vector const toStart = Subtract(other->StartPosition, anchor);
                Vector const toEnd = Subtract(other->EndPosition, anchor);
                double const startSq = ((double)toStart.z * toStart.z +
                                        (double)toStart.y * toStart.y) +
                                       (double)toStart.x * toStart.x;
                double const endSq = ((double)toEnd.z * toEnd.z +
                                      (double)toEnd.y * toEnd.y) +
                                     (double)toEnd.x * toEnd.x;
                Vector const* farEnd = endSq > startSq ? &other->EndPosition : &other->StartPosition;
                target1 = PickLeaderDockTarget(system, leader, &target2, farEnd, TARGET_SEARCH_RANGE);
                nearbyLanes.erase(nearbyLanes.begin() + pick);
            }
            if (target2 == 0)
                target2 = PickLeaderDockTarget(system, leader, &target1, &origin, -1.0f);
        }
        int const rep = leader->ReputationHandle->GetReputation();
        desc->SetTargets(&target2, &target1, &rep);
        return;
    }

    unsigned int target1 = 0;
    unsigned int target2 = 0;
    PatrolPath* path = plan->Path;
    if (path != nullptr)
    {
        int const lastPoint = (int)path->Points.size() - 1;
        int first;
        int last;
        if ((path->Usage & PATH_USAGE_TRADE) != 0)
        {
            if (plan->PathDirection == 1)
            {
                first = plan->PathTargetPoint;
                last = lastPoint;
            }
            else
            {
                first = 0;
                last = plan->PathTargetPoint;
            }
        }
        else
        {
            first = 0;
            last = lastPoint;
        }
        unsigned int const affiliation = leader->ReputationHandle->GetAffiliation();
        target1 = system->PickPathDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &affiliation,
                                             &NO_OBJECT_ID, path, first, last, 0.0f,
                                             &ANY_OBJECT_TYPE);
        std::vector<int> points;
        path->GetObjectPointIndices(&target1, &points);
        KeepPointsInRange(&points, first, last);
        // PathPoint stays -1 when the path has no usable dock.
        if (!points.empty())
            plan->PathPoint = points.data()[RandomIndex((int)points.size())];

        int secondFirst;
        int secondLast;
        if (!path->Loop)
        {
            if ((path->Usage & PATH_USAGE_TRADE) != 0)
            {
                if (plan->PathDirection == 1)
                {
                    secondFirst = 0;
                    secondLast = plan->PathTargetPoint;
                }
                else
                {
                    secondFirst = plan->PathTargetPoint;
                    secondLast = lastPoint;
                }
            }
            else
            {
                secondFirst = 0;
                secondLast = lastPoint;
            }
        }
        else
        {
            secondFirst = plan->PathTargetPoint;
            secondLast = plan->PathPoint;
        }
        unsigned int const secondAffiliation = leader->ReputationHandle->GetAffiliation();
        target2 = system->PickPathDockTarget(&leader->ClassIDs, &NO_SHIP_REP, &secondAffiliation,
                                             &target1, path, secondFirst, secondLast, SECOND_TARGET_MIN_DISTANCE_SQ,
                                             &ANY_OBJECT_TYPE);
        if (target2 == 0)
            target2 = target1;
    }
    else
    {
        if ((double)rand() * RAND_SCALE < NEAR_TARGET_CHANCE)
            target1 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &leader->Position, TARGET_SEARCH_RANGE);
        if (target1 == 0)
            target1 = PickLeaderDockTarget(system, leader, &NO_OBJECT_ID, &origin, -1.0f);
        target2 = PickLeaderDockTarget(system, leader, &target1, &origin, -1.0f);
    }
    if (wander)
    {
        if (target2 == 0)
            target2 = target1;
        else if (target1 == 0)
            target1 = target2;
    }
    int const rep = leader->ReputationHandle->GetReputation();
    desc->SetTargets(&target2, &target1, &rep);
}
