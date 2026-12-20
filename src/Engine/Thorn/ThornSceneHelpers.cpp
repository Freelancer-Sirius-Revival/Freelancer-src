// The helper functions of the Thorn scene code that the event, entity and scene files share:
// csys inversion and the math-engine transforms.
//
// Declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ReadFile/ReadFile.h"

#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>
#include "ThornSceneInternal.h"

// All three components are read before the first store, so result may be source.
// Retail: 0x06f23090
void NegateVector3(Vector* result, const Vector* source)
{
    const float z = -source->z;
    const float y = -source->y;
    const float x = -source->x;
    *result = {x, y, z};
}

// Every word is read before the first store, so out9 may be in9. All nine are plain float
// assignments (docs/deviations.md, "Float copies through the x87 stack are plain
// assignments").
// Retail: 0x06f3b670
void Transpose9(Matrix* out9, const Matrix* in9)
{
    const float e22 = in9->e[2][2];
    const float e10 = in9->e[1][0];
    const float e12 = in9->e[1][2];
    const float e02 = in9->e[0][2];
    const float e21 = in9->e[2][1];
    const float e11 = in9->e[1][1];
    const float e01 = in9->e[0][1];
    const float e20 = in9->e[2][0];
    const float e00 = in9->e[0][0];
    out9->e[0][0] = e00;
    out9->e[0][1] = e10;
    out9->e[0][2] = e20;
    out9->e[1][0] = e01;
    out9->e[1][1] = e11;
    out9->e[1][2] = e21;
    out9->e[2][0] = e02;
    out9->e[2][1] = e12;
    out9->e[2][2] = e22;
}

// The math engine's TransposeTransform gives the rotated position; the inverse is the
// transposed rotation and that position negated. The result is used even when the math engine
// reports failure.
Transform InvertTransform(const Transform& csys)
{
    Vector rotatedPosition;
    AcquireThornMathEngine()->TransposeTransform(rotatedPosition, csys.rotation, csys.translation);
    Transform inverse;
    Transpose9(&inverse.rotation, &csys.rotation);
    inverse.translation = -rotatedPosition;
    return inverse;
}

// Calls the math engine directly; no wrapper guard runs first.
Genresult SceneMathTransform(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source)
{
    Transform transformInput;
    Vector sourceInput;
    Vector result;
    transformInput = *xform;
    sourceInput = *source;
    const Genresult status = math->TransformXform(result, transformInput, sourceInput);
    *out = result;
    return status;
}

Genresult SceneMathMulMatrix(CI3DMathEngine* math, Matrix* out, const Matrix* a, const Matrix* b)
{
    Matrix leftInput;
    Matrix rightInput;
    Matrix result;
    leftInput = *a;
    rightInput = *b;
    const Genresult status = math->MulMatrix(result, leftInput, rightInput);
    *out = result;
    return status;
}

void SpatialMatrixToQuaternion(CI3DMathEngine* math, Quaternion& destination, const void* source)
{
    Matrix matrixInput;
    std::memcpy(&matrixInput, source, sizeof(matrixInput));
    math->MatrixToQuaternion(destination, matrixInput);
}
