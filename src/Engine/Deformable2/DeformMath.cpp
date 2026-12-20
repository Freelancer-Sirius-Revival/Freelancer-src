// Math helpers shared by the Deformable2 source files: the math engine accessor, three-float
// vector helpers, an Euler rebuild and two math engine wrappers.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformableObject.cpp and DeformablePart.cpp.

#include "DeformMath.h"

#include <cmath>

// Variables local to this file.
namespace
{
    CI3DMathEngine* s_MathEngine = nullptr;
} // namespace

// One lazily filled math engine cache, shared by every call site.
CI3DMathEngine* AcquireMathEngine()
{
    if (s_MathEngine != nullptr)
        return s_MathEngine;
    s_MathEngine = Create3DMathEngine();
    return s_MathEngine;
}

// Retail: 0x065f4580
void WriteVec3(float* dest, float x, float y, float z)
{
    dest[0] = x;
    dest[1] = y;
    dest[2] = z;
}

// Retail: 0x065f45a0
void ScaleVec3(float* out, const float* in, float scale)
{
    out[0] = in[0] * scale;
    out[1] = in[1] * scale;
    out[2] = in[2] * scale;
}

// Retail: 0x065f4c50
void SubVec3(float* out, const float* a, const float* b)
{
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

// The Euler rebuild AllocAimEvent and the IK code share.
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll)
{
    const double sinY = std::sin((double)yaw);
    const double cosY = std::cos((double)yaw);
    const double sinP = std::sin((double)pitch);
    const double cosP = std::cos((double)pitch);
    const double sinR = std::sin((double)roll);
    const double cosR = std::cos((double)roll);
    const double sinPSinY = sinP * sinY;
    const float sinRCosY = (float)(sinR * cosY);
    const float cosRCosY = (float)(cosR * cosY);
    out->e[0][0] = (float)(cosR * cosP);
    out->e[0][1] = (float)(sinPSinY * cosR - (double)sinRCosY);
    out->e[0][2] = (float)((double)cosRCosY * sinP + sinR * sinY);
    out->e[1][0] = (float)(sinR * cosP);
    out->e[1][1] = (float)(sinPSinY * sinR + (double)cosRCosY);
    out->e[1][2] = (float)((double)sinRCosY * sinP - cosR * sinY);
    out->e[2][0] = (float)-sinP;
    out->e[2][1] = (float)(cosP * sinY);
    out->e[2][2] = (float)(cosP * cosY);
}

void IkMathQuatToMatrix(Matrix* out, const Quaternion* quat)
{
    AcquireMathEngine()->QuaternionToMatrix(*out,
                                            *quat);
}

// TransposeTransform into a temporary, copied to dest. No tests.
// Retail: 0x065f7120
void MathTransformVec3(Vector* dest, const Matrix* rotation, const Vector* in)
{
    CI3DMathEngine* math = AcquireMathEngine();
    Vector tmp;
    math->TransposeTransform(tmp,
                                                          *rotation,
                                                          *in);
    *dest = tmp;
}
