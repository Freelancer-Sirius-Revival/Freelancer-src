// The path through the zones that share a path_label.
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"

#include <map>
#include <vector>

struct CSystemInfo;
struct ZonePathLabel;

// An object near the path and the points it is near.
struct PatrolPathObject
{
    WorldObjectID ObjectID = NO_OBJECT_ID;
    std::vector<int> PointIndices;
};

// A part of the path: two indices into PatrolPath::Points.
struct PatrolPathSegment
{
    int FirstPoint;
    int SecondPoint;
};

// Bits for the usage values of path_label.
enum PathUsage
{
    PATH_USAGE_PATROL = 0x1,
    PATH_USAGE_TRADE = 0x10
};

// A dockable object within this distance of a point of the path is a dock target of the path
// ([PatrolPath] dock_object_distance of decomp_extended.ini).
float GetPatrolPathObjectDistance();

// CSystemInfo owns the paths; each zone of a path points at it.
struct PatrolPath
{
    std::vector<PatrolPathObject> Objects;
    IDString Label;                                // path_label
    std::vector<Vector> Points;
    // The parts of the path that belong to a zone, by zone id. Part i lies between Points[i] and
    // Points[i + 1].
    std::map<SpaceZoneID, std::vector<int>> ZoneSteps;
    CSystemInfo* System = nullptr;
    bool Loop = false;                             // the last point is also the first
    bool MissionEligible = false;
    unsigned int Usage = 0;                         // PathUsage bits

    // first and last point to the iterators of all labels with one path_label. The constructor
    // sets the Start and End of the labels.
    PatrolPath(ZonePathLabel* const* first, ZonePathLabel* const* last,
                CSystemInfo* system);

    // Adds the object to all points it is near. False when there is none.
    bool RegisterObject(WorldObjectID objectID, const Vector& position);
    // The objects near the points first to last whose type has a bit of typeMask. -1 stands for
    // the first and the last point of the path. first can be greater than last.
    void FindObjectsInRange(std::vector<PatrolPathObject>* out, int first, int last,
                            unsigned int typeMask);
    // Empty for an object that is not near the path.
    void GetObjectPointIndices(WorldObjectID objectID, std::vector<int>* out);
    // False when the zone is not on the path.
    bool GetZoneSegments(SpaceZoneID zoneID, std::vector<PatrolPathSegment>* out);
    // In ascending order. Returns their number.
    int GetZoneIDs(std::vector<SpaceZoneID>* out);

private:
    // Sets Points and Loop. steps are the zones in the order of the path.
    void BuildPoints(const std::vector<ZonePathLabel*>& steps);
};
