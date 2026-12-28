// The hardpoint record of EngBase and Common.
//
// Retail: EngBase.dll and Common.dll, the hardpoint record.

#pragma once

#include "Math/Math3D.h"

#include <cstddef>

// A hardpoint of an archetype, relative to its part. Type, Axis and the limits describe the joint
// that ConnectHardpoints makes from it.
struct HardpointInfo
{
    // EngineJointType. Only fixed, prismatic and revolute hardpoints are used.
    unsigned long Type;
    Vector Position;
    Matrix Orient;
    Vector Axis;          // not used by a fixed hardpoint
    float Minimum;
    float Maximum;

    Transform GetTransform() const { return {Orient, Position}; }
};
