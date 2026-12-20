// The helper functions of the Thorn scene code that the event, entity and scene files share:
// the math engine caches, csys inversion and transforms, and pose copies.
//
// Declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "Decomp/BitCast.h"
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

CI3DMathEngine* g_SceneEventMathEngine = nullptr; // Retained, never released.
CI3DMathEngine* g_SceneCsysMathEngine = nullptr; // Retained, never released.


CI3DMathEngine* AcquireSceneCsysMathEngine()
{
    return MathEngineCached(g_SceneCsysMathEngine);
}

CI3DMathEngine* AcquireSceneEventMathEngine()
{
    return MathEngineCached(g_SceneEventMathEngine);
}

// Raw word-by-word pose copy. Forward reads and stores keep overlapping outputs right and avoid
// x87 conversion.
void CopyPoseWordsForward(float* dst, const float* src, int count)
{
    for (int index = 0; index < count; ++index)
    {
        unsigned int word;
        std::memcpy(&word, src + index, sizeof(word));
        std::memcpy(dst + index, &word, sizeof(word));
    }
}

void CopyPoseWordsForward(Vector* dst, const Vector* src)
{
    CopyPoseWordsForward(&dst->x, &src->x, 3);
}

void CopyPoseWordsForward(Matrix* dst, const Matrix* src)
{
    CopyPoseWordsForward(&dst->e[0][0], &src->e[0][0], 9);
}

void Copy3(float* dst, const float* src)
{
    dst[0] = src[0];
    dst[1] = src[1];
    dst[2] = src[2];
}

void Copy3(Vector* dst, const Vector* src)
{
    *dst = *src;
}

void Copy9(float* dst, const float* src)
{
    for (int index = 0; index < 9; ++index)
        dst[index] = src[index];
}

void Copy9(Matrix* dst, const Matrix* src)
{
    Copy9(&dst->e[0][0], &src->e[0][0]);
}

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

// The math engine's TransposeTransform of the csys position by the csys rotation.
// Retail: 0x06f3b9a0
void TransposeTransformCsysPos(Vector* out3, const ThornCsys* csys)
{
    CI3DMathEngine* math = AcquireSceneCsysMathEngine();
    // Snapshot the live input only after the math engine is acquired.
    Matrix orientation;
    Vector position;
    Vector result;
    orientation = csys->rotation;
    position = csys->translation;
    math->TransposeTransform(result, orientation, position);
    *out3 = result;
}

// Nine then three forward DWORD copies. Reading each word
// just before its store keeps overlapping buffers right.
// Retail: 0x06f3b970
void PackCsysWords(void* destination, const void* orientation, const void* position)
{
    unsigned char* output = static_cast<unsigned char*>(destination);
    const unsigned char* input = static_cast<const unsigned char*>(orientation);
    for (int index = 0; index < 9; ++index)
    {
        unsigned int word;
        std::memcpy(&word, input + index * 4, sizeof(word));
        std::memcpy(output + index * 4, &word, sizeof(word));
    }
    input = static_cast<const unsigned char*>(position);
    for (int index = 0; index < 3; ++index)
    {
        unsigned int word;
        std::memcpy(&word, input + index * 4, sizeof(word));
        std::memcpy(output + 36 + index * 4, &word, sizeof(word));
    }
}

// Inverse of the parent csys: TransposeTransformCsysPos, NegateVector3 and Transpose9, packed
// into one Transform.
void InvertParentCsys(Transform* out12, const ThornCsys* csys)
{
    Vector tmp;
    TransposeTransformCsysPos(&tmp, csys);
    Vector neg;
    NegateVector3(&neg, &tmp);
    Matrix transposed;
    Transpose9(&transposed, &csys->rotation);
    PackCsysWords(out12, &transposed, &neg);
}

// The negation in GetRelativePosition's inline inverse: each component is stored before the
// next.
void NegateInversePositionWords(Vector* words)
{
    words->x = -words->x;
    words->y = -words->y;
    words->z = -words->z;
}

// The negation in GetRelativeOrientation's inline inverse runs Z, Y, X.
void NegateInverseOrientationWords(Vector* words)
{
    words->z = -words->z;
    words->y = -words->y;
    words->x = -words->x;
}

// The inline inverse of the entity and event code. It uses its own cached math engine, separate
// from TransposeTransformCsysPos's. The math engine's output is used even when its Genresult
// reports failure.
void InvertEventParentCsys(Transform* out12, const ThornCsys* csys,
                           EventInverseNegateOrder negateOrder)
{
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Matrix orientationInput;
    Vector positionInput;
    Vector transformedPosition;
    orientationInput = csys->rotation;
    positionInput = csys->translation;
    math->TransposeTransform(transformedPosition, orientationInput, positionInput);
    Vector tmp = transformedPosition;
    Vector neg;
    if (negateOrder == EventInverseNegateOrder::SHARED)
        NegateVector3(&neg, &tmp);
    else
    {
        neg = tmp;
        if (negateOrder == EventInverseNegateOrder::POSITION)
            NegateInversePositionWords(&neg);
        else
            NegateInverseOrientationWords(&neg);
    }
    // Raw word transpose, as in the inline inverse of GetRelativePosition and
    // GetRelativeOrientation.
    Matrix transposed;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            BitCopy(transposed.e[row][column], csys->rotation.e[column][row]);
    }
    PackCsysWords(out12, &transposed, &neg);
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
