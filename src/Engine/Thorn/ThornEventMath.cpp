// The math helpers of the Thorn event playback: axis frames, csys products, quaternion and
// matrix conversions, and the lerps of the light, fog, audio, spatial and attach animations.
//
// Declared in ThornSceneInternal.h.
//
// Retail: Thorn.dll, the helper functions of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "ThornSceneInternal.h"
#include "Decomp/BitCast.h"

#include <cstring>

// Helpers local to this file.
namespace
{
    // Z/Y/X differences; every input is read before the first store.
    // Retail: 0x06f2ecc0
    void Cross3(Vector* result, const Vector* a, const Vector* b)
    {
        const float x = a->y * b->z - a->z * b->y;
        const float y = a->z * b->x - b->z * a->x;
        const float z = a->x * b->y - a->y * b->x;
        *result = {x, y, z};
    }

    // (X*X + Y*Y) + Z*Z, then extended reciprocal.
    // Retail: 0x06f2ec80
    void Normalize3(Vector* v)
    {
        const float one = 1.0f;
        __asm
        {
            mov ecx, v
            fld dword ptr [ecx]Vector.z
            fld dword ptr [ecx]Vector.y
            fld dword ptr [ecx]Vector.x
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr dword ptr one
            mov eax, v
            fld st(0)
            fmul dword ptr [eax]Vector.x
            fstp dword ptr [eax]Vector.x
            fld st(0)
            fmul dword ptr [eax]Vector.y
            fstp dword ptr [eax]Vector.y
            fmul dword ptr [eax]Vector.z
            fstp dword ptr [eax]Vector.z
        }
    }

    void WriteColumn(Matrix* m9, int col, const Vector* v)
    {
        // Raw word reads and stores, interleaved. Floating loads would quiet signalling NaNs in
        // the Debug build.
        for (int index = 0; index != 3; ++index)
        {
            unsigned int word;
            std::memcpy(&word, &v->x + index, sizeof(word));
            std::memcpy(&m9->e[index][col], &word, sizeof(word));
        }
    }

    // Column getter with plain assignments (docs/deviations.md, "Float copies through the x87
    // stack are plain assignments"). V is never part of M9.
    void ReadColumn(const Matrix* m9, int col, Vector* v)
    {
        *v = {m9->e[0][col], m9->e[1][col], m9->e[2][col]};
    }

    Genresult SceneQuatToMatrix(CI3DMathEngine* math, Matrix* out, const Quaternion& source)
    {
        Quaternion quaternionInput;
        Matrix matrixResult;
        quaternionInput = source;
        const Genresult status = math->QuaternionToMatrix(matrixResult, quaternionInput);
        *out = matrixResult;
        return status;
    }

    // Takes an already prepared inverse; builds none and checks
    // no pointers.
    // Retail: 0x06f44ce0
    void MulTransformByPreparedInverse(const Transform* inverse, Transform* destination, const Transform* source)
    {
        CI3DMathEngine* math = AcquireSceneEventMathEngine();
        Transform result;
        SceneMathMulTransform(math, &result, inverse, source);
        *destination = result;
    }

    // Each inlined axis normalization multiplies by the still-extended
    // reciprocal and pops it last.
    void NormalizeAxis3(Vector* v)
    {
        const float one = 1.0f;
        __asm
        {
            mov ecx, v
            fld dword ptr [ecx]Vector.z
            fld dword ptr [ecx]Vector.y
            fld dword ptr [ecx]Vector.x
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            fdivr dword ptr one
            mov eax, v
            fld dword ptr [eax]Vector.x
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.x
            fld dword ptr [eax]Vector.y
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.y
            fld dword ptr [eax]Vector.z
            fmul st(0), st(1)
            fstp dword ptr [eax]Vector.z
            fstp st(0)
        }
    }

    // Part of BuildAxisFrame: Up cross Front, Z/Y/X float stores.
    // The initial basis differs only in the operand order of the final product.
    void CrossAxisSide3(Vector* result, const Vector* up, const Vector* front, bool initial)
    {
        const float* lastLeft = initial ? &front->y : &up->z;
        const float* lastRight = initial ? &up->z : &front->y;
        result->z = front->y * up->x - up->y * front->x;
        result->y = up->z * front->x - front->z * up->x;
        result->x = front->z * up->y - *lastLeft * *lastRight;
    }

    // Part of BuildAxisFrame: Dir cross Side, Z/Y/X float stores.
    void CrossAxisUp3(Vector* result, const Vector* dir, const Vector* side)
    {
        result->z = side->y * dir->x - dir->y * side->x;
        result->y = dir->z * side->x - side->z * dir->x;
        result->x = side->z * dir->y - side->y * dir->z;
    }

    bool AxisDotNotGreater(const Vector* up, const Vector* dir)
    {
        // The threshold is the double 0.99. |dot| > 0.99 is two comparisons of the unrounded sum;
        // not-greater includes unordered.
        const double threshold = 0.99;
        return !(up->z * dir->z + up->y * dir->y + up->x * dir->x > threshold ||
                 up->z * dir->z + up->y * dir->y + up->x * dir->x < -threshold);
    }

    // Input-first signalling compare against 1.0: less and unordered skip.
    bool IsLightInterpolationComplete(const float* u)
    {
        return *u >= 1.0f;
    }

    // X's product and Z's difference are rounded to float; Y stays unrounded to its sum.
    void InterpolateLightDirection(Vector* out, const Vector* from, const Vector* to, const float* u)
    {
        const float deltaX = (to->x - from->x) * *u;
        const float differenceZ = to->z - from->z;
        out->x = deltaX + from->x;
        out->y = (to->y - from->y) * *u + from->y;
        out->z = differenceZ * *u + from->z;
    }
} // namespace

Genresult SceneMathMulTransform(CI3DMathEngine* math, Transform* out, const Transform* a, const Transform* b)
{
    Transform leftInput;
    Transform rightInput;
    Transform result;
    leftInput = *a;
    rightInput = *b;
    const Genresult status = math->MulTransform(result, leftInput, rightInput);
    *out = result;
    return status;
}

Genresult SceneMathRotate(CI3DMathEngine* math, Vector* out, const Transform* xform, const Vector* source)
{
    Transform transformInput;
    Vector sourceInput;
    Vector result;
    transformInput = *xform;
    sourceInput = *source;
    const Genresult status = math->Rotate(result, transformInput, sourceInput);
    *out = result;
    return status;
}

// Inverts through InvertParentCsys (csys math cache), then applies the inverse with
// MulTransformByPreparedInverse (event math cache).
void MulXformByInverseCsys(const ThornCsys* csys, Transform* xform12)
{
    Transform inverse;
    InvertParentCsys(&inverse, csys);
    MulTransformByPreparedInverse(&inverse, xform12, xform12);
}

// Csys math cache, Z/Y/X negate, raw transpose (integer moves), then the event math cache.
void TransformFloorHardpoint(const ThornCsys* parent, Transform* hardpoint)
{
    Vector negativePosition;
    TransposeTransformCsysPos(&negativePosition, parent);
    NegateInverseOrientationWords(&negativePosition);
    Matrix transposed;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            BitCopy(transposed.e[row][column], parent->rotation.e[column][row]);
    }
    Transform inverse;
    PackCsysWords(&inverse, &transposed, &negativePosition);
    MulTransformByPreparedInverse(&inverse, hardpoint, hardpoint);
}

// Look-at frame from direction + Lua up/front axis IDs (0..5).
// Retail: 0x06f2e440
void BuildAxisFrame(Matrix* out9, const Vector* direction, unsigned frontAxis, unsigned upAxis,
                    const unsigned int* sceneFrontAxis, const unsigned int* sceneUpAxis)
{
    static const Vector AXIS_TABLE[6] = {
        {1.0f, 0.0f, 0.0f},  {0.0f, 1.0f, 0.0f},  {0.0f, 0.0f, 1.0f},
        {-1.0f, 0.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}};

    int upIdx = THORN_AXIS_Y;
    int frontIdx = THORN_AXIS_Z;
    // A null or sentinel (6) scene up axis skips BOTH scene selections.
    if (sceneUpAxis != nullptr && *sceneUpAxis != THORN_AXIS_UNSET)
    {
        upIdx = (int)(*sceneUpAxis);
        if (sceneFrontAxis != nullptr && *sceneFrontAxis != THORN_AXIS_UNSET)
            frontIdx = (int)(*sceneFrontAxis);
    }

    Vector tableFront;
    Copy3(&tableFront, &AXIS_TABLE[frontIdx]);
    Vector tableUp;
    Copy3(&tableUp, &AXIS_TABLE[upIdx]);
    Vector tableSide;
    CrossAxisSide3(&tableSide, &tableUp, &tableFront, true);

    Vector dir;
    Copy3(&dir, direction);
    NormalizeAxis3(&dir);

    Vector upVec;
    Copy3(&upVec, &tableUp);

    if (frontAxis > 2)
        NegateVector3(&dir, &dir);
    if (upAxis > 2)
        NegateVector3(&upVec, &upVec);

    Vector orthoUp;
    Vector side;
    if (AxisDotNotGreater(&upVec, &dir))
    {
        CrossAxisSide3(&side, &upVec, &dir, false);
        NormalizeAxis3(&side);
        CrossAxisUp3(&orthoUp, &dir, &side);
        NormalizeAxis3(&orthoUp);
    }
    else
    {
        // Near-parallel: build the final up directly from Dir x TableSide.
        CrossAxisUp3(&orthoUp, &dir, &tableSide);
        NormalizeAxis3(&orthoUp);
        CrossAxisSide3(&side, &orthoUp, &dir, false);
        NormalizeAxis3(&side);
    }

    bool col0 = false;
    bool col1 = false;
    bool col2 = false;
    bool upColumn0 = false;
    switch (frontAxis)
    {
    case THORN_AXIS_X:
    case THORN_AXIS_NEG_X:
        WriteColumn(out9, 0, &dir);
        col0 = true;
        break;
    case THORN_AXIS_Y:
    case THORN_AXIS_NEG_Y:
        WriteColumn(out9, 1, &dir);
        col1 = true;
        break;
    case THORN_AXIS_Z:
    case THORN_AXIS_NEG_Z:
        WriteColumn(out9, 2, &dir);
        col2 = true;
        break;
    }
    switch (upAxis)
    {
    case THORN_AXIS_X:
    case THORN_AXIS_NEG_X:
        WriteColumn(out9, 0, &orthoUp);
        upColumn0 = true;
        break;
    case THORN_AXIS_Y:
    case THORN_AXIS_NEG_Y:
        WriteColumn(out9, 1, &orthoUp);
        col1 = true;
        break;
    case THORN_AXIS_Z:
    case THORN_AXIS_NEG_Z:
        WriteColumn(out9, 2, &orthoUp);
        col2 = true;
        break;
    }

    // Up in column 0 skips the missing-X handling.
    if (!upColumn0 && !col0)
    {
        Vector colY;
        Vector colZ;
        Vector colX;
        // Z is read before the Y getter.
        colZ = {out9->e[0][2], out9->e[1][2], out9->e[2][2]};
        ReadColumn(out9, 1, &colY);
        Cross3(&colX, &colY, &colZ);
        Normalize3(&colX);
        WriteColumn(out9, 0, &colX);
        return;
    }
    if (col1)
    {
        if (col2)
            return;

        Vector colX;
        Vector colY;
        Vector colZ;
        ReadColumn(out9, 1, &colY);
        ReadColumn(out9, 0, &colX);
        Cross3(&colZ, &colX, &colY);
        Normalize3(&colZ);
        WriteColumn(out9, 2, &colZ);
        return;
    }
    Vector colX;
    Vector colZ;
    Vector colY;
    ReadColumn(out9, 0, &colX);
    ReadColumn(out9, 2, &colZ);
    Cross3(&colY, &colZ, &colX);
    Normalize3(&colY);
    WriteColumn(out9, 1, &colY);
}

// AUDIO tick: expects the caller's progress on the x87 stack at entry. Plain C++ would
// reorder the add, store and pop.
void AudioLerpFloat(const float* from, const float* to, float* output)
{
    __asm
    {
        mov eax, from
        fld dword ptr [eax]
        mov eax, to
        fld dword ptr [eax]
        fsub st(0), st(1)
        fmul st(0), st(2)
        fadd st(0), st(1)
        mov eax, output
        fstp dword ptr [eax]
        fstp st(0)
    }
}

// AUDIO tick: the wrapped 32-bit difference times the progress, plus From (added signed).
// Progress is on ST(0) at entry.
#pragma warning(push)
#pragma warning(disable: 4716) // The x86 double result is left in ST(0).
__declspec(noinline) double ComputeAudioLerpInteger(int from, int to)
{
    // The difference is signed, so a downward animation interpolates. The original takes it
    // unsigned.
    const int difference = (int)((unsigned int)to - (unsigned int)from);
    __asm
    {
        fild dword ptr difference
        fmul st(0), st(1)
        fiadd dword ptr from
    }
}
#pragma warning(pop)

// FOG, LIGHT and REVERB ticks: (To - From) * U + From, rounded once to float.
void FogLerpFloat(const float* from, const float* to, const float* u, float* resultValue)
{
    *resultValue = (*to - *from) * *u + *from;
}

// FOG and LIGHT ticks: the int32 wrapped difference times U plus From, truncated to 64 bits;
// the low 32 bits are kept.
int FogLerpInteger(int from, int to, const float* u)
{
    const int difference = (int)((unsigned int)to - (unsigned int)from);
    return (int)(unsigned int)(
        (__int64)(difference * (double)(*u) + from));
}

void CopyLightProps(ThornLightProps* dst, const ThornLightProps* src)
{
    if (dst == nullptr || src == nullptr)
        return;
    *dst = *src;
}

// The LIGHT tick's mask loop. Out starts as the live primary; Target is the
// target (or the live secondary).
void EvalLightProps(ThornLightProps* out, const ThornLightProps* capture,
                    const ThornLightProps* target, const volatile int* maskOwner, const float* u)
{
    int mask = *maskOwner;
    if ((mask & THORN_LIGHT_BIT_RANGE) != 0)
        FogLerpFloat(&capture->D3d.Range, &target->D3d.Range, u, &out->D3d.Range);
    if ((mask & THORN_LIGHT_BIT_CUTOFF) != 0)
        FogLerpFloat(&capture->D3d.Phi, &target->D3d.Phi, u, &out->D3d.Phi);
    if ((mask & THORN_LIGHT_BIT_TYPE) != 0 && IsLightInterpolationComplete(u))
        out->D3d.Type = target->D3d.Type;
    if ((mask & THORN_LIGHT_BIT_THETA) != 0)
        FogLerpFloat(&capture->D3d.Theta, &target->D3d.Theta, u, &out->D3d.Theta);
    if ((mask & THORN_LIGHT_BIT_SPECULAR) != 0)
    {
        for (int index = 0; index < 3; ++index)
            FogLerpFloat(capture->D3d.Specular + index, target->D3d.Specular + index, u, out->D3d.Specular + index);
    }
    if ((mask & THORN_LIGHT_BIT_AMBIENT) != 0)
    {
        for (int index = 0; index < 3; ++index)
            FogLerpFloat(capture->D3d.Ambient + index, target->D3d.Ambient + index, u, out->D3d.Ambient + index);
    }
    if ((mask & THORN_LIGHT_BIT_DIFFUSE) != 0)
    {
        for (int index = 0; index < 3; ++index)
            FogLerpFloat(capture->D3d.Diffuse + index, target->D3d.Diffuse + index, u, out->D3d.Diffuse + index);
    }
    if ((mask & THORN_LIGHT_BIT_ATTEN) != 0)
    {
        for (int index = 0; index < 3; ++index)
            FogLerpFloat(capture->D3d.Attenuation + index, target->D3d.Attenuation + index, u, out->D3d.Attenuation + index);
    }
    if ((mask & THORN_LIGHT_BIT_COLOR) != 0)
    {
        out->Color[0] = FogLerpInteger(capture->Color[0], target->Color[0], u);
        out->Color[1] = FogLerpInteger(capture->Color[1], target->Color[1], u);
        out->Color[2] = FogLerpInteger(capture->Color[2], target->Color[2], u);
    }
    mask = *maskOwner; // Reread after the color conversions.
    if ((mask & THORN_LIGHT_BIT_INFINITE) != 0 && IsLightInterpolationComplete(u))
        out->Infinite = target->Infinite;
    if ((mask & THORN_LIGHT_BIT_DIRECTION) != 0)
        InterpolateLightDirection(&out->Direction, &capture->Direction, &target->Direction, u);
    if ((mask & THORN_LIGHT_BIT_ON) != 0 && IsLightInterpolationComplete(u))
        out->On = target->On;
}

// The QuaternionToMatrix result is not tested and there is no identity
// fallback.
void Quat4ToMat9(Matrix* out9, const Quaternion* src4)
{
    Quaternion quat = *src4;
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    SceneQuatToMatrix(math, out9, quat);
}

void SlerpQuat4(Quaternion* out4, const Quaternion& from4, const Quaternion& to4, const float* u)
{
    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Quaternion fromQuat;
    Quaternion toQuat;
    Quaternion resultQuat;
    // Inputs are read after the math cache is acquired; U stays a pointer.
    fromQuat = from4;
    toQuat = to4;
    // QuatSlerp with the weight passed as raw bits.
    I3DMathEngineQuatSlerpRaw(math, resultQuat, fromQuat, toQuat, u);
    *out4 = resultQuat;
}

// Each component: (To - From) * Scale + From, rounded once to float.
void LerpSpatialPosition(Vector* resultPosition, const Vector* from, const Vector* to, const float* scale)
{
    resultPosition->x = (to->x - from->x) * *scale + from->x;
    resultPosition->y = (to->y - from->y) * *scale + from->y;
    resultPosition->z = (to->z - from->z) * *scale + from->z;
}

// The delta is stored as float; the new total adds the old one to the unrounded delta.
void AccumulateAxisDelta(const float* animT, const float* angle, float* applied, float* delta)
{
    *delta = *animT * *angle - *applied;
    *applied = (*animT * *angle - *applied) + *applied;
}

// The cosine is stored to float, the sine stays on x87 through all three columns, and
// the radian product has no intermediate float store.
// THORN_AXIS_X and THORN_AXIS_NEG_X rotate about X, the _Y and _Z pairs about Y and Z;
// any other value keeps the identity without trig.
void ApplyAxisRotFpu(Matrix* orient9, const Quaternion& baseQuat4, int axisID, const float* deltaDeg)
{
    const unsigned int piOver180Bits = 0x3c8efa35;
    const unsigned int kind = (unsigned int)axisID;
    Matrix rot;
    InitializeEventFrameWords(&rot);
    if (kind <= 5)
    {
        float cosValue;
        __asm
        {
            mov eax, deltaDeg
            fld dword ptr [eax]
            fmul dword ptr piOver180Bits
            fld st(0)
            fcos
            fstp dword ptr cosValue
            fsin
            mov edx, kind
            cmp edx, 0
            je AxisXColumns
            cmp edx, 3
            je AxisXColumns
            cmp edx, 1
            je AxisYColumns
            cmp edx, 4
            je AxisYColumns
            lea eax, rot
            add eax, 12
            mov ecx, 3
        AxisZLoop:
            fld dword ptr [eax-12]
            add eax, 4
            dec ecx
            fld dword ptr cosValue
            fmul st(0), st(1)
            fld st(2)
            fmul dword ptr [eax-4]
            fsubp st(1), st(0)
            fstp dword ptr [eax-16]
            fld dword ptr cosValue
            fmul dword ptr [eax-4]
            fxch st(1)
            fmul st(0), st(2)
            faddp st(1), st(0)
            fstp dword ptr [eax-4]
            jnz AxisZLoop
            jmp AxisColumnsDone
        AxisXColumns:
            lea eax, rot
            add eax, 24
            mov ecx, 3
        AxisXLoop:
            fld dword ptr [eax-12]
            add eax, 4
            dec ecx
            fld dword ptr cosValue
            fmul st(0), st(1)
            fld st(2)
            fmul dword ptr [eax-4]
            fsubp st(1), st(0)
            fstp dword ptr [eax-16]
            fmul st(0), st(1)
            fld dword ptr cosValue
            fmul dword ptr [eax-4]
            faddp st(1), st(0)
            fstp dword ptr [eax-4]
            jnz AxisXLoop
            jmp AxisColumnsDone
        AxisYColumns:
            lea eax, rot
            add eax, 24
            mov ecx, 3
        AxisYLoop:
            fld dword ptr [eax-24]
            add eax, 4
            dec ecx
            fld st(1)
            fmul dword ptr [eax-4]
            fld st(1)
            fmul dword ptr cosValue
            faddp st(1), st(0)
            fstp dword ptr [eax-28]
            fld dword ptr cosValue
            fmul dword ptr [eax-4]
            fxch st(1)
            fmul st(0), st(2)
            fsubp st(1), st(0)
            fstp dword ptr [eax-4]
            jnz AxisYLoop
        AxisColumnsDone:
            fstp st(0)
        }
    }

    CI3DMathEngine* math = AcquireSceneEventMathEngine();
    Quaternion baseQuaternion;
    Matrix baseMatrix;
    baseQuaternion = baseQuat4;
    math->QuaternionToMatrix(baseMatrix, baseQuaternion);
    Matrix base9 = baseMatrix;
    math = AcquireSceneEventMathEngine();
    Matrix resultMatrix;
    if (kind <= 2)
        SceneMathMulMatrix(math, &resultMatrix, &rot, &base9);
    else
        SceneMathMulMatrix(math, &resultMatrix, &base9, &rot);
    // Copied before the primary orientation callback.
    *orient9 = resultMatrix;
}

// reverseStores stores Z/Y/X (the position), else X/Y/Z (the target). The child word is the
// first x87 operand.
void AddAttachOffset(Vector* result, const Vector* childPosition, const Vector* offsetVector, bool reverseStores)
{
    if (reverseStores)
    {
        result->z = childPosition->z + offsetVector->z;
        result->y = childPosition->y + offsetVector->y;
        result->x = childPosition->x + offsetVector->x;
    }
    else
    {
        result->x = childPosition->x + offsetVector->x;
        result->y = childPosition->y + offsetVector->y;
        result->z = childPosition->z + offsetVector->z;
    }
}

// Squared-length test with the Y/Z differences unrounded. Zero exits; nonzero or unordered goes
// on to the look-at helper. The relational compare signals on NaN.
bool BuildAttachLookDirection(Vector* directionOut, const Vector* target, const Vector* origin)
{
    directionOut->x = target->x - origin->x;
    directionOut->y = target->y - origin->y;
    directionOut->z = target->z - origin->z;
    return !(directionOut->x * directionOut->x + (target->y - origin->y) * (target->y - origin->y) +
             (target->z - origin->z) * (target->z - origin->z) <= 0.0f);
}

// Identity written with raw integer moves, even with a pending x87 trap.
void InitializeEventFrameWords(Matrix* frame)
{
    static const unsigned int words[9] = {
        0x3f800000u, 0u, 0u, 0u, 0x3f800000u, 0u, 0u, 0u, 0x3f800000u};
    std::memcpy(frame, words, sizeof(words));
}
