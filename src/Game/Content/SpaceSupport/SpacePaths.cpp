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

// Types and helpers local to this file.
namespace
{
    // Squared metres. A route goes on with every lane that has an end within this range.
    const double LANE_JOIN_RANGE_SQUARED = 11000.0 * 11000.0;

    // Metres per second.
    constexpr float FREE_FLIGHT_SPEED = 300.0f;
    constexpr float TRADE_LANE_SPEED = 2500.0f;

    Vector Subtract(Vector const& a, Vector const& b)
    {
        Vector out;
        out.x = a.x - b.x;
        out.y = a.y - b.y;
        out.z = a.z - b.z;
        return out;
    }

    // Retail: 0x06f5f4f0
    double LengthSquaredZyx(Vector const& v)
    {
        return ((double)v.z * v.z + (double)v.y * v.y) + (double)v.x * v.x;
    }

    float SqrtGuess(double lengthSquared)
    {
        float const stored = (float)lengthSquared;
        int32_t const bits = 0x5f3759df - (BitCast<int32_t>(stored) >> 1);
        float const guess = BitCast<float>(bits);
        return guess;
    }

    // The length, estimated, divided by divisor.
    double FastLengthOver(double lengthSquared, float divisor)
    {
        float const guess = SqrtGuess(lengthSquared);
        double const step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
        return ((lengthSquared / divisor) * step) * guess;
    }

    unsigned int const MAX_SOLAR_OBJECTS = 32;
    // Built at the first call of PickPointsAround.
    Vector s_RingDirections[WANDER_POINT_COUNT];
    bool s_RingDirectionsBuilt = false;

    bool s_WanderRandomDirections = false;

    const DecompExtended::Key SPACE_PATHS_KEYS[] = {
        DecompExtended::Bool("Wander", "random_directions", &s_WanderRandomDirections, false,
                           DecompExtended::SIDE_SERVER,
                           "The candidate points a ship with behavior = wander picks from lie "
                           "in random directions of the level plane at its wander height, each "
                           "at the usual random distance; off: in 16 fixed directions 22.5 "
                           "degrees apart."),
    };

    DecompExtended::Registration s_SpacePathsKeysRegistration(SPACE_PATHS_KEYS);

    // Level in the x-z plane.
    Vector RandomLevelDirection()
    {
        double const angle = (double)rand() * (TWO_PI_DOUBLE / (RAND_MAX + 1.0));
        return {(float)std::cos(angle), 0.0f, (float)std::sin(angle)};
    }

    // *out stays as it is when no lane has the ring.
    // Retail: 0x06f62750
    void GetLaneRingsOf(CSystemInfo* system, unsigned int ringID, std::vector<TradeLaneRing>* out)
    {
        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (TradeLane const& lane : *lanes)
        {
            std::vector<TradeLaneRing> rings(lane.Rings);
            for (TradeLaneRing const& ring : rings)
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
    void FindRing(CSystemInfo* system, unsigned int const* ringID, TradeLaneRing* out)
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, *ringID, &rings);
        for (TradeLaneRing const& ring : rings)
        {
            if (ring.ObjectID == *ringID)
            {
                *out = ring;
                return;
            }
        }
    }

    // The first or last ring of a lane that is nearest to position.
    // Retail: 0x06f62290
    void FindNearestLaneEnd(TradeLaneRing* out, CSystemInfo* system, Vector const* position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (TradeLane const& lane : *lanes)
        {
            TradeLaneRing const& first = lane.Rings.front();
            TradeLaneRing const& last = lane.Rings.back();

            double const dx = (double)first.Position.x - position->x;
            double const dy = (double)first.Position.y - position->y;
            double const dz = (double)first.Position.z - position->z;
            double const firstDistance = (dx * dx + dz * dz) + dy * dy;

            double const lx = (double)last.Position.x - position->x;
            double const ly = (double)last.Position.y - position->y;
            double const lz = (double)last.Position.z - position->z;
            float const lastDistance = (float)((lz * lz + ly * ly) + lx * lx);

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
    void FindNearestRing(TradeLaneRing* out, CSystemInfo* system, Vector const* position)
    {
        TradeLaneRing bestRing;
        bestRing.InitEmpty();
        float best = -1.0f;

        std::vector<TradeLane>* lanes = system->GetTradeLanes();
        for (TradeLane const& lane : *lanes)
        {
            TradeLaneRing ring;
            FindEntryRing(&ring, position, &lane.Rings, nullptr);
            double const dx = (double)ring.Position.x - position->x;
            double const dy = (double)ring.Position.y - position->y;
            double const dz = (double)ring.Position.z - position->z;
            double const distance = (dz * dz + dx * dx) + dy * dy;
            if (best == -1.0f || distance < best)
            {
                best = (float)distance;
                bestRing = ring;
            }
        }
        *out = bestRing;
    }

    struct NNPathPlanner
    {
        // Each route is a chain of lanes.
        std::list<std::list<NNPathLeg>> Routes;
        // A lane leaves the list when the best route has reached its end.
        std::list<NNPathLeg> Lanes;
        Vector Start;
        Vector End;

        bool FindExitRing(CSystemInfo* system, TradeLaneRing const* startRing,
                          Vector const* target, TradeLaneRing* out);
        void PickBestRoute(CSystemInfo* system, TradeLaneRing* current);
        void RemoveLaneEndingAt(TradeLaneRing const* ring);
        void ExtendRoutes(TradeLaneRing const* current);
        void CopyRouteEndingAt(TradeLaneRing const* ring, std::list<NNPathLeg>* out,
                               bool erase);
        double GetRouteCost(CSystemInfo* system, std::list<NNPathLeg> const* legs);
    };

    // The end of the ring's lane where a ship that enters at startRing leaves it. When
    // startRing is an end, that is the other end, else the one nearer to target. False when the
    // ring has no lane.
    // Retail: 0x06f5f760
    bool NNPathPlanner::FindExitRing(CSystemInfo* system, TradeLaneRing const* startRing,
                                      Vector const* target, TradeLaneRing* out)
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

        TradeLaneRing const first = rings.front();
        TradeLaneRing const* chosen = &rings.back();
        if (first.ObjectID != startRing->ObjectID)
        {
            if (chosen->ObjectID == startRing->ObjectID)
            {
                chosen = &first;
            }
            else
            {
                double const fx = (double)first.Position.x - target->x;
                double const fy = (double)first.Position.y - target->y;
                double const fz = (double)first.Position.z - target->z;
                double const lx = (double)chosen->Position.x - target->x;
                double const ly = (double)chosen->Position.y - target->y;
                float const lzStored = (float)(
                    (double)chosen->Position.z - target->z);
                double const firstDistance = (fz * fz + fy * fy) + fx * fx;
                double const lastDistance =
                    ((double)lzStored * lzStored + ly * ly) + lx * lx;
                if (lastDistance > firstDistance)
                    chosen = &first;
            }
        }
        *out = *chosen;
        return true;
    }

    // Picks the route with the lowest cost and gives the ring where it ends. The cost of a leg
    // is the sum of the squared distances from its ends to Start and End.
    // Retail: 0x06f5f5c0
    void NNPathPlanner::PickBestRoute(CSystemInfo* system, TradeLaneRing* current)
    {
        float best = -1.0f;
        for (std::list<NNPathLeg> const& route : Routes)
        {
            float sum = 0.0f;
            for (NNPathLeg const& leg : route)
            {
                Vector const aStart = SubtractVectors(leg.PointA, Start);
                Vector const aEnd = Subtract(leg.PointA, End);
                Vector const bStart = Subtract(leg.PointB, Start);
                double const bx = (double)leg.PointB.x - End.x;
                double const by = (double)leg.PointB.y - End.y;
                double const bz = (double)leg.PointB.z - End.z;
                double const bEnd = (bz * bz + by * by) + bx * bx;
                double const pointBCost = bEnd + LengthSquaredZyx(bStart);
                double const aEndSquared = LengthSquaredZyx(aEnd);
                double const aStartSquared = LengthSquaredZyx(aStart);
                sum = (float)(pointBCost + (aEndSquared + aStartSquared) + sum);
            }
            if (sum < best || best < 0.0f)
            {
                best = sum;
                FindRing(system, &route.back().ObjectB, current);
            }
        }
    }

    // Retail: 0x06f5f570
    void NNPathPlanner::RemoveLaneEndingAt(TradeLaneRing const* ring)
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
    void NNPathPlanner::ExtendRoutes(TradeLaneRing const* current)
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

        for (NNPathLeg const& lane : Lanes)
        {
            Vector const toA = SubtractVectors(lane.PointA, current->Position);
            double const distanceA = ((double)toA.z * toA.z +
                                      (double)toA.y * toA.y) +
                                     (double)toA.x * toA.x;
            if (distanceA <= LANE_JOIN_RANGE_SQUARED)
            {
                std::list<NNPathLeg> route(base);
                route.push_back(lane);
                Routes.push_back(route);
                continue;
            }
            Vector const toB = SubtractVectors(lane.PointB, current->Position);
            double const distanceB = ((double)toB.z * toB.z +
                                      (double)toB.y * toB.y) +
                                     (double)toB.x * toB.x;
            if (!(distanceB <= LANE_JOIN_RANGE_SQUARED))
                continue;

            std::list<NNPathLeg> route(base);
            NNPathLeg reversed;
            reversed.Kind = NN_PATH_LEG_TRADE_LANE;
            reversed.PointA = lane.PointB;
            reversed.PointB = lane.PointA;
            reversed.ObjectA = lane.ObjectB;
            reversed.ObjectB = lane.ObjectA;
            route.push_back(reversed);
            Routes.push_back(route);
        }
    }

    // erase removes the route from Routes.
    // Retail: 0x06f5fe50
    void NNPathPlanner::CopyRouteEndingAt(TradeLaneRing const* ring, std::list<NNPathLeg>* out,
                                           bool erase)
    {
        for (std::list<std::list<NNPathLeg>>::iterator route = Routes.begin();
             route != Routes.end(); ++route)
        {
            if (route->back().ObjectB != ring->ObjectID)
                continue;
            if (out != &*route)
                *out = *route;
            if (erase)
                Routes.erase(route);
            return;
        }
    }

    // Seconds, with the flight from Start to the first ring.
    // Retail: 0x06f5f930
    double NNPathPlanner::GetRouteCost(CSystemInfo* system, std::list<NNPathLeg> const* legs)
    {
        float total = 0.0f;
        for (std::list<NNPathLeg>::const_iterator leg = legs->begin(); leg != legs->end(); ++leg)
        {
            if (leg == legs->begin())
            {
                std::vector<TradeLaneRing> rings;
                GetLaneRingsOf(system, leg->ObjectA, &rings);
                if (!rings.empty())
                {
                    TradeLaneRing entry;
                    FindEntryRing(&entry, &Start, &rings, &End);
                    Vector const toEntry = SubtractVectors(Start, entry.Position);
                    double const lengthSquared = LengthSquaredZyx(toEntry);
                    total = static_cast<float>(FastLengthOver(lengthSquared, FREE_FLIGHT_SPEED) + total);
                }
            }
            if (leg->Kind == NN_PATH_LEG_FLIGHT)
            {
                Vector const along = Subtract(leg->PointA, leg->PointB);
                total = static_cast<float>(FastLengthOver(LengthSquaredZyx(along), FREE_FLIGHT_SPEED) + total);
            }
            else
            {
                double const dx = (double)leg->PointA.x - leg->PointB.x;
                double const dy = (double)leg->PointA.y - leg->PointB.y;
                double const dz = (double)leg->PointA.z - leg->PointB.z;
                double const lengthSquared = (dz * dz + dy * dy) + dx * dx;
                total = static_cast<float>(FastLengthOver(lengthSquared, TRADE_LANE_SPEED) + total);
            }
        }
        return total;
    }

    // Retail: 0x06f5ea20
    NNPathLeg MakeFreeLeg(Vector const& pointA, Vector const& pointB)
    {
        NNPathLeg leg;
        leg.Kind = NN_PATH_LEG_FLIGHT;
        leg.PointA = pointA;
        leg.PointB = pointB;
        leg.ObjectA = 0;
        leg.ObjectB = 0;
        return leg;
    }
} // namespace

// One Newton step from the bit guess.
// Retail: 0x06f5f510
double __cdecl FastLength(double lengthSquared)
{
    float const guess = SqrtGuess(lengthSquared);
    double const step = 1.5 - ((double)guess * guess * lengthSquared) * 0.5;
    return (step * guess) * lengthSquared;
}

// Retail: 0x06f60d60
void __cdecl RegisterGuidedShip(CContentNpcShip* ship)
{
    g_SpaceSupportGuidedShips.push_back(ship);
}

// Sets the entry to null, because the list may be in use.
// Retail: 0x06f60da0
void __cdecl UnregisterGuidedShip(CContentNpcShip* ship)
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
bool __cdecl IsSegmentClear(Vector const* from, Vector const* to, CSystemInfo* system)
{
    // A segment shorter than twice the first value is scanned with the second.
    constexpr double SHORT_SEGMENT_HALF_LENGTH = 1000.0;
    constexpr float SHORT_SEGMENT_SCAN_RADIUS = 2000.0f;
    // Added to the radius of a moon or planet.
    constexpr double PLANET_CLEARANCE = 600.0;

    if (!SpacePopGetSolarDetection())
        return true;

    double const dx = (double)to->x - from->x;
    float const dy = to->y - from->y;
    float const dz = to->z - from->z;
    double const length = std::sqrt((dx * dx + (double)dz * dz) +
                                    (double)dy * dy);
    float scanRadius = (float)length;
    if (length * 0.5 < SHORT_SEGMENT_HALF_LENGTH)
        scanRadius = SHORT_SEGMENT_SCAN_RADIUS;

    struct ScanCenter
    {
        Vector Position;
        unsigned int SystemID;
    } center;
    center.Position.x = (float)(dx * 0.5 + from->x);
    center.Position.y = (float)(dy * 0.5f + from->y);
    center.Position.z = (float)(dz * 0.5f + from->z);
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
        float const reachSquared = (float)(reach * reach);
        Vector closest;
        if (DistanceSquaredToSegment(&objectCenter, from, to, &closest) < reachSquared)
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
    float const scanRadius = (float)(((400.0 + 600.0) + range) * 0.5);
    pub::System::ScanObjects(systemID, objects, MAX_SOLAR_OBJECTS, center, scanRadius,
                             OBJ_SOLAR_NO_WAYPOINT_MASK, count);

    Vector obstacles[MAX_SOLAR_OBJECTS];
    int obstacleCount = 0;
    float const halfRange = (float)(range * 0.5);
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
        float const limit = (float)(halfRange + reach);

        double const dx = (double)center.x - objectCenter.x;
        double const dy = (double)center.y - objectCenter.y;
        double const dz = (double)center.z - objectCenter.z;
        double const distanceSquared = (dz * dz + dy * dy) + dx * dx;
        if ((double)limit * limit > distanceSquared)
        {
            obstacles[obstacleCount] = objectCenter;
            ++obstacleCount;
        }
    }

    *outCenter = {0.0f, 0.0f, 0.0f};
    if (obstacleCount <= 0)
        return obstacleCount > 0;

    float const inverse = (float)(1.0 / obstacleCount);
    double sumX = 0.0;
    double sumY = 0.0;
    double sumZ = 0.0;
    for (int index = 0; index < obstacleCount; ++index)
    {
        float const partY = inverse * obstacles[index].y;
        float const partZ = inverse * obstacles[index].z;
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
void __cdecl PickPointsAround(Vector const* center, float const* minRange, float maxRange,
                              Vector* outPoints)
{
    // 22.5 degrees.
    constexpr double WANDER_DIRECTION_STEP = PI_FLOAT / 8.0;

    if (!s_RingDirectionsBuilt)
    {
        for (int index = 0; index < WANDER_POINT_COUNT; ++index)
        {
            double const angle = (double)index * WANDER_DIRECTION_STEP;
            s_RingDirections[index] = {(float)std::cos(angle), 0.0f,
                                      (float)std::sin(angle)};
        }
        s_RingDirectionsBuilt = true;
    }

    for (int index = 0; index < WANDER_POINT_COUNT; ++index)
    {
        float const low = *minRange;
        double const range = (double)rand() * 3.0517578125e-05 *
                             ((double)maxRange - low) + low;
        Vector direction = s_RingDirections[index];
        if (s_WanderRandomDirections)
            direction = RandomLevelDirection();
        float const offsetY = (float)(range * direction.y);
        float const offsetZ = (float)(range * direction.z);
        outPoints[index].x = (float)(range * direction.x + center->x);
        outPoints[index].y = offsetY + center->y;
        outPoints[index].z = offsetZ + center->z;
    }
}

// Prefers the nearest ring whose plane lies between position and target.
// Retail: 0x06f62440
void __cdecl FindEntryRing(TradeLaneRing* out, Vector const* position,
                           std::vector<TradeLaneRing> const* rings, Vector const* target)
{
    TradeLaneRing nearest;
    nearest.InitEmpty();
    float nearestDistance = -1.0f;
    TradeLaneRing crossing;
    crossing.InitEmpty();
    float crossingDistance = -1.0f;

    for (TradeLaneRing const& ring : *rings)
    {
        Vector const diff = Subtract(ring.Position, *position);
        double const wideDistance = LengthSquaredZyx(diff);
        float const distance = (float)wideDistance;
        if (wideDistance < nearestDistance || nearestDistance == -1.0f)
        {
            nearest = ring;
            nearestDistance = distance;
        }
        if (target == nullptr)
            continue;

        Vector const back = {0.0f, 0.0f, -1.0f};
        Vector const axis = RotateVector(ring.Placement.rotation, back);
        double const inverse = 1.0 / std::sqrt(((double)axis.x * axis.x +
                                                (double)axis.y * axis.y) +
                                               (double)axis.z * axis.z);
        double const nx = axis.x * inverse;
        double const ny = inverse * axis.y;
        double const nz = inverse * axis.z;
        // The plane of the ring lies between the two when the distances have different signs.
        double const offset = -((ring.Position.z * nz + ring.Position.x * nx) +
                                ring.Position.y * ny);
        double const targetSide = ((nz * target->z + ny * target->y) + nx * target->x) + offset;
        double const positionSide =
            ((nz * position->z + ny * position->y) + nx * position->x) + offset;
        if (!(targetSide * positionSide < 0.0))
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

// The base must have a record.
// Retail: 0x06f6cb60
bool __cdecl IsBaseOfAffiliation(int const* reputation, unsigned int const* baseID)
{
    unsigned int affiliation = 0;
    pub::Reputation::GetAffiliation(*reputation, affiliation);
    CContentBase* base = FindContentBaseInfo(baseID);
    return base->FindFaction(affiliation) != nullptr;
}

// The lanes win a tie with the direct flight. Only the direct flight tests whether the
// destination is in range.
// Retail: 0x06f5ea40
bool __cdecl BuildNNPath(CSystemInfo* system, Vector const* from, Vector const* to,
                         std::list<NNPathLeg>* legs, float const* range)
{
    bool result = true;

    TradeLaneRing endRing;
    FindNearestLaneEnd(&endRing, system, to);

    NNPathPlanner planner;
    planner.Start = *from;
    planner.End = *to;

    std::vector<TradeLane>* lanes = system->GetTradeLanes();
    for (TradeLane const& lane : *lanes)
    {
        NNPathLeg leg = MakeFreeLeg(lane.StartPosition, lane.EndPosition);
        leg.Kind = NN_PATH_LEG_TRADE_LANE;
        leg.ObjectA = lane.Rings.empty() ? 0 : lane.Rings.front().ObjectID;
        leg.ObjectB = lane.Rings.empty() ? 0 : lane.Rings.back().ObjectID;
        planner.Lanes.push_back(leg);
    }

    if (planner.Routes.empty())
    {
        TradeLaneRing startRing;
        FindNearestRing(&startRing, system, &planner.Start);
        TradeLaneRing exitRing;
        exitRing.InitEmpty();
        if (!planner.FindExitRing(system, &startRing, &planner.End, &exitRing))
        {
            // Without a lane the ship flies straight. In range there is no path.
            legs->clear();
            Vector const diff = SubtractVectors(*from, *to);
            double const distanceSquared = LengthSquaredZyx(diff);
            double const rangeValue = *range;
            if (!(rangeValue * rangeValue < distanceSquared))
                return false;
            legs->push_back(MakeFreeLeg(*from, *to));
            return result;
        }

        // The lane of the exit ring is the first route. entryPoint is where the ship joins it.
        Vector entryPoint = {0.0f, 0.0f, 0.0f};
        for (std::list<NNPathLeg>::iterator lane = planner.Lanes.begin();
             lane != planner.Lanes.end(); ++lane)
        {
            if (exitRing.ObjectID == lane->ObjectA)
            {
                entryPoint = lane->PointB;
                std::list<NNPathLeg> route;
                NNPathLeg reversed = MakeFreeLeg(lane->PointB, lane->PointA);
                reversed.Kind = NN_PATH_LEG_TRADE_LANE;
                reversed.ObjectA = lane->ObjectB;
                reversed.ObjectB = lane->ObjectA;
                route.push_back(reversed);
                planner.Routes.push_back(route);
                planner.Lanes.erase(lane);
                break;
            }
            if (exitRing.ObjectID != lane->ObjectB)
                continue;

            entryPoint = lane->PointA;
            std::list<NNPathLeg> route;
            route.push_back(*lane);
            planner.Routes.push_back(route);
            planner.Lanes.erase(lane);
            break;
        }

        // Each lane with an end near entryPoint starts a route too.
        std::list<NNPathLeg>::iterator lane = planner.Lanes.begin();
        while (lane != planner.Lanes.end())
        {
            if (LengthSquaredZyx(SubtractVectors(entryPoint, lane->PointA)) <
                LANE_JOIN_RANGE_SQUARED)
            {
                std::list<NNPathLeg> route;
                route.push_back(*lane);
                planner.Routes.push_back(route);
                lane = planner.Lanes.erase(lane);
                continue;
            }
            if (LengthSquaredZyx(SubtractVectors(entryPoint, lane->PointB)) <
                LANE_JOIN_RANGE_SQUARED)
            {
                std::list<NNPathLeg> route;
                NNPathLeg reversed = MakeFreeLeg(lane->PointB, lane->PointA);
                reversed.Kind = NN_PATH_LEG_TRADE_LANE;
                reversed.ObjectA = lane->ObjectB;
                reversed.ObjectB = lane->ObjectA;
                route.push_back(reversed);
                planner.Routes.push_back(route);
                lane = planner.Lanes.erase(lane);
                continue;
            }
            ++lane;
        }
    }

    TradeLaneRing current;
    current.InitEmpty();
    planner.PickBestRoute(system, &current);
    for (std::list<NNPathLeg>::iterator lane = planner.Lanes.begin();
         lane != planner.Lanes.end(); ++lane)
    {
        if (lane->ObjectB == current.ObjectID)
        {
            planner.Lanes.erase(lane);
            break;
        }
    }

    // Until a route reaches the lane end of the destination or comes near it, or no route is
    // left.
    Vector toEnd = SubtractVectors(current.Position, endRing.Position);
    bool close = LengthSquaredZyx(toEnd) <= LANE_JOIN_RANGE_SQUARED;
    while (current.ObjectID != endRing.ObjectID && !planner.Routes.empty() && !close)
    {
        planner.ExtendRoutes(&current);
        planner.PickBestRoute(system, &current);
        planner.RemoveLaneEndingAt(&current);
        toEnd = SubtractVectors(current.Position, endRing.Position);
        close = LengthSquaredZyx(toEnd) <= LANE_JOIN_RANGE_SQUARED;
    }

    planner.CopyRouteEndingAt(&current, legs, false);
    legs->push_back(MakeFreeLeg(current.Position, *to));

    float const cost = (float)planner.GetRouteCost(system, legs);
    double const direct = FastLength(LengthSquaredZyx(SubtractVectors(*from, *to))) / FREE_FLIGHT_SPEED;
    if (cost > direct)
    {
        // In range there is no path.
        legs->clear();
        double const distanceSquared = LengthSquaredZyx(SubtractVectors(*from, *to));
        double const rangeValue = *range;
        if (!(rangeValue * rangeValue < distanceSquared))
            return false;
        legs->push_back(MakeFreeLeg(*from, *to));
        return result;
    }

    // The ship joins the first lane at the nearest ring on its way, not at the start of the
    // lane. A lane that it would join at its exit is dropped.
    std::list<NNPathLeg>::iterator first = legs->begin();
    if (first != legs->end())
    {
        std::vector<TradeLaneRing> rings;
        GetLaneRingsOf(system, first->ObjectA, &rings);
        TradeLaneRing entry;
        FindEntryRing(&entry, from, &rings, &first->PointB);
        first->ObjectA = entry.ObjectID;
        first->PointA = entry.Position;
        if (first->ObjectA == first->ObjectB)
        {
            legs->pop_front();
            if (legs->empty())
                legs->push_back(MakeFreeLeg(*from, *to));
        }
    }
    return result;
}

// The list holds a reference to each directive.
// Retail: 0x06f60020
void __cdecl BuildPathDirectives(CSystemInfo* system, Vector const* from, Vector const* to,
                                 std::list<CObjListDirective*>* directives,
                                 float const* range)
{
    std::list<NNPathLeg> legs;
    BuildNNPath(system, from, to, &legs, range);
    for (NNPathLeg const& leg : legs)
    {
        if (leg.Kind == NN_PATH_LEG_TRADE_LANE)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_DOCK, &directive.Pointer);
            CObjListDock* dock = static_cast<CObjListDock*>(directive.Pointer);
            dock->SetTarget(&leg.ObjectA, &leg.ObjectB);
            dock->Op.Priority = pub::AI::DIR_PRI_LOW;
            directives->push_back(directive.Pointer);
            directive->AddRef();
        }
        else if (leg.Kind == NN_PATH_LEG_FLIGHT)
        {
            RefHandle<CObjListDirective> directive;
            CreateObjListDirective(OBJLIST_GOTO_VEC, &directive.Pointer);
            CObjListGotoVec* objListGotoVec = static_cast<CObjListGotoVec*>(directive.Pointer);
            objListGotoVec->SetDestination(&leg.PointB, *range, -1.0f, 0, false, false);
            objListGotoVec->Op.Priority = pub::AI::DIR_PRI_LOW;
            directives->push_back(directive.Pointer);
            directive->AddRef();
        }
    }
}

// Retail: 0x06f68270
bool __cdecl IsSameShipOrFormation(CContentShipBase* ship, unsigned int otherID)
{
    CContentShipBase* other =
        static_cast<CContentShipBase*>(ship->GetSystem()->FindShip(otherID));
    if (other == nullptr)
        return false;
    if (other->GetFormationID() != NO_FORMATION_ID && other->GetFormationID() == ship->GetFormationID())
        return true;
    return ship->SpaceObjID == other->SpaceObjID;
}

// Helpers local to this file.
namespace
{
    // The formation of the ship, or only the ship.
    void CollectAttitudeMembers(std::vector<CContentShipBase*>* out, CContentShipBase* object)
    {
        if (object->GetFormationID() == NO_FORMATION_ID)
        {
            out->push_back(object);
            return;
        }
        out->reserve(5);
        CollectFormationMembers(out, object->GetFormationID());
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
        if (FindContentPlayerStateByShip(&shipID) == nullptr)
            pub::Reputation::SetAttitude(shipRep, otherRep, attitude);
        if (mutual && FindContentPlayerStateByShip(&otherID) == nullptr)
            pub::Reputation::SetAttitude(otherRep, shipRep, attitude);
        return;
    }

    std::vector<CContentShipBase*> shipMembers;
    CollectAttitudeMembers(&shipMembers,
                           static_cast<CContentShipBase*>(system->FindShip(shipID)));

    unsigned int otherType = 0;
    pub::SpaceObj::GetType(otherID, otherType);
    if ((otherType & OBJ_SHIP_MASK) == 0)
    {
        // otherID is not a ship.
        int otherRep;
        if (pub::SpaceObj::GetRep(otherID, otherRep) != 0)
            return;
        for (CContentShipBase* member : shipMembers)
        {
            if (member->IsNpcShip())
            {
                int memberRep = member->ReputationHandle->GetReputation();
                pub::Reputation::SetAttitude(memberRep, otherRep, attitude);
                if (mutual)
                {
                    int memberRepAgain = member->ReputationHandle->GetReputation();
                    pub::Reputation::SetAttitude(otherRep, memberRepAgain, attitude);
                }
            }
            else if (mutual)
            {
                int memberRep;
                pub::SpaceObj::GetRep(member->SpaceObjID, memberRep);
                pub::Reputation::SetAttitude(otherRep, memberRep, attitude);
            }
        }
        return;
    }

    std::vector<CContentShipBase*> otherMembers;
    CollectAttitudeMembers(&otherMembers,
                           static_cast<CContentShipBase*>(system->FindShip(otherID)));

    for (CContentShipBase* member : shipMembers)
    {
        if (member->IsNpcShip())
        {
            for (CContentShipBase* target : otherMembers)
            {
                if (target->IsNpcShip())
                {
                    int targetRep = target->ReputationHandle->GetReputation();
                    int memberRep = member->ReputationHandle->GetReputation();
                    pub::Reputation::SetAttitude(memberRep, targetRep, attitude);
                    if (mutual)
                    {
                        int memberRepAgain = member->ReputationHandle->GetReputation();
                        int targetRepAgain = target->ReputationHandle->GetReputation();
                        pub::Reputation::SetAttitude(targetRepAgain, memberRepAgain, attitude);
                    }
                }
                else
                {
                    // The attitude of the player's ship is not set.
                    int targetRep;
                    pub::SpaceObj::GetRep(target->SpaceObjID, targetRep);
                    int memberRep = member->ReputationHandle->GetReputation();
                    pub::Reputation::SetAttitude(memberRep, targetRep, attitude);
                }
            }
        }
        else if (mutual)
        {
            // Only the attitude of the NPC ships towards the player's ship is set.
            for (CContentShipBase* target : otherMembers)
            {
                if (!target->IsNpcShip())
                    continue;
                int memberRep;
                pub::SpaceObj::GetRep(member->SpaceObjID, memberRep);
                int targetRep = target->ReputationHandle->GetReputation();
                pub::Reputation::SetAttitude(targetRep, memberRep, attitude);
            }
        }
    }
}
