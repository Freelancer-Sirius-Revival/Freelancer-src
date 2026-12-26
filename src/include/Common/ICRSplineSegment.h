// ICRSplineSegment, a part of a Catmull-Rom spline.
//
// Retail: Common.dll, class ICRSplineSegment.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

// The curve goes from P1 to P2. P0 and P3 only give the direction at the ends.
struct COMMON_API ICRSplineSegment
{
    Vector P0{0.0f, 0.0f, 0.0f};
    Vector P1{0.0f, 0.0f, 0.0f};  // t = 0
    Vector P2{0.0f, 0.0f, 0.0f};  // t = 1
    Vector P3{0.0f, 0.0f, 0.0f};
    unsigned SampleCount = 20;    // how many lines replace the curve when its length is measured

    Vector CalculateSplineVector(float t);  // retail: calculate_spline_vector

    // A unit vector.
    Vector CalculateSplineTangent(float t);  // retail: calculate_spline_tangent

    // The length of the curve from P1 to P2.
    float GetSplineLength();  // retail: get_spline_length

    // Goes from startT in steps of stepT as long as the distance to point does not grow and t
    // grows.
    // retail: get_t_from_point
    float GetTFromPoint(const Vector& point, float startT, float stepT);
};
