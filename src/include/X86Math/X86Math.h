// The functions of x86math.dll: vector, matrix and quaternion maths for all modules. The types are
// in Math3D.h.
//
// Retail: x86math.dll.

#pragma once

#include "Math/Math3D.h"

#ifdef X86MATH_EXPORTS
#define X86MATH_API __declspec(dllexport)
#else
#define X86MATH_API __declspec(dllimport)
#endif

// A Matrix is 3x3 in row order and acts on a column vector. A Transform is a Matrix and a
// translation, a Quaternion is (w, x, y, z).
//
// The functions must not be inlined into the callers: results reach physics, and the place where a
// value is rounded to float changes them.

// Vectors and points.

// matrix * vector.
X86MATH_API Vector RotateVector(const Matrix& rotation, const Vector& vector);
// transpose(matrix) * vector, which undoes RotateVector when the matrix is a rotation.
X86MATH_API Vector InverseRotateVector(const Matrix& rotation, const Vector& vector);
X86MATH_API Vector RotateVectorByQuaternion(const Quaternion& rotation, const Vector& vector);
// Rotation, then translation.
X86MATH_API Vector TransformPoint(const Transform& transform, const Vector& point);
// Undoes TransformPoint when the transform has no scale.
X86MATH_API Vector InverseTransformPoint(const Transform& transform, const Vector& point);

// The same four functions for count vectors. results may be the same array as the input.
X86MATH_API void RotateVectors(Vector* results, const Matrix& rotation, const Vector* vectors, int count);
X86MATH_API void InverseRotateVectors(Vector* results, const Matrix& rotation, const Vector* vectors, int count);
X86MATH_API void TransformPoints(Vector* results, const Transform& transform, const Vector* points, int count);
X86MATH_API void InverseTransformPoints(Vector* results, const Transform& transform, const Vector* points,
                                        int count);

// Matrices and transforms. A product applies b first and then a.

X86MATH_API Matrix MultiplyMatrices(const Matrix& a, const Matrix& b);
X86MATH_API Transform MultiplyTransforms(const Transform& a, const Transform& b);
X86MATH_API Matrix ScaleMatrix(const Matrix& matrix, float scale);
X86MATH_API float Determinant(const Matrix& matrix);
// Also for a matrix with scale. False when the determinant is almost zero; inverse is then not
// divided by the determinant.
X86MATH_API bool InvertMatrix(const Matrix& matrix, Matrix& inverse);
X86MATH_API bool InvertAffineTransform(const Transform& transform, Transform& inverse);

// Quaternions.

// Applies b first and then a.
X86MATH_API Quaternion MultiplyQuaternions(const Quaternion& a, const Quaternion& b);
X86MATH_API Quaternion MatrixToQuaternion(const Matrix& rotation);
// The quaternion does not need unit length.
X86MATH_API Matrix QuaternionToMatrix(const Quaternion& rotation);
// Blends from a (t = 0) to b (t = 1) the shorter way round. The result has unit length.
X86MATH_API Quaternion BlendQuaternions(const Quaternion& a, const Quaternion& b, float t);

// Fast square roots, exact except for the last bits.

X86MATH_API float FastInverseSqrt(float x);
X86MATH_API float FastSqrt(float x);
