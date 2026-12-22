// Geometry::Sphere, Geometry::Frustum and ZoneFrame, with the tests against zones.
//
// Retail: Common.dll.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

#include <cstddef>

namespace Universe { struct IZone; }

struct CullPlane;
namespace Geometry
{
    struct Sphere
    {
        Vector center;
        float radius;
    };

    struct Frustum
    {
        Transform xform;
        float angleX;
        float angleY;
        float distance;

        // 0 is the near side, 1 the far one, 2 to 5 are the others.
        CullPlane GetPlane(unsigned index) const;
    };
}

// The position and size of a zone shape. The two functions below take dim as half the size of a
// box.
struct ZoneFrame
{
    Transform xform;
    float dim[3];

    // Only for a box. dst is the nearest point of the box. Returns whether src is outside.
    bool ClampPointToBoxSurface(Vector const* src, Vector* dst) const;
    // Only for a box. The squared distance to the surface, negative inside.
    double BoxSignedDistanceSq(Vector const& point) const;
};

COMMON_API bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone);

// A sphere that only touches the zone is outside.
COMMON_API bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone);
