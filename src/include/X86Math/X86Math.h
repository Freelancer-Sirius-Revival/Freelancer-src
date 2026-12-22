// The functions of x86math.dll, which do the vector, matrix and quaternion work of all modules.
// The types are in Math3D.h.
//
// Retail: x86math.dll.

#pragma once

#include "Math/Math3D.h"

#ifdef X86MATH_EXPORTS
#define X86MATH_API __declspec(dllexport)
#else
#define X86MATH_API __declspec(dllimport)
#endif

// Matrix is 3x3 row-major, a Transform is a Matrix and a translation, a Quaternion is
// (w, x, y, z). A matrix acts on a column vector.
//
// The functions stay in x86math.dll and are never inlined into the caller, because the place
// where a value is rounded to float is part of the result.

// Vectors and points.

// matrix * vector.
X86MATH_API Vector RotateVector(Matrix const& rotation, Vector const& vector);
// transpose(matrix) * vector, which undoes RotateVector when the matrix is a rotation.
X86MATH_API Vector InverseRotateVector(Matrix const& rotation, Vector const& vector);
X86MATH_API Vector RotateVectorByQuaternion(Quaternion const& rotation, Vector const& vector);
// Rotation, then translation.
X86MATH_API Vector TransformPoint(Transform const& transform, Vector const& point);
// Minus the translation, then the transposed rotation. Undoes TransformPoint when the transform
// has no scale.
X86MATH_API Vector InverseTransformPoint(Transform const& transform, Vector const& point);

// The same four functions for count vectors. results may be the same array as the input.
X86MATH_API void RotateVectors(Vector* results, Matrix const& rotation, Vector const* vectors, int count);
X86MATH_API void InverseRotateVectors(Vector* results, Matrix const& rotation, Vector const* vectors, int count);
X86MATH_API void TransformPoints(Vector* results, Transform const& transform, Vector const* points, int count);
X86MATH_API void InverseTransformPoints(Vector* results, Transform const& transform, Vector const* points,
                                        int count);

// Matrices and transforms. A product applies b first and then a.

X86MATH_API Matrix MultiplyMatrices(Matrix const& a, Matrix const& b);
X86MATH_API Transform MultiplyTransforms(Transform const& a, Transform const& b);
X86MATH_API Matrix ScaleMatrix(Matrix const& matrix, float scale);
X86MATH_API float Determinant(Matrix const& matrix);
// The inverse, also of a matrix with scale. False when the determinant is almost zero: inverse is
// then the adjugate, not divided by the determinant.
X86MATH_API bool InvertMatrix(Matrix const& matrix, Matrix& inverse);
// The same for a transform. When it returns false, the translation is not divided either.
X86MATH_API bool InvertAffineTransform(Transform const& transform, Transform& inverse);

// Quaternions.

// Applies b first and then a.
X86MATH_API Quaternion MultiplyQuaternions(Quaternion const& a, Quaternion const& b);
X86MATH_API Quaternion MatrixToQuaternion(Matrix const& rotation);
// The quaternion needs no unit length.
X86MATH_API Matrix QuaternionToMatrix(Quaternion const& rotation);
// The normalized linear blend from a (t = 0) to b (t = 1) on the shorter way round.
X86MATH_API Quaternion BlendQuaternions(Quaternion const& a, Quaternion const& b, float t);

// Fast square roots with an error in the last bits, from a table and two Newton steps.

X86MATH_API float FastInverseSqrt(float x);
X86MATH_API float FastSqrt(float x);
