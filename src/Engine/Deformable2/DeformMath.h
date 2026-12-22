// Math helpers of the deformable characters.
//
// Retail: Deformable2.dll.

#pragma once

#include "X86Math/X86Math.h"

// The matrix of the angles in radians.
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll);

// source and dest can be the same matrix.
void Transpose3X3(const Matrix* source, Matrix* dest);
