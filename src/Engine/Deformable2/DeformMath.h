// Math helpers shared by the Deformable2 source files.
//
// Retail: Deformable2.dll.

#pragma once

#include "X86Math/X86Math.h"

// One lazily filled math engine, shared by every call site.
CI3DMathEngine* AcquireMathEngine();

// The Euler rebuild AllocAimEvent and the IK code share.
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll);
void IkMathQuatToMatrix(Matrix* out, const Quaternion* quat);

// dest = the transpose of source; source and dest may be the same matrix.
void Transpose3X3(const Matrix* source, Matrix* dest);

// The inverse rotation applied to in.
void MathTransformVec3(Vector* dest, const Matrix* rotation, const Vector* in);
