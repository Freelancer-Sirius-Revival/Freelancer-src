// Paths through a system over its trade lanes, tests for obstacles, and attitudes of whole
// formations.
//
// Retail: Content.dll.

#include "SpacePaths.h"

#include "Bases/BaseDB.h"
#include "NPCs/ContentShipBase.h"
#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "DockQueues.h"
#include "Encounters/Formations.h"
#include "Missions/MissionObject.h"
#include "Missions/MissionObjList.h"
#include "SpacePop.h"
#include "SpaceSupport.h"
#include "Universe/SystemInfo.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"
#include "X86Math/X86Math.h"
#include "Decomp/BitCast.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <utility>

// Types and helpers local to this file.
namespace
{
    // Squared metres. A route goes on with every lane that has an end within this range.
    const double LANE_JOIN_RANGE_SQUARED = 11000.0 * 11000.0;

    // Metres per second.
    constexpr float FREE_FLIGHT_SPEED = 300.0f;
    constexpr float TRADE_LANE_SPEED = 2500.0f;

    // Retail: 0x06f5f4f0
    double LengthSquaredZyx(const Vector& v)
    {
        return ((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x;
    }

    float SqrtGuess(double lengthSquared)
    {
        const float stored = (float)lengthSquared;
        const int32_t bits = 0x5f3759df - (BitCast<int32_t>(stored) >> 1);
        const float guess = BitCast<float>(bits);
        return guess;
    }

    // The length, estimated, divided by divisor.
    double FastLengthOver(double lengthSquared, float divisor)
    {
        const float guess = SqrtGuess(lengthSquared);
        const double step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
        return ((lengthSquared / divisor) * step) * guess;
    }

    const unsigned int MAX_SOLAR_OBJECTS = 32;
    // Built at the first call of PickPointsAround.
    Vector s_RingDirections[WANDER_POINT_COUNT];
    bool s_RingDirectionsBuilt = false;

    bool s_WanderRandomDirections = false;

    const DecompExtended::Key SPACE_PATHS_KEYS[] = {
        DecompExtended::Bool("Wander", "random_directions", &s_WanderRandomDirections, false,
                           DecompExtended::SIDE_SERVER,
                           "Ships with behavior = wander pick from points in random directions "
                           "of the level plane at wander height, at the usual random distance. "
                           "Off, the points are in 16 fixed directions, 22.5 degrees apart."),
    };

    DecompExtended::Registration s_SpacePathsKeysRegistration(SPACE_PATHS_KEYS);

    // Level in the x-z plane.
    Vector RandomLevelDirection()
    {
        const double angle = (double)rand() * (TWO_PI_DOUBLE / (RAND_MAX + 1.0));
        return {(float)std::cos(angle), 0.0f, (float)std::sin(angle)};
    }

    // *out stays as it is when no lane has the ring.
    // Retail: 0x06f62750
    void GetLaneRingsOf(CSystemInfo* system, unsigned int ringID, std::vector<TradeLaneRing>* out)
    {
        const std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (const TradeLane& lane : *lanes)
        {
            std::vector<TradeLaneRing> rings(lane.Rings);
            for (const TradeLaneRing& ring : rings)
            {
                if (ring.ObjectID == ringID)
                {
                    *out = rings;
                    return;
                }
            }
        }
    }

    // *out stays as it is when the ring is not found.
    // Retail: 0x06f62880
    void FindRing(CSystemInfo* system, unsigned int ringID, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, ringID, &rings);
        for (const TradeLaneRing& ring : rings)
        {
            if (ring.ObjectID == ringID)
            {
                *out = ring;
                return;
            }
        }
    }

    // The first or last ring of a lane that is nearest to position.
    // Retail: 0x06f62290
    void FindNearestLaneEnd(TradeLaneRing* out, CSystemInfo* system, const Vector& position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        const std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (const TradeLane& lane : *lanes)
        {
            const TradeLaneRing& first = lane.Rings.front();
            const TradeLaneRing& last = lane.Rings.back();

            const double dx = (double)first.Position.x - position.x;
            const double dy = (double)first.Position.y - position.y;
            const double dz = (double)first.Position.z - position.z;
            const double firstDistance = (dx * dx + dz * dz) + dy * dy;

            const double lx = (double)last.Position.x - position.x;
            const double ly = (double)last.Position.y - position.y;
            const double lz = (double)last.Position.z - position.z;
            const float lastDistance = (float)((lz * lz + ly * ly) + lx * lx);

            if (best == -1.0f || firstDistance < best)
            {
                best = (float)firstDistance;
                bestRing = first;
            }
            if (lastDistance < best)
            {
                bestRing = last;
                best = lastDistance;
            }
        }
        *out = bestRing;
    }

    // The nearest of the entry rings of all lanes.
    // Retail: 0x06f62120
    void FindNearestRing(TradeLaneRing* out, CSystemInfo* system, const Vector& position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        const std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (const TradeLane& lane : *lanes)
        {
            TradeLaneRing ring;
            FindEntryRing(&ring, position, lane.Rings, nullptr);
            const double dx = (double)ring.Position.x - position.x;
            const double dy = (double)ring.Position.y - position.y;
            const double dz = (double)ring.Position.z - position.z;
            const double distance = (dz * dz + dx * dx) + dy * dy;
            if (best == -1.0f || distance < best)
            {
                best = (float)distance;
                bestRing = ring;
            }
        }
        *out = bestRing;
    }

    // Retail: 0x06f5ea20
    NNPathLeg MakeFreeLeg(const Vector& pointA, const Vector& pointB)
    {
        NNPathLeg leg;
        leg.Kind = NN_PATH_LEG_FLIGHT;
        leg.PointA = pointA;
        leg.PointB = pointB;
        leg.ObjectA = 0;
        leg.ObjectB = 0;
        return leg;
    }

    // The same lane, flown the other way.
    NNPathLeg ReverseLane(const NNPathLeg& lane)
    {
        NNPathLeg reversed = lane;
        std::swap(reversed.PointA, reversed.PointB);
        std::swap(reversed.ObjectA, reversed.ObjectB);
        return reversed;
    }

    bool IsInJoinRange(const Vector& a, const Vector& b)
    {
        return LengthSquaredZyx(a - b) <= LANE_JOIN_RANGE_SQUARED;
    }

    struct NNPathPlanner
    {
        // Each route is a chain of lanes.
        std::list<std::list<NNPathLeg>> Routes;
        // A lane leaves the list when the best route has reached its end.
        std::list<NNPathLeg> Lanes;
        Vector Start;
        Vector End;

        bool FindExitRing(CSystemInfo* system, const TradeLaneRing* startRing,
                          const Vector& target, TradeLaneRing* out);
        // The lane that ends at exitRing is the first route. The lanes with an end near the
        // start of that lane are routes too. All of them leave Lanes.
        void StartRoutes(const TradeLaneRing& exitRing);
        void PickBestRoute(CSystemInfo* system, TradeLaneRing* current);
        void RemoveLaneEndingAt(const TradeLaneRing* ring);
        void ExtendRoutes(const TradeLaneRing* current);
        void CopyRouteEndingAt(const TradeLaneRing* ring, std::list<NNPathLeg>* out);
        double GetRouteCost(CSystemInfo* system, const std::list<NNPathLeg>& legs);
    };

    // The end of the ring's lane where a ship that enters at startRing leaves it. When
    // startRing is an end, that is the other end, else the one nearer to target. False when the
    // ring has no lane.
    // Retail: 0x06f5f760
    bool NNPathPlanner::FindExitRing(CSystemInfo* system, const TradeLaneRing* startRing,
                                      const Vector& target, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, startRing->ObjectID, &rings);
        if (rings.empty())
        {
            out->Position = {0.0f, 0.0f, 0.0f};
            out->Reputation = NO_AFFILIATION;
            out->ObjectID = 0;
            return false;
        }

        const TradeLaneRing first = rings.front();
        const TradeLaneRing* chosen = &rings.back();
        if (first.ObjectID != startRing->ObjectID)
        {
            if (chosen->ObjectID == startRing->ObjectID)
            {
                chosen = &first;
            }
            else
            {
                const double fx = (double)first.Position.x - target.x;
                const double fy = (double)first.Position.y - target.y;
                const double fz = (double)first.Position.z - target.z;
                const double lx = (double)chosen->Position.x - target.x;
                const double ly = (double)chosen->Position.y - target.y;
                const float lzStored = (float)((double)chosen->Position.z - target.z);
                const double firstDistance = (fz * fz + fy * fy) + fx * fx;
                const double lastDistance =
                    ((double)lzStored * lzStored + ly * ly) + lx * lx;
                if (lastDistance > firstDistance)
                    chosen = &first;
            }
        }
        *out = *chosen;
        return true;
    }

    void NNPathPlanner::StartRoutes(const TradeLaneRing& exitRing)
    {
        Vector entryPoint = {0.0f, 0.0f, 0.0f};
        for (std::list<NNPathLeg>::iterator lane = Lanes.begin(); lane != Lanes.end(); ++lane)
        {
            const bool isReversed = exitRing.ObjectID == lane->ObjectA;
            if (!isReversed && exitRing.ObjectID != lane->ObjectB)
                continue;
            const NNPathLeg leg = isReversed ? ReverseLane(*lane) : *lane;
            entryPoint = leg.PointA;
            Routes.push_back(std::list<NNPathLeg>(1, leg));
            Lanes.erase(lane);
            break;
        }

        std::list<NNPathLeg>::iterator lane = Lanes.begin();
        while (lane != Lanes.end())
        {
            const bool isNearA = LengthSquaredZyx(entryPoint - lane->PointA) <
                                 LANE_JOIN_RANGE_SQUARED;
            const bool isNearB = LengthSquaredZyx(entryPoint - lane->PointB) <
                                 LANE_JOIN_RANGE_SQUARED;
            if (!isNearA && !isNearB)
            {
                ++lane;
                continue;
            }
            const NNPathLeg leg = isNearA ? *lane : ReverseLane(*lane);
            Routes.push_back(std::list<NNPathLeg>(1, leg));
            lane = Lanes.erase(lane);
        }
    }

    // Picks the route with the lowest cost and gives the ring where it ends. The cost of a leg
    // is the sum of the squared distances from its ends to Start and End.
    // Retail: 0x06f5f5c0
    void NNPathPlanner::PickBestRoute(CSystemInfo* system, TradeLaneRing* current)
    {
        float best = -1.0f;
        for (const std::list<NNPathLeg>& route : Routes)
        {
            float sum = 0.0f;
            for (const NNPathLeg& leg : route)
            {
                const Vector aStart = leg.PointA - Start;
                const Vector aEnd = leg.PointA - End;
                const Vector bStart = leg.PointB - Start;
                const double bx = (double)leg.PointB.x - End.x;
                const double by = (double)leg.PointB.y - End.y;
                const double bz = (double)leg.PointB.z - End.z;
                const double bEnd = (bz * bz + by * by) + bx * bx;
                const double pointBCost = bEnd + LengthSquaredZyx(bStart);
                const double aEndSquared = LengthSquaredZyx(aEnd);
                const double aStartSquared = LengthSquaredZyx(aStart);
                sum = (float)(pointBCost + (aEndSquared + aStartSquared) + sum);
            }
            if (sum < best || best < 0.0f)
            {
                best = sum;
                FindRing(system, route.back().ObjectB, current);
            }
        }
    }

    // Retail: 0x06f5f570
    void NNPathPlanner::RemoveLaneEndingAt(const TradeLaneRing* ring)
    {
        for (std::list<NNPathLeg>::iterator lane = Lanes.begin(); lane != Lanes.end(); ++lane)
        {
            if (lane->ObjectB == ring->ObjectID)
            {
                Lanes.erase(lane);
                return;
            }
        }
    }

    // Replaces the route that ends at *current with one longer route for each lane that has an
    // end near *current. A lane is reversed when its far end is the near one.
    // Retail: 0x06f5fb90
    void NNPathPlanner::ExtendRoutes(const TradeLaneRing* current)
    {
        std::list<NNPathLeg> base;
        for (std::list<std::list<NNPathLeg>>::iterator route = Routes.begin();
             route != Routes.end(); ++route)
        {
            if (route->back().ObjectB == current->ObjectID)
            {
                base = *route;
                Routes.erase(route);
                break;
            }
        }

        for (const NNPathLeg& lane : Lanes)
        {
            const bool isNearA = IsInJoinRange(lane.PointA, current->Position);
            if (!isNearA && !IsInJoinRange(lane.PointB, current->Position))
                continue;
            std::list<NNPathLeg> route(base);
            route.push_back(isNearA ? lane : ReverseLane(lane));
            Routes.push_back(route);
        }
    }

    // *out stays as it is when no route ends at the ring.
    // Retail: 0x06f5fe50
    void NNPathPlanner::CopyRouteEndingAt(const TradeLaneRing* ring, std::list<NNPathLeg>* out)
    {
        for (const std::list<NNPathLeg>& route : Routes)
        {
            if (route.back().ObjectB != ring->ObjectID)
                continue;
            *out = route;
            return;
        }
    }

    // Seconds, with the flight from Start to the first ring.
    // Retail: 0x06f5f930
    double NNPathPlanner::GetRouteCost(CSystemInfo* system, const std::list<NNPathLeg>& legs)
    {
        float total = 0.0f;
        for (std::list<NNPathLeg>::const_iterator leg = legs.begin(); leg != legs.end(); ++leg)
        {
            if (leg == legs.begin())
            {
                std::vector<TradeLaneRing> rings;
                GetLaneRingsOf(system, leg->ObjectA, &rings);
                if (!rings.empty())
                {
                    TradeLaneRing entry;
                    FindEntryRing(&entry, Start, rings, &End);
                    const Vector toEntry = Start - entry.Position;
                    const double lengthSquared = LengthSquaredZyx(toEntry);
                    total = static_cast<float>(FastLengthOver(lengthSquared, FREE_FLIGHT_SPEED) + total);
                }
            }
            if (leg->Kind == NN_PATH_LEG_FLIGHT)
            {
                const Vector along = leg->PointA - leg->PointB;
                total = static_cast<float>(FastLengthOver(LengthSquaredZyx(along), FREE_FLIGHT_SPEED) + total);
            }
            else
            {
                const double dx = (double)leg->PointA.x - leg->PointB.x;
                const double dy = (double)leg->PointA.y - leg->PointB.y;
                const double dz = (double)leg->PointA.z - leg->PointB.z;
                const double lengthSquared = (dz * dz + dy * dy) + dx * dx;
                total = static_cast<float>(FastLengthOver(lengthSquared, TRADE_LANE_SPEED) + total);
            }
        }
        return total;
    }
} // namespace

// One Newton step from the bit guess.
// Retail: 0x06f5f510
double __cdecl FastLength(double lengthSquared)
{
    const float guess = SqrtGuess(lengthSquared);
    const double step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
    return (step * guess) * lengthSquared;
}

// Retail: 0x06f60d60
void __cdecl RegisterGuidedShip(CContentNpcShip* ship)
{
    g_SpaceSupportGuidedShips.push_back(ship);
}

// Sets the entry to null, because the list may be in use.
// Retail: 0x06f60da0
void __cdecl UnregisterGuidedShip(const CContentNpcShip* ship)
{
    for (CContentNpcShip*& guidedShip : g_SpaceSupportGuidedShips)
    {
        if (guidedShip == ship)
        {
            guidedShip = nullptr;
            return;
        }
    }
}

// Moons and planets need 600 m of clearance.
// Retail: 0x06f60e10
bool __cdecl IsSegmentClear(const Vector& from, const Vector& to, const CSystemInfo* system)
{
    // A segment shorter than twice the first value is scanned with the second.
    constexpr double SHORT_SEGMENT_HALF_LENGTH = 1000.0;
    constexpr float SHORT_SEGMENT_SCAN_RADIUS = 2000.0f;
    // Added to the radius of a moon or planet.
    constexpr double PLANET_CLEARANCE = 600.0;

    if (!SpacePopGetSolarDetection())
        return true;

    const double dx = (double)to.x - from.x;
    const float dy = to.y - from.y;
    const float dz = to.z - from.z;
    const double length = std::sqrt((dx * dx + (double)dz * dz) +
                                    (double)dy * dy);
    float scanRadius = (float)length;
    if (length * 0.5 < SHORT_SEGMENT_HALF_LENGTH)
        scanRadius = SHORT_SEGMENT_SCAN_RADIUS;

    struct ScanCenter
    {
        Vector Position;
        unsigned int SystemID;
    } center;
    center.Position.x = (float)(dx * 0.5 + from.x);
    center.Position.y = (float)(dy * 0.5f + from.y);
    center.Position.z = (float)(dz * 0.5f + from.z);
    center.SystemID = system->GetSystemID();

    unsigned int objects[MAX_SOLAR_OBJECTS];
    unsigned int count = 0;
    pub::System::ScanObjects(center.SystemID, objects, MAX_SOLAR_OBJECTS, center.Position, scanRadius,
                             OBJ_SOLAR_NO_WAYPOINT_MASK, count);
    for (unsigned int index = 0; index < count; ++index)
    {
        float radius = 0.0f;
        Vector objectCenter;
        pub::SpaceObj::GetRadius(objects[index], radius, objectCenter);
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        double reach = radius;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0)
            reach = PLANET_CLEARANCE + radius;
        const float reachSquared = (float)(reach * reach);
        Vector closest;
        if (DistanceSquaredToSegment(objectCenter, from, to, &closest) < reachSquared)
            return false;
    }
    return true;
}

// The mean centre of the obstacles near center.
// Retail: 0x06f60fc0
bool __cdecl FindObstacleCenter(unsigned int systemID, Vector center, float range,
                                Vector* outCenter)
{
    // Added to the radius of a moon or planet.
    constexpr double PLANET_MARGIN = 400.0;

    unsigned int objects[MAX_SOLAR_OBJECTS];
    unsigned int count = 0;
    const float scanRadius = (float)(((400.0 + 600.0) + range) * 0.5);
    pub::System::ScanObjects(systemID, objects, MAX_SOLAR_OBJECTS, center, scanRadius,
                             OBJ_SOLAR_NO_WAYPOINT_MASK, count);

    Vector obstacles[MAX_SOLAR_OBJECTS];
    int obstacleCount = 0;
    const float halfRange = (float)(range * 0.5);
    for (unsigned int index = 0; index < count; ++index)
    {
        float radius = 0.0f;
        Vector objectCenter;
        pub::SpaceObj::GetRadius(objects[index], radius, objectCenter);
        unsigned int type = 0;
        pub::SpaceObj::GetType(objects[index], type);
        double reach = radius;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0)
            reach = PLANET_MARGIN + radius;
        const float limit = (float)(halfRange + reach);

        const double dx = (double)center.x - objectCenter.x;
        const double dy = (double)center.y - objectCenter.y;
        const double dz = (double)center.z - objectCenter.z;
        const double distanceSquared = (dz * dz + dy * dy) + dx * dx;
        if ((double)limit * limit > distanceSquared)
        {
            obstacles[obstacleCount] = objectCenter;
            ++obstacleCount;
        }
    }

    *outCenter = {0.0f, 0.0f, 0.0f};
    if (obstacleCount <= 0)
        return obstacleCount > 0;

    const float inverse = (float)(1.0 / obstacleCount);
    double sumX = 0.0;
    double sumY = 0.0;
    double sumZ = 0.0;
    for (int index = 0; index < obstacleCount; ++index)
    {
        const float partY = inverse * obstacles[index].y;
        const float partZ = inverse * obstacles[index].z;
        sumX += (double)inverse * obstacles[index].x;
        sumY += partY;
        sumZ += partZ;
    }
    outCenter->x = (float)sumX;
    outCenter->z = (float)sumZ;
    outCenter->y = (float)sumY;
    return obstacleCount > 0;
}

// Retail: 0x06f61430
void __cdecl PickPointsAround(const Vector& center, float minRange, float maxRange,
                              Vector* outPoints)
{
    // 22.5 degrees.
    constexpr double WANDER_DIRECTION_STEP = PI_FLOAT / 8.0;

    if (!s_RingDirectionsBuilt)
    {
        for (int index = 0; index < WANDER_POINT_COUNT; ++index)
        {
            const double angle = (double)index * WANDER_DIRECTION_STEP;
            s_RingDirections[index] = {(float)std::cos(angle), 0.0f,
                                      (float)std::sin(angle)};
        }
        s_RingDirectionsBuilt = true;
    }

    for (int index = 0; index < WANDER_POINT_COUNT; ++index)
    {
        const float low = minRange;
        const double range = (double)rand() * 3.0517578125e-05 *
                             ((double)maxRange - low) + low;
        Vector direction = s_RingDirections[index];
        if (s_WanderRandomDirections)
            direction = RandomLevelDirection();
        const float offsetY = (float)(range * direction.y);
        const float offsetZ = (float)(range * direction.z);
        outPoints[index].x = (float)(range * direction.x + center.x);
        outPoints[index].y = offsetY + center.y;
        outPoints[index].z = offsetZ + center.z;
    }
}

// Prefers the nearest ring whose plane lies between position and target.
// Retail: 0x06f62440
void __cdecl FindEntryRing(TradeLaneRing* out, const Vector& position,
                           const std::vector<TradeLaneRing>& rings, const Vector* target)
{
    TradeLaneRing nearest;
    nearest.InitEmpty();
    float nearestDistance = -1.0f;
    TradeLaneRing crossing;
    crossing.InitEmpty();
    float crossingDistance = -1.0f;

    for (const TradeLaneRing& ring : rings)
    {
        const Vector diff = ring.Position - position;
        const double wideDistance = LengthSquaredZyx(diff);
        const float distance = (float)wideDistance;
        if (wideDistance < nearestDistance || nearestDistance == -1.0f)
        {
            nearest = ring;
            nearestDistance = distance;
        }
        if (target == nullptr)
            continue;

        const Vector back = {0.0f, 0.0f, -1.0f};
        const Vector axis = RotateVector(ring.Placement.rotation, back);
        const double inverse = 1.0 / std::sqrt(((double)axis.x * axis.x +
                                                (double)axis.y * axis.y) +
                                               (double)axis.z * axis.z);
        const double nx = axis.x * inverse;
        const double ny = inverse * axis.y;
        const double nz = inverse * axis.z;
        // The plane of the ring lies between the two when the distances have different signs.
        const double offset = -((ring.Position.z * nz + ring.Position.x * nx) +
                                ring.Position.y * ny);
        const double targetSide = ((nz * target->z + ny * target->y) + nx * target->x) + offset;
        const double positionSide =
            ((nz * position.z + ny * position.y) + nx * position.x) + offset;
        if (targetSide * positionSide >= 0.0)
            continue;
        if (distance < crossingDistance || crossingDistance == -1.0f)
        {
            crossing = ring;
            crossingDistance = distance;
        }
    }

    if (target != nullptr && IsSetID(crossing.ObjectID))
        nearest = crossing;
    *out = nearest;
}

// Retail: 0x06f6cb60
bool __cdecl IsBaseOfAffiliation(int reputation, unsigned int baseID)
{
    unsigned int affiliation = 0;
    pub::Reputation::GetAffiliation(reputation, affiliation);
    CContentBase* base = FindContentBaseInfo(baseID);
    return base != nullptr && base->FindFaction(affiliation) != nullptr;
}

// Helpers local to this file.
namespace
{
    // The straight flight. False, without a leg, when the destination is in range.
    bool BuildDirectPath(const Vector& from, const Vector& to, std::list<NNPathLeg>* legs,
                         float range)
    {
        legs->clear();
        const double rangeValue = range;
        if (LengthSquaredZyx(from - to) <= rangeValue * rangeValue)
            return false;
        legs->push_back(MakeFreeLeg(from, to));
        return true;
    }
} // namespace

// The lanes win a tie with the direct flight. Only the direct flight tests whether the
// destination is in range.
// Retail: 0x06f5ea40
bool __cdecl BuildNNPath(CSystemInfo* system, const Vector& from, const Vector& to,
                         std::list<NNPathLeg>* legs, float range)
{
    TradeLaneRing endRing;
    FindNearestLaneEnd(&endRing, system, to);

    NNPathPlanner planner;
    planner.Start = from;
    planner.End = to;

    const std::vector<TradeLane>* lanes = system->GetTradeLanes();
    for (const TradeLane& lane : *lanes)
    {
        NNPathLeg leg = MakeFreeLeg(lane.StartPosition, lane.EndPosition);
        leg.Kind = NN_PATH_LEG_TRADE_LANE;
        leg.ObjectA = lane.Rings.empty() ? 0 : lane.Rings.front().ObjectID;
        leg.ObjectB = lane.Rings.empty() ? 0 : lane.Rings.back().ObjectID;
        planner.Lanes.push_back(leg);
    }

    TradeLaneRing startRing;
    FindNearestRing(&startRing, system, planner.Start);
    TradeLaneRing exitRing;
    exitRing.InitEmpty();
    // Without a lane the ship flies straight.
    if (!planner.FindExitRing(system, &startRing, planner.End, &exitRing))
        return BuildDirectPath(from, to, legs, range);
    planner.StartRoutes(exitRing);

    TradeLaneRing current;
    current.InitEmpty();
    planner.PickBestRoute(system, &current);
    planner.RemoveLaneEndingAt(&current);

    // Until a route reaches the lane end of the destination or comes near it, or no route is
    // left.
    while (current.ObjectID != endRing.ObjectID && !planner.Routes.empty() &&
           !IsInJoinRange(current.Position, endRing.Position))
    {
        planner.ExtendRoutes(&current);
        planner.PickBestRoute(system, &current);
        planner.RemoveLaneEndingAt(&current);
    }

    planner.CopyRouteEndingAt(&current, legs);
    legs->push_back(MakeFreeLeg(current.Position, to));

    const float cost = (float)planner.GetRouteCost(system, *legs);
    const double direct = FastLength(LengthSquaredZyx(from - to)) / FREE_FLIGHT_SPEED;
    if (cost > direct)
        return BuildDirectPath(from, to, legs, range);

    // The ship joins the first lane at the nearest ring on its way, not at the start of the
    // lane. A lane that it would join at its exit is dropped.
    NNPathLeg& first = legs->front();
    std::vector<TradeLaneRing> rings;
    GetLaneRingsOf(system, first.ObjectA, &rings);
    TradeLaneRing entry;
    FindEntryRing(&entry, from, rings, &first.PointB);
    first.ObjectA = entry.ObjectID;
    first.PointA = entry.Position;
    if (first.ObjectA == first.ObjectB)
    {
        legs->pop_front();
        if (legs->empty())
            legs->push_back(MakeFreeLeg(from, to));
    }
    return true;
}

// Retail: 0x06f60020
void __cdecl BuildPathDirectives(CSystemInfo* system, const Vector& from, const Vector& to,
                                 MissionDirectiveList* directives, float range)
{
    std::list<NNPathLeg> legs;
    BuildNNPath(system, from, to, &legs, range);
    for (const NNPathLeg& leg : legs)
    {
        if (leg.Kind == NN_PATH_LEG_TRADE_LANE)
        {
            const RefHandle<CObjListDock> dock = MakeRef<CObjListDock>();
            dock->SetTarget(leg.ObjectA, leg.ObjectB);
            dock->Op.Priority = pub::AI::DIR_PRI_LOW;
            directives->emplace_back(dock);
        }
        else if (leg.Kind == NN_PATH_LEG_FLIGHT)
        {
            const RefHandle<CObjListGotoVec> gotoVec = MakeRef<CObjListGotoVec>();
            gotoVec->SetDestination(leg.PointB, range, -1.0f, 0, false, false);
            gotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
            directives->emplace_back(gotoVec);
        }
    }
}

// Retail: 0x06f68270
bool __cdecl IsSameShipOrFormation(const CContentShipBase* ship, unsigned int otherID)
{
    const CContentShipBase* other = ship->GetSystem()->FindShip(otherID);
    if (other == nullptr)
        return false;
    if (other->GetFormationID() != NO_FORMATION_ID && other->GetFormationID() == ship->GetFormationID())
        return true;
    return ship->SpaceObjID == other->SpaceObjID;
}

// Helpers local to this file.
namespace
{
    int GetShipReputation(const CContentShipBase* ship)
    {
        if (ship->IsNpcShip())
            return ship->ReputationHandle->GetReputation();
        int reputation = -1;
        pub::SpaceObj::GetRep(ship->SpaceObjID, reputation);
        return reputation;
    }

    // The formation of the ship, or only the ship.
    void CollectAttitudeMembers(std::vector<CContentShipBase*>* out, CContentShipBase* object)
    {
        if (object->GetFormationID() == NO_FORMATION_ID)
        {
            out->push_back(object);
            return;
        }

        CollectFormationMembers(out, object->GetFormationID());
    }

    // The attitude of a player's ship is not set. With mutual the attitude towards ship is set
    // too.
    void SetShipAttitude(const CContentShipBase* ship, const CContentShipBase* other, bool mutual,
                         float attitude)
    {
        const int shipRep = GetShipReputation(ship);
        const int otherRep = GetShipReputation(other);
        if (ship->IsNpcShip())
            pub::Reputation::SetAttitude(shipRep, otherRep, attitude);
        if (mutual && other->IsNpcShip())
            pub::Reputation::SetAttitude(otherRep, shipRep, attitude);
    }
} // namespace

// SetAttitude(A, B) sets the attitude of A towards B.
// Retail: 0x06f67d80
void __cdecl SetFormationAttitudes(CSystemInfo* system, unsigned int shipID, unsigned int otherID,
                                   bool formations, bool mutual, float attitude)
{
    if (!formations)
    {
        // The attitude of a player's ship is not set.
        int shipRep;
        int otherRep;
        if (pub::SpaceObj::GetRep(shipID, shipRep) != 0)
            return;
        if (pub::SpaceObj::GetRep(otherID, otherRep) != 0)
            return;
        if (FindContentPlayerStateByShip(shipID) == nullptr)
            pub::Reputation::SetAttitude(shipRep, otherRep, attitude);
        if (mutual && FindContentPlayerStateByShip(otherID) == nullptr)
            pub::Reputation::SetAttitude(otherRep, shipRep, attitude);
        return;
    }

    std::vector<CContentShipBase*> shipMembers;
    CollectAttitudeMembers(&shipMembers, system->FindShip(shipID));

    unsigned int otherType = 0;
    pub::SpaceObj::GetType(otherID, otherType);
    if ((otherType & OBJ_SHIP_MASK) == 0)
    {
        // otherID is not a ship.
        int otherRep;
        if (pub::SpaceObj::GetRep(otherID, otherRep) != 0)
            return;
        for (const CContentShipBase* member : shipMembers)
        {
            const int memberRep = GetShipReputation(member);
            if (member->IsNpcShip())
                pub::Reputation::SetAttitude(memberRep, otherRep, attitude);
            if (mutual)
                pub::Reputation::SetAttitude(otherRep, memberRep, attitude);
        }
        return;
    }

    std::vector<CContentShipBase*> otherMembers;
    CollectAttitudeMembers(&otherMembers, system->FindShip(otherID));
    for (const CContentShipBase* member : shipMembers)
    {
        for (const CContentShipBase* target : otherMembers)
            SetShipAttitude(member, target, mutual, attitude);
    }
}
