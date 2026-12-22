// Small helpers, defined in Graphics/EngineLight.cpp.
//
// Retail: freelancer.exe, Client\cmn\EngineLight.cpp.

#pragma once

#include "Math/Math3D.h"

void ScaleVec3(float* out, float const* v, float scalar);
// *out = (lo & 0xF) | (hi << 4). For a severity of g_Fdump: (0x10000, 1) is FDUMP_ERROR, (0x10000,
// 2) is FDUMP_WARNING.
void PackNibbleByte(unsigned int* out, int hi, unsigned int lo);
