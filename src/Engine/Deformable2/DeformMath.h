// Math helpers shared by the Deformable2 source files.
//
// Retail: Deformable2.dll.

#pragma once

#include "X86Math/X86Math.h"

// The Euler rebuild AllocAimEvent and the IK code share.
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll);

// dest = the transpose of source; source and dest may be the same matrix.
void Transpose3X3(const Matrix* source, Matrix* dest);
