// The shapes and vector functions that Zone.cpp and ZoneCull.cpp share.
//
// Retail: Common.dll, Common\Systems.cpp.

#pragma once

#include "Zone.h"
#include "Common/Archetype.h"

#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <math.h>
#include <stdlib.h>

char const ZONE_TYPE_NOT_SUPPORTED[] = "PCI - zone type not supported!\n";

// A point this close to the centre has no direction. Its distance is the smallest radius, negative.
constexpr double NEAR_CENTRE_LENGTH = 1.0e-4;
constexpr double MIN_ELLIPSOID_PRODUCT = 1.0e-4;

struct ZoneSegment
{
    Vector Start;
    Vector End;
};

// Normal has the length 1. d is the distance of the plane from the origin.
struct CullPlane
{
    Vector Normal;
    float d;

    void Set(Vector const& point, Vector const& n);
};

struct ZoneEllipsoid
{
private:
    Matrix m_Orientation;
    Vector m_Pos;
    float m_Radius[3];
    Matrix m_Scaled;

public:
    Matrix const& GetOrientation() const { return m_Orientation; }
    Vector const& GetPos() const { return m_Pos; }

    void SetFrame(Matrix const& orientation, Vector const& pos)
    {
        m_Orientation = orientation;
        m_Pos = pos;
    }

    // m_Scaled has each axis multiplied by its squared radius.
    void SetRadii(Vector const& radii)
    {
        m_Scaled = m_Orientation;
        m_Radius[0] = radii.x;
        m_Radius[1] = radii.y;
        m_Radius[2] = radii.z;
        for (int axis = 0; axis < 3; ++axis)
        {
            double const square = (double)(m_Radius[axis]) * m_Radius[axis];
            for (int row = 0; row < 3; ++row)
                m_Scaled.e[row][axis] = (float)(square * m_Scaled.e[row][axis]);
        }
    }

    float MinRadius() const
    {
        float const r0 = m_Radius[0];
        float const r1 = m_Radius[1];
        float const r2 = m_Radius[2];
        if (r0 < r1)
        {
            if (r0 < r2)
                return r0;
            return r2;
        }
        if (r1 < r2)
            return r1;
        return r2;
    }

    // dir has the length 1.
    double RadiusAlong(Vector const& dir) const
    {
        double const a = (double)(m_Radius[0]) * m_Radius[0];
        double const b = (double)(m_Radius[1]) * m_Radius[1];
        double const c = (double)(m_Radius[2]) * m_Radius[2];
        double const x = dir.x;
        double const y = dir.y;
        double const z = dir.z;
        double const sum = ((((x * x) * c) * b) + (((z * z) * b) * a)) + (((y * y) * c) * a);
        double const product = (a * (c * b)) * sum;
        if (!(product > MIN_ELLIPSOID_PRODUCT))
            return 0.0;
        return sqrt(product) / sum;
    }

    int PlaneSide(CullPlane const& plane) const;

    // Negative inside.
    double SignedDistance(Vector const& point) const;
};

inline Vector MakeVector(float x, float y, float z)
{
    Vector result;
    result.x = x;
    result.y = y;
    result.z = z;
    return result;
}

inline Vector Vec3Sub(Vector const& a, Vector const& b)
{
    return MakeVector(a.x - b.x, a.y - b.y, a.z - b.z);
}

inline Vector Vec3Add(Vector const& a, Vector const& b)
{
    return MakeVector(a.x + b.x, a.y + b.y, a.z + b.z);
}

inline Vector Vec3Scale(Vector const& v, float s)
{
    return MakeVector(s * v.x, s * v.y, s * v.z);
}

inline double VecLength(Vector const& v)
{
    return sqrt(((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z);
}

inline double VecLengthSq(Vector const& v)
{
    return ((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z;
}

inline void VecScaleInPlace(Vector& v, float s)
{
    v.x = s * v.x;
    v.y = s * v.y;
    v.z = s * v.z;
}

// dim has half of the size.
inline bool ClampToBoxSurface(ZoneFrame& frame, Vector const& src, Vector& dst)
{
    return frame.ClampPointToBoxSurface(&src, &dst);
}

inline ZoneFrame GetZoneFrame(Universe::IZone const& zone)
{
    ZoneFrame frame;
    frame.xform.rotation = zone.GetOrientationMatrix();
    frame.xform.translation = zone.GetPosition();
    frame.dim[0] = 0.0f;
    frame.dim[1] = 0.0f;
    frame.dim[2] = 0.0f;
    return frame;
}

inline void ZoneTypeNotSupported(const char* file, int line)
{
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", file, line, ZONE_TYPE_NOT_SUPPORTED);
}

// From the middle of the ring's cross section to its surface. w has the length 1.
inline double RingSurfaceScale(Vector const& size, Vector const& w)
{
    double const halfH = (double)size.z * 0.5;
    double const absY = fabs((double)w.y);
    double const cutoff = halfH / sqrt((double)size.x * size.x + halfH * halfH);
    if (absY > cutoff)
        return halfH / absY;
    return (((double)size.x - size.y) * 0.5) / sqrt((double)w.z * w.z + (double)w.x * w.x);
}
