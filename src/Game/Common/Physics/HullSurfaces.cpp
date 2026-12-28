// The collision surfaces that do not come from a .sur file: a pyramid and a box.
//
// A surface has the form of the surf chunk of a .sur file: the header with the mass properties, one
// ledge (a convex hull) of triangles and points, and the root of the ledge tree with the bounding
// sphere and box.
//
// Decomp-only: no retail counterpart. The original computes both hulls from their points with qhull.

#include "HullSurfaces.h"
#include "Math/Math3D.h"
#include "ivp_collision/ivp_compact_surface.h"
#include "ivp_utility/ivp_malloc.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>

// Types, constants and helpers local to this file.
namespace
{
    // A length in a surface can be a byte in units of this part of the radius.
    constexpr float RADIUS_STEP = 0.004f;
    // In IVP_Compact_Ledge::SizeAndFlags: the ledge is in its compact form.
    constexpr uint32_t LEDGE_COMPACT_FLAG = 0x4;
    constexpr uint32_t OPPOSITE_OFFSET_MASK = 0x7fff;

    struct HullTriangle
    {
        // Indices of points, counter-clockwise seen from outside.
        uint32_t Corners[3];
        // The index of a triangle on the far side of the hull. IVP starts there to find the triangle
        // nearest to a point behind the hull.
        uint32_t FarTriangle;
    };

    struct HullMass
    {
        Vector Center;
        // For a mass of 1. For each axis the root of b * b + c * c, where b and c are the mean
        // squares of the distance from the centre along the two other axes.
        Vector Inertia;
        // The distance of the farthest corner from the centre.
        float Radius;
        // The largest distance of a corner from the line through the centre at a right angle to one of
        // its triangles.
        float Deviation;
    };

    template <int POINT_COUNT, int TRIANGLE_COUNT>
    struct HullSurface
    {
        IVP_Compact_Surface Header;
        IVP_Compact_Ledge Ledge;
        IVP_Compact_Triangle Triangles[TRIANGLE_COUNT];
        IVP_U_Float_Point Points[POINT_COUNT];
        IVP_Compact_Ledgetree_Node Root;
    };

    uint8_t InRadiusSteps(double length, float radius)
    {
        return (uint8_t)((int)(length / ((double)radius * RADIUS_STEP)) + 1);
    }

    // The steps from an edge to the edge of the neighbour triangle with the same two points, in units
    // of an edge. Each triangle has the size of four edges.
    template <int TRIANGLE_COUNT>
    int OppositeEdgeOffset(HullTriangle const (&triangles)[TRIANGLE_COUNT], int triangle, int edge)
    {
        uint32_t const start = triangles[triangle].Corners[edge];
        uint32_t const end = triangles[triangle].Corners[(edge + 1) % 3];
        for (int other = 0; other < TRIANGLE_COUNT; ++other)
        {
            for (int otherEdge = 0; otherEdge < 3; ++otherEdge)
            {
                // The neighbour has the edge in the other direction.
                if (triangles[other].Corners[otherEdge] == end && triangles[other].Corners[(otherEdge + 1) % 3] == start)
                    return (other - triangle) * 4 + (otherEdge - edge);
            }
        }
        return 0;
    }

    // The bounding box of the points has its centre at 0 and the size 2 * halfExtents.
    template <int POINT_COUNT, int TRIANGLE_COUNT>
    IVP_Compact_Surface* CreateHullSurface(Vector const (&points)[POINT_COUNT],
                                           HullTriangle const (&triangles)[TRIANGLE_COUNT],
                                           HullMass const& mass, Vector const& halfExtents)
    {
        using Hull = HullSurface<POINT_COUNT, TRIANGLE_COUNT>;
        constexpr int LEDGE_OFFSET = offsetof(Hull, Ledge);
        constexpr int ROOT_OFFSET = offsetof(Hull, Root);
        constexpr int HULL_SIZE = ROOT_OFFSET + sizeof(IVP_Compact_Ledgetree_Node);

        Hull* const hull = new (ivp_malloc_aligned(sizeof(Hull), alignof(Hull))) Hull{};

        IVP_Compact_Surface& header = hull->Header;
        header.mass_center[0] = mass.Center.x;
        header.mass_center[1] = mass.Center.y;
        header.mass_center[2] = mass.Center.z;
        header.rotation_inertia[0] = mass.Inertia.x;
        header.rotation_inertia[1] = mass.Inertia.y;
        header.rotation_inertia[2] = mass.Inertia.z;
        header.upper_limit_radius = mass.Radius;
        header.max_deviation_and_size = (uint32_t)HULL_SIZE << 8 | InRadiusSteps(mass.Deviation, mass.Radius);
        header.offset_ledgetree_root = ROOT_OFFSET;

        IVP_Compact_Ledge& ledge = hull->Ledge;
        ledge.CPointOffset = offsetof(Hull, Points) - LEDGE_OFFSET;
        ledge.SizeAndFlags = (uint32_t)(ROOT_OFFSET - LEDGE_OFFSET) / 16 << 8 | LEDGE_COMPACT_FLAG;
        ledge.NTriangles = TRIANGLE_COUNT;

        for (int index = 0; index < TRIANGLE_COUNT; ++index)
        {
            IVP_Compact_Triangle& triangle = hull->Triangles[index];
            triangle.TriInfo = (uint32_t)index | triangles[index].FarTriangle << 12;
            for (int edge = 0; edge < 3; ++edge)
            {
                uint32_t const opposite = (uint32_t)OppositeEdgeOffset(triangles, index, edge) & OPPOSITE_OFFSET_MASK;
                triangle.CEdge[edge].Data = triangles[index].Corners[edge] | opposite << 16;
            }
        }

        for (int index = 0; index < POINT_COUNT; ++index)
            hull->Points[index] = { points[index].x, points[index].y, points[index].z, 0.0f };

        IVP_Compact_Ledgetree_Node& root = hull->Root;
        root.offset_compact_ledge = LEDGE_OFFSET - ROOT_OFFSET;
        root.radius = Length(halfExtents);
        root.box_sizes[0] = InRadiusSteps(halfExtents.x, root.radius);
        root.box_sizes[1] = InRadiusSteps(halfExtents.y, root.radius);
        root.box_sizes[2] = InRadiusSteps(halfExtents.z, root.radius);

        return &header;
    }
} // namespace

IVP_Compact_Surface* CmnPhySys::CreatePyramidSurface()
{
    Vector const points[] = {
        { -0.5f, -0.5f,  0.5f },
        {  0.5f,  0.5f,  0.5f },
        { -0.5f,  0.5f,  0.5f },
        {  0.5f, -0.5f,  0.5f },
        {  0.0f,  0.0f, -0.5f },  // the tip
    };
    HullTriangle const triangles[] = {
        { { 0, 1, 2 }, 2 },  // the base
        { { 0, 3, 1 }, 2 },
        { { 4, 2, 1 }, 5 },  // the sides
        { { 2, 4, 0 }, 4 },
        { { 1, 3, 4 }, 3 },
        { { 3, 0, 4 }, 2 },
    };

    HullMass mass;
    mass.Center = { 0.0f, 0.0f, 0.25f };
    // 1/16, 1/16 and the root of 1/200 with the rounding errors of IVP's calculation.
    mass.Inertia = { 0.0625000149f, 0.0625000224f, 0.0707106888f };
    mass.Radius = 0.75f;
    // From the middle of the base to its corners.
    mass.Deviation = 0.707106769f;

    return CreateHullSurface(points, triangles, mass, { 0.5f, 0.5f, 0.5f });
}

IVP_Compact_Surface* CmnPhySys::CreateBoxSurface(Vector const& halfExtents)
{
    float const x = halfExtents.x;
    float const y = halfExtents.y;
    float const z = halfExtents.z;
    Vector const points[] = {
        {  x,  y, -z },
        {  x, -y, -z },
        { -x,  y, -z },
        { -x, -y, -z },
        {  x, -y,  z },
        {  x,  y,  z },
        { -x,  y,  z },
        { -x, -y,  z },
    };
    // Two for each side.
    HullTriangle const triangles[] = {
        { { 0, 1, 2 }, 9 },   // -z
        { { 2, 1, 3 }, 8 },
        { { 0, 4, 1 }, 11 },  // x
        { { 0, 5, 4 }, 10 },
        { { 0, 2, 5 }, 7 },   // y
        { { 5, 2, 6 }, 6 },
        { { 1, 7, 3 }, 5 },   // -y
        { { 1, 4, 7 }, 4 },
        { { 7, 5, 6 }, 1 },   // z
        { { 7, 4, 5 }, 0 },
        { { 7, 6, 3 }, 3 },   // -x
        { { 3, 6, 2 }, 2 },
    };

    // The mean squares of the distance from the middle along each axis.
    float const meanX = x * x / 3.0f;
    float const meanY = y * y / 3.0f;
    float const meanZ = z * z / 3.0f;

    HullMass mass;
    mass.Center = { 0.0f, 0.0f, 0.0f };
    mass.Inertia = { std::hypot(meanY, meanZ), std::hypot(meanX, meanZ), std::hypot(meanX, meanY) };
    mass.Radius = Length(halfExtents);
    // From the middle of the largest side to its corners.
    mass.Deviation = std::fmax(std::fmax(std::hypot(x, y), std::hypot(x, z)), std::hypot(y, z));

    return CreateHullSurface(points, triangles, mass, halfExtents);
}
