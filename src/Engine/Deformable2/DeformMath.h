// Math helpers shared by the Deformable2 source files.
//
// Retail: Deformable2.dll.

#pragma once

#include "X86Math/X86Math.h"

// One lazily filled math engine, shared by every call site.
CI3DMathEngine* AcquireMathEngine();

void WriteVec3(float* dest, float x, float y, float z);
void ScaleVec3(float* out, const float* in, float scale);
void SubVec3(float* out, const float* a, const float* b);

// The Euler rebuild AllocAimEvent and the IK code share.
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll);
void IkMathQuatToMatrix(Matrix* out, const Quaternion* quat);

// The inverse rotation applied to in.
void MathTransformVec3(Vector* dest, const Matrix* rotation, const Vector* in);
