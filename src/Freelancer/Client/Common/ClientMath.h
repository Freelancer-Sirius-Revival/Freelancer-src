// Small helpers defined in EngineLight.cpp and used outside the light code: the scale of a
// 3-float vector and a nibble pack.
//
// The definitions are in Graphics/EngineLight.cpp.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "Math/Math3D.h"

// Generic out = scalar * v.
void ScaleVec3(float* out, float const* v, float scalar);
// *out = (lo & 0xF) | (hi << 4). It builds a g_Fdump severity: (0x10000, 1) is FDUMP_ERROR's
// value, (0x10000, 2) FDUMP_WARNING's.
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo);
