// ICRSplineSegment, a part of a Catmull-Rom spline.
//
// Retail: Common.dll, class ICRSplineSegment.

#pragma once

#include "Common/Exports.h"
#include "Math/Math3D.h"

// The curve goes from P1 to P2. P0 and P3 only give the direction at the ends.
struct COMMON_API ICRSplineSegment
{
    Vector P0;
    Vector P1;              // t = 0
    Vector P2;              // t = 1
    Vector P3;
    float ArcLength;        // set by CalculateArclength
    unsigned SampleCount;    // how many lines replace the curve when its length is measured

    // The points have no value.
    ICRSplineSegment() : SampleCount(20) {}

    Vector CalculateSplineVector(float t);  // retail: calculate_spline_vector

    // A unit vector.
    Vector CalculateSplineTangent(float t);  // retail: calculate_spline_tangent

    // Starts at P0 and not at P1, unlike GetSplineLength.
    void CalculateArclength();  // retail: calculate_arclength

    // The length of the curve from P1 to P2.
    float GetSplineLength();  // retail: get_spline_length

    // Goes from startT in steps of stepT as long as the distance to point does not grow. Does not
    // return if the distance never grows.
    // retail: get_t_from_point
    float GetTFromPoint(Vector const& point, float startT, float stepT);
};
