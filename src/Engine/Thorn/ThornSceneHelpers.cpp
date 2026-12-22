// The helper functions of the Thorn scene code that the event, entity and scene files share:
// csys inversion and the 3x3 transpose.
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
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>
#include "ThornSceneInternal.h"
#include "X86Math/X86Math.h"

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

Transform InvertTransform(const Transform& csys)
{
    Vector const rotatedPosition = InverseRotateVector(csys.rotation, csys.translation);
    Transform inverse;
    Transpose9(&inverse.rotation, &csys.rotation);
    inverse.translation = -rotatedPosition;
    return inverse;
}
