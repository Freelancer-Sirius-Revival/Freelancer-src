// FrustumCull and SphereCull, which tell whether a zone is outside a view frustum or a sphere.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "ZoneInternal.h"
#include "Common/Geometry.h"

#include "Math/X87Trig.h"
#include "X86Math/X86Math.h"

// Helpers local to this file.
namespace
{
    enum FrustumPlane : unsigned
    {
        FRUSTUM_NEAR = 0,
        FRUSTUM_FAR = 1,
        FRUSTUM_LEFT = 2,
        FRUSTUM_RIGHT = 3,
        FRUSTUM_TOP = 4,
        FRUSTUM_BOTTOM = 5,
        FRUSTUM_PLANE_COUNT = 6
    };

    const float CULL_HALF = 0.5f;

    int s_FrustumCapSteps = 5;

    Vector FrustumColumn(const Geometry::Frustum& frustum, int column)
    {
        return GetMatrixColumn(frustum.xform.rotation, column);
    }

} // namespace

// n does not need the length 1.
// Retail: 0x0632f8b0
void CullPlane::Set(const Vector& point, const Vector& n)
{
    Normal = n;
    const double inverse = 1.0 / sqrt(((double)Normal.x * Normal.x +
                                       (double)(Normal.y) * Normal.y) +
                                      (double)(Normal.z) * Normal.z);
    const double normalX = inverse * Normal.x;
    Normal.x = (float)normalX;
    const double normalY = inverse * Normal.y;
    Normal.y = (float)normalY;
    const double normalZ = inverse * Normal.z;
    Normal.z = (float)normalZ;
    d = (float)((normalZ * point.z + normalY * point.y) + normalX * point.x);
}

// Helpers local to this file.
namespace
{
    // angle is in radians. axis does not need the length 1.
    // Retail: 0x0633d150
    void CullQuatFromAxisAngle(Quaternion& quat, const Vector& axis, float angle)
    {
        const double half = (double)angle * CULL_HALF;
        const double length = sqrt(((double)axis.x * axis.x + (double)axis.y * axis.y) +
                                   (double)axis.z * axis.z);
        const float scale = (float)(X87Sin(half) / length);
        quat.w = X87CosF(half);
        quat.x = scale * axis.x;
        quat.y = scale * axis.y;
        quat.z = scale * axis.z;
    }

    // Retail: 0x0633d040
    Vector CullQuatRotate(const Quaternion& quat, const Vector& v)
    {
        const double crossX = (double)quat.z * v.y - (double)v.z * quat.y;
        const double crossY = (double)v.z * quat.x - (double)quat.z * v.x;
        const float crossZ = (float)((double)v.x * quat.y - (double)quat.x * v.y);
        const float twoW = (float)((double)quat.w + quat.w);
        const float spinX = (float)(crossX * twoW);
        const double spinY = crossY * twoW;
        const double spinZ = (double)crossZ * twoW;

        const double twoDot = (((double)quat.z * v.z + (double)quat.y * v.y) +
                               (double)quat.x * v.x) * 2.0;
        const double alongX = twoDot * quat.x;
        const float alongY = (float)(twoDot * quat.y);
        const float alongZ = (float)(twoDot * quat.z);

        const double cos2 = ((double)quat.w * quat.w) * 2.0 - 1.0;
        const float keepX = (float)(cos2 * v.x);
        const float keepY = (float)(cos2 * v.y);
        const float keepZ = (float)(cos2 * v.z);

        const double sumX = (double)keepX + alongX;
        const double sumY = (double)keepY + alongY;
        const float sumZ = (float)((double)keepZ + alongZ);

        return {(float)(sumX - spinX), (float)(sumY - spinY), (float)((double)sumZ - spinZ)};
    }

    // Retail: 0x0633d5d0
    Vector CullRotateAboutAxis(const Vector& v, const Vector& axis, float angle)
    {
        Quaternion quat;
        CullQuatFromAxisAngle(quat, axis, angle);

        const double crossX = (double)quat.z * v.y - (double)quat.y * v.z;
        const double crossY = (double)quat.x * v.z - (double)quat.z * v.x;
        const double crossZ = (double)quat.y * v.x - (double)quat.x * v.y;
        const float twoW = (float)((double)quat.w + quat.w);
        const Vector spin = {(float)(crossX * twoW), (float)(crossY * twoW), (float)(crossZ * twoW)};

        const double twoDot = (((double)quat.x * v.x + (double)quat.y * v.y) +
                               (double)quat.z * v.z) * 2.0;
        const Vector along = {(float)(twoDot * quat.x), (float)(quat.y * twoDot), (float)(quat.z * twoDot)};

        const double cos2 = ((double)quat.w * quat.w) * 2.0 - 1.0;
        const Vector keep = {(float)(cos2 * v.x), (float)(cos2 * v.y), (float)(cos2 * v.z)};

        const double sumX = (double)along.x + keep.x;
        const double sumY = (double)along.y + keep.y;
        const float sumZ = (float)((double)along.z + keep.z);

        return {(float)(sumX - spin.x), (float)(sumY - spin.y), (float)((double)sumZ - spin.z)};
    }
} // namespace

// The normal points into the frustum.
// Retail: 0x0633cc20
CullPlane Geometry::Frustum::GetPlane(unsigned index) const
{
    const Vector& apex = xform.translation;
    Vector point;
    Vector normal;
    switch (index)
    {
    case FRUSTUM_NEAR:
        point = apex;
        normal = -FrustumColumn(*this, 2);
        break;
    case FRUSTUM_FAR:
    {
        const Vector forward = FrustumColumn(*this, 2);
        point = apex - (forward * distance);
        normal = FrustumColumn(*this, 2);
        break;
    }
    case FRUSTUM_LEFT:
    case FRUSTUM_RIGHT:
    case FRUSTUM_TOP:
    case FRUSTUM_BOTTOM:
    {
        point = apex;
        const bool horizontal = (index == FRUSTUM_LEFT || index == FRUSTUM_RIGHT);
        const Vector axis = FrustumColumn(*this, horizontal ? 1 : 0);
        const Vector back = -FrustumColumn(*this, 2);
        const double halfAngle = (double)(horizontal ? angleX : angleY) * CULL_HALF;
        const float angle = (index == FRUSTUM_LEFT || index == FRUSTUM_TOP)
            ? (float)(halfAngle - HALF_PI_FLOAT)
            : (float)(HALF_PI_FLOAT - halfAngle);
        Quaternion quat;
        CullQuatFromAxisAngle(quat, axis, angle);
        normal = CullQuatRotate(quat, back);
        break;
    }
    default:
        point = {0.0f, 0.0f, 0.0f};
        normal = point;
        break;
    }

    CullPlane plane;
    plane.Set(point, normal);
    return plane;
}

// Types and helpers local to this file.
namespace
{
    enum PlaneSide
    {
        PLANE_SIDE_STRADDLE = 0,
        PLANE_SIDE_FRONT = 1,
        PLANE_SIDE_BEHIND = 2,
    };
} // namespace

// Retail: 0x0633cb50
int ZoneEllipsoid::PlaneSide(const CullPlane& plane) const
{
    Matrix transposed;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            transposed.e[row][column] = m_Scaled.e[column][row];
    }
    const Vector spread = RotateVector(transposed, plane.Normal);

    const double dist = (((double)m_Pos.y * plane.Normal.y +
                          (double)m_Pos.z * plane.Normal.z) +
                         (double)plane.Normal.x * m_Pos.x) - plane.d;
    const double extent = ((double)spread.z * plane.Normal.z +
                           (double)spread.x * plane.Normal.x) +
                          (double)spread.y * plane.Normal.y;
    if (extent > dist * dist)
        return PLANE_SIDE_STRADDLE;
    if (dist < 0.0f)
        return PLANE_SIDE_BEHIND;
    return PLANE_SIDE_FRONT;
}

// Helpers local to this file.
namespace
{
    // The sphere is completely outside one of the planes.
    // Retail: 0x0633d1e0
    bool FrustumCullsSphere(const Geometry::Frustum& frustum, const Geometry::Sphere& sphere)
    {
        const Vector& apex = frustum.xform.translation;
        for (unsigned index = 0; index < FRUSTUM_PLANE_COUNT; ++index)
        {
            Vector point;
            Vector normal;
            switch (index)
            {
            case FRUSTUM_NEAR:
                point = apex;
                normal = -FrustumColumn(frustum, 2);
                break;
            case FRUSTUM_FAR:
                point = apex - (FrustumColumn(frustum, 2) * frustum.distance);
                normal = FrustumColumn(frustum, 2);
                break;
            case FRUSTUM_LEFT:
                point = apex;
                normal = CullRotateAboutAxis(-FrustumColumn(frustum, 2), FrustumColumn(frustum, 1),
                                             (float)((double)frustum.angleX * CULL_HALF - HALF_PI_FLOAT));
                break;
            case FRUSTUM_RIGHT:
                point = apex;
                normal = CullRotateAboutAxis(-FrustumColumn(frustum, 2), FrustumColumn(frustum, 1),
                                             (float)(HALF_PI_FLOAT - (double)frustum.angleX * CULL_HALF));
                break;
            case FRUSTUM_TOP:
            {
                point = apex;
                Quaternion quat;
                CullQuatFromAxisAngle(quat, FrustumColumn(frustum, 0),
                                      (float)((double)frustum.angleY * CULL_HALF - HALF_PI_FLOAT));
                normal = CullQuatRotate(quat, -FrustumColumn(frustum, 2));
                break;
            }
            case FRUSTUM_BOTTOM:
                point = apex;
                normal = CullRotateAboutAxis(-FrustumColumn(frustum, 2), FrustumColumn(frustum, 0),
                                             (float)(HALF_PI_FLOAT - (double)frustum.angleY * CULL_HALF));
                break;
            default:
                point = {0.0f, 0.0f, 0.0f};
                normal = point;
                break;
            }

            CullPlane plane;
            plane.Set(point, normal);

            const double dist = (((double)plane.Normal.x * sphere.center.x +
                                  (double)plane.Normal.z * sphere.center.z) +
                                 (double)plane.Normal.y * sphere.center.y) - plane.d;
            const double radius = sphere.radius;
            int side = PLANE_SIDE_STRADDLE;
            if (dist > radius)
                side = PLANE_SIDE_FRONT;
            else if (dist < -radius)
                side = PLANE_SIDE_BEHIND;
            if (side == PLANE_SIDE_BEHIND)
                return true;
        }
        return false;
    }

} // namespace

// Negative inside. dim has half of the size.
// Retail: 0x0633daa0
double ZoneFrame::BoxSignedDistanceSq(const Vector& point) const
{
    const Vector delta = point - xform.translation;
    const Vector local = InverseRotateVector(xform.rotation, delta);

    bool outside = false;
    float closestX = local.x;
    float closestY = local.y;
    double closestZ = local.z;

    const double rawX = fabs((double)local.x) - dim[0];
    const float excessX = (float)rawX;
    if (rawX >= 0.0)
    {
        closestX = (float)(copysign((double)(dim[0]), (double)local.x));
        outside = true;
    }

    const double rawY = fabs((double)local.y) - dim[1];
    const float excessY = (float)rawY;
    if (rawY >= 0.0)
    {
        closestY = (float)(copysign((double)(dim[1]), (double)local.y));
        outside = true;
    }

    const double rawZ = fabs((double)local.z) - dim[2];
    const float excessZ = (float)rawZ;
    if (rawZ >= 0.0)
    {
        closestZ = copysign((double)dim[2], (double)local.z);
        outside = true;
    }
    else if (!outside)
    {
        if (excessX >= excessY)
        {
            if (excessX >= excessZ)
                closestX = (float)(copysign((double)(dim[0]), (double)local.x));
            else
                closestZ = copysign((double)dim[2], (double)local.z);
        }
        else
        {
            if (excessY >= excessZ)
                closestY = (float)(copysign((double)(dim[1]), (double)local.y));
            else
                closestZ = copysign((double)dim[2], (double)local.z);
        }
    }

    const float dx = (float)((double)local.x - closestX);
    const float dy = (float)((double)local.y - closestY);
    const double dz = (double)local.z - closestZ;
    double value = ((dz * dz) + (double)dy * dy) + (double)dx * dx;
    if (!outside)
        value = -value;
    return value;
}

// Negative inside.
// Retail: 0x0633dd10
double ZoneEllipsoid::SignedDistance(const Vector& point) const
{
    const double dx = (double)point.x - m_Pos.x;
    const float dy = (float)((double)point.y - m_Pos.y);
    const double dz = (double)point.z - m_Pos.z;
    const double length = sqrt((dx * dx + dz * dz) + (double)dy * dy);
    const float lengthF = (float)length;
    if (length < NEAR_CENTRE_LENGTH)
        return -MinRadius();

    const double inverse = 1.0 / lengthF;
    const Vector dir = {(float)(dx * inverse), (float)(dy * inverse), (float)(dz * inverse)};
    const Vector local = InverseRotateVector(m_Orientation, dir);
    return lengthF - RadiusAlong(local);
}

// Helpers local to this file.
namespace
{
    ZoneEllipsoid CullEllipsoid(const Universe::IZone& zone)
    {
        ZoneEllipsoid ellipsoid;
        const Vector size = zone.GetSize();
        const Transform& xform = zone.GetTransform();
        ellipsoid.SetFrame(xform.rotation, xform.translation);
        ellipsoid.SetRadii(size);
        return ellipsoid;
    }

    // True when the ellipsoid is outside the plane of the step.
    bool CapStepCulls(const ZoneEllipsoid& ellipsoid, const Vector& center, float sweep, int step, bool horizontal)
    {
        const double angle = ((double)step * sweep) / s_FrustumCapSteps;
        const float sin = X87SinF(angle);
        const float negCos = -X87CosF(angle);
        const Vector dir = horizontal ? Vector{sin, 0.0f, negCos} : Vector{0.0f, sin, negCos};
        CullPlane plane;
        plane.Set(center, dir);
        return ellipsoid.PlaneSide(plane) == PLANE_SIDE_FRONT;
    }
} // namespace

// True when the zone is outside. An ellipsoid that crosses only the far plane and one side plane is
// also tested against planes between these two.
// Retail: 0x0633c6d0
bool __cdecl FrustumCull(const Geometry::Frustum& frustum, const Universe::IZone* zone)
{
    if (zone == nullptr)
        return false;

    if (zone->GetShape() != Universe::ZONE_SHAPE_ELLIPSOID)
    {
        Geometry::Sphere sphere;
        const float radius = zone->GetRadius();
        sphere.center = zone->GetPos();
        sphere.radius = radius;
        return FrustumCullsSphere(frustum, sphere);
    }

    const ZoneEllipsoid ellipsoid = CullEllipsoid(*zone);

    int sides[FRUSTUM_PLANE_COUNT];
    for (unsigned index = 0; index < FRUSTUM_PLANE_COUNT; ++index)
    {
        const CullPlane plane = frustum.GetPlane(index);
        sides[index] = ellipsoid.PlaneSide(plane);
        if (sides[index] == PLANE_SIDE_BEHIND)
            return true;
    }
    if (sides[FRUSTUM_FAR] != PLANE_SIDE_STRADDLE)
        return false;

    enum StraddleMask : unsigned
    {
        STRADDLE_LEFT = 1u,
        STRADDLE_RIGHT = 2u,
        STRADDLE_TOP = 4u,
        STRADDLE_BOTTOM = 8u
    };
    const unsigned straddle = (sides[FRUSTUM_LEFT] == PLANE_SIDE_STRADDLE ? STRADDLE_LEFT : 0u) |
                              (sides[FRUSTUM_RIGHT] == PLANE_SIDE_STRADDLE ? STRADDLE_RIGHT : 0u) |
                              (sides[FRUSTUM_TOP] == PLANE_SIDE_STRADDLE ? STRADDLE_TOP : 0u) |
                              (sides[FRUSTUM_BOTTOM] == PLANE_SIDE_STRADDLE ? STRADDLE_BOTTOM : 0u);
    const float distance = frustum.distance;
    const Vector back = -FrustumColumn(frustum, 2);

    const unsigned horizontal = straddle & (STRADDLE_LEFT | STRADDLE_RIGHT);
    if (horizontal == STRADDLE_LEFT || horizontal == STRADDLE_RIGHT)
    {
        const float spread = (float)(X87Tan((double)frustum.angleX * 0.5) * distance);
        const Vector right = FrustumColumn(frustum, 0);
        Vector center = frustum.xform.translation + (back * distance);
        float sweep;
        if ((straddle & STRADDLE_LEFT) != 0)
        {
            center += right * -spread;
            sweep = (float)(((double)frustum.angleX + PI_FLOAT) * -0.5);
        }
        else
        {
            center += right * spread;
            sweep = (float)(((double)frustum.angleX + PI_FLOAT) * 0.5);
        }
        for (int step = 1; step < s_FrustumCapSteps; ++step)
        {
            if (CapStepCulls(ellipsoid, center, sweep, step, true))
                return true;
        }
    }

    const unsigned vertical = straddle & (STRADDLE_TOP | STRADDLE_BOTTOM);
    if (vertical != STRADDLE_TOP && vertical != STRADDLE_BOTTOM)
        return false;

    const float spread = (float)(X87Tan((double)frustum.angleY * 0.5) * distance);
    const Vector up = FrustumColumn(frustum, 1);
    Vector center = frustum.xform.translation + (back * distance);
    float sweep;
    if ((straddle & STRADDLE_TOP) != 0)
    {
        center += up * spread;
        sweep = (float)(((double)frustum.angleY + PI_FLOAT) * 0.5);
    }
    else
    {
        center += up * -spread;
        sweep = (float)(((double)frustum.angleY + PI_FLOAT) * -0.5);
    }
    for (int step = 1; step < s_FrustumCapSteps; ++step)
    {
        if (CapStepCulls(ellipsoid, center, sweep, step, false))
            return true;
    }
    return false;
}

// True when the sphere does not touch the zone.
// Retail: 0x0633d770
bool __cdecl SphereCull(const Geometry::Sphere& sphere, const Universe::IZone* zone)
{
    if (zone == nullptr)
        return false;

    const double radius = sphere.radius;
    if (zone->GetShape() == Universe::ZONE_SHAPE_ELLIPSOID)
    {
        const ZoneEllipsoid ellipsoid = CullEllipsoid(*zone);
        return ellipsoid.SignedDistance(sphere.center) >= radius;
    }

    if (zone->GetShape() == Universe::ZONE_SHAPE_BOX)
    {
        const Vector size = zone->GetSize();
        const Vector half = size * CULL_HALF;
        const Transform& xform = zone->GetTransform();
        ZoneFrame frame;
        frame.xform.rotation = xform.rotation;
        frame.xform.translation = xform.translation;
        frame.dim[0] = half.x;
        frame.dim[1] = half.y;
        frame.dim[2] = half.z;
        return frame.BoxSignedDistanceSq(sphere.center) >= radius * radius;
    }

    if (zone->GetShape() == Universe::ZONE_SHAPE_CYLINDER)
    {
        // A cylinder counts as a box.
        const float dimX = zone->GetSize().x;
        const float dimZ = zone->GetSize().x;
        const float dimY = (float)((double)(zone->GetSize().y) * 0.5);
        const Transform& xform = zone->GetTransform();
        ZoneFrame frame;
        frame.xform.rotation = xform.rotation;
        frame.xform.translation = xform.translation;
        frame.dim[0] = dimX;
        frame.dim[1] = dimY;
        frame.dim[2] = dimZ;
        const Vector delta = sphere.center - frame.xform.translation;
        const Vector local = InverseRotateVector(frame.xform.rotation, delta);
        Vector clamped;
        const bool outside = ClampToBoxSurface(frame, local, clamped);
        const Vector diff = local - clamped;
        double value = VecLengthSq(diff);
        if (!outside)
            value = -value;
        return value >= radius * radius;
    }

    const float zoneRadius = zone->GetRadius();
    const Vector zonePos = zone->GetPos();
    const double dx = (double)sphere.center.x - zonePos.x;
    const double dy = (double)sphere.center.y - zonePos.y;
    const double dz = (double)sphere.center.z - zonePos.z;
    const double reach = (double)zoneRadius + sphere.radius;
    const double sum = (dx * dx + dz * dz) + dy * dy;
    return reach * reach <= sum;
}
