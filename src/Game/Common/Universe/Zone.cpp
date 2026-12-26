// CZone, a zone of a star system, and the tests of its shapes.
//
// Drag and damage depend on the results, on the client and on the server. The order of the
// operations and the places where a value is rounded to float decide the last bit.
//
// Retail: Common.dll, Common\Systems.cpp, struct ZONE.

#include "Zone.h"

#include "ZoneInternal.h"
#include "EngBase/EngBase.h"
#include "X86Math/X86Math.h"

// Constants local to this file.
namespace
{
    // No hit yet: behind the end of the segment, which is 1.
    constexpr float NO_HIT_T = 2.0f;
    // A smaller edge fraction gives a zone without a soft edge.
    constexpr double MIN_EDGE_FRACTION = 1.0e-4;
    // A point this close to the centre is always inside.
    constexpr float NEAR_CENTRE_DIST_SQ = 1.0e-4f;
    // A shorter vector has no direction.
    constexpr float MIN_DIRECTION_LENGTH = 1.0e-4f;
    // A smaller component of the direction does not limit the radius.
    constexpr float MIN_AXIS_COMPONENT = 1.0e-4f;
    constexpr float NO_LIMIT_RADIUS = 1.0e10f;
    constexpr float MIN_CLASSIFY_RADIUS = 1.0e-4f;
} // namespace

// Helpers local to this file.
namespace
{
    void WriteClipPoint(const ZoneSegment& segment, float t, Vector& out)
    {
        const double deltaX = (double)segment.End.x - segment.Start.x;
        const double deltaY = (double)segment.End.y - segment.Start.y;
        const float deltaZ = (float)((double)segment.End.z - segment.Start.z);
        const float offsetX = (float)(deltaX * t);
        out.x = offsetX + segment.Start.x;
        out.y = (float)(deltaY * t + segment.Start.y);
        out.z = (float)((double)deltaZ * t + segment.Start.z);
    }

    // The point of entry, or of exit when start is inside. The exit can lie behind end.
    // Retail: 0x06334ac0
    bool ClipSegmentSphere(const Geometry::Sphere& sphere, const ZoneSegment& segment, Vector& out)
    {
        const Vector d = segment.End - segment.Start;
        const Vector f = segment.Start - sphere.center;
        const float a = (float)(((double)d.z * d.z + (double)d.y * d.y) + (double)d.x * d.x);
        const double b = ((double)d.z * f.z + (double)d.y * f.y) + (double)f.x * d.x;
        const double c0 = ((double)f.z * f.z + (double)f.y * f.y) + (double)f.x * f.x;
        const double r = sphere.radius;
        const float disc = (float)(b * b - (c0 - r * r) * a);

        // Also true for NaN.
        if (!(disc >= 0.0f))
            return false;

        if (disc <= 0.0f)
        {
            // The line touches the sphere, or start and end are the same point and t is NaN.
            const double t = -(b / a);
            const float roundedT = (float)t;
            if (!(t >= 0.0))
                return false;
            if (roundedT > 1.0f)
                return false;
            const float offsetZ = d.z * roundedT;
            out.x = (float)((double)d.x * roundedT + segment.Start.x);
            out.y = (float)((double)d.y * roundedT + segment.Start.y);
            out.z = offsetZ + segment.Start.z;
            return true;
        }

        const double root = sqrt((double)disc);
        const double invA = 1.0 / a;
        const float t1 = (float)((-b - root) * invA);
        const float t2 = (float)((root - b) * invA);
        if (t1 > 1.0f)
            return false;
        if (t2 < 0.0f)
            return false;
        const float t = (t1 >= 0.0f) ? t1 : t2;
        const float offsetY = d.y * t;
        const float offsetZ = d.z * t;
        out.x = (float)((double)d.x * t + segment.Start.x);
        out.y = offsetY + segment.Start.y;
        out.z = offsetZ + segment.Start.z;
        return true;
    }

    // The segment is scaled so that the ellipsoid is a sphere of radius 1.
    // Retail: 0x06334d10
    bool ClipSegmentEllipsoid(const ZoneFrame& ellipsoid, const ZoneSegment& segment, Vector& out)
    {
        const Vector startRel = segment.Start - ellipsoid.xform.translation;
        const Vector localStart = InverseRotateVector(ellipsoid.xform.rotation, startRel);
        const Vector endRel = segment.End - ellipsoid.xform.translation;
        const Vector localEnd = InverseRotateVector(ellipsoid.xform.rotation, endRel);

        const double invX = 1.0 / ellipsoid.dim[0];
        const double invY = 1.0 / ellipsoid.dim[1];
        const double invZ = 1.0 / ellipsoid.dim[2];
        const float invZF = (float)invZ;

        ZoneSegment unit;
        unit.Start = {(float)(localStart.x * invX), (float)(localStart.y * invY), (float)(localStart.z * invZ)};
        unit.End = {(float)(localEnd.x * invX), (float)(invY * localEnd.y),
                    (float)((double)invZF * localEnd.z)};

        Geometry::Sphere unitSphere;
        unitSphere.center = {0.0f, 0.0f, 0.0f};
        unitSphere.radius = 1.0f;

        const bool hit = ClipSegmentSphere(unitSphere, unit, out);
        if (hit)
        {
            out = {out.x * ellipsoid.dim[0], ellipsoid.dim[1] * out.y, out.z * ellipsoid.dim[2]};
            out = RotateVector(ellipsoid.xform.rotation, out);
            out = ellipsoid.xform.translation + out;
        }
        return hit;
    }

    // The side wall of a cylinder or ring. tBest is the nearest hit so far and only gets smaller.
    void ClipSideWall(float a, double b, double disc, const Vector& localStart, const Vector& localEnd,
                      float halfH, float& tBest)
    {
        if (disc > 0.0)
        {
            const double root = sqrt(disc);
            const double twoA = (double)a + a;
            const float t1 = (float)((-b - root) / twoA);
            const float t2 = (float)((root - b) / twoA);

            if (t1 >= 0.0f && t1 <= tBest)
            {
                const double dy = (double)localEnd.y - localStart.y;
                const float dyF = (float)dy;
                if (halfH >= fabs(dy * t1 + localStart.y))
                {
                    if (t2 >= 0.0f && t2 <= t1 && halfH >= fabs((double)dyF * t2 + localStart.y))
                        tBest = t2;
                    else
                        tBest = t1;
                    return;
                }
            }

            if (t2 >= 0.0f && t2 <= tBest &&
                halfH >= fabs(((double)localEnd.y - localStart.y) * t2 + localStart.y))
                tBest = t2;
            return;
        }

        if (disc != 0.0)
            return;

        const double t = -b / ((double)a + a);
        const float roundedT = (float)t;
        if (t >= 0.0 && roundedT <= tBest &&
            halfH >= fabs(((double)localEnd.y - localStart.y) * roundedT + localStart.y))
            tBest = roundedT;
    }

    // The crossing with the plane of a cap. num is the height of the cap minus that of the start.
    bool CapCrossing(float num, float dirY, const Vector& localStart, float dxF, float dzF,
                     float tBest, float& outT, double& outRadialSq)
    {
        if (!((dirY > 0.0f && num > 0.0f) || (dirY < 0.0f && num < 0.0f)))
            return false;
        const double t = (double)num / dirY;
        const float roundedT = (float)t;
        if (t <= 0.0)
            return false;
        if (roundedT >= tBest)
            return false;
        const float offsetX = dxF * roundedT;
        const double x = (double)localStart.x + offsetX;
        const double z = (double)localStart.z + (double)dzF * roundedT;
        outT = roundedT;
        outRadialSq = z * z + x * x;
        return true;
    }

    // dim is the radius and the height.
    // Retail: 0x06334f30
    bool ClipSegmentCylinder(const ZoneFrame& cylinder, const ZoneSegment& segment, Vector& out)
    {
        const Vector startRel = segment.Start - cylinder.xform.translation;
        const Vector localStart = InverseRotateVector(cylinder.xform.rotation, startRel);
        const Vector endRel = segment.End - cylinder.xform.translation;
        const Vector localEnd = InverseRotateVector(cylinder.xform.rotation, endRel);

        const float halfH = (float)((double)(cylinder.dim[1]) * 0.5);
        float tBest = NO_HIT_T;
        const double dx = (double)localEnd.x - localStart.x;
        const float dxF = (float)dx;
        const double dz = (double)localEnd.z - localStart.z;
        const float dzF = (float)dz;
        const float a = (float)(dz * dz + dx * dx);
        double b = (double)localStart.z * dz + (double)localStart.x * dx;
        b = b + b;
        const double radius = cylinder.dim[0];
        const double c0 = (double)localStart.z * localStart.z + (double)localStart.x * localStart.x;
        const double disc = b * b - ((c0 - radius * radius) * a) * 4.0f;

        ClipSideWall(a, b, disc, localStart, localEnd, halfH, tBest);

        // The caps.
        const Vector along = segment.End - segment.Start;
        const Vector localDir = InverseRotateVector(cylinder.xform.rotation, along);
        const double radiusSq = radius * radius;

        float capT = 0.0f;
        double radialSq = 0.0;
        const float lowerOffset = (float)(-(double)halfH - localStart.y);
        if (CapCrossing(lowerOffset, localDir.y, localStart, dxF, dzF, tBest, capT, radialSq) &&
            radiusSq > radialSq)
            tBest = capT;
        const float upperOffset = (float)((double)halfH - localStart.y);
        if (CapCrossing(upperOffset, localDir.y, localStart, dxF, dzF, tBest, capT, radialSq) &&
            radiusSq > radialSq)
            tBest = capT;

        if (tBest < 0.0f)
            return false;
        if (tBest > 1.0f)
            return false;
        WriteClipPoint(segment, tBest, out);
        return true;
    }

    // dim is the outer radius, the inner radius and the height.
    // Retail: 0x06335440
    bool ClipSegmentRing(const ZoneFrame& ring, const ZoneSegment& segment, Vector& out)
    {
        const Vector startRel = segment.Start - ring.xform.translation;
        const Vector localStart = InverseRotateVector(ring.xform.rotation, startRel);
        const Vector endRel = segment.End - ring.xform.translation;
        const Vector localEnd = InverseRotateVector(ring.xform.rotation, endRel);

        const float halfH = (float)((double)(ring.dim[2]) * 0.5);
        float tBest = NO_HIT_T;
        const double dx = (double)localEnd.x - localStart.x;
        const float dxF = (float)dx;
        const double dz = (double)localEnd.z - localStart.z;
        const float dzF = (float)dz;
        const float a = (float)(dz * dz + dx * dx);
        double b = (double)localStart.z * dz + (double)localStart.x * dx;
        b = b + b;
        const double c0 = (double)localStart.z * localStart.z + (double)localStart.x * localStart.x;
        const double outer = ring.dim[0];
        const double outerDisc = b * b - ((c0 - outer * outer) * a) * 4.0f;
        ClipSideWall(a, b, outerDisc, localStart, localEnd, halfH, tBest);

        const double inner = ring.dim[1];
        const double innerDisc = b * b - ((c0 - inner * inner) * a) * 4.0f;
        ClipSideWall(a, b, innerDisc, localStart, localEnd, halfH, tBest);

        const Vector along = segment.End - segment.Start;
        const Vector localDir = InverseRotateVector(ring.xform.rotation, along);
        const double outerSq = outer * outer;
        const double innerSq = inner * inner;

        float capT = 0.0f;
        double radialSq = 0.0;
        const float lowerOffset = (float)(-(double)halfH - localStart.y);
        if (CapCrossing(lowerOffset, localDir.y, localStart, dxF, dzF, tBest, capT, radialSq) &&
            radialSq < outerSq && radialSq > innerSq)
            tBest = capT;
        const float upperOffset = (float)((double)halfH - localStart.y);
        if (CapCrossing(upperOffset, localDir.y, localStart, dxF, dzF, tBest, capT, radialSq) &&
            radialSq < outerSq && radialSq > innerSq)
            tBest = capT;

        if (tBest < 0.0f)
            return false;
        if (tBest > 1.0f)
            return false;
        WriteClipPoint(segment, tBest, out);
        return true;
    }

    Vector BoxFacePoint(const Vector& localStart, const Vector& localEnd, float t)
    {
        const Vector q = localEnd - localStart;
        const Vector scaled = q * t;
        return localStart + scaled;
    }

    // dim is the whole size.
    // Retail: 0x06335b10
    bool ClipSegmentBox(const ZoneFrame& box, const ZoneSegment& segment, Vector& out)
    {
        const Vector startRel = segment.Start - box.xform.translation;
        const Vector localStart = InverseRotateVector(box.xform.rotation, startRel);
        const Vector endRel = segment.End - box.xform.translation;
        const Vector localEnd = InverseRotateVector(box.xform.rotation, endRel);

        // For a start inside the box out is the start.
        const double halfX = (double)(box.dim[0]) * 0.5;
        const float halfXF = (float)halfX;
        const float halfYF = (float)((double)(box.dim[1]) * 0.5);
        const float halfZF = (float)((double)(box.dim[2]) * 0.5);
        if (halfX > fabs((double)localStart.x) && halfYF > fabs(localStart.y) &&
            halfZF > fabs(localStart.z))
        {
            out = segment.Start;
            return true;
        }

        const Vector along = segment.End - segment.Start;
        const Vector localDir = InverseRotateVector(box.xform.rotation, along);
        float tBest = NO_HIT_T;

        // The x faces. Any hit counts.
        {
            double num = 0.0;
            bool face = false;
            if (localDir.x > 0.0f)
            {
                num = -(double)halfXF - localStart.x;
                face = num > 0.0;
            }
            else if (localDir.x < 0.0f)
            {
                num = (double)halfXF - localStart.x;
                face = num < 0.0;
            }
            if (face)
            {
                const float roundedT = (float)(num / localDir.x);
                const Vector p = BoxFacePoint(localStart, localEnd, roundedT);
                if (halfYF > fabs(p.y) && halfZF > fabs(p.z))
                    tBest = roundedT;
            }
        }

        // The y faces.
        {
            double num = 0.0;
            bool face = false;
            if (localDir.y > 0.0f)
            {
                num = -(double)halfYF - localStart.y;
                face = num > 0.0;
            }
            else if (localDir.y < 0.0f)
            {
                num = (double)halfYF - localStart.y;
                face = num < 0.0;
            }
            if (face)
            {
                const double t = num / localDir.y;
                const float roundedT = (float)t;
                if (t < tBest)
                {
                    const Vector p = BoxFacePoint(localStart, localEnd, roundedT);
                    if (halfXF > fabs(p.x) && halfZF > fabs(p.z))
                        tBest = roundedT;
                }
            }
        }

        // The z faces.
        if (localDir.z > 0.0f)
        {
            const double num = -(double)halfZF - localStart.z;
            if (num > 0.0)
            {
                const double t = num / localDir.z;
                const float roundedT = (float)t;
                if (t < tBest)
                {
                    const Vector q = localEnd - localStart;
                    const Vector p = {(float)(localStart.x + (double)q.x * roundedT),
                                      (float)(localStart.y + (double)q.y * roundedT),
                                      (float)(localStart.z + (double)q.z * roundedT)};
                    if (halfXF > fabs(p.x) && halfYF > fabs(p.y))
                        tBest = roundedT;
                }
            }
        }
        else if (localDir.z < 0.0f)
        {
            const double num = (double)halfZF - localStart.z;
            if (num < 0.0)
            {
                const double t = num / localDir.z;
                const float roundedT = (float)t;
                if (t < tBest)
                {
                    const Vector q = localEnd - localStart;
                    const float hitX = (float)(localStart.x + (double)q.x * roundedT);
                    const double hitY = (double)localStart.y + (double)q.y * roundedT;
                    if (halfXF > fabs(hitX) && halfYF > fabs(hitY))
                        tBest = roundedT;
                }
            }
        }

        if (tBest > 1.0f)
            return false;
        WriteClipPoint(segment, tBest, out);
        return true;
    }
} // namespace

CZone::CZone()
{
    m_NicknameID = 0;
    SystemID = 0;
    TransformSetIdentity(m_Transform);
    m_Shape = Universe::ZONE_SHAPE_INVALID;
    m_PropertyFlags = 0;
    m_Size = {0.0f, 0.0f, 0.0f};
    m_EdgeFraction = 0.0f;
    m_DragModifier = 1.0f;
    m_Damage = 0.0f;
    m_Interference = 0.0f;
    m_MusicID = 0;
    m_Spacedust.Clear();
    m_SpacedustMaxParticles = 0;
    m_FogColor = {1.0f, 1.0f, 1.0f};
    m_PathLabel = false;
    m_Visit = VISIT_ZONE;
    m_IDsName = 0;
    m_IDsInfo = 0;
}

CZone::CZone(CZone&& other)
    : CZone(static_cast<const CZone&>(other))
{
    other.m_MeshHandle = INVALID_ARCHETYPE_INDEX;
    other.m_OwnedLootEntry = nullptr;
}

// Retail: 0x06339010
CZone::~CZone()
{
    if (m_MeshHandle != INVALID_ARCHETYPE_INDEX)
        DALib::g_Engine->ReleaseHandle(m_MeshHandle);
    if (m_OwnedLootEntry != nullptr)
        free(m_OwnedLootEntry);
}

// From 1 to 0 in the outer part that the edge fraction gives.
// Retail: 0x0633ac30
double CZone::GetImmersion(const Vector& point) const
{
    const float dx = point.x - m_Transform.translation.x;
    const float dy = point.y - m_Transform.translation.y;
    const float dz = point.z - m_Transform.translation.z;
    const double radius = GetRadius();
    const double distSq = ((double)dx * dx + (double)dz * dz) + (double)dy * dy;
    if (radius * radius < distSq)
        return 0.0;

    const double value = ClassifyPoint(point);
    const float valueF = (float)value;
    if (value >= 1.0)
        return 0.0;

    if ((1.0 - m_EdgeFraction) > valueF)
        return 1.0;
    if (m_EdgeFraction < MIN_EDGE_FRACTION)
        return 1.0;
    return (1.0 - valueF) / m_EdgeFraction;
}

// Retail: 0x062d1ad0
unsigned CZone::GetID() const
{
    return m_NicknameID;
}

// Retail: 0x062a66a0
unsigned CZone::GetSystem() const
{
    return SystemID;
}

// Retail: 0x062d1ae0
const Transform& CZone::GetTransform() const
{
    return m_Transform;
}

// Retail: 0x063390a0
const Vector& CZone::GetPos() const
{
    return m_Transform.translation;
}

// Retail: 0x062d1ae0
const Matrix& CZone::GetOrientation() const
{
    return m_Transform.rotation;
}

// Retail: 0x0626c6b0
unsigned CZone::GetShape() const
{
    return m_Shape;
}

// local is a point in the space of the zone. height is its distance from the middle plane, or 0
// when the height does not count.
namespace
{
    bool IsInCylinder(const Vector& size, const Vector& local, double height, float margin)
    {
        if ((double)size.y * 0.5 < height - margin)
            return false;
        const double radialSq = (double)local.x * local.x + (double)local.z * local.z;
        const double reach = ((double)margin + margin + size.x) * size.x + (double)margin * margin;
        return radialSq - reach < 0.0;
    }

    bool IsInRing(const Vector& size, const Vector& local, double height, float margin)
    {
        if ((double)size.z * 0.5 < height - margin)
            return false;
        const float inner = (float)(sqrt((double)size.y * size.y + ((double)size.z * size.z) * 0.25));
        const double radialSq = (double)local.x * local.x + (double)local.z * local.z;
        const double outerReach = ((double)margin + margin + size.x) * size.x + (double)margin * margin;
        const double innerReach = ((double)inner + inner + size.y) * size.y + (double)inner * inner;
        return radialSq - outerReach <= 0.0 && radialSq - innerReach >= 0.0;
    }
}

// Retail: 0x062a6690
unsigned long CZone::GetProperties() const
{
    return m_PropertyFlags;
}

// Retail: 0x063390c0
const Vector& CZone::GetFogColor() const
{
    return m_FogColor;
}

// Retail: 0x063390d0
Vector CZone::GetSize() const
{
    return m_Size;
}

// Retail: 0x063390f0
long CZone::GetMeshHandle() const
{
    return m_MeshHandle;
}

// Retail: 0x06339100
float CZone::GetRadius() const
{
    if (m_CachedRadius >= 0.0f)
        return m_CachedRadius;

    const double x = m_Size.x;
    const double y = m_Size.y;
    const double z = m_Size.z;
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        m_CachedRadius = m_Size.x;
        break;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        float largest = (m_Size.y < m_Size.x) ? m_Size.x : m_Size.y;
        if (largest < m_Size.z)
            largest = m_Size.z;
        m_CachedRadius = largest;
        break;
    }

    case Universe::ZONE_SHAPE_BOX:
        m_CachedRadius = (float)(sqrt((x * x + y * y) + z * z) * 0.5);
        break;

    case Universe::ZONE_SHAPE_CYLINDER:
        m_CachedRadius = (float)(sqrt(x * x + (y * y) * 0.25));
        break;

    case Universe::ZONE_SHAPE_RING:
        m_CachedRadius = (float)(sqrt(x * x + (z * z) * 0.25));
        break;

    default:
        ZoneTypeNotSupported(__FILE__, __LINE__);
        m_CachedRadius = 0.0f;
        break;
    }
    return m_CachedRadius;
}

Vector CZone::ToLocal(const Vector& point) const
{
    return InverseRotateVector(m_Transform.rotation, point - m_Transform.translation);
}

ZoneFrame CZone::HalfSizeFrame() const
{
    ZoneFrame frame = GetZoneFrame(*this);
    frame.dim[0] = m_Size.x * 0.5f;
    frame.dim[1] = m_Size.y * 0.5f;
    frame.dim[2] = m_Size.z * 0.5f;
    return frame;
}

// A point near the centre is always inside.
// Retail: 0x06339220
bool CZone::InZone(const Vector& point, float margin) const
{
    const float dx = point.x - m_Transform.translation.x;
    const float dy = point.y - m_Transform.translation.y;
    const double dzExact = (double)point.z - m_Transform.translation.z;
    const float dz = (float)dzExact;
    const double distSq = (dzExact * dz + (double)dx * dx) + (double)dy * dy;
    const float distSqF = (float)distSq;
    if (distSq < NEAR_CENTRE_DIST_SQ)
        return true;

    const double reach = (double)(GetRadius()) + margin;
    if (distSqF >= reach * reach)
        return false;

    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        return true;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        const float length = (float)(sqrt((double)distSqF));
        const double inv = 1.0 / length;
        const Vector dir = {(float)(dx * inv), (float)(dy * inv), (float)(dz * inv)};
        if (GetRadiusAlong(dir) + margin < length)
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_BOX:
    {
        // The squared distance to the surface, negative inside.
        ZoneFrame frame = HalfSizeFrame();
        const Vector local = ToLocal(point);
        Vector clamped;
        const bool outside = ClampToBoxSurface(frame, local, clamped);
        const Vector diff = local - clamped;
        double value = ((double)diff.x * diff.x + (double)diff.y * diff.y) +
                       (double)diff.z * diff.z;
        if (!outside)
            value = -value;
        if (value >= (double)margin * margin)
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    {
        const Vector local = ToLocal(point);
        return IsInCylinder(m_Size, local, fabs((double)local.y), margin);
    }

    case Universe::ZONE_SHAPE_RING:
    {
        const Vector local = ToLocal(point);
        return IsInRing(m_Size, local, fabs((double)local.y), margin);
    }

    case Universe::ZONE_SHAPE_MESH:
        return false;

    default:
        ZoneTypeNotSupported(__FILE__, __LINE__);
        return false;
    }
}

// The box takes the height of the point into account when the zone is rotated.
// Retail: 0x06339670
bool CZone::InZoneXZ(const Vector& point, float margin) const
{
    const float dx = point.x - m_Transform.translation.x;
    const float dy = 0.0f;
    const float dz = point.z - m_Transform.translation.z;
    const double distSq = (double)dx * dx + (double)dz * dz;
    const float distSqF = (float)distSq;
    if (distSq < NEAR_CENTRE_DIST_SQ)
        return true;

    const double reach = (double)(GetRadius()) + margin;
    if (distSqF >= reach * reach)
        return false;

    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        return true;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        const float length = (float)(sqrt((double)distSqF));
        const double inv = 1.0 / length;
        const Vector dir = {(float)(dx * inv), (float)(dy * inv), (float)(inv * dz)};
        if (GetRadiusAlong(dir) + margin < length)
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_BOX:
    {
        ZoneFrame frame = HalfSizeFrame();
        frame.xform.translation.y = 0.0f;
        const Vector local = InverseRotateVector(frame.xform.rotation, point - frame.xform.translation);
        Vector clamped;
        const bool outside = ClampToBoxSurface(frame, local, clamped);
        const Vector diff = local - clamped;
        double value = ((double)diff.y * diff.y + (double)diff.z * diff.z) +
                       (double)diff.x * diff.x;
        if (!outside)
            value = -value;
        if (value >= (double)margin * margin)
            return false;
        return true;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    {
        const Vector local = ToLocal(point);
        return IsInCylinder(m_Size, local, 0.0, margin);
    }

    case Universe::ZONE_SHAPE_RING:
    {
        const Vector local = ToLocal(point);
        return IsInRing(m_Size, local, 0.0, margin);
    }

    case Universe::ZONE_SHAPE_MESH:
        return false;

    default:
        ZoneTypeNotSupported(__FILE__, __LINE__);
        return false;
    }
}

// Negative inside. For a ring and an unknown shape it is the distance from the centre to the
// surface, and a cylinder counts as a box.
// Retail: 0x06339b00
double CZone::GetDistance(const Vector& point) const
{
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
    {
        const Vector delta = point - m_Transform.translation;
        return sqrt(((double)delta.z * delta.z + (double)delta.y * delta.y) +
                    (double)delta.x * delta.x) -
               m_Size.x;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    case Universe::ZONE_SHAPE_BOX:
    {
        ZoneFrame frame = HalfSizeFrame();
        if (m_Shape == Universe::ZONE_SHAPE_CYLINDER)
        {
            frame.dim[0] = m_Size.x;
            frame.dim[2] = m_Size.x;
        }

        const Vector local = ToLocal(point);
        Vector clamped;
        const bool outside = ClampToBoxSurface(frame, local, clamped);
        const Vector diff = local - clamped;

        double value = VecLengthSq(diff);
        if (!outside)
            value = -value;
        if (value < 0.0)
            return -sqrt(-value);
        return sqrt(value);
    }

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        ZoneEllipsoid ellipsoid;
        ellipsoid.SetFrame(m_Transform.rotation, m_Transform.translation);
        ellipsoid.SetRadii(m_Size);
        Vector delta = point - ellipsoid.GetPos();
        const double length = VecLength(delta);
        const float lengthF = (float)length;
        if (length < NEAR_CENTRE_LENGTH)
            return -ellipsoid.MinRadius();
        delta *= (float)(1.0 / lengthF);
        const Vector local = InverseRotateVector(ellipsoid.GetOrientation(), delta);
        return lengthF - ellipsoid.RadiusAlong(local);
    }

    default:
    {
        const Vector surface = GetSurfacePoint(point);
        const Vector delta = surface - m_Transform.translation;
        const float length = (float)(sqrt(((double)delta.z * delta.z +
                                                      (double)delta.y * delta.y) +
                                                     (double)delta.x * delta.x));
        if (InZone(point, 0.0f))
            return -length;
        return length;
    }
    }
}

// Retail: 0x06339ff0
double CZone::GetRadiusAlong(const Vector& direction) const
{
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_SPHERE:
        return m_Size.x;

    case Universe::ZONE_SHAPE_ELLIPSOID:
    {
        ZoneEllipsoid ellipsoid;
        ellipsoid.SetFrame(m_Transform.rotation, m_Transform.translation);
        ellipsoid.SetRadii(m_Size);
        const Vector local = InverseRotateVector(m_Transform.rotation, direction);
        return ellipsoid.RadiusAlong(local);
    }

    case Universe::ZONE_SHAPE_BOX:
    {
        const Vector local = InverseRotateVector(m_Transform.rotation, direction);
        const double absX = fabs((double)local.x);
        const float alongX = (absX > MIN_AXIS_COMPONENT) ? (float)(m_Size.x / absX) : NO_LIMIT_RADIUS;
        const double absY = fabs((double)local.y);
        const double alongY = (absY > MIN_AXIS_COMPONENT) ? (m_Size.y / absY) : (double)NO_LIMIT_RADIUS;
        const double absZ = fabs((double)local.z);
        const float alongZ = (absZ > MIN_AXIS_COMPONENT) ? (float)(m_Size.z / absZ) : NO_LIMIT_RADIUS;
        double smallest = (alongX < alongY) ? (double)alongX : alongY;
        if (smallest >= alongZ)
            smallest = alongZ;
        return smallest * 0.5;
    }

    case Universe::ZONE_SHAPE_CYLINDER:
    case Universe::ZONE_SHAPE_RING:
    {
        const Vector local = InverseRotateVector(m_Transform.rotation, direction);
        const double halfH = (double)((m_Shape == Universe::ZONE_SHAPE_CYLINDER) ? m_Size.y : m_Size.z) * 0.5;
        const double absY = fabs((double)local.y);
        const double cutoff = halfH / sqrt((double)m_Size.x * m_Size.x + halfH * halfH);
        if (absY > cutoff)
            return halfH / absY;
        return m_Size.x / sqrt((double)local.x * local.x + (double)local.z * local.z);
    }

    default:
        ZoneTypeNotSupported(__FILE__, __LINE__);
        return GetRadius();
    }
}

// For a box the nearest point of the surface, for a ring the point in the direction from the middle
// circle of the ring, else in the direction from the centre.
// Retail: 0x0633a290
Vector CZone::GetSurfacePoint(const Vector& point) const
{
    if (m_Shape == Universe::ZONE_SHAPE_BOX)
    {
        ZoneFrame frame = HalfSizeFrame();
        const Vector local = ToLocal(point);
        Vector clamped;
        ClampToBoxSurface(frame, local, clamped);
        return TransformPoint(frame.xform, clamped);
    }

    if (m_Shape == Universe::ZONE_SHAPE_RING)
    {
        const Vector local = ToLocal(point);
        Vector rim = {local.x, 0.0f, local.z};
        const float midRadius = (float)(((double)m_Size.y + m_Size.x) * 0.5);
        const double scale = midRadius / VecLength(rim);
        rim = {(float)(rim.x * scale), (float)(0.0f * scale), (float)(rim.z * scale)};
        Vector tube = local - rim;
        const double tubeLength = VecLength(tube);
        if (tubeLength >= MIN_DIRECTION_LENGTH)
        {
            const double inv = 1.0 / tubeLength;
            tube = {(float)(tube.x * inv), (float)(tube.y * inv), (float)(inv * tube.z)};
        }
        const double surface = RingSurfaceScale(m_Size, tube);
        const Vector offset = {(float)(tube.x * surface), (float)(tube.y * surface), (float)(tube.z * surface)};
        const Vector localSurface = rim + offset;
        const Vector world = RotateVector(m_Transform.rotation, localSurface);
        return m_Transform.translation + world;
    }

    // A point near the centre gives the centre.
    Vector delta = point - m_Transform.translation;
    const double length = VecLength(delta);
    if (length < MIN_DIRECTION_LENGTH)
        return m_Transform.translation;
    const double inv = 1.0 / length;
    delta = {(float)(delta.x * inv), (float)(delta.y * inv), (float)(delta.z * inv)};
    const float radius = (float)GetRadiusAlong(delta);
    const Vector offset = delta * radius;
    return offset + m_Transform.translation;
}

// Retail: 0x0633a6e0
double CZone::ClassifyPoint(const Vector& point) const
{
    if (m_Shape == Universe::ZONE_SHAPE_BOX)
        return ClassifyBox(point);

    float lengthF = 0.0f;
    double radius = 0.0;
    if (m_Shape == Universe::ZONE_SHAPE_RING)
    {
        const Vector local = ToLocal(point);
        const double midRadius = ((double)m_Size.y + m_Size.x) * 0.5;
        const double scale = midRadius / sqrt((double)local.z * local.z +
                                              (double)local.x * local.x);
        const float rimX = (float)(scale * local.x);
        const float rimY = (float)(0.0f * scale);
        const double rimZ = local.z * scale;
        Vector tube = {local.x - rimX, local.y - rimY, (float)((double)local.z - rimZ)};
        const double tubeLength = sqrt(((double)tube.y * tube.y + (double)tube.z * tube.z) +
                                       (double)tube.x * tube.x);
        lengthF = (float)tubeLength;
        if (tubeLength >= MIN_DIRECTION_LENGTH)
            tube *= (float)(1.0 / tubeLength);
        radius = RingSurfaceScale(m_Size, tube);
    }
    else
    {
        Vector delta = point - m_Transform.translation;
        const double length = sqrt(((double)delta.y * delta.y + (double)delta.z * delta.z) +
                                   (double)delta.x * delta.x);
        lengthF = (float)length;
        if (length < MIN_DIRECTION_LENGTH)
            return 0.0;
        const double inv = 1.0 / lengthF;
        delta = {(float)(delta.x * inv), (float)(delta.y * inv), (float)(delta.z * inv)};
        radius = GetRadiusAlong(delta);
    }

    // Also true for NaN, from a point on the axis of a ring.
    if (!(radius > MIN_CLASSIFY_RADIUS))
        return 0.0;
    return lengthF / radius;
}

// Not the ratio of distances as for the other shapes: 1 plus the squared distance to the surface
// divided by the squared radius.
double CZone::ClassifyBox(const Vector& point) const
{
    ZoneFrame frame = HalfSizeFrame();
    const Vector local = ToLocal(point);
    Vector clamped;
    const bool outside = ClampToBoxSurface(frame, local, clamped);
    const Vector diff = local - clamped;
    double value = ((double)diff.y * diff.y + (double)diff.z * diff.z) +
                   (double)diff.x * diff.x;
    if (!outside)
        value = -value;
    const float valueF = (float)value;
    const double radius = GetRadius();
    const double radiusSq = radius * radius;
    return (valueF + radiusSq) / radiusSq;
}

// outHit is in world space. For a start inside a box it is the start, for one inside another shape
// the point of exit.
// Retail: 0x0633aa40
bool CZone::Intersect(const Vector& start, const Vector& end, Vector& outHit) const
{
    ZoneSegment segment;
    segment.Start = start;
    segment.End = end;

    ZoneFrame frame = GetZoneFrame(*this);
    switch (m_Shape)
    {
    case Universe::ZONE_SHAPE_ELLIPSOID:
        frame.dim[0] = m_Size.x;
        frame.dim[1] = m_Size.y;
        frame.dim[2] = m_Size.z;
        return ClipSegmentEllipsoid(frame, segment, outHit);

    case Universe::ZONE_SHAPE_BOX:
        frame.dim[0] = m_Size.x;
        frame.dim[1] = m_Size.y;
        frame.dim[2] = m_Size.z;
        return ClipSegmentBox(frame, segment, outHit);

    case Universe::ZONE_SHAPE_CYLINDER:
        frame.dim[0] = m_Size.x;
        frame.dim[1] = m_Size.y;
        return ClipSegmentCylinder(frame, segment, outHit);

    case Universe::ZONE_SHAPE_RING:
        frame.dim[0] = m_Size.x;
        frame.dim[1] = m_Size.y;
        frame.dim[2] = m_Size.z;
        return ClipSegmentRing(frame, segment, outHit);

    case Universe::ZONE_SHAPE_SPHERE:
        break;

    default:
        // Counts as a sphere.
        ZoneTypeNotSupported(__FILE__, __LINE__);
        break;
    }

    Geometry::Sphere sphere;
    sphere.radius = GetRadius();
    sphere.center = m_Transform.translation;
    return ClipSegmentSphere(sphere, segment, outHit);
}

// Retail: 0x0633ac20
float CZone::GetEdgeFraction() const
{
    return m_EdgeFraction;
}

// Drag other than 1, interference or damage. The original leaves out negative damage, with which
// the zone repairs.
// Retail: 0x0633ad10
bool CZone::HasPhysicalEffect() const
{
    if (m_PhysicalEffect >= 0)
        return m_PhysicalEffect != 0;

    if (m_DragModifier != 1.0f || m_Interference > 0.0f || m_Damage != 0.0f)
        m_PhysicalEffect = 1;
    else
    {
        m_PhysicalEffect = 0;
        return false;
    }
    return m_PhysicalEffect != 0;
}

// Retail: 0x0633ad70
float CZone::GetDragModifier() const
{
    return m_DragModifier;
}

// Retail: 0x0633ad80
float CZone::GetDamage() const
{
    return m_Damage;
}

// Retail: 0x0633ad90
float CZone::GetInterference() const
{
    return m_Interference;
}

// Retail: 0x0633add0
int CZone::GetPopulationCount() const
{
    if (m_Population.Items.data() == nullptr)
        return 0;
    return (int)m_Population.Items.size();
}

// Retail: 0x0633adf0
bool CZone::GetPopulationEntry(int index, unsigned& outID, float& outWeight) const
{
    if (index < 0)
        return false;
    if (m_Population.Items.data() == nullptr)
        return false;
    if ((unsigned)index >= m_Population.Items.size())
        return false;
    outID = m_Population.Items[index].first;
    outWeight = m_Population.Items[index].second;
    return true;
}

// Retail: 0x0633ae40
const WeightedVector<unsigned int>& CZone::GetPopulation() const
{
    return m_Population;
}

// Retail: 0x0633ae50
bool CZone::HasPathLabel() const
{
    return m_PathLabel;
}

// Retail: 0x0633ada0
IDString CZone::GetMusic() const
{
    IDString result;
    result.ID = m_MusicID;
    return result;
}

// Retail: 0x0633adb0
bool CZone::GetSpacedust(const char*& outSpacedust, int& outMaxParticles) const
{
    outSpacedust = m_Spacedust.Value;
    outMaxParticles = m_SpacedustMaxParticles;
    return (m_PropertyFlags & Universe::ZONE_PROP_SPACEDUST) != 0;
}

// Retail: 0x06262dd0
CmnAsteroid::LootableZoneEntry* CZone::GetLootableInfo() const
{
    return m_OwnedLootEntry;
}

// Retail: 0x0633ae60
unsigned char CZone::GetVisit() const
{
    return m_Visit;
}

// Retail: 0x0633ae80
int CZone::GetName() const
{
    return m_IDsName;
}

// Retail: 0x0633ae90
int CZone::GetIDsInfo() const
{
    return m_IDsInfo;
}

// Retail: 0x0633aea0
void CZone::SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry)
{
    if (m_OwnedLootEntry != nullptr)
    {
        free(m_OwnedLootEntry);
        m_OwnedLootEntry = nullptr;
    }
    m_OwnedLootEntry = lootEntry;
}

// Retail: 0x0633ae70
void CZone::SetVisit(unsigned char newVisit)
{
    m_Visit = (unsigned char)(newVisit | VISIT_ZONE);
}
