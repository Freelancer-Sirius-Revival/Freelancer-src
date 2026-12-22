// Math helpers of the deformable characters.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformableObject.cpp and DeformablePart.cpp.

#include "DeformMath.h"
#include "Math/X87Trig.h"
#include "X86Math/X86Math.h"

#include <cmath>

void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll)
{
    const double sinY = X87Sin((double)yaw);
    const double cosY = X87Cos((double)yaw);
    const double sinP = X87Sin((double)pitch);
    const double cosP = X87Cos((double)pitch);
    const double sinR = X87Sin((double)roll);
    const double cosR = X87Cos((double)roll);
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

// Retail: 0x065f70d0
void Transpose3X3(const Matrix* source, Matrix* dest)
{
    Matrix copy = *source;
    dest->e[0][0] = copy.e[0][0];
    dest->e[0][1] = copy.e[1][0];
    dest->e[0][2] = copy.e[2][0];
    dest->e[1][0] = copy.e[0][1];
    dest->e[1][1] = copy.e[1][1];
    dest->e[1][2] = copy.e[2][1];
    dest->e[2][0] = copy.e[0][2];
    dest->e[2][1] = copy.e[1][2];
    dest->e[2][2] = copy.e[2][2];
}
