// The public ABI of x86math.dll: CI3DMathEngine, the DACOM 3DMathEngine component that does the
// vector, matrix and quaternion work for everything.
//
// The interface is declared here and nowhere else (docs/cross_dll_protocol.md). The method
// order is the one x86math.dll implements. Types are in Math3D.h.
//
// Retail: x86math.dll.

#pragma once


#include "DACOM/DACOM.h"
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

// Types are 3x3 row-major Matrix, Transform = Matrix + translation, Quaternion = (W,X,Y,Z).

// GR_INVALID_PARMS / GR_INTERFACE_UNSUPPORTED are DACOM-wide result codes (DACOM.h), not part
// of this interface.

// The 3DMathEngine creation descriptor: the component descriptor with "3DMathEngine", and an
// implementation id the factory compares with its own, or null for any.
struct MathDesc : ComponentDesc
{
    const char* implementation;
};

// The math engine interface. The method order is fixed by x86math.dll and differs from the
// overload grouping in Liberty's 3dMath.h.
struct CI3DMathEngine : IDAComponent
{
    // On GR_INVALID_PARMS, dst receives the unscaled adjugate.
    virtual Genresult DACOM_API Inverse(Matrix& dst, const Matrix& source) = 0;
    virtual Genresult DACOM_API Scale(Matrix& dst, const Matrix& source, float scale) = 0;
    virtual float DACOM_API Det(const Matrix& source) = 0;
    virtual Genresult DACOM_API MulQuat(Quaternion& dst, const Quaternion& a,
                                        const Quaternion& b) = 0;
    // Apply b first and then a. Later input reads can see earlier writes to dst.
    virtual Genresult DACOM_API MulTransform(Transform& dst, const Transform& a,
                                             const Transform& b) = 0;
    virtual Genresult DACOM_API MulMatrix(Matrix& dst, const Matrix& a, const Matrix& b) = 0;
    virtual Genresult DACOM_API TransformQuat(Vector& dst, const Quaternion& quat,
                                              const Vector& source) = 0;
    virtual Genresult DACOM_API TransformXform(Vector& dst, const Transform& xform,
                                               const Vector& source) = 0;
    virtual Genresult DACOM_API TransformMatrix(Vector& dst, const Matrix& mat,
                                                const Vector& source) = 0;
    virtual Genresult DACOM_API Rotate(Vector& dst, const Transform& xform,
                                       const Vector& source) = 0;
    virtual Genresult DACOM_API InverseRotate(Vector& dst, const Transform& xform,
                                              const Vector& source) = 0;
    virtual Genresult DACOM_API TransposeTransform(Vector& dst, const Matrix& mat,
                                                   const Vector& source) = 0;
    // Subtract the translation and multiply by the transpose of the rotation.
    virtual Genresult DACOM_API InverseTransform(Vector& dst, const Transform& xform,
                                                 const Vector& source) = 0;
    virtual Genresult DACOM_API TransformListXform(Vector* dst, const Transform& xform,
                                                   const Vector* source, int count) = 0;
    virtual Genresult DACOM_API TransformListMatrix(Vector* dst, const Matrix& mat,
                                                    const Vector* source, int count) = 0;
    virtual Genresult DACOM_API TransposeTransformList(Vector* dst, const Matrix& mat,
                                                       const Vector* source, int count) = 0;
    virtual Genresult DACOM_API InverseTransformList(Vector* dst, const Transform& xform,
                                                     const Vector* source, int count) = 0;
    virtual Genresult DACOM_API MatrixToQuaternion(Quaternion& dst, const Matrix& source) = 0;
    virtual Genresult DACOM_API QuaternionToMatrix(Matrix& dst, const Quaternion& quat) = 0;
    // Normalize a linear blend of a and b, reversing b when the dot product is negative.
    virtual Genresult DACOM_API QuatSlerp(Quaternion& dst, const Quaternion& a,
                                          const Quaternion& b, float t) = 0;
    // Invert the affine transform, including scale. On failure dst and w are still written
    // without division by the determinant.
    virtual Genresult DACOM_API GeneralInverse(Transform& dst, float& w,
                                               const Transform& source) = 0;
    // Both square root methods use the same reciprocal square root approximation.
    virtual Genresult DACOM_API InvSqrt(float& dst, float x) = 0;
    virtual Genresult DACOM_API Sqrt(float& dst, float x) = 0;
};

// Creates a 3DMathEngine component through the component manager. The out slot starts null.
// The callers keep their own caches.
inline CI3DMathEngine* Create3DMathEngine()
{
    MathDesc desc;
    desc.Size = sizeof(MathDesc);
    desc.InterfaceName = "3DMathEngine";
    desc.implementation = nullptr;
    void* instance = nullptr;
    DACOM_Acquire()->CreateInstance(&desc, &instance);
    return static_cast<CI3DMathEngine*>(instance);
}

// The lazy cache: `if (cache == 0) cache = create(); use cache`.
inline CI3DMathEngine* MathEngineCached(CI3DMathEngine*& cache)
{
    if (cache == nullptr)
        cache = Create3DMathEngine();
    return cache;
}
