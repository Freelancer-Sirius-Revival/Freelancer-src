// thorn_t2.exe: the Thorn helper comparison test (T2). It compiles the original forms of Thorn's
// numeric helpers (inline x87 assembly, naked functions, staged stores; copied below in the
// namespace old_forms, as they were in src before the plain C++ forms) next to the plain C++
// forms of src/Engine/Thorn/ThornMath.h and the call sites that replaced them (the sample
// fraction, the QuatSlerp weight through a stand-in math engine), runs both on the same inputs
// and compares the result bits:
//   - edge inputs (0, -0, 1 and its neighbours, large, small, subnormal, infinity, NaN), each in
//     every input position, the rest random;
//   - seeded random inputs (typical ranges, any bit pattern, any exponent);
//   - with --stock <file>, the keys of the stock curves and the points and orientations of the
//     stock paths (the runner writes the file from the numeric test's log).
// Each check runs in the game's floating-point state (24-bit precision, round to nearest,
// exceptions masked; pc24) and, for information, with 53-bit precision (pc53).
//
// A difference is counted as "nan" when both results are NaN (another payload or sign), as
// "tiny" when an input is subnormal or below 2^-60 in magnitude or a result is subnormal, as
// "range" when the original kept an 80-bit result beyond the float range that the new form
// rounds to infinity, and as "other" otherwise. The program exits with 1 when a pc24 check has
// an "other" difference.
//
// Usage: thorn_t2.exe [--cases <n>] [--only <check name start>] [--stock <file>]
//                     [--exhaustive] [--out <log>]
// --exhaustive also compares the quaternion log and exp over every float input that decides
// their sine (several minutes on all cores).

#define NOMINMAX
#include "Math/Math3D.h"
#include "ThornMath.h"
#include "X86Math/X86Math.h"

#include <float.h>
#include <limits.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#pragma warning(disable: 4100) // unreferenced parameters of the original forms
#pragma warning(disable: 4189) // locals of the original forms that only the assembly reads
#pragma warning(disable: 4740) // flow in or out of inline asm code suppresses optimization

// ------------------------------------------------------------------------------------------
// The original forms
// ------------------------------------------------------------------------------------------

namespace old_forms
{
    // The 80-bit x87 result of a curve evaluation.
    struct ExtendedProgress
    {
        unsigned char Bytes[10];
    };

    // ---- SplineMath.h ----

    inline void Scale(float* dst, const float* src, float factor)
    {
        dst[0] = factor * src[0];
        dst[1] = factor * src[1];
        dst[2] = factor * src[2];
    }

    inline void Add(float* dst, const float* a, const float* b)
    {
        dst[0] = a[0] + b[0];
        dst[1] = a[1] + b[1];
        dst[2] = a[2] + b[2];
    }

    inline void SubtractVector(float* dst, const float* a, const float* b)
    {
        dst[0] = a[0] - b[0];
        dst[1] = a[1] - b[1];
        dst[2] = a[2] - b[2];
    }

    inline void DoubleStored(float* dst, const float* src)
    {
        dst[2] = src[2] + src[2];
        dst[1] = src[1] + src[1];
        dst[0] = src[0] + src[0];
    }

    inline void Subtract(float* dst, const float* a, const float* b)
    {
        dst[2] = a[2] - b[2];
        dst[1] = a[1] - b[1];
        dst[0] = a[0] - b[0];
    }

    inline void AddStored(float* dst, const float* a, const float* b)
    {
        dst[2] = a[2] + b[2];
        dst[1] = a[1] + b[1];
        dst[0] = a[0] + b[0];
    }

    inline void Negate(float* dst, const float* src)
    {
        dst[0] = -src[0];
        dst[1] = -src[1];
        dst[2] = -src[2];
    }

    inline void ScaleStored(float* dst, const float* src, float factor)
    {
        dst[2] = src[2] * factor;
        dst[1] = src[1] * factor;
        dst[0] = src[0] * factor;
    }

    inline void NegateStored(float* dst, const float* src)
    {
        dst[2] = -src[2];
        dst[1] = -src[1];
        dst[0] = -src[0];
    }

    inline void CatmullRom3D(const float* p0, const float* p1, const float* p2,
                             const float* p3, float u, float* resultVector)
    {
        const float u2 = u * u;
        const float u3 = u * u * u;
        float twiceP1[3], minusP0[3], delta[3], linear[3];
        float fourP2[3], fiveP1[3], twiceP0[3], quadratic[3];
        float threeP2[3], threeP1[3], cubic[3], sum[3];
        Scale(twiceP1, p1, 2.0f);
        Negate(minusP0, p0);
        Add(delta, minusP0, p2);
        Scale(linear, delta, u);
        Scale(fourP2, p2, 4.0f);
        Scale(fiveP1, p1, 5.0f);
        DoubleStored(twiceP0, p0);
        SubtractVector(quadratic, twiceP0, fiveP1);
        Add(quadratic, quadratic, fourP2);
        Subtract(quadratic, quadratic, p3);
        ScaleStored(quadratic, quadratic, u2);
        ScaleStored(threeP2, p2, 3.0f);
        ScaleStored(threeP1, p1, 3.0f);
        NegateStored(minusP0, p0);
        AddStored(cubic, threeP1, minusP0);
        Subtract(cubic, cubic, threeP2);
        AddStored(cubic, cubic, p3);
        ScaleStored(cubic, cubic, u3);
        AddStored(sum, quadratic, cubic);
        AddStored(sum, linear, sum);
        const float half = 0.5f;
        const float roundedZ = twiceP1[2] + sum[2];
        resultVector[0] = (twiceP1[0] + sum[0]) * half;
        resultVector[1] = (twiceP1[1] + sum[1]) * half;
        resultVector[2] = roundedZ * half;
    }

    inline float SampleParameter(int index, float step)
    {
        const long long unsignedIndex = (unsigned int)index;
        return (float)((double)unsignedIndex * step);
    }

    inline void Lerp3D(const float* a, const float* b, float fraction, float* resultVector)
    {
        const float xProduct = (b[0] - a[0]) * fraction;
        const float zDifference = b[2] - a[2];
        resultVector[0] = a[0] + xProduct;
        resultVector[1] = a[1] + (b[1] - a[1]) * fraction;
        resultVector[2] = a[2] + zDifference * fraction;
    }

    inline void CatmullRomTangent3D(const float* p0, const float* p1, const float* p2,
                                    const float* p3, float u, float* resultVector)
    {
        float minusP0[3], delta[3], fourP2[3], fiveP1[3], twiceP0[3];
        float quadratic[3], threeP2[3], threeP1[3], cubic[3], sum[3];
        Negate(minusP0, p0);
        Add(delta, minusP0, p2);
        Scale(fourP2, p2, 4.0f);
        Scale(fiveP1, p1, 5.0f);
        DoubleStored(twiceP0, p0);
        SubtractVector(quadratic, twiceP0, fiveP1);
        Add(quadratic, quadratic, fourP2);
        Subtract(quadratic, quadratic, p3);
        quadratic[2] = quadratic[2] * (u + u);
        quadratic[1] = quadratic[1] * (u + u);
        quadratic[0] = quadratic[0] * (u + u);
        ScaleStored(threeP2, p2, 3.0f);
        ScaleStored(threeP1, p1, 3.0f);
        NegateStored(minusP0, p0);
        AddStored(cubic, threeP1, minusP0);
        Subtract(cubic, cubic, threeP2);
        AddStored(cubic, cubic, p3);
        const float three = 3.0f;
        cubic[2] = cubic[2] * (u * u * three);
        cubic[1] = cubic[1] * (u * u * three);
        cubic[0] = cubic[0] * (u * u * three);
        AddStored(sum, quadratic, cubic);
        AddStored(sum, delta, sum);
        const float half = 0.5f;
        const float one = 1.0f;
        resultVector[0] = sum[0] * half;
        resultVector[1] = sum[1] * half;
        resultVector[2] = sum[2] * half;
        __asm
        {
            mov eax, resultVector
            fld dword ptr [eax + 8]
            fld dword ptr [eax + 4]
            fld dword ptr [eax]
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
            fdivr one
            fld st(0)
            fmul dword ptr [eax]
            fstp dword ptr [eax]
            fld st(0)
            fmul dword ptr [eax + 4]
            fstp dword ptr [eax + 4]
            fmul dword ptr [eax + 8]
            fstp dword ptr [eax + 8]
        }
    }

    // ---- ThornEventMath.cpp: the normalizations ----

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

    // ---- SplinePath.cpp: one arc-length sample ----

    void AccumulateSegmentSample(Vector& prev, const Vector& cur, const float& globalOffset,
                                 float& segmentLength, float& sampleTime)
    {
        __asm
        {
            mov edx, cur
            mov ecx, prev
            fld dword ptr [edx]Vector.x
            fsub dword ptr [ecx]Vector.x
            mov eax, dword ptr [edx]Vector.x
            fld dword ptr [edx]Vector.y
            mov ebx, dword ptr [edx]Vector.z
            fsub dword ptr [ecx]Vector.y
            mov edi, dword ptr [edx]Vector.y
            fld dword ptr [edx]Vector.z
            mov dword ptr [ecx]Vector.x, eax
            fsub dword ptr [ecx]Vector.z
            fld st(0)
            mov dword ptr [ecx]Vector.z, ebx
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            mov dword ptr [ecx]Vector.y, edi
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            mov eax, segmentLength
            fadd dword ptr [eax]
            fst dword ptr [eax]
            mov eax, globalOffset
            fadd dword ptr [eax]
            mov edx, sampleTime
            fstp dword ptr [edx]
        }
    }

    // ---- ParamCurve.cpp: the curve kernels with an 80-bit result ----

    struct ParamKey
    {
        float t;
        float Value;
        float TangentIn;
        float TangentOut;
        int ID;
    };

    struct HermiteKnot
    {
        float Value;
        float t;
        float MIn;
        float MOut;
    };

    const float SCALAR_ONE = 1.0f;
    const float SCALAR_THREE = 3.0f;
    const float SCALAR_FOUR = 4.0f;
    const float SCALAR_FIVE = 5.0f;
    const double SCALAR_HALF = 0.5;

    __declspec(naked) void __cdecl CatmullRom1D(const float* p0, const float* p1,
                                               const float* p2, const float* p3, float u,
                                               ExtendedProgress* output)
    {
        __asm
        {
            fld dword ptr [esp + 14h]
            mov eax, dword ptr [esp + 4]
            test eax, eax
            fmul dword ptr [esp + 14h]
            fld dword ptr [esp + 14h]
            push esi
            mov esi, dword ptr [esp + 0ch]
            fmul st(0), st(1)
            jnz ScalarLeftPresent
            mov eax, esi
        ScalarLeftPresent:
            mov edx, dword ptr [esp + 14h]
            test edx, edx
            mov ecx, dword ptr [esp + 10h]
            jnz ScalarRightPresent
            mov edx, ecx
        ScalarRightPresent:
            fld dword ptr [eax]
            fadd st(0), st(0)
            fld dword ptr [esi]
            fmul SCALAR_FIVE
            fsubp st(1), st(0)
            fld dword ptr [ecx]
            fmul SCALAR_FOUR
            faddp st(1), st(0)
            fsub dword ptr [edx]
            fmulp st(2), st(0)
            fld dword ptr [esi]
            fmul SCALAR_THREE
            fsub dword ptr [eax]
            fld dword ptr [ecx]
            fmul SCALAR_THREE
            fsubp st(1), st(0)
            fadd dword ptr [edx]
            fmul st(0), st(1)
            faddp st(2), st(0)
            fld dword ptr [ecx]
            fsub dword ptr [eax]
            fmul dword ptr [esp + 18h]
            faddp st(2), st(0)
            fld dword ptr [esi]
            pop esi
            fadd st(0), st(0)
            faddp st(2), st(0)
            fxch st(1)
            fmul SCALAR_HALF
            fstp st(1)
            mov eax, dword ptr [esp + 18h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    __declspec(naked) void __cdecl ParamLerp(const ParamKey* left, const ParamKey* right,
                                            const float* t, ExtendedProgress* output)
    {
        __asm
        {
            mov eax, dword ptr [esp + 0ch]
            mov eax, dword ptr [eax]
            mov dword ptr [esp + 0ch], eax
            mov eax, dword ptr [esp + 4]
            mov ecx, dword ptr [esp + 8]
            fld dword ptr [eax]ParamKey.Value
            fld dword ptr [esp + 0ch]
            fsub dword ptr [eax]ParamKey.t
            fld dword ptr [ecx]ParamKey.t
            fsub dword ptr [eax]ParamKey.t
            fdivp st(1), st(0)
            fld dword ptr [ecx]ParamKey.Value
            fsub st(0), st(2)
            fmulp st(1), st(0)
            faddp st(1), st(0)
            mov eax, dword ptr [esp + 10h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    __declspec(naked) void __cdecl Hermite1D(const HermiteKnot& a, const HermiteKnot& b,
                                            const float* t, ExtendedProgress* output)
    {
        __asm
        {
            mov eax, dword ptr [esp + 0ch]
            mov eax, dword ptr [eax]
            mov dword ptr [esp + 0ch], eax
            mov ecx, dword ptr [esp + 4]
            fld dword ptr [ecx]HermiteKnot.t
            fcomp dword ptr [esp + 0ch]
            fnstsw ax
            test ah, 44h
            jp CompareRight
            fld dword ptr [ecx]HermiteKnot.Value
            jmp HermiteStoreOutput
        CompareRight:
            mov edx, dword ptr [esp + 8]
            fld dword ptr [edx]HermiteKnot.t
            fcomp dword ptr [esp + 0ch]
            fnstsw ax
            test ah, 44h
            jp NormalizeTime
            fld dword ptr [edx]HermiteKnot.Value
            jmp HermiteStoreOutput
        NormalizeTime:
            fld dword ptr [edx]HermiteKnot.t
            mov eax, dword ptr [ecx]HermiteKnot.MOut
            cmp eax, -1
            fsub dword ptr [ecx]HermiteKnot.t
            fld dword ptr [esp + 0ch]
            fsub dword ptr [ecx]HermiteKnot.t
            fdiv st(0), st(1)
            fstp dword ptr [esp + 0ch]
            jnz EvaluatePolynomial
            fstp st(0)
            fld dword ptr [ecx]HermiteKnot.Value
            jmp HermiteStoreOutput
        EvaluatePolynomial:
            fld dword ptr [esp + 0ch]
            fmul dword ptr [esp + 0ch]
            fld dword ptr [esp + 0ch]
            fmul st(0), st(1)
            fld st(0)
            fadd st(0), st(1)
            fld st(2)
            fmul SCALAR_THREE
            fld st(3)
            fadd st(0), st(0)
            fsubr st(0), st(3)
            fadd dword ptr [esp + 0ch]
            fmul dword ptr [ecx]HermiteKnot.MOut
            fmul st(0), st(5)
            fxch st(3)
            fsub st(0), st(4)
            fmul dword ptr [edx]HermiteKnot.MIn
            fmul st(0), st(5)
            faddp st(3), st(0)
            fld st(1)
            fsub st(0), st(1)
            fadd SCALAR_ONE
            fmul dword ptr [ecx]HermiteKnot.Value
            faddp st(3), st(0)
            fsub st(0), st(1)
            fmul dword ptr [edx]HermiteKnot.Value
            faddp st(2), st(0)
            fxch st(1)
            fstp st(3)
            fstp st(0)
            fstp st(0)
        HermiteStoreOutput:
            mov eax, dword ptr [esp + 10h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    // ---- SplineQuaternion.cpp: quaternion log and exp ----

    const float QUAT_SIN_EPS = 0.001f;

#pragma intrinsic(acos)
    __declspec(noinline) bool IsQuatLogAccepted(const float& w)
    {
        return std::fabs((double)w) < 1.0;
    }

    // roundScale: the three logs of EvalCrOrientation that round the scale to float.
    void QuatLog(Quaternion& dst, const Quaternion& q, bool roundScale)
    {
        if (!IsQuatLogAccepted(q.w))
        {
            dst.w = 0.0f;
            dst.x = q.x;
            dst.y = q.y;
            dst.z = q.z;
            return;
        }
        const double angle = std::acos((double)q.w);
        const float epsilon = QUAT_SIN_EPS;
        float scale;
        float x;
        float y;
        float z;
        bool fallback = false;
        __asm
        {
            fld angle
            fld st(0)
            fsin
            fcom epsilon
            fnstsw ax
            test ah, 1
            jnz LogCopyInput
            fxch st(1)
            fdiv st(0), st(1)
            cmp roundScale, 0
            je LogRetainedProducts
            fstp scale
            fstp st(0)
            jmp LogArithmeticDone
        LogRetainedProducts:
            fxch st(1)
            fstp st(0)
            mov edx, q
            fld st(0)
            fmul dword ptr [edx]Quaternion.x
            fstp x
            fld st(0)
            fmul dword ptr [edx]Quaternion.y
            fstp y
            fmul dword ptr [edx]Quaternion.z
            mov ecx, dst
            mov eax, x
            mov dword ptr [ecx]Quaternion.x, eax
            mov eax, y
            mov dword ptr [ecx]Quaternion.y, eax
            fstp z
            mov dword ptr [ecx]Quaternion.w, 0
            mov eax, z
            mov dword ptr [ecx]Quaternion.z, eax
            jmp LogArithmeticDone
        LogCopyInput:
            fstp st(0)
            fstp st(0)
            mov fallback, 1
        LogArithmeticDone:
        }
        if (fallback)
        {
            dst.w = 0.0f;
            dst.x = q.x;
            dst.y = q.y;
            dst.z = q.z;
            return;
        }
        if (roundScale)
        {
            dst.w = 0.0f;
            dst.x = scale * q.x;
            dst.y = scale * q.y;
            dst.z = scale * q.z;
        }
    }

    // The first squad control's exp: the sine of the unrounded norm, a float scale.
    void QuatFirstControlExp(Quaternion& dst, const Quaternion& q)
    {
        const float epsilon = QUAT_SIN_EPS;
        float norm;
        float scale;
        bool scaleVector = false;
        __asm
        {
            mov edx, q
            fld dword ptr [edx]Quaternion.x
            fmul dword ptr [edx]Quaternion.x
            fld dword ptr [edx]Quaternion.y
            fmul dword ptr [edx]Quaternion.y
            faddp st(1), st(0)
            fld dword ptr [edx]Quaternion.z
            fmul dword ptr [edx]Quaternion.z
            faddp st(1), st(0)
            fsqrt
            fst norm
            fsin
            fcom epsilon
            fnstsw ax
            test ah, 1
            jnz FirstExpCopyVector
            fdiv norm
            fstp scale
            mov scaleVector, 1
            jmp FirstExpVectorReady
        FirstExpCopyVector:
            fstp st(0)
        FirstExpVectorReady:
        }
        Quaternion result;
        if (scaleVector)
        {
            result.x = scale * q.x;
            result.y = scale * q.y;
            result.z = scale * q.z;
        }
        else
        {
            result.x = q.x;
            result.y = q.y;
            result.z = q.z;
        }
        __asm
        {
            fld norm
            fcos
            fstp result.w
        }
        dst = result;
    }

    // The standalone exp (keepNormForSin false; true was not called).
    void QuatExp(Quaternion& dst, const Quaternion& q, bool keepNormForSin)
    {
        const float epsilon = QUAT_SIN_EPS;
        float norm;
        Quaternion result;
        result.x = q.x;
        result.y = q.y;
        result.z = q.z;
        __asm
        {
            mov edx, q
            fld dword ptr [edx]Quaternion.x
            fmul st(0), st(0)
            fld dword ptr [edx]Quaternion.y
            fmul st(0), st(0)
            faddp st(1), st(0)
            fld dword ptr [edx]Quaternion.z
            fmul st(0), st(0)
            faddp st(1), st(0)
            fsqrt
            fst norm
            cmp keepNormForSin, 0
            jne ExpSin
            fstp st(0)
            fld norm
        ExpSin:
            fsin
            fcom epsilon
            fnstsw ax
            test ah, 01h
            jnz ExpPopSin
            fdiv norm
            lea ecx, result
            fld st(0)
            fmul dword ptr [edx]Quaternion.x
            fstp dword ptr [ecx]Quaternion.x
            fld st(0)
            fmul dword ptr [edx]Quaternion.y
            fstp dword ptr [ecx]Quaternion.y
            fmul dword ptr [edx]Quaternion.z
            fstp dword ptr [ecx]Quaternion.z
            jmp ExpCos
        ExpPopSin:
            fstp st(0)
            cmp keepNormForSin, 0
            jne ExpCos
            lea ecx, result
            fld dword ptr [edx]Quaternion.z
            fld dword ptr [edx]Quaternion.y
            fld dword ptr [edx]Quaternion.x
            fld norm
            fcos
            fstp dword ptr [ecx]Quaternion.w
            fstp dword ptr [ecx]Quaternion.x
            fstp dword ptr [ecx]Quaternion.y
            fstp dword ptr [ecx]Quaternion.z
            jmp ExpDone
        ExpCos:
            lea ecx, result
            fld norm
            fcos
            fstp dword ptr [ecx]Quaternion.w
        ExpDone:
        }
        dst = result;
    }

    // ---- ThornEventPlayback.cpp / ThornEventMath.cpp: playback lerps and axis frames ----
    // The wrap scales as they were after the progress became a float (part 3).

    void SpatialWrapScale(float* last, float progress, float* roundedProgress, float* resultScale)
    {
        static const float zero = 0.0f;
        static const float one = 1.0f;
        static const double oneDouble = 1.0;
        float t;
        float delta;
        float scale;
        __asm
        {
            mov ecx, last
            fld progress
            fst t
            fsub dword ptr [ecx]
            fst delta
            fcomp zero
            fnstsw ax
            test ah, 44h
            jnp SpatialScaleZero
            fld t
            fcomp oneDouble
            fnstsw ax
            test ah, 05h
            jp SpatialScaleOne
            fld one
            fsub dword ptr [ecx]
            fcom zero
            fnstsw ax
            test ah, 44h
            jp SpatialScaleDivide
            mov edx, t
            fstp st(0)
            mov scale, 3f800000h
            mov dword ptr [ecx], edx
            jmp SpatialScaleDone
        SpatialScaleDivide:
            fld delta
            mov edx, t
            fdiv st(0), st(1)
            mov dword ptr [ecx], edx
            fstp scale
            fstp st(0)
            jmp SpatialScaleDone
        SpatialScaleOne:
            mov scale, 3f800000h
            jmp SpatialScaleDone
        SpatialScaleZero:
            mov scale, 0
        SpatialScaleDone:
        }
        *roundedProgress = t;
        *resultScale = scale;
    }

    void FloorWrapScale(float* last, float progress, float* scaleOutput)
    {
        const float zero = 0.0f;
        const float one = 1.0f;
        const double oneDouble = 1.0;
        float delta;
        float scale;
        __asm
        {
            mov ecx, last
            fld progress
            fld st(0)
            fsub dword ptr [ecx]
            fst delta
            fcomp zero
            fnstsw ax
            test ah, 44h
            jnp FloorScaleZero
            fcom oneDouble
            fnstsw ax
            test ah, 05h
            jp FloorScaleOne
            fld one
            fsub dword ptr [ecx]
            fcom zero
            fnstsw ax
            test ah, 44h
            jp FloorScaleDivide
            fstp st(0)
            mov scale, 3f800000h
            fstp dword ptr [ecx]
            jmp FloorScaleDone
        FloorScaleDivide:
            fld delta
            fdiv st(0), st(1)
            fstp scale
            fstp st(0)
            fstp dword ptr [ecx]
            jmp FloorScaleDone
        FloorScaleOne:
            mov scale, 3f800000h
            jmp FloorScalePopT
        FloorScaleZero:
            mov scale, 0
        FloorScalePopT:
            fstp st(0)
        FloorScaleDone:
        }
        std::memcpy(scaleOutput, &scale, sizeof(scale));
    }

    // The AUDIO lerps with the progress pushed on the x87 stack by the caller.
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

#pragma warning(push)
#pragma warning(disable: 4716)
    __declspec(noinline) double ComputeAudioLerpInteger(int from, int to)
    {
        const int difference = (int)((unsigned int)to - (unsigned int)from);
        __asm
        {
            fild dword ptr difference
            fmul st(0), st(1)
            fiadd dword ptr from
        }
    }
#pragma warning(pop)

    void AudioLerps(float progress, const float* from, const float* to, float* output,
                    const int* fromInt, const int* toInt, int* outputInt)
    {
        __asm
        {
            fld progress
        }
        AudioLerpFloat(from, to, output);
        *outputInt = (int)(unsigned int)(__int64)(ComputeAudioLerpInteger(*fromInt, *toInt));
        __asm { fstp st(0) }
    }

    void FogLerpFloat(const float* from, const float* to, const float* u, float* resultValue)
    {
        *resultValue = (*to - *from) * *u + *from;
    }

    int FogLerpInteger(int from, int to, const float* u)
    {
        const int difference = (int)((unsigned int)to - (unsigned int)from);
        return (int)(unsigned int)((__int64)(difference * (double)(*u) + from));
    }

    // The rotation part of ApplyAxisRotFpu.
    void AxisRotation(Matrix* rotOut, unsigned int kind, const float* deltaDeg)
    {
        const unsigned int piOver180Bits = 0x3c8efa35;
        static const unsigned int words[9] = {
            0x3f800000u, 0u, 0u, 0u, 0x3f800000u, 0u, 0u, 0u, 0x3f800000u};
        Matrix rot;
        std::memcpy(&rot, words, sizeof(words));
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
        *rotOut = rot;
    }

    // ---- SplinePath.cpp: the tangent frame and the sample ratio ----

    void BuildTangentMatrix(const Vector& tangent, Matrix* mat9)
    {
        float scratch[27];
        std::memcpy(scratch + 3, &tangent, sizeof(tangent));
        const float one = 1.0f;
        const float zero = 0.0f;
        __asm
        {
            lea edx, scratch
            fld dword ptr [edx + 14h]
            fmul dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 10h]
            faddp st(1), st(0)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 0ch]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx + 0ch]
            fmul st(0), st(1)
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 14h]
            fstp st(0)
            fld dword ptr [edx + 0ch]
            fchs
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fchs
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fchs
            fstp dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul zero
            fld dword ptr [edx + 14h]
            fsub st(0), st(1)
            fstp dword ptr [edx + 18h]
            fld dword ptr [edx + 0ch]
            fmul zero
            fld dword ptr [edx + 14h]
            fmul zero
            fsubp st(1), st(0)
            fstp dword ptr [edx + 1ch]
            fsub dword ptr [edx + 0ch]
            fst dword ptr [edx + 20h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 1ch]
            faddp st(1), st(0)
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 18h]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 20h]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 20h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(2)
            fsubp st(1), st(0)
            fld dword ptr [edx + 14h]
            fmul st(0), st(3)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 20h]
            fsubp st(1), st(0)
            fstp dword ptr [edx + 28h]
            fld dword ptr [edx + 0ch]
            fmul st(0), st(2)
            fld dword ptr [edx + 10h]
            fmul st(0), st(4)
            fsubp st(1), st(0)
            fst dword ptr [edx + 2ch]
            fmul dword ptr [edx + 2ch]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 28h]
            faddp st(1), st(0)
            fld st(1)
            fmul st(0), st(2)
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 2ch]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 5ch]
            fxch st(1)
            fstp dword ptr [edx + 44h]
            fstp dword ptr [edx + 50h]
            fxch st(1)
            fstp dword ptr [edx + 40h]
            fstp dword ptr [edx + 4ch]
        }
        std::memcpy(&scratch[18], &scratch[3], 4);
        std::memcpy(&scratch[21], &scratch[4], 4);
        std::memcpy(&scratch[24], &scratch[5], 4);
        std::memcpy(&scratch[22], &scratch[8], 4);
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                std::memcpy(&mat9->e[row][column], &scratch[16 + row * 3 + column], 4);
        }
    }

    // ---- X86Math.h: the slerp call with the weight passed as its raw 32 bits ----

    inline Genresult I3DMathEngineQuatSlerpRaw(CI3DMathEngine* math, Quaternion& dst,
                                               const Quaternion& a, const Quaternion& b,
                                               const float* t)
    {
        typedef Genresult(DACOM_API * QuatSlerpSlot)(CI3DMathEngine*, Quaternion&,
                                                     const Quaternion&, const Quaternion&,
                                                     unsigned long);
        unsigned long bits;
        std::memcpy(&bits, t, sizeof(bits));
        QuatSlerpSlot const slot =
            (*reinterpret_cast<QuatSlerpSlot const* const*>(math))[0x58 / sizeof(void*)];
        return slot(math, dst, a, b, bits);
    }

#pragma float_control(except, on, push)
    __declspec(noinline) float CalculateSampleRatio(const float* t, const float* interval,
                                                    float& ratio)
    {
        ratio = (*t - interval[0]) / (interval[1] - interval[0]);
        return interval[0];
    }
#pragma float_control(pop)
} // namespace old_forms

// ------------------------------------------------------------------------------------------
// Floating-point state and float bits
// ------------------------------------------------------------------------------------------

namespace
{
    FILE* g_Out = stdout;

    void Print(const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        std::vfprintf(g_Out, format, args);
        va_end(args);
        if (g_Out != stdout)
        {
            va_start(args, format);
            std::vfprintf(stdout, format, args);
            va_end(args);
        }
    }

    enum FpuMode
    {
        PC24,
        PC53,
    };

    const char* ModeName(FpuMode mode)
    {
        return mode == PC24 ? "pc24" : "pc53";
    }

    void SetFpuMode(FpuMode mode)
    {
        unsigned int state = 0;
        const unsigned int precision = mode == PC24 ? _PC_24 : _PC_53;
        _controlfp_s(&state, precision | _RC_NEAR | _MCW_EM, _MCW_PC | _MCW_RC | _MCW_EM);
        _clearfp();
    }

    unsigned int Bits(float value)
    {
        unsigned int bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    float FromBits(unsigned int bits)
    {
        float value;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    bool IsNan(float value)
    {
        return (Bits(value) & 0x7fffffffu) > 0x7f800000u;
    }

    bool IsSubnormal(float value)
    {
        const unsigned int bits = Bits(value);
        return (bits & 0x7f800000u) == 0 && (bits & 0x007fffffu) != 0;
    }

    // Nonzero and below 2^-60: a product of two such values is no longer a normal float.
    bool IsTiny(float value)
    {
        const unsigned int magnitude = Bits(value) & 0x7fffffffu;
        return magnitude != 0 && magnitude < 0x21800000u;
    }

    // An int carried in a float slot.
    float IntSlot(int value)
    {
        return FromBits((unsigned int)value);
    }

    int SlotInt(float slot)
    {
        return (int)Bits(slot);
    }

    // The 80-bit value as the float a caller stores.
    float Round80(const old_forms::ExtendedProgress& value)
    {
        float result;
        __asm
        {
            mov eax, value
            fld tbyte ptr [eax]
            fstp dword ptr [result]
        }
        return result;
    }

    // How the 80-bit value differs from its float rounding: 0 not at all (two NaNs count as the
    // same), 1 by the mantissa, 2 beyond the float range, 3 below the normal float range.
    int Inexact80(const old_forms::ExtendedProgress& value)
    {
        unsigned short status;
        float rounded;
        __asm
        {
            mov eax, value
            fld tbyte ptr [eax]
            fst dword ptr [rounded]
            fld dword ptr [rounded]
            fucompp
            fnstsw status
        }
        const unsigned int flags = status & 0x4500u; // C3, C2, C0
        if (flags == 0x4000u)
            return 0;
        if (flags == 0x4500u)
            return 0; // unordered: a NaN
        const unsigned int magnitude = Bits(rounded) & 0x7fffffffu;
        if (magnitude == 0x7f800000u)
            return 2;
        if (magnitude < 0x00800000u)
            return 3;
        return 1;
    }

    // ------------------------------------------------------------------------------------
    // Inputs
    // ------------------------------------------------------------------------------------

    class Random
    {
    public:
        explicit Random(unsigned int seed) : m_State(seed) {}
        unsigned int Next()
        {
            m_State = m_State * 1664525u + 1013904223u;
            return m_State ^ (m_State >> 15);
        }
        // A float in [low, high) from 24 random bits.
        float Range(float low, float high)
        {
            const double unit = (double)(Next() >> 8) / 16777216.0;
            return (float)(low + (high - low) * unit);
        }

    private:
        unsigned int m_State;
    };

    const std::vector<float>& EdgeValues()
    {
        static const std::vector<float> values = {
            0.0f, -0.0f, 1.0f, -1.0f, FromBits(0x3f7fffffu), FromBits(0x3f800001u),
            FromBits(0xbf7fffffu), 0.5f, 2.0f, 3.0f, 0.1f, 0.9f, 0.001f, -0.001f, 0.0625f,
            1e-7f, 100.0f, -100.0f, 1e18f, 1e19f, 1e20f, 1e30f, -1e30f, 1e37f, 3e38f, -3e38f,
            FLT_MAX, -FLT_MAX, 1e-19f, 1e-20f, 1e-30f, FLT_MIN, -FLT_MIN, 1e-38f, 1e-40f,
            -1e-40f, FromBits(0x00000001u), FromBits(0x80000001u), FromBits(0x7f800000u),
            FromBits(0xff800000u), FromBits(0x7fc00000u), FromBits(0xffc00000u),
            FromBits(0x7fa00000u), // a signalling NaN
        };
        return values;
    }

    // One random input: mostly typical values, some edge values, any bit pattern or any
    // exponent.
    float RandomInput(Random& random)
    {
        const unsigned int kind = random.Next() % 100;
        if (kind < 45)
            return random.Range(-10.0f, 10.0f);
        if (kind < 60)
            return random.Range(0.0f, 1.0f);
        if (kind < 70)
        {
            const std::vector<float>& edges = EdgeValues();
            return edges[random.Next() % edges.size()];
        }
        if (kind < 80)
            return FromBits(random.Next());
        if (kind < 90)
            return random.Range(-1000.0f, 1000.0f);
        // Any exponent: a random mantissa and sign scaled by 2^-149 .. 2^127.
        const int exponent = (int)(random.Next() % 277) - 149;
        const float mantissa = random.Range(1.0f, 2.0f);
        const float value = (float)std::ldexp((double)mantissa, exponent);
        return (random.Next() & 1) != 0 ? -value : value;
    }

    // ------------------------------------------------------------------------------------
    // Checks
    // ------------------------------------------------------------------------------------

    typedef std::function<void(const float* in, float* out)> Form;
    typedef std::function<void(Random& random, float* in)> Generator;

    struct Check
    {
        std::string Name;
        int Inputs;
        int Outputs;
        Form Old;
        Form New;
        Generator Generate;                    // null: every input from RandomInput
        std::vector<std::vector<float>> Stock; // inputs from the stock scenes
        bool EdgeSweep = true;                 // each edge value in each input position
        // The output that holds the old form's Inexact80 flag, or -1: flag 2 counts a
        // difference as "range", flag 3 as "tiny".
        int RangeFlag = -1;
        // Optional: the kind of a difference for these inputs ("range" or "tiny"), or null.
        std::function<const char*(const float* in)> Classify;
        // Inputs and outputs that carry an int (bit n for position n): never "tiny".
        unsigned int IntInputs = 0;
        unsigned int IntOutputs = 0;
    };

    struct Tally
    {
        long long Cases = 0;
        long long Same = 0;
        long long Nan = 0;
        long long Tiny = 0;
        long long Range = 0;
        long long Other = 0;
    };

    std::string FloatsText(const float* values, int count, bool ints = false)
    {
        std::string text = "(";
        for (int index = 0; index < count; ++index)
        {
            char item[48];
            if (ints)
                std::snprintf(item, sizeof(item), "%d", SlotInt(values[index]));
            else
                std::snprintf(item, sizeof(item), "%.9g/%08x", (double)values[index],
                              Bits(values[index]));
            if (index != 0)
                text += ",";
            text += item;
        }
        return text + ")";
    }

    int g_Cases = 200000;
    std::string g_Only;
    std::vector<Check> g_Checks;
    bool g_PcFailed = false;

    void RunCase(const Check& check, const float* in, Tally& tally, int& examples,
                 FpuMode mode)
    {
        float oldOut[16];
        float newOut[16];
        for (int index = 0; index < 16; ++index)
        {
            oldOut[index] = FromBits(0x5a5a5a5au);
            newOut[index] = FromBits(0x5a5a5a5au);
        }
        check.Old(in, oldOut);
        check.New(in, newOut);
        _clearfp();
        ++tally.Cases;
        bool same = true;
        bool allNan = true;
        bool tiny = false;
        for (int index = 0; index < check.Outputs; ++index)
        {
            if (Bits(oldOut[index]) == Bits(newOut[index]))
                continue;
            same = false;
            const bool isInt = (check.IntOutputs & (1u << index)) != 0;
            if (isInt || !(IsNan(oldOut[index]) && IsNan(newOut[index])))
                allNan = false;
            if (!isInt && (IsSubnormal(oldOut[index]) || IsSubnormal(newOut[index])))
                tiny = true;
        }
        if (same)
        {
            ++tally.Same;
            return;
        }
        for (int index = 0; index < check.Inputs; ++index)
        {
            if ((check.IntInputs & (1u << index)) == 0 &&
                (IsSubnormal(in[index]) || IsTiny(in[index])))
                tiny = true;
        }
        float rangeFlag = check.RangeFlag >= 0 ? oldOut[check.RangeFlag] : 0.0f;
        const char* inputKind = check.Classify ? check.Classify(in) : nullptr;
        if (inputKind != nullptr && inputKind[0] == 'r')
            rangeFlag = 2.0f;
        if (rangeFlag == 3.0f || (inputKind != nullptr && inputKind[0] == 't'))
            tiny = true;
        const char* kind;
        if (allNan)
        {
            ++tally.Nan;
            kind = "nan";
        }
        else if (rangeFlag == 2.0f)
        {
            ++tally.Range;
            kind = "range";
        }
        else if (tiny)
        {
            ++tally.Tiny;
            kind = "tiny";
        }
        else
        {
            ++tally.Other;
            kind = "other";
        }
        // Up to five examples of "other" and two of the other kinds per check and mode.
        const bool isOther = kind[0] == 'o';
        if ((isOther && examples < 5) || (!isOther && examples < 2))
        {
            ++examples;
            Print("  %s %s in=%s\n    old=%s\n    new=%s\n", ModeName(mode), kind,
                  FloatsText(in, check.Inputs).c_str(), FloatsText(oldOut, check.Outputs).c_str(),
                  FloatsText(newOut, check.Outputs).c_str());
        }
    }

    void RunCheck(const Check& check, FpuMode mode)
    {
        Tally tally;
        int examples = 0;
        Random random(0x7432u + (unsigned int)check.Name.size() * 977u);
        float in[32];
        // Each edge value in each input position, the other inputs random.
        if (check.EdgeSweep)
        {
            for (int position = 0; position < check.Inputs; ++position)
            {
                for (float edge : EdgeValues())
                {
                    for (int repeat = 0; repeat < 4; ++repeat)
                    {
                        // The inputs are made in one state, so both modes get the same.
                        SetFpuMode(PC53);
                        if (check.Generate)
                            check.Generate(random, in);
                        else
                        {
                            for (int index = 0; index < check.Inputs; ++index)
                                in[index] = random.Range(-10.0f, 10.0f);
                        }
                        in[position] = edge;
                        SetFpuMode(mode);
                        RunCase(check, in, tally, examples, mode);
                    }
                }
            }
        }
        for (int caseIndex = 0; caseIndex < g_Cases; ++caseIndex)
        {
            SetFpuMode(PC53);
            if (check.Generate)
                check.Generate(random, in);
            else
            {
                for (int index = 0; index < check.Inputs; ++index)
                    in[index] = RandomInput(random);
            }
            SetFpuMode(mode);
            RunCase(check, in, tally, examples, mode);
        }
        for (const std::vector<float>& stock : check.Stock)
        {
            SetFpuMode(mode);
            RunCase(check, stock.data(), tally, examples, mode);
        }
        Print("check %s %s cases=%lld same=%lld nan=%lld tiny=%lld range=%lld other=%lld "
              "stock=%u\n",
              ModeName(mode), check.Name.c_str(), tally.Cases, tally.Same, tally.Nan, tally.Tiny,
              tally.Range, tally.Other, (unsigned)check.Stock.size());
        if (mode == PC24 && tally.Other != 0)
            g_PcFailed = true;
    }

    // ------------------------------------------------------------------------------------
    // Stock inputs
    // ------------------------------------------------------------------------------------

    struct StockData
    {
        std::vector<std::vector<float>> Curves; // key quadruples (t, value, in, out)
        std::vector<std::vector<Vector>> Paths;
        std::vector<std::vector<Quaternion>> Orientations;
    };

    StockData g_Stock;

    // Lines "curve <hex>...", "points <hex>..." and "quats <hex>...".
    void ReadStock(const char* path)
    {
        FILE* file = std::fopen(path, "r");
        if (file == nullptr)
        {
            Print("no stock file %s\n", path);
            return;
        }
        char line[1 << 16];
        while (std::fgets(line, sizeof(line), file) != nullptr)
        {
            char kind[16] = {};
            int offset = 0;
            if (std::sscanf(line, "%15s%n", kind, &offset) != 1)
                continue;
            std::vector<float> values;
            const char* cursor = line + offset;
            unsigned int bits = 0;
            int used = 0;
            while (std::sscanf(cursor, "%x%n", &bits, &used) == 1)
            {
                values.push_back(FromBits(bits));
                cursor += used;
            }
            const std::string name = kind;
            if (name == "curve")
                g_Stock.Curves.push_back(values);
            else if (name == "points")
            {
                std::vector<Vector> points;
                for (size_t index = 0; index + 2 < values.size(); index += 3)
                    points.push_back({values[index], values[index + 1], values[index + 2]});
                g_Stock.Paths.push_back(points);
            }
            else if (name == "quats")
            {
                std::vector<Quaternion> quats;
                for (size_t index = 0; index + 3 < values.size(); index += 4)
                {
                    Quaternion q;
                    q.w = values[index];
                    q.x = values[index + 1];
                    q.y = values[index + 2];
                    q.z = values[index + 3];
                    quats.push_back(q);
                }
                g_Stock.Orientations.push_back(quats);
            }
        }
        std::fclose(file);
        Print("stock: %u curves, %u paths, %u orientation lists\n",
              (unsigned)g_Stock.Curves.size(), (unsigned)g_Stock.Paths.size(),
              (unsigned)g_Stock.Orientations.size());
    }

    // The sample parameters of the paths (k / 16) and a few others.
    const std::vector<float>& PathParameters()
    {
        static std::vector<float> values;
        if (values.empty())
        {
            for (int sample = 0; sample <= 16; ++sample)
                values.push_back((float)sample * 0.0625f);
            values.push_back(0.1f);
            values.push_back(0.9f);
            values.push_back(0.37f);
        }
        return values;
    }

    // Four consecutive points of every stock path with each path parameter: 13 inputs.
    std::vector<std::vector<float>> StockSegments()
    {
        std::vector<std::vector<float>> cases;
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t first = 0; first + 3 < points.size(); ++first)
            {
                for (float u : PathParameters())
                {
                    std::vector<float> in;
                    for (size_t index = first; index < first + 4; ++index)
                    {
                        in.push_back(points[index].x);
                        in.push_back(points[index].y);
                        in.push_back(points[index].z);
                    }
                    in.push_back(u);
                    cases.push_back(in);
                }
            }
        }
        return cases;
    }

    Vector VectorAt(const float* in)
    {
        return {in[0], in[1], in[2]};
    }

    void StoreVector(const Vector& v, float* out)
    {
        out[0] = v.x;
        out[1] = v.y;
        out[2] = v.z;
    }

    // ------------------------------------------------------------------------------------
    // Part 1: the SplineMath helpers
    // ------------------------------------------------------------------------------------

    void AddSplineChecks()
    {
        Check point;
        point.Name = "catmull-rom-point";
        point.Inputs = 13;
        point.Outputs = 3;
        point.Old = [](const float* in, float* out) {
            old_forms::CatmullRom3D(in, in + 3, in + 6, in + 9, in[12], out);
        };
        point.New = [](const float* in, float* out) {
            StoreVector(ThornMath::CatmullRomPoint(VectorAt(in), VectorAt(in + 3), VectorAt(in + 6),
                                                   VectorAt(in + 9), in[12]),
                        out);
        };
        point.Stock = StockSegments();
        g_Checks.push_back(point);

        Check tangent = point;
        tangent.Name = "catmull-rom-tangent";
        tangent.Old = [](const float* in, float* out) {
            old_forms::CatmullRomTangent3D(in, in + 3, in + 6, in + 9, in[12], out);
        };
        tangent.New = [](const float* in, float* out) {
            StoreVector(ThornMath::CatmullRomTangent(VectorAt(in), VectorAt(in + 3),
                                                     VectorAt(in + 6), VectorAt(in + 9), in[12]),
                        out);
        };
        g_Checks.push_back(tangent);

        // The parameter of the path sampling: (float)index * 0.0625 for the indices 0 to 16
        // that FindSample gives.
        Check sample;
        sample.Name = "sample-parameter";
        sample.Inputs = 1;
        sample.Outputs = 1;
        sample.EdgeSweep = false;
        sample.Generate = [](Random& random, float* in) { in[0] = IntSlot((int)(random.Next() % 17)); };
        sample.Old = [](const float* in, float* out) {
            out[0] = old_forms::SampleParameter(SlotInt(in[0]), 0.0625f);
        };
        sample.New = [](const float* in, float* out) { out[0] = (float)SlotInt(in[0]) * 0.0625f; };
        g_Checks.push_back(sample);

        Check lerp;
        lerp.Name = "lerp-vector";
        lerp.Inputs = 7;
        lerp.Outputs = 3;
        lerp.Old = [](const float* in, float* out) { old_forms::Lerp3D(in, in + 3, in[6], out); };
        lerp.New = [](const float* in, float* out) {
            StoreVector(ThornMath::LerpVector(VectorAt(in), VectorAt(in + 3), in[6]), out);
        };
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t index = 0; index + 1 < points.size(); ++index)
            {
                for (float u : PathParameters())
                {
                    lerp.Stock.push_back({points[index].x, points[index].y, points[index].z,
                                          points[index + 1].x, points[index + 1].y,
                                          points[index + 1].z, u});
                }
            }
        }
        g_Checks.push_back(lerp);
    }

    // ------------------------------------------------------------------------------------
    // Part 2: the normalizations and the arc-length step
    // ------------------------------------------------------------------------------------

    void AddNormalizeChecks()
    {
        // Both original normalizations (reciprocal times coordinate, and coordinate times
        // reciprocal) against the one Normalize.
        Check normalize;
        normalize.Name = "normalize-reciprocal-first";
        normalize.Inputs = 3;
        normalize.Outputs = 3;
        normalize.Old = [](const float* in, float* out) {
            Vector v = VectorAt(in);
            old_forms::Normalize3(&v);
            StoreVector(v, out);
        };
        normalize.New = [](const float* in, float* out) {
            Vector v = VectorAt(in);
            ThornMath::Normalize(v);
            StoreVector(v, out);
        };
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t index = 0; index + 1 < points.size(); ++index)
            {
                normalize.Stock.push_back({points[index + 1].x - points[index].x,
                                           points[index + 1].y - points[index].y,
                                           points[index + 1].z - points[index].z});
                normalize.Stock.push_back({points[index].x, points[index].y, points[index].z});
            }
        }
        g_Checks.push_back(normalize);

        Check axis = normalize;
        axis.Name = "normalize-coordinate-first";
        axis.Old = [](const float* in, float* out) {
            Vector v = VectorAt(in);
            old_forms::NormalizeAxis3(&v);
            StoreVector(v, out);
        };
        g_Checks.push_back(axis);

        // prev, cur, offset, length -> length, sample time.
        Check arc;
        arc.Name = "arc-step";
        arc.Inputs = 8;
        arc.Outputs = 2;
        arc.Old = [](const float* in, float* out) {
            Vector prev = VectorAt(in);
            const Vector cur = VectorAt(in + 3);
            float length = in[7];
            float sample = 0.0f;
            old_forms::AccumulateSegmentSample(prev, cur, in[6], length, sample);
            out[0] = length;
            out[1] = sample;
        };
        arc.New = [](const float* in, float* out) {
            float length = in[7];
            out[1] = ThornMath::AddArcStep(VectorAt(in), VectorAt(in + 3), in[6], length);
            out[0] = length;
        };
        for (const std::vector<Vector>& points : g_Stock.Paths)
        {
            for (size_t index = 0; index + 1 < points.size(); ++index)
            {
                arc.Stock.push_back({points[index].x, points[index].y, points[index].z,
                                     points[index + 1].x, points[index + 1].y,
                                     points[index + 1].z, 12.5f * (float)index, 3.0f});
            }
        }
        g_Checks.push_back(arc);
    }

    // ------------------------------------------------------------------------------------
    // Part 3: the curve values (80-bit result before, float result now)
    // ------------------------------------------------------------------------------------

    // Output 0 is the value as float; output 1 (the range flag of the check) is nonzero when the
    // original 80-bit result was no float (Inexact80), so such a case counts as a difference.
    void StoreCurveResult(const old_forms::ExtendedProgress& result, float* out)
    {
        out[0] = Round80(result);
        out[1] = (float)Inexact80(result);
    }

    void StoreCurveResult(float result, float* out)
    {
        out[0] = result;
        out[1] = 0.0f;
    }

    // The keys of a stock curve as (t, value, in, out) quadruples.
    int StockKeyCount(const std::vector<float>& curve)
    {
        return (int)(curve.size() / 4);
    }

    const std::vector<float>& CurveFractions()
    {
        static const std::vector<float> values = {0.0f, 0.0625f, 0.1f, 0.25f, 0.37f, 0.5f,
                                                  0.75f, 0.9f, 1.0f};
        return values;
    }

    void AddCurveChecks()
    {
        // p0, p1, p2, p3, u.
        Check catmull;
        catmull.Name = "curve-catmull-rom";
        catmull.Inputs = 5;
        catmull.Outputs = 2;
        catmull.RangeFlag = 1;
        catmull.Old = [](const float* in, float* out) {
            old_forms::ExtendedProgress result;
            old_forms::CatmullRom1D(&in[0], &in[1], &in[2], &in[3], in[4], &result);
            StoreCurveResult(result, out);
        };
        catmull.New = [](const float* in, float* out) {
            StoreCurveResult(ThornMath::CatmullRomValue(in[0], in[1], in[2], in[3], in[4]), out);
        };
        // The curve's first and last interval: no outside key.
        Check ends = catmull;
        ends.Name = "curve-catmull-rom-ends";
        ends.Old = [](const float* in, float* out) {
            old_forms::ExtendedProgress result;
            old_forms::CatmullRom1D(nullptr, &in[1], &in[2], nullptr, in[4], &result);
            StoreCurveResult(result, out);
        };
        ends.New = [](const float* in, float* out) {
            StoreCurveResult(ThornMath::CatmullRomValue(in[1], in[1], in[2], in[2], in[4]), out);
        };

        // t0, v0, t1, v1, t.
        Check lerp;
        lerp.Name = "curve-lerp";
        lerp.Inputs = 5;
        lerp.Outputs = 2;
        lerp.RangeFlag = 1;
        lerp.Old = [](const float* in, float* out) {
            const old_forms::ParamKey left = {in[0], in[1], 0.0f, 0.0f, 0};
            const old_forms::ParamKey right = {in[2], in[3], 0.0f, 0.0f, 1};
            old_forms::ExtendedProgress result;
            old_forms::ParamLerp(&left, &right, &in[4], &result);
            StoreCurveResult(result, out);
        };
        lerp.New = [](const float* in, float* out) {
            StoreCurveResult(ThornMath::LerpKeys(in[0], in[1], in[2], in[3], in[4]), out);
        };

        // Knot a (value, t, in, out), knot b, t.
        Check hermite;
        hermite.Name = "curve-hermite";
        hermite.Inputs = 9;
        hermite.Outputs = 2;
        hermite.RangeFlag = 1;
        hermite.Old = [](const float* in, float* out) {
            old_forms::HermiteKnot a;
            old_forms::HermiteKnot b;
            std::memcpy(&a, &in[0], sizeof(a));
            std::memcpy(&b, &in[4], sizeof(b));
            old_forms::ExtendedProgress result;
            old_forms::Hermite1D(a, b, &in[8], &result);
            StoreCurveResult(result, out);
        };
        hermite.New = [](const float* in, float* out) {
            ThornMath::HermiteKnot a;
            ThornMath::HermiteKnot b;
            std::memcpy(&a, &in[0], sizeof(a));
            std::memcpy(&b, &in[4], sizeof(b));
            StoreCurveResult(ThornMath::HermiteValue(a, b, in[8]), out);
        };
        // Mostly t between the knot times, a quarter of the knots are step knots.
        Check hermiteInside = hermite;
        hermiteInside.Name = "curve-hermite-inside";
        hermiteInside.Generate = [](Random& random, float* in) {
            for (int index = 0; index < 8; ++index)
                in[index] = RandomInput(random);
            in[1] = random.Range(0.0f, 0.5f);
            in[5] = random.Range(0.5f, 1.0f);
            in[8] = random.Range(in[1], in[5]);
            if (random.Next() % 4 == 0)
                in[3] = FromBits(0xffffffffu);
        };

        for (const std::vector<float>& curve : g_Stock.Curves)
        {
            const int keys = StockKeyCount(curve);
            for (int left = 0; left + 1 < keys; ++left)
            {
                const float* a = &curve[left * 4];
                const float* b = &curve[(left + 1) * 4];
                const float* before = left > 0 ? &curve[(left - 1) * 4] : a;
                const float* after = left + 2 < keys ? &curve[(left + 2) * 4] : b;
                for (float fraction : CurveFractions())
                {
                    SetFpuMode(PC53);
                    const float t = (float)(a[0] + (b[0] - a[0]) * (double)fraction);
                    catmull.Stock.push_back({before[1], a[1], b[1], after[1], fraction});
                    ends.Stock.push_back({a[1], a[1], b[1], b[1], fraction});
                    lerp.Stock.push_back({a[0], a[1], b[0], b[1], t});
                    // Knots from the keys: value, t, incoming tangent, outgoing tangent.
                    hermite.Stock.push_back({a[1], a[0], a[2], a[3], b[1], b[0], b[2], b[3], t});
                }
            }
        }
        g_Checks.push_back(catmull);
        g_Checks.push_back(ends);
        g_Checks.push_back(lerp);
        g_Checks.push_back(hermite);
        g_Checks.push_back(hermiteInside);
    }

    // ------------------------------------------------------------------------------------
    // Part 4: quaternion log and exp
    // ------------------------------------------------------------------------------------

    Quaternion QuatAt(const float* in)
    {
        Quaternion q;
        q.w = in[0];
        q.x = in[1];
        q.y = in[2];
        q.z = in[3];
        return q;
    }

    void StoreQuat(const Quaternion& q, float* out)
    {
        out[0] = q.w;
        out[1] = q.x;
        out[2] = q.y;
        out[3] = q.z;
    }

    // conj(a) * b, the product the log of a squad control sees for neighbouring unit
    // quaternions.
    Quaternion RelativeQuat(const Quaternion& a, const Quaternion& b)
    {
        Quaternion q;
        q.w = (float)((double)a.w * b.w + (double)a.x * b.x + (double)a.y * b.y + (double)a.z * b.z);
        q.x = (float)((double)a.w * b.x - (double)a.x * b.w - (double)a.y * b.z + (double)a.z * b.y);
        q.y = (float)((double)a.w * b.y + (double)a.x * b.z - (double)a.y * b.w - (double)a.z * b.x);
        q.z = (float)((double)a.w * b.z - (double)a.x * b.y + (double)a.y * b.x - (double)a.z * b.w);
        return q;
    }

    void AddQuaternionChecks()
    {
        Check log;
        log.Name = "quat-log";
        log.Inputs = 4;
        log.Outputs = 4;
        log.Old = [](const float* in, float* out) {
            Quaternion result;
            old_forms::QuatLog(result, QuatAt(in), false);
            StoreQuat(result, out);
        };
        log.New = [](const float* in, float* out) {
            Quaternion result;
            ThornMath::QuatLog(result, QuatAt(in));
            StoreQuat(result, out);
        };
        // Mostly unit quaternions.
        log.Generate = [](Random& random, float* in) {
            if (random.Next() % 4 == 0)
            {
                for (int index = 0; index < 4; ++index)
                    in[index] = RandomInput(random);
                return;
            }
            double components[4];
            double sum = 0.0;
            for (int index = 0; index < 4; ++index)
            {
                components[index] = random.Range(-1.0f, 1.0f);
                sum += components[index] * components[index];
            }
            const double length = std::sqrt(sum);
            for (int index = 0; index < 4; ++index)
                in[index] = (float)(components[index] / length);
        };
        for (const std::vector<Quaternion>& quats : g_Stock.Orientations)
        {
            for (size_t index = 0; index + 1 < quats.size(); ++index)
            {
                SetFpuMode(PC53);
                const Quaternion q = RelativeQuat(quats[index], quats[index + 1]);
                log.Stock.push_back({q.w, q.x, q.y, q.z});
                log.Stock.push_back({quats[index].w, quats[index].x, quats[index].y, quats[index].z});
            }
        }
        Check logRounded = log;
        logRounded.Name = "quat-log-rounded-scale";
        logRounded.Old = [](const float* in, float* out) {
            Quaternion result;
            old_forms::QuatLog(result, QuatAt(in), true);
            StoreQuat(result, out);
        };

        Check exp;
        exp.Name = "quat-exp";
        exp.Inputs = 4;
        exp.Outputs = 4;
        exp.Old = [](const float* in, float* out) {
            Quaternion result;
            old_forms::QuatExp(result, QuatAt(in), false);
            StoreQuat(result, out);
        };
        exp.New = [](const float* in, float* out) {
            Quaternion result;
            ThornMath::QuatExp(result, QuatAt(in));
            StoreQuat(result, out);
        };
        // Mostly vector parts of norm up to 4.
        exp.Generate = [](Random& random, float* in) {
            in[0] = RandomInput(random);
            for (int index = 1; index < 4; ++index)
                in[index] = random.Next() % 4 == 0 ? RandomInput(random) : random.Range(-2.0f, 2.0f);
        };
        for (const std::vector<Quaternion>& quats : g_Stock.Orientations)
        {
            for (size_t index = 1; index + 1 < quats.size(); ++index)
            {
                SetFpuMode(PC53);
                Quaternion logPrev;
                Quaternion logNext;
                ThornMath::QuatLog(logPrev, RelativeQuat(quats[index], quats[index - 1]));
                ThornMath::QuatLog(logNext, RelativeQuat(quats[index], quats[index + 1]));
                exp.Stock.push_back({0.0f, (logPrev.x + logNext.x) * -0.25f,
                                     (logPrev.y + logNext.y) * -0.25f,
                                     (logPrev.z + logNext.z) * -0.25f});
            }
        }
        Check expFirst = exp;
        expFirst.Name = "quat-exp-first-control";
        // The original takes the sine of the unrounded norm and stores sine / norm as float:
        // a norm beyond the float range ("range") or of 2^115 and more (a subnormal scale,
        // "tiny") changes the vector part. Beyond the float range the cosine is NaN in both
        // forms, and the squad control's product with it is NaN in every component.
        expFirst.Classify = [](const float* in) -> const char* {
            const double squared = (double)in[1] * in[1] + (double)in[2] * in[2] +
                                   (double)in[3] * in[3];
            if (squared > (double)FLT_MAX * FLT_MAX)
                return "range";
            if (squared >= std::ldexp(1.0, 230))
                return "tiny";
            return nullptr;
        };
        expFirst.Old = [](const float* in, float* out) {
            Quaternion result;
            old_forms::QuatFirstControlExp(result, QuatAt(in));
            StoreQuat(result, out);
        };

        g_Checks.push_back(log);
        g_Checks.push_back(logRounded);
        g_Checks.push_back(exp);
        g_Checks.push_back(expFirst);
    }

    // ------------------------------------------------------------------------------------
    // Part 5: playback lerps and axis frames
    // ------------------------------------------------------------------------------------

    // A progress: mostly in [0, 1], some equal to 1 or to the other input.
    float ProgressInput(Random& random)
    {
        const unsigned int kind = random.Next() % 10;
        if (kind < 6)
            return random.Range(0.0f, 1.0f);
        if (kind == 6)
            return 1.0f;
        if (kind == 7)
            return (float)(random.Next() % 17) * 0.0625f;
        return RandomInput(random);
    }

    // A random int: small, any bits, or near the 32-bit ends.
    int IntInput(Random& random)
    {
        const unsigned int kind = random.Next() % 4;
        if (kind == 0)
            return (int)(random.Next() % 512) - 256;
        if (kind == 1)
            return (int)(random.Next() % 256);
        if (kind == 2)
            return (int)random.Next();
        return (random.Next() & 1) != 0 ? INT_MAX - (int)(random.Next() % 16)
                                        : INT_MIN + (int)(random.Next() % 16);
    }

    void AddPlaybackChecks()
    {
        // t, last -> scale, last, rounded t.
        Check spatial;
        spatial.Name = "wrap-share-spatial";
        spatial.Inputs = 2;
        spatial.Outputs = 3;
        spatial.Old = [](const float* in, float* out) {
            float last = in[1];
            old_forms::SpatialWrapScale(&last, in[0], &out[2], &out[0]);
            out[1] = last;
        };
        spatial.New = [](const float* in, float* out) {
            float last = in[1];
            out[0] = ThornMath::WrapShare(in[0], last);
            out[1] = last;
            out[2] = in[0];
        };
        spatial.Generate = [](Random& random, float* in) {
            in[0] = ProgressInput(random);
            const unsigned int kind = random.Next() % 4;
            in[1] = kind == 0 ? in[0] : (kind == 1 ? 1.0f : ProgressInput(random));
        };
        Check floor = spatial;
        floor.Name = "wrap-share-floor";
        floor.Outputs = 2;
        floor.Old = [](const float* in, float* out) {
            float last = in[1];
            old_forms::FloorWrapScale(&last, in[0], &out[0]);
            out[1] = last;
        };

        // progress, from, to, from (int), to (int) -> float, int.
        Check audio;
        audio.Name = "lerp-audio";
        audio.Inputs = 5;
        audio.Outputs = 2;
        audio.Old = [](const float* in, float* out) {
            const int fromInt = SlotInt(in[3]);
            const int toInt = SlotInt(in[4]);
            int result = 0;
            old_forms::AudioLerps(in[0], &in[1], &in[2], &out[0], &fromInt, &toInt, &result);
            out[1] = IntSlot(result);
        };
        audio.New = [](const float* in, float* out) {
            out[0] = ThornMath::LerpFloat(in[1], in[2], in[0]);
            out[1] = IntSlot(ThornMath::LerpInteger(SlotInt(in[3]), SlotInt(in[4]), in[0]));
        };
        audio.Generate = [](Random& random, float* in) {
            in[0] = ProgressInput(random);
            in[1] = RandomInput(random);
            in[2] = RandomInput(random);
            in[3] = IntSlot(IntInput(random));
            in[4] = IntSlot(IntInput(random));
        };
        audio.EdgeSweep = false;
        audio.IntInputs = (1u << 3) | (1u << 4);
        audio.IntOutputs = 1u << 1;
        Check fog = audio;
        fog.Name = "lerp-fog-light-reverb";
        fog.Old = [](const float* in, float* out) {
            old_forms::FogLerpFloat(&in[1], &in[2], &in[0], &out[0]);
            out[1] = IntSlot(old_forms::FogLerpInteger(SlotInt(in[3]), SlotInt(in[4]), &in[0]));
        };

        // kind (int), degrees -> the nine elements.
        Check rotation;
        rotation.Name = "axis-rotation";
        rotation.Inputs = 2;
        rotation.Outputs = 9;
        rotation.Old = [](const float* in, float* out) {
            Matrix rot;
            old_forms::AxisRotation(&rot, (unsigned int)SlotInt(in[0]), &in[1]);
            std::memcpy(out, &rot, sizeof(rot));
        };
        rotation.New = [](const float* in, float* out) {
            const Matrix rot = ThornMath::AxisRotation((unsigned int)SlotInt(in[0]), in[1]);
            std::memcpy(out, &rot, sizeof(rot));
        };
        rotation.Generate = [](Random& random, float* in) {
            in[0] = IntSlot((int)(random.Next() % 8));
            const unsigned int kind = random.Next() % 4;
            in[1] = kind == 0 ? RandomInput(random)
                              : (kind == 1 ? (float)((int)(random.Next() % 721) - 360)
                                           : random.Range(-30.0f, 30.0f));
        };
        rotation.EdgeSweep = false;
        rotation.IntInputs = 1u;
        // Every kind with every edge angle.
        for (int kind = 0; kind < 8; ++kind)
        {
            for (float edge : EdgeValues())
                rotation.Stock.push_back({IntSlot(kind), edge});
        }

        g_Checks.push_back(spatial);
        g_Checks.push_back(floor);
        g_Checks.push_back(audio);
        g_Checks.push_back(fog);
        g_Checks.push_back(rotation);
    }

    // ------------------------------------------------------------------------------------
    // Part 6: the tangent frame and the sample ratio
    // ------------------------------------------------------------------------------------

    void AddPathFrameChecks()
    {
        // The tangent -> the nine elements.
        Check frame;
        frame.Name = "tangent-frame";
        frame.Inputs = 3;
        frame.Outputs = 9;
        frame.Old = [](const float* in, float* out) {
            Matrix result;
            old_forms::BuildTangentMatrix(VectorAt(in), &result);
            std::memcpy(out, &result, sizeof(result));
        };
        frame.New = [](const float* in, float* out) {
            const Matrix result = ThornMath::TangentFrame(VectorAt(in));
            std::memcpy(out, &result, sizeof(result));
        };
        // Tangents of the stock paths at the sample parameters.
        for (const std::vector<float>& segment : StockSegments())
        {
            SetFpuMode(PC53);
            const Vector tangent = ThornMath::CatmullRomTangent(
                VectorAt(&segment[0]), VectorAt(&segment[3]), VectorAt(&segment[6]),
                VectorAt(&segment[9]), segment[12]);
            frame.Stock.push_back({tangent.x, tangent.y, tangent.z});
        }

        // t, interval start, interval end -> the fraction.
        Check ratio;
        ratio.Name = "sample-fraction";
        ratio.Inputs = 3;
        ratio.Outputs = 1;
        ratio.Old = [](const float* in, float* out) {
            old_forms::CalculateSampleRatio(&in[0], &in[1], out[0]);
        };
        ratio.New = [](const float* in, float* out) {
            out[0] = (float)(((double)in[0] - in[1]) / ((double)in[2] - in[1]));
        };

        g_Checks.push_back(frame);
        g_Checks.push_back(ratio);
    }

    // ------------------------------------------------------------------------------------
    // Part 7: the slerp weight as the math engine receives it
    // ------------------------------------------------------------------------------------

    // A stand-in math engine: an object whose table has only the QuatSlerp slot (+0x58), which
    // records the 32 bits of the weight it receives.
    unsigned long g_ReceivedWeight = 0;

    Genresult DACOM_API RecordQuatSlerp(void*, Quaternion& dst, const Quaternion&,
                                        const Quaternion&, unsigned long weightBits)
    {
        g_ReceivedWeight = weightBits;
        dst = Quaternion{0.0f, 0.0f, 0.0f, 0.0f};
        return GR_OK;
    }

    struct FakeMathEngine
    {
        void* const* Table;
    };

    void* g_FakeTable[26] = {};
    FakeMathEngine g_FakeEngine = {g_FakeTable};

    CI3DMathEngine* FakeEngine()
    {
        g_FakeTable[0x58 / sizeof(void*)] = (void*)&RecordQuatSlerp;
        return reinterpret_cast<CI3DMathEngine*>(&g_FakeEngine);
    }

    // The new call as CoreQuatSlerpWithMath and SlerpQuat4 make it.
    __declspec(noinline) void NewSlerpCall(CI3DMathEngine* math, Quaternion& dst,
                                           const Quaternion& a, const Quaternion& b,
                                           const float* t)
    {
        Quaternion result;
        math->QuatSlerp(result, a, b, *t);
        dst = result;
    }

    void AddSlerpWeightChecks()
    {
        Check weight;
        weight.Name = "slerp-weight";
        weight.Inputs = 1;
        weight.Outputs = 1;
        weight.IntOutputs = 1u;
        weight.Old = [](const float* in, float* out) {
            Quaternion a = {1.0f, 0.0f, 0.0f, 0.0f};
            Quaternion dst;
            old_forms::I3DMathEngineQuatSlerpRaw(FakeEngine(), dst, a, a, &in[0]);
            out[0] = IntSlot((int)g_ReceivedWeight);
        };
        weight.New = [](const float* in, float* out) {
            Quaternion a = {1.0f, 0.0f, 0.0f, 0.0f};
            Quaternion dst;
            NewSlerpCall(FakeEngine(), dst, a, a, &in[0]);
            out[0] = IntSlot((int)g_ReceivedWeight);
        };
        g_Checks.push_back(weight);
    }

    // ------------------------------------------------------------------------------------
    // --exhaustive: the quaternion log for every float w in (-1, 1), the exp for every float
    // norm (the vector (x, 0, 0) for every x >= 0), at pc24 on all cores
    // ------------------------------------------------------------------------------------

    struct ExhaustiveForm
    {
        const char* Name;
        std::function<void(float value, float* out)> Old;
        std::function<void(float value, float* out)> New;
        unsigned int FirstBits;
        unsigned int LastBits; // inclusive
        bool Negative;         // also the same magnitudes with the sign bit
        // Inputs from this magnitude on (bits) count as "tiny": the original's intermediate is
        // subnormal there.
        unsigned int TinyFromBits = 0xffffffffu;
    };

    void RunExhaustive(const ExhaustiveForm& form)
    {
        const unsigned int threadCount = std::max(1u, std::thread::hardware_concurrency() - 1);
        std::atomic<long long> cases(0);
        std::atomic<long long> differences(0);
        std::atomic<long long> tinyDifferences(0);
        std::atomic<int> examples(0);
        std::vector<std::thread> threads;
        const unsigned int span = form.LastBits - form.FirstBits + 1;
        for (unsigned int thread = 0; thread < threadCount; ++thread)
        {
            const unsigned int begin = form.FirstBits + (unsigned int)((unsigned long long)span * thread / threadCount);
            const unsigned int end = form.FirstBits + (unsigned int)((unsigned long long)span * (thread + 1) / threadCount);
            threads.emplace_back([&, begin, end]() {
                SetFpuMode(PC24);
                long long localCases = 0;
                long long localDifferences = 0;
                long long localTiny = 0;
                for (int sign = 0; sign < (form.Negative ? 2 : 1); ++sign)
                {
                    for (unsigned int bits = begin; bits != end; ++bits)
                    {
                        const float value = FromBits(bits | (sign != 0 ? 0x80000000u : 0u));
                        float oldOut[4];
                        float newOut[4];
                        form.Old(value, oldOut);
                        form.New(value, newOut);
                        ++localCases;
                        bool same = true;
                        bool tiny = IsSubnormal(value) ||
                                    (Bits(value) & 0x7fffffffu) >= form.TinyFromBits;
                        for (int index = 0; index < 4; ++index)
                        {
                            if (Bits(oldOut[index]) == Bits(newOut[index]))
                                continue;
                            if (IsNan(oldOut[index]) && IsNan(newOut[index]))
                                continue;
                            same = false;
                            if (IsSubnormal(oldOut[index]) || IsSubnormal(newOut[index]))
                                tiny = true;
                        }
                        if (same)
                            continue;
                        if (tiny)
                        {
                            ++localTiny;
                            continue;
                        }
                        ++localDifferences;
                        if (examples.fetch_add(1) < 5)
                        {
                            Print("  exhaustive %s value=%.9g/%08x\n    old=%s\n    new=%s\n",
                                  form.Name, (double)value, Bits(value),
                                  FloatsText(oldOut, 4).c_str(), FloatsText(newOut, 4).c_str());
                        }
                    }
                }
                cases += localCases;
                differences += localDifferences;
                tinyDifferences += localTiny;
            });
        }
        for (std::thread& thread : threads)
            thread.join();
        Print("exhaustive pc24 %s cases=%lld tiny=%lld other=%lld\n", form.Name, cases.load(),
              tinyDifferences.load(), differences.load());
        if (differences.load() != 0)
            g_PcFailed = true;
    }

    void RunExhaustiveChecks()
    {
        // The log's ratio angle / sin(angle) reaches the result unrounded: q = (w, 1, 0, 0)
        // gives it in x.
        const auto logInput = [](float w) {
            Quaternion q;
            q.w = w;
            q.x = 1.0f;
            q.y = 0.0f;
            q.z = 0.0f;
            return q;
        };
        const auto expInput = [](float x) {
            Quaternion q;
            q.w = 0.0f;
            q.x = x;
            q.y = 0.0f;
            q.z = 0.0f;
            return q;
        };
        std::vector<ExhaustiveForm> forms = {
            {"quat-log",
             [&](float w, float* out) {
                 Quaternion result;
                 old_forms::QuatLog(result, logInput(w), false);
                 StoreQuat(result, out);
             },
             [&](float w, float* out) {
                 Quaternion result;
                 ThornMath::QuatLog(result, logInput(w));
                 StoreQuat(result, out);
             },
             0x00000000u, 0x3f7fffffu, true},
            {"quat-log-rounded-scale",
             [&](float w, float* out) {
                 Quaternion result;
                 old_forms::QuatLog(result, logInput(w), true);
                 StoreQuat(result, out);
             },
             [&](float w, float* out) {
                 Quaternion result;
                 ThornMath::QuatLog(result, logInput(w));
                 StoreQuat(result, out);
             },
             0x00000000u, 0x3f7fffffu, true},
            {"quat-exp",
             [&](float x, float* out) {
                 Quaternion result;
                 old_forms::QuatExp(result, expInput(x), false);
                 StoreQuat(result, out);
             },
             [&](float x, float* out) {
                 Quaternion result;
                 ThornMath::QuatExp(result, expInput(x));
                 StoreQuat(result, out);
             },
             0x00000000u, 0x7fffffffu, false},
            {"quat-exp-first-control",
             [&](float x, float* out) {
                 Quaternion result;
                 old_forms::QuatFirstControlExp(result, expInput(x));
                 StoreQuat(result, out);
             },
             [&](float x, float* out) {
                 Quaternion result;
                 ThornMath::QuatExp(result, expInput(x));
                 StoreQuat(result, out);
             },
             // From a norm of 2^115 on the float scale sin / norm can be subnormal.
             0x00000000u, 0x7fffffffu, false, 0x79000000u},
        };
        for (const ExhaustiveForm& form : forms)
        {
            if (!g_Only.empty() && std::strncmp(form.Name, g_Only.c_str(), g_Only.size()) != 0)
                continue;
            RunExhaustive(form);
        }
    }
} // namespace

int main(int argc, char** argv)
{
    const char* stockPath = nullptr;
    const char* outPath = nullptr;
    bool exhaustive = false;
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--cases" && index + 1 < argc)
            g_Cases = std::atoi(argv[++index]);
        else if (argument == "--only" && index + 1 < argc)
            g_Only = argv[++index];
        else if (argument == "--stock" && index + 1 < argc)
            stockPath = argv[++index];
        else if (argument == "--out" && index + 1 < argc)
            outPath = argv[++index];
        else if (argument == "--exhaustive")
            exhaustive = true;
        else
        {
            std::fprintf(stderr, "unknown argument %s\n", argument.c_str());
            return 2;
        }
    }
    if (outPath != nullptr)
    {
        g_Out = std::fopen(outPath, "w");
        if (g_Out == nullptr)
        {
            std::fprintf(stderr, "cannot write %s\n", outPath);
            return 2;
        }
    }
    if (stockPath != nullptr)
        ReadStock(stockPath);

    AddSplineChecks();
    AddNormalizeChecks();
    AddCurveChecks();
    AddQuaternionChecks();
    AddPlaybackChecks();
    AddPathFrameChecks();
    AddSlerpWeightChecks();

    for (FpuMode mode : {PC24, PC53})
    {
        for (const Check& check : g_Checks)
        {
            if (!g_Only.empty() && check.Name.compare(0, g_Only.size(), g_Only) != 0)
                continue;
            RunCheck(check, mode);
        }
    }
    if (exhaustive)
        RunExhaustiveChecks();
    Print("result %s\n", g_PcFailed ? "pc24 differences" : "pc24 same");
    if (g_Out != stdout)
        std::fclose(g_Out);
    return g_PcFailed ? 1 : 0;
}
