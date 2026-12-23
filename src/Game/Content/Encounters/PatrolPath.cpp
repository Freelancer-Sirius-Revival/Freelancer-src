// Builds the points of a patrol path from its zones and answers questions about it.
//
// Retail: Content.dll.

#include "PatrolPath.h"

#include "Core/ContentInternal.h"
#include "Universe/SystemInfo.h"
#include "Universe/SystemZoneEnumerator.h"
#include "Core/IDLists.h"
#include "Common/DecompExtended.h"
#include "Server/Pub.h"

// Constants local to this file.
namespace
{
    // In meters.
    constexpr float DEFAULT_OBJECT_DISTANCE = 5000.0f;
    // Two points are the same when no component differs by more than 1 m.
    constexpr double SAME_POINT_TOLERANCE_SQUARED = 1.0;
    // A path whose ends are less than 5000 m apart is a loop.
    constexpr double LOOP_DISTANCE_SQUARED = 25000000.0;
} // namespace

float g_PatrolPathObjectDistanceSq = DEFAULT_OBJECT_DISTANCE * DEFAULT_OBJECT_DISTANCE;

// Helpers local to this file.
namespace
{
    const DecompExtended::Key PATROL_PATH_KEYS[] = {
        DecompExtended::Float("PatrolPath", "dock_object_distance", &g_PatrolPathObjectDistanceSq,
                            DEFAULT_OBJECT_DISTANCE, DecompExtended::SIDE_SERVER, "m",
                            "Distance from a patrol path point within which a ring, gate, "
                            "station, jump hole or other dockable object becomes a dock target "
                            "of the NPCs on that path.")
            .AtLeast(0.0)
            .Squared(),
    };

    DecompExtended::Registration s_PatrolPathKeysRegistration(PATROL_PATH_KEYS);

    // Retail: 0x06f0bb80
    Vector AddVectors(Vector const& a, Vector const& b)
    {
        Vector result;
        result.z = a.z + b.z;
        result.y = a.y + b.y;
        result.x = a.x + b.x;
        return result;
    }

    // The result decides where ships are placed: z is scaled with the unrounded reciprocal, x and
    // y with the rounded one.
    // Retail: 0x06f37d00
    Vector DivideVector(Vector const& v, float divisor)
    {
        double const exactReciprocal = 1.0 / (double)divisor;
        float const reciprocal = (float)exactReciprocal;
        Vector result;
        result.z = (float)(exactReciprocal * v.z);
        result.y = (float)((double)reciprocal * v.y);
        result.x = (float)((double)reciprocal * v.x);
        return result;
    }

    double LengthSquaredXZY(Vector const& v)
    {
        return (double)v.x * v.x + (double)v.z * v.z
             + (double)v.y * v.y;
    }

    // Retail: 0x06f38120
    std::vector<PatrolPathObject>::iterator FindPathObject(std::vector<PatrolPathObject>* objects,
                                                            unsigned int objectID)
    {
        return std::find_if(objects->begin(), objects->end(),
                            [objectID](PatrolPathObject const& object)
                            { return object.ObjectID == objectID; });
    }

    bool IsSamePoint(Vector const& a, Vector const& b)
    {
        double const deltaX = (double)a.x - b.x;
        double const deltaY = (double)a.y - b.y;
        double const deltaZ = (double)a.z - b.z;
        return deltaX * deltaX <= SAME_POINT_TOLERANCE_SQUARED &&
               deltaY * deltaY <= SAME_POINT_TOLERANCE_SQUARED &&
               deltaZ * deltaZ <= SAME_POINT_TOLERANCE_SQUARED;
    }
} // namespace

// Retail: 0x06f37110
PatrolPath::PatrolPath(ZonePathLabel* const* first, ZonePathLabel* const* last,
                         CSystemInfo* system)
{
    System = system;
    Loop = false;
    Label.ID = (*first)->Label.ID;
    Usage = (*first)->Usage;
    MissionEligible = (*first)->MissionEligible;

    int indexCount = 0;
    for (ZonePathLabel* it = *first; it != *last; ++it)
        indexCount += (int)it->Indices.size();

    // The labels ordered by their path index. A label with several indices is used for each of
    // them, and a gap in the numbers is skipped.
    std::vector<ZonePathLabel*> steps;
    for (int index = 1; index <= indexCount; ++index)
    {
        ZonePathLabel* step = *first;
        while (step != *last && !Contains(step->Indices, index))
            ++step;
        if (step == *last)
            continue;
        SystemZone* zone = System->FindZone(step->ZoneID);
        zone->GetPathEnds(&step->Start, &step->End);
        steps.push_back(step);
    }

    BuildPoints(steps);
    for (size_t index = 0; index < steps.size(); ++index)
        ZoneSteps[steps[index]->ZoneID].push_back((int)index);
}

// Two neighbouring zones meet at the midpoint of their nearest ends.
void PatrolPath::BuildPoints(std::vector<ZonePathLabel*> const& steps)
{
    if (steps.empty())
        return;

    ZonePathLabel const& first = *steps.front();
    if (steps.size() == 1)
    {
        Points.push_back(first.Start);
        Points.push_back(first.End);
        return;
    }

    // The path starts at the end of the first zone that is farther from the second one.
    ZonePathLabel const& second = *steps[1];
    Vector closest;
    float const startDistance = (float)DistanceSquaredToSegment(first.Start, second.Start,
                                                                second.End, &closest);
    double const endDistance = DistanceSquaredToSegment(first.End, second.Start, second.End,
                                                        &closest);
    bool const startIsNearer = (double)startDistance < endDistance ||
                               IsSamePoint(first.End, first.Start);
    Points.push_back(startIsNearer ? first.End : first.Start);

    // The end of the zone before.
    Vector current = startIsNearer ? first.Start : first.End;
    for (size_t index = 1; index < steps.size(); ++index)
    {
        ZonePathLabel const& step = *steps[index];
        bool const fromStart = LengthSquaredXZY(SubtractVectors(current, step.End)) >
                               LengthSquaredXZY(SubtractVectors(current, step.Start));
        Vector const& nearEnd = fromStart ? step.Start : step.End;
        Points.push_back(DivideVector(AddVectors(current, nearEnd), 2.0f));
        current = fromStart ? step.End : step.Start;
    }

    // The two ends of a loop become one point.
    Loop = LengthSquaredXZY(SubtractVectors(Points.front(), current)) < LOOP_DISTANCE_SQUARED;
    if (Loop)
    {
        Vector const sum = AddVectors(current, Points.front());
        current.x = sum.x * 0.5f;
        current.y = sum.y * 0.5f;
        current.z = sum.z * 0.5f;
        Points.front() = current;
    }
    Points.push_back(current);
}

// An object can be near several points.
// Retail: 0x06f378c0
bool PatrolPath::RegisterObject(unsigned int objectID, Vector const& position)
{
    bool registered = false;
    for (unsigned int index = 0; index < Points.size(); ++index)
    {
        Vector offset;
        offset.x = Points[index].x - position.x;
        offset.y = Points[index].y - position.y;
        offset.z = Points[index].z - position.z;
        double const distanceSquared = (double)offset.z * offset.z
                                     + (double)offset.y * offset.y
                                     + (double)offset.x * offset.x;
        if (!(distanceSquared < (double)g_PatrolPathObjectDistanceSq))
            continue;

        std::vector<PatrolPathObject>::iterator found = FindPathObject(&Objects, objectID);
        if (found == Objects.end())
        {
            PatrolPathObject entry;
            entry.ObjectID = objectID;
            found = Objects.insert(Objects.end(), entry);
        }
        found->PointIndices.push_back((int)index);
        registered = true;
    }
    return registered;
}

// When first is greater than last, the range goes through the end of the path to its start. Each
// object is returned once, with all its points. A mask of 0 finds nothing.
// Retail: 0x06f37aa0
void PatrolPath::FindObjectsInRange(std::vector<PatrolPathObject>* out, int first, int last,
                                     unsigned int typeMask)
{
    out->clear();

    if (first == -1)
        first = 0;
    if (last == -1)
        last = (int)Points.size() - 1;

    for (PatrolPathObject const& object : Objects)
    {
        unsigned int type = 0xffffffff;
        if (typeMask != 0)
            pub::SpaceObj::GetType(object.ObjectID, type);
        if ((type & typeMask) == 0)
            continue;

        for (int index : object.PointIndices)
        {
            bool inRange;
            if (first <= last)
                inRange = first <= index && index <= last;
            else
                inRange = first <= index || index <= last;
            if (!inRange)
                continue;

            if (FindPathObject(out, object.ObjectID) == out->end())
                out->push_back(object);
            break;
        }
    }
}

// Retail: 0x06f37d30
void PatrolPath::GetObjectPointIndices(unsigned int objectID, std::vector<int>* out)
{
    out->clear();

    std::vector<PatrolPathObject>::iterator found = FindPathObject(&Objects, objectID);
    if (found != Objects.end())
        *out = found->PointIndices;
}

// Retail: 0x06f37ea0
bool PatrolPath::GetZoneSegments(unsigned int zoneID, std::vector<PatrolPathSegment>* out)
{
    out->clear();

    std::map<unsigned int, std::vector<int>>::iterator found = ZoneSteps.find(zoneID);
    if (found == ZoneSteps.end())
        return false;

    std::vector<int> const& steps = found->second;
    out->reserve(steps.size() * 2);

    for (int step : steps)
    {
        PatrolPathSegment segment;
        segment.FirstPoint = step;
        segment.SecondPoint = step + 1;
        out->push_back(segment);
    }
    return true;
}

// Retail: 0x06f37ff0
int PatrolPath::GetZoneIDs(std::vector<unsigned int>* out)
{
    out->clear();
    out->reserve(ZoneSteps.size());

    for (auto const& [zoneID, steps] : ZoneSteps)
    {
        out->push_back(zoneID);
    }
    return (int)out->size();
}
