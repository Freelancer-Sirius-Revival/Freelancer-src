// The shapes and vector functions that Zone.cpp and ZoneCull.cpp share.
//
// Retail: Common.dll, Common\Systems.cpp.

#pragma once

#include "Zone.h"
#include "Common/Archetype.h"

#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"
#include "Math/VectorX87.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <math.h>
#include <stdlib.h>

const char ZONE_TYPE_NOT_SUPPORTED[] = "PCI - zone type not supported!\n";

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

    void Set(const Vector& point, const Vector& n);
};

struct ZoneEllipsoid
{
private:
    Matrix m_Orientation;
    Vector m_Pos;
    float m_Radius[3];
    Matrix m_Scaled;

public:
    const Matrix& GetOrientation() const { return m_Orientation; }
    const Vector& GetPos() const { return m_Pos; }

    void SetFrame(const Matrix& orientation, const Vector& pos)
    {
        m_Orientation = orientation;
        m_Pos = pos;
    }

    // m_Scaled has each axis multiplied by its squared radius.
    void SetRadii(const Vector& radii)
    {
        m_Scaled = m_Orientation;
        m_Radius[0] = radii.x;
        m_Radius[1] = radii.y;
        m_Radius[2] = radii.z;
        for (int axis = 0; axis < 3; ++axis)
        {
            const double square = (double)(m_Radius[axis]) * m_Radius[axis];
            for (int row = 0; row < 3; ++row)
                m_Scaled.e[row][axis] = (float)(square * m_Scaled.e[row][axis]);
        }
    }

    float MinRadius() const
    {
        const float r0 = m_Radius[0];
        const float r1 = m_Radius[1];
        const float r2 = m_Radius[2];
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
    double RadiusAlong(const Vector& dir) const
    {
        const double a = (double)(m_Radius[0]) * m_Radius[0];
        const double b = (double)(m_Radius[1]) * m_Radius[1];
        const double c = (double)(m_Radius[2]) * m_Radius[2];
        const double x = dir.x;
        const double y = dir.y;
        const double z = dir.z;
        const double sum = ((((x * x) * c) * b) + (((z * z) * b) * a)) + (((y * y) * c) * a);
        const double product = (a * (c * b)) * sum;
        // Also true for NaN.
        if (!(product > MIN_ELLIPSOID_PRODUCT))
            return 0.0;
        return sqrt(product) / sum;
    }

    int PlaneSide(const CullPlane& plane) const;

    // Negative inside.
    double SignedDistance(const Vector& point) const;
};

inline double VecLength(const Vector& v)
{
    return sqrt(((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z);
}

inline double VecLengthSq(const Vector& v)
{
    return ((double)v.x * v.x + (double)v.y * v.y) + (double)v.z * v.z;
}

// dim has half of the size.
inline bool ClampToBoxSurface(const ZoneFrame& frame, const Vector& src, Vector& dst)
{
    return frame.ClampPointToBoxSurface(&src, &dst);
}

inline ZoneFrame GetZoneFrame(const Universe::IZone& zone)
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
inline double RingSurfaceScale(const Vector& size, const Vector& w)
{
    const double halfH = (double)size.z * 0.5;
    const double absY = fabs((double)w.y);
    const double cutoff = halfH / sqrt((double)size.x * size.x + halfH * halfH);
    if (absY > cutoff)
        return halfH / absY;
    return (((double)size.x - size.y) * 0.5) / sqrt((double)w.z * w.z + (double)w.x * w.x);
}
