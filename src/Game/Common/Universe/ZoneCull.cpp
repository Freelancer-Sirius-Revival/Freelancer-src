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

    float const CULL_HALF = 0.5f;

    int s_FrustumCapSteps = 5;

    Vector FrustumColumn(Geometry::Frustum const& frustum, int column)
    {
        Matrix const& rotation = frustum.xform.rotation;
        return MakeVector(rotation.e[0][column], rotation.e[1][column], rotation.e[2][column]);
    }

    // Retail: 0x062c5a70
    Vector VecNegate(Vector const& v)
    {
        return MakeVector(-v.x, -v.y, -v.z);
    }

} // namespace

// n does not need the length 1.
// Retail: 0x0632f8b0
void CullPlane::Set(Vector const& point, Vector const& n)
{
    Normal = n;
    double const inverse = 1.0 / sqrt(((double)Normal.x * Normal.x +
                                       (double)(Normal.y) * Normal.y) +
                                      (double)(Normal.z) * Normal.z);
    double const normalX = inverse * Normal.x;
    Normal.x = (float)normalX;
    double const normalY = inverse * Normal.y;
    Normal.y = (float)normalY;
    double const normalZ = inverse * Normal.z;
    Normal.z = (float)normalZ;
    d = (float)((normalZ * point.z + normalY * point.y) + normalX * point.x);
}

// Helpers local to this file.
namespace
{
    // angle is in radians. axis does not need the length 1.
    // Retail: 0x0633d150
    void CullQuatFromAxisAngle(Quaternion& quat, Vector const& axis, float angle)
    {
        double const half = (double)angle * CULL_HALF;
        double const length = sqrt(((double)axis.x * axis.x + (double)axis.y * axis.y) +
                                   (double)axis.z * axis.z);
        float const scale = (float)(X87Sin(half) / length);
        quat.w = X87CosF(half);
        quat.x = scale * axis.x;
        quat.y = scale * axis.y;
        quat.z = scale * axis.z;
    }

    // Retail: 0x0633d040
    Vector CullQuatRotate(Quaternion const& quat, Vector const& v)
    {
        double const crossX = (double)quat.z * v.y - (double)v.z * quat.y;
        double const crossY = (double)v.z * quat.x - (double)quat.z * v.x;
        float const crossZ = (float)((double)v.x * quat.y - (double)quat.x * v.y);
        float const twoW = (float)((double)quat.w + quat.w);
        float const spinX = (float)(crossX * twoW);
        double const spinY = crossY * twoW;
        double const spinZ = (double)crossZ * twoW;

        double const twoDot = (((double)quat.z * v.z + (double)quat.y * v.y) +
                               (double)quat.x * v.x) * 2.0;
        double const alongX = twoDot * quat.x;
        float const alongY = (float)(twoDot * quat.y);
        float const alongZ = (float)(twoDot * quat.z);

        double const cos2 = ((double)quat.w * quat.w) * 2.0 - 1.0;
        float const keepX = (float)(cos2 * v.x);
        float const keepY = (float)(cos2 * v.y);
        float const keepZ = (float)(cos2 * v.z);

        double const sumX = (double)keepX + alongX;
        double const sumY = (double)keepY + alongY;
        float const sumZ = (float)((double)keepZ + alongZ);

        return MakeVector((float)(sumX - spinX), (float)(sumY - spinY),
                          (float)((double)sumZ - spinZ));
    }

    // Retail: 0x0633d5d0
    Vector CullRotateAboutAxis(Vector const& v, Vector const& axis, float angle)
    {
        Quaternion quat;
        CullQuatFromAxisAngle(quat, axis, angle);

        double const crossX = (double)quat.z * v.y - (double)quat.y * v.z;
        double const crossY = (double)quat.x * v.z - (double)quat.z * v.x;
        double const crossZ = (double)quat.y * v.x - (double)quat.x * v.y;
        float const twoW = (float)((double)quat.w + quat.w);
        Vector const spin = MakeVector((float)(crossX * twoW), (float)(crossY * twoW),
                                       (float)(crossZ * twoW));

        double const twoDot = (((double)quat.x * v.x + (double)quat.y * v.y) +
                               (double)quat.z * v.z) * 2.0;
        Vector const along = MakeVector((float)(twoDot * quat.x), (float)(quat.y * twoDot),
                                        (float)(quat.z * twoDot));

        double const cos2 = ((double)quat.w * quat.w) * 2.0 - 1.0;
        Vector const keep = MakeVector((float)(cos2 * v.x), (float)(cos2 * v.y),
                                       (float)(cos2 * v.z));

        double const sumX = (double)along.x + keep.x;
        double const sumY = (double)along.y + keep.y;
        float const sumZ = (float)((double)along.z + keep.z);

        return MakeVector((float)(sumX - spin.x), (float)(sumY - spin.y),
                          (float)((double)sumZ - spin.z));
    }
} // namespace

// The normal points into the frustum.
// Retail: 0x0633cc20
CullPlane Geometry::Frustum::GetPlane(unsigned index) const
{
    Vector const& apex = xform.translation;
    Vector point;
    Vector normal;
    switch (index)
    {
    case FRUSTUM_NEAR:
        point = apex;
        normal = VecNegate(FrustumColumn(*this, 2));
        break;
    case FRUSTUM_FAR:
    {
        Vector const forward = FrustumColumn(*this, 2);
        point = Vec3Sub(apex, Vec3Scale(forward, distance));
        normal = FrustumColumn(*this, 2);
        break;
    }
    case FRUSTUM_LEFT:
    case FRUSTUM_RIGHT:
    case FRUSTUM_TOP:
    case FRUSTUM_BOTTOM:
    {
        point = apex;
        bool const horizontal = (index == FRUSTUM_LEFT || index == FRUSTUM_RIGHT);
        Vector const axis = FrustumColumn(*this, horizontal ? 1 : 0);
        Vector const back = VecNegate(FrustumColumn(*this, 2));
        double const halfAngle = (double)(horizontal ? angleX : angleY) * CULL_HALF;
        float const angle = (index == FRUSTUM_LEFT || index == FRUSTUM_TOP)
            ? (float)(halfAngle - HALF_PI_FLOAT)
            : (float)(HALF_PI_FLOAT - halfAngle);
        Quaternion quat;
        CullQuatFromAxisAngle(quat, axis, angle);
        normal = CullQuatRotate(quat, back);
        break;
    }
    default:
        point = MakeVector(0.0f, 0.0f, 0.0f);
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
int ZoneEllipsoid::PlaneSide(CullPlane const& plane) const
{
    Matrix transposed;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            transposed.e[row][column] = m_Scaled.e[column][row];
    }
    Vector const spread = RotateVector(transposed, plane.Normal);

    double const dist = (((double)m_Pos.y * plane.Normal.y +
                          (double)m_Pos.z * plane.Normal.z) +
                         (double)plane.Normal.x * m_Pos.x) - plane.d;
    double const extent = ((double)spread.z * plane.Normal.z +
                           (double)spread.x * plane.Normal.x) +
                          (double)spread.y * plane.Normal.y;
    if (!(extent <= dist * dist))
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
    bool FrustumCullsSphere(Geometry::Frustum const& frustum, Geometry::Sphere const& sphere)
    {
        Vector const& apex = frustum.xform.translation;
        for (unsigned index = 0; index < FRUSTUM_PLANE_COUNT; ++index)
        {
            Vector point;
            Vector normal;
            switch (index)
            {
            case FRUSTUM_NEAR:
                point = apex;
                normal = VecNegate(FrustumColumn(frustum, 2));
                break;
            case FRUSTUM_FAR:
                point = Vec3Sub(apex, Vec3Scale(FrustumColumn(frustum, 2), frustum.distance));
                normal = FrustumColumn(frustum, 2);
                break;
            case FRUSTUM_LEFT:
                point = apex;
                normal = CullRotateAboutAxis(VecNegate(FrustumColumn(frustum, 2)), FrustumColumn(frustum, 1),
                                             (float)((double)frustum.angleX * CULL_HALF - HALF_PI_FLOAT));
                break;
            case FRUSTUM_RIGHT:
                point = apex;
                normal = CullRotateAboutAxis(VecNegate(FrustumColumn(frustum, 2)), FrustumColumn(frustum, 1),
                                             (float)(HALF_PI_FLOAT - (double)frustum.angleX * CULL_HALF));
                break;
            case FRUSTUM_TOP:
            {
                point = apex;
                Quaternion quat;
                CullQuatFromAxisAngle(quat, FrustumColumn(frustum, 0),
                                      (float)((double)frustum.angleY * CULL_HALF - HALF_PI_FLOAT));
                normal = CullQuatRotate(quat, VecNegate(FrustumColumn(frustum, 2)));
                break;
            }
            case FRUSTUM_BOTTOM:
                point = apex;
                normal = CullRotateAboutAxis(VecNegate(FrustumColumn(frustum, 2)), FrustumColumn(frustum, 0),
                                             (float)(HALF_PI_FLOAT - (double)frustum.angleY * CULL_HALF));
                break;
            default:
                point = MakeVector(0.0f, 0.0f, 0.0f);
                normal = point;
                break;
            }

            CullPlane plane;
            plane.Set(point, normal);

            double const dist = (((double)plane.Normal.x * sphere.center.x +
                                  (double)plane.Normal.z * sphere.center.z) +
                                 (double)plane.Normal.y * sphere.center.y) - plane.d;
            double const radius = sphere.radius;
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
double ZoneFrame::BoxSignedDistanceSq(Vector const& point) const
{
    Vector const delta = MakeVector(point.x - xform.translation.x, point.y - xform.translation.y, point.z - xform.translation.z);
    Vector const local = InverseRotateVector(xform.rotation, delta);

    bool outside = false;
    float closestX = local.x;
    float closestY = local.y;
    double closestZ = local.z;

    double const rawX = fabs((double)local.x) - dim[0];
    float const excessX = (float)rawX;
    if (rawX >= 0.0)
    {
        closestX = (float)(copysign((double)(dim[0]), (double)local.x));
        outside = true;
    }

    double const rawY = fabs((double)local.y) - dim[1];
    float const excessY = (float)rawY;
    if (rawY >= 0.0)
    {
        closestY = (float)(copysign((double)(dim[1]), (double)local.y));
        outside = true;
    }

    double const rawZ = fabs((double)local.z) - dim[2];
    float const excessZ = (float)rawZ;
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

    float const dx = (float)((double)local.x - closestX);
    float const dy = (float)((double)local.y - closestY);
    double const dz = (double)local.z - closestZ;
    double value = ((dz * dz) + (double)dy * dy) + (double)dx * dx;
    if (!outside)
        value = -value;
    return value;
}

// Negative inside.
// Retail: 0x0633dd10
double ZoneEllipsoid::SignedDistance(Vector const& point) const
{
    double const dx = (double)point.x - m_Pos.x;
    float const dy = (float)((double)point.y - m_Pos.y);
    double const dz = (double)point.z - m_Pos.z;
    double const length = sqrt((dx * dx + dz * dz) + (double)dy * dy);
    float const lengthF = (float)length;
    if (length < NEAR_CENTRE_LENGTH)
        return -MinRadius();

    double const inverse = 1.0 / lengthF;
    Vector const dir = MakeVector((float)(dx * inverse), (float)(dy * inverse),
                                  (float)(dz * inverse));
    Vector const local = InverseRotateVector(m_Orientation, dir);
    return lengthF - RadiusAlong(local);
}

// Helpers local to this file.
namespace
{
    ZoneEllipsoid CullEllipsoid(Universe::IZone const& zone)
    {
        ZoneEllipsoid ellipsoid;
        Vector const size = zone.GetSize();
        Transform const& xform = zone.GetTransform();
        ellipsoid.SetFrame(xform.rotation, xform.translation);
        ellipsoid.SetRadii(size);
        return ellipsoid;
    }

    // True when the ellipsoid is outside the plane of the step.
    bool CapStepCulls(ZoneEllipsoid const& ellipsoid, Vector const& center, float sweep, int step, bool horizontal)
    {
        double const angle = ((double)step * sweep) / s_FrustumCapSteps;
        float const sin = X87SinF(angle);
        float const negCos = -X87CosF(angle);
        Vector const dir = horizontal ? MakeVector(sin, 0.0f, negCos) : MakeVector(0.0f, sin, negCos);
        CullPlane plane;
        plane.Set(center, dir);
        return ellipsoid.PlaneSide(plane) == PLANE_SIDE_FRONT;
    }
} // namespace

// True when the zone is outside. An ellipsoid that crosses only the far plane and one side plane is
// also tested against planes between these two.
// Retail: 0x0633c6d0
bool __cdecl FrustumCull(Geometry::Frustum const& frustum, Universe::IZone const* zone)
{
    if (zone == nullptr)
        return false;

    if (zone->GetShape() != Universe::ZONE_SHAPE_ELLIPSOID)
    {
        Geometry::Sphere sphere;
        float const radius = zone->GetRadius();
        sphere.center = zone->GetPos();
        sphere.radius = radius;
        return FrustumCullsSphere(frustum, sphere);
    }

    ZoneEllipsoid const ellipsoid = CullEllipsoid(*zone);

    int sides[FRUSTUM_PLANE_COUNT];
    for (unsigned index = 0; index < FRUSTUM_PLANE_COUNT; ++index)
    {
        CullPlane const plane = frustum.GetPlane(index);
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
    unsigned const straddle = (sides[FRUSTUM_LEFT] == PLANE_SIDE_STRADDLE ? STRADDLE_LEFT : 0u) |
                              (sides[FRUSTUM_RIGHT] == PLANE_SIDE_STRADDLE ? STRADDLE_RIGHT : 0u) |
                              (sides[FRUSTUM_TOP] == PLANE_SIDE_STRADDLE ? STRADDLE_TOP : 0u) |
                              (sides[FRUSTUM_BOTTOM] == PLANE_SIDE_STRADDLE ? STRADDLE_BOTTOM : 0u);
    float const distance = frustum.distance;
    Vector const back = VecNegate(FrustumColumn(frustum, 2));

    unsigned const horizontal = straddle & (STRADDLE_LEFT | STRADDLE_RIGHT);
    if (horizontal == STRADDLE_LEFT || horizontal == STRADDLE_RIGHT)
    {
        float const spread = (float)(X87Tan((double)frustum.angleX * 0.5) * distance);
        Vector const right = FrustumColumn(frustum, 0);
        Vector center = Vec3Add(frustum.xform.translation, Vec3Scale(back, distance));
        float sweep;
        if ((straddle & STRADDLE_LEFT) != 0)
        {
            Vector const shift = Vec3Scale(right, -spread);
            center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
            sweep = (float)(((double)frustum.angleX + PI_FLOAT) * -0.5);
        }
        else
        {
            Vector const shift = Vec3Scale(right, spread);
            center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
            sweep = (float)(((double)frustum.angleX + PI_FLOAT) * 0.5);
        }
        for (int step = 1; step < s_FrustumCapSteps; ++step)
        {
            if (CapStepCulls(ellipsoid, center, sweep, step, true))
                return true;
        }
    }

    unsigned const vertical = straddle & (STRADDLE_TOP | STRADDLE_BOTTOM);
    if (vertical != STRADDLE_TOP && vertical != STRADDLE_BOTTOM)
        return false;

    float const spread = (float)(X87Tan((double)frustum.angleY * 0.5) * distance);
    Vector const up = FrustumColumn(frustum, 1);
    Vector center = Vec3Add(frustum.xform.translation, Vec3Scale(back, distance));
    float sweep;
    if ((straddle & STRADDLE_TOP) != 0)
    {
        Vector const shift = Vec3Scale(up, spread);
        center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
        sweep = (float)(((double)frustum.angleY + PI_FLOAT) * 0.5);
    }
    else
    {
        Vector const shift = Vec3Scale(up, -spread);
        center = MakeVector(shift.x + center.x, shift.y + center.y, shift.z + center.z);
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
bool __cdecl SphereCull(Geometry::Sphere const& sphere, Universe::IZone const* zone)
{
    if (zone == nullptr)
        return false;

    double const radius = sphere.radius;
    if (zone->GetShape() == Universe::ZONE_SHAPE_ELLIPSOID)
    {
        ZoneEllipsoid const ellipsoid = CullEllipsoid(*zone);
        return !(ellipsoid.SignedDistance(sphere.center) < radius);
    }

    if (zone->GetShape() == Universe::ZONE_SHAPE_BOX)
    {
        Vector const size = zone->GetSize();
        Vector const half = MakeVector(size.x * CULL_HALF, size.y * CULL_HALF, size.z * CULL_HALF);
        Transform const& xform = zone->GetTransform();
        ZoneFrame frame;
        frame.xform.rotation = xform.rotation;
        frame.xform.translation = xform.translation;
        frame.dim[0] = half.x;
        frame.dim[1] = half.y;
        frame.dim[2] = half.z;
        return !(frame.BoxSignedDistanceSq(sphere.center) < radius * radius);
    }

    if (zone->GetShape() == Universe::ZONE_SHAPE_CYLINDER)
    {
        // A cylinder counts as a box.
        float const dimX = zone->GetSize().x;
        float const dimZ = zone->GetSize().x;
        float const dimY = (float)((double)(zone->GetSize().y) * 0.5);
        Transform const& xform = zone->GetTransform();
        ZoneFrame frame;
        frame.xform.rotation = xform.rotation;
        frame.xform.translation = xform.translation;
        frame.dim[0] = dimX;
        frame.dim[1] = dimY;
        frame.dim[2] = dimZ;
        Vector const delta = Vec3Sub(sphere.center, frame.xform.translation);
        Vector const local = InverseRotateVector(frame.xform.rotation, delta);
        Vector clamped;
        bool const outside = ClampToBoxSurface(frame, local, clamped);
        Vector const diff = Vec3Sub(local, clamped);
        double value = VecLengthSq(diff);
        if (!outside)
            value = -value;
        return !(value < radius * radius);
    }

    float const zoneRadius = zone->GetRadius();
    Vector const zonePos = zone->GetPos();
    double const dx = (double)sphere.center.x - zonePos.x;
    double const dy = (double)sphere.center.y - zonePos.y;
    double const dz = (double)sphere.center.z - zonePos.z;
    double const reach = (double)zoneRadius + sphere.radius;
    double const sum = (dx * dx + dz * dz) + dy * dy;
    return !(reach * reach > sum);
}
