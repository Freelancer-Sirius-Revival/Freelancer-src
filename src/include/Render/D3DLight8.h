// The Direct3D 8 light record for code that does not include the Direct3D headers.
//
// Exists only in this project.

#pragma once

#include "Math/Math3D.h"

#include <cstddef>

// Same layout as D3DLIGHT8.
struct D3DLight8
{
    int Type;               // 1 point, 2 spot, 3 directional
    float Diffuse[4];
    float Specular[4];
    float Ambient[4];
    Vector Position;
    Vector Direction;
    float Range;
    float Falloff;
    float Attenuation[3];   // constant, linear, quadratic
    float Theta;
    float Phi;
};

static_assert(sizeof(D3DLight8) == 0x68, "D3DLIGHT8 is 0x68 bytes");
static_assert(offsetof(D3DLight8, Position) == 0x34, "D3DLIGHT8 Position at +0x34");
static_assert(offsetof(D3DLight8, Attenuation) == 0x54, "D3DLIGHT8 Attenuation at +0x54");
static_assert(offsetof(D3DLight8, Phi) == 0x64, "D3DLIGHT8 Phi at +0x64");
