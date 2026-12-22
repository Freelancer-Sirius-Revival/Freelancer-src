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
        std::vector<PatrolPathObject>::iterator it = objects->begin();
        while (it != objects->end() && it->ObjectID != objectID)
            ++it;
        return it;
    }
} // namespace

// Two neighbouring zones meet at the midpoint of their nearest ends.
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
        steps.insert(steps.end(), step);
    }

    if (steps.empty())
        return;

    if (steps.begin() + 1 == steps.end())
    {
        ZonePathLabel* step = steps.front();
        Loop = false;
        Points.insert(Points.end(), 1, step->Start);
        Points.insert(Points.end(), 1, step->End);
    }
    else
    {
        // The path starts at the end of the first zone that is farther from the second one.
        ZonePathLabel* firstStep = steps[0];
        ZonePathLabel* secondStep = steps[1];
        Vector startClosest;
        Vector endClosest;
        float const startDistance = (float)DistanceSquaredToSegment(
            &firstStep->Start, &secondStep->Start, &secondStep->End, &startClosest);
        double const endDistance = DistanceSquaredToSegment(
            &firstStep->End, &secondStep->Start, &secondStep->End, &endClosest);
        Vector const nearObject = ((double)startDistance < endDistance)
            ? firstStep->Start : firstStep->End;

        double const deltaX = (double)nearObject.x - firstStep->Start.x;
        double const deltaY = (double)nearObject.y - firstStep->Start.y;
        double const deltaZ = (double)nearObject.z - firstStep->Start.z;
        Vector current;
        if (deltaX * deltaX <= SAME_POINT_TOLERANCE_SQUARED && deltaY * deltaY <= SAME_POINT_TOLERANCE_SQUARED &&
            deltaZ * deltaZ <= SAME_POINT_TOLERANCE_SQUARED)
        {
            Points.insert(Points.end(), firstStep->End);
            current = firstStep->Start;
        }
        else
        {
            Points.insert(Points.end(), firstStep->Start);
            current = firstStep->End;
        }

        // current is the end of the zone before.
        for (std::vector<ZonePathLabel*>::iterator it = steps.begin() + 1; it != steps.end(); ++it)
        {
            ZonePathLabel* step = *it;
            Vector const toStart = SubtractVectors(current, step->Start);
            Vector const toEnd = SubtractVectors(current, step->End);
            Vector joint;
            if (LengthSquaredXZY(toEnd) > LengthSquaredXZY(toStart))
            {
                joint = DivideVector(AddVectors(current, step->Start), 2.0f);
                current = step->End;
            }
            else
            {
                joint = DivideVector(AddVectors(current, step->End), 2.0f);
                current = step->Start;
            }
            Points.insert(Points.end(), 1, joint);
        }

        // The two ends of a loop become one point.
        Vector gap;
        gap.z = Points.front().z - current.z;
        gap.y = Points.front().y - current.y;
        gap.x = Points.front().x - current.x;
        if (LengthSquaredXZY(gap) < LOOP_DISTANCE_SQUARED)
        {
            Loop = true;
            Vector const sum = AddVectors(current, Points.front());
            Vector middle;
            middle.x = sum.x * 0.5f;
            middle.y = sum.y * 0.5f;
            middle.z = sum.z * 0.5f;
            Points.insert(Points.end(), 1, middle);
            Points.front() = middle;
        }
        else
        {
            Loop = false;
            Points.insert(Points.end(), 1, current);
        }
    }

    int stepIndex = 0;
    for (ZonePathLabel const* label : steps)
    {
        unsigned int const zoneID = label->ZoneID;
        std::map<unsigned int, std::vector<int>>::iterator found = ZoneSteps.find(zoneID);
        if (found == ZoneSteps.end())
        {
            found = ZoneSteps.insert(
                std::pair<unsigned int const, std::vector<int>>(zoneID, std::vector<int>())).first;
        }
        found->second.insert(found->second.end(), 1, stepIndex);
        ++stepIndex;
    }
}

// An object can be near several points.
// Retail: 0x06f378c0
bool PatrolPath::RegisterObject(unsigned int objectID, Vector const* position)
{
    bool registered = false;
    for (unsigned int index = 0; index < Points.size(); ++index)
    {
        Vector offset;
        offset.x = Points[index].x - position->x;
        offset.y = Points[index].y - position->y;
        offset.z = Points[index].z - position->z;
        double const distanceSquared = (double)offset.z * offset.z
                                     + (double)offset.y * offset.y
                                     + (double)offset.x * offset.x;
        if (!(distanceSquared < (double)g_PatrolPathObjectDistanceSq))
            continue;

        PatrolPathObject entry;
        entry.ObjectID = objectID;
        std::vector<PatrolPathObject>::iterator found = FindPathObject(&Objects, objectID);
        if (found != Objects.end())
        {
            found->PointIndices.insert(found->PointIndices.end(), 1, (int)index);
        }
        else
        {
            entry.PointIndices.insert(entry.PointIndices.end(), 1, (int)index);
            Objects.insert(Objects.end(), entry);
        }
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
                out->insert(out->end(), object);
            break;
        }
    }
}

// Retail: 0x06f37d30
void PatrolPath::GetObjectPointIndices(unsigned int const* objectID, std::vector<int>* out)
{
    out->clear();

    std::vector<PatrolPathObject>::iterator found = FindPathObject(&Objects, *objectID);
    if (found == Objects.end())
        return;
    if (&found->PointIndices == out)
        return;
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
        out->insert(out->end(), 1, segment);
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
        out->insert(out->end(), 1, zoneID);
    }
    return (int)out->size();
}
