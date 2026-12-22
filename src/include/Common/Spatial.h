// Spatial partitions: NewSpatial makes one, FreeSpatial deletes it.
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "INIReader.h"

namespace Geometry { struct Sphere; struct Frustum; } // Geometry.h

struct SpatialEntry
{
    void* Object;
    Vector Position;
    float Radius;
};

// A query adds to the result and does not reset Count. Capacity needs a value before.
struct SpatialQueryResult
{
    unsigned Capacity;
    unsigned Count;
    void* Items[0x800];

    // Null is left out, and so is everything after Capacity.
    void Append(void* object);
};

// Direction is a unit vector.
struct SpatialRay
{
    Vector Origin;
    Vector Direction;
    float Length;
};

struct ISpatialPartition
{
    virtual ~ISpatialPartition() {}
    virtual void Clear() = 0;
    virtual void Remove(void* object) = 0;
    virtual void Add(SpatialEntry const* entry) = 0;
    virtual void AddArray(SpatialEntry const* entries, unsigned count) = 0;
    // A BSP uses the sphere around the frustum. Linear always gives 0.
    virtual int QueryFrustum(Geometry::Frustum const* frustum, SpatialQueryResult* result) = 0;
    virtual int QuerySphere(Geometry::Sphere const* sphere, SpatialQueryResult* result) = 0;
    // A BSP can also find entries behind the end of the ray. Linear always gives 0.
    virtual int QueryRay(SpatialRay const* ray, SpatialQueryResult* result) = 0;
};

inline void SpatialAddObject(ISpatialPartition* spatial, SpatialEntry const* entry)
{
    spatial->Add(entry);
}

inline int SpatialFill(ISpatialPartition* spatial, Geometry::Sphere const* query, SpatialQueryResult* result)
{
    return spatial->QuerySphere(query, result);
}

inline int SpatialFillFrustum(ISpatialPartition* spatial, Geometry::Frustum const* query,
                              SpatialQueryResult* result)
{
    return spatial->QueryFrustum(query, result);
}

COMMON_API void __cdecl FreeSpatial(ISpatialPartition* spatial);
COMMON_API ISpatialPartition* __cdecl NewSpatial(char const* type);
