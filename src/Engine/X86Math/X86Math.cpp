// The 3DMathEngine component: matrix, transform, quaternion and vector operations behind
// CI3DMathEngine, with a fast reciprocal square root table.
//
// One object serves both CI3DMathEngine and the component factory (two vtables). Results follow
// fixed x87 operation orders, so several functions use inline assembly. The ABI is
// src/include/X86Math/X86Math.h and Math3D.h; docs/re/x86math.md describes how callers obtain the engine.
//
// Retail: x86math.dll.

#include "X86Math/X86Math.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <new>

#include "DACOM/CallDacomStricmp.h"

// Types and helpers local to this file.
namespace
{
    const char COMPONENT_NAME[] = "3DMathEngine";
    const char* s_ImplementationID = "x86";
    const float MIN_DET = 1e-8f;
    const unsigned int REGISTER_PRIORITY = 0x40000000;
    // The factory compares exactly 13 bytes (12 chars + NUL) of the interface name.
    const unsigned int COMPONENT_NAME_BYTES = 13;
    static_assert(sizeof(COMPONENT_NAME) == COMPONENT_NAME_BYTES, "CMPSB ECX=0xD");

    // The fields of a float's bits.
    constexpr unsigned int FLOAT_EXPONENT_SHIFT = 23;
    constexpr unsigned int FLOAT_EXPONENT_MASK = 0xFF;
    constexpr unsigned int FLOAT_SIGN_EXPONENT_MASK = 0xFF800000;

    // s_InvSqrtTable has one entry per value of a float's lowest exponent bit and top nine
    // mantissa bits: (bits >> INV_SQRT_INDEX_SHIFT) & INV_SQRT_INDEX_MASK.
    constexpr unsigned int INV_SQRT_TABLE_SIZE = 0x400;
    constexpr unsigned int INV_SQRT_INDEX_SHIFT = 14;
    constexpr unsigned int INV_SQRT_INDEX_MASK = INV_SQRT_TABLE_SIZE - 1;

    // OR'd onto an index before the shift, these bits give the float in [0.5, 2) that the entry
    // stands for (0xFC00 << 14 is 0x3F000000, the bits of 0.5f).
    constexpr unsigned int INV_SQRT_SAMPLE_HIGH_BITS = 0xFC00;

    // An entry is the reciprocal root's mantissa from bit 15 up, rounded with the bias.
    constexpr unsigned int INV_SQRT_BYTE_SHIFT = 15;
    constexpr unsigned int INV_SQRT_BYTE_ROUNDING = 0x2000;

    // The entry of mantissa 1.0 with an odd exponent field (X = 1.0, 4.0, ...).
    constexpr unsigned int INV_SQRT_ONE_INDEX = 0x200;

    // The first guess's sign and exponent field: 0x5F000000 (biased exponent 190, that is
    // 127 + 127 / 2) minus half the input's biased exponent.
    constexpr unsigned int INV_SQRT_GUESS_EXPONENT_BASE = 0x5F000000;

    // Reciprocal square root mantissa bytes.
    unsigned char s_InvSqrtTable[INV_SQRT_TABLE_SIZE];

    // Called from DllMain. Fills every entry: the x87 square root, 1.0 in double divided by it,
    // rounded to float, then (bits + INV_SQRT_BYTE_ROUNDING) >> INV_SQRT_BYTE_SHIFT.
    // Retail: 0x06f71010
    void BuildInvSqrtTable()
    {
        const double one = 1.0;
        for (unsigned int index = 0; index < INV_SQRT_TABLE_SIZE; ++index)
        {
            unsigned int bits = (index | INV_SQRT_SAMPLE_HIGH_BITS) << INV_SQRT_INDEX_SHIFT;
            unsigned int recipBits = 0;
            __asm
            {
                fld dword ptr [bits]
                fsqrt
                fdivr qword ptr [one]
                fstp dword ptr [recipBits]
            }
            s_InvSqrtTable[index] =
                (unsigned char)((recipBits + INV_SQRT_BYTE_ROUNDING) >> INV_SQRT_BYTE_SHIFT);
        }
        // The computed byte of the mantissa-1.0 entry wraps to 0x00 and is patched to 0xFF.
        s_InvSqrtTable[INV_SQRT_ONE_INDEX] = 0xFF;
    }

    // Use the exponent and table byte as a first guess, then apply two Newton steps.
    float TableInvSqrt(float x)
    {
        union
        {
            unsigned int bits;
            float value;
        } pun;
        pun.value = x;
        unsigned int exponent = (pun.bits >> FLOAT_EXPONENT_SHIFT) & FLOAT_EXPONENT_MASK;
        const unsigned int tableIndex = (pun.bits >> INV_SQRT_INDEX_SHIFT) & INV_SQRT_INDEX_MASK;
        unsigned int guess = (INV_SQRT_GUESS_EXPONENT_BASE - (exponent << (FLOAT_EXPONENT_SHIFT - 1))) &
                             FLOAT_SIGN_EXPONENT_MASK;
        guess |= (unsigned int)s_InvSqrtTable[tableIndex] << INV_SQRT_BYTE_SHIFT;
        pun.bits = guess;
        float y = pun.value;
        y = (3.0f - y * y * x) * y * 0.5f;
        y = (3.0f - y * y * x) * y * 0.5f;
        return y;
    }

    // Body shared by Rotate and TransformMatrix, on x87. Each component is stored before the
    // next one reads the source, also when dst aliases source.
    // Retail: 0x06f71830
    void MulVecByMatrix(Vector& dst, const Matrix& mat, const Vector& source)
    {
        float* resultVector = &dst.x;
        const float* matrixValues = &mat.e[0][0];
        const float* sourceVector = &source.x;
        __asm
        {
            mov ecx, matrixValues
            mov eax, sourceVector
            mov edx, resultVector
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fld dword ptr [ecx]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.x
            fld dword ptr [ecx + 014h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 0ch]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 010h]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.y
            fld dword ptr [ecx + 020h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 018h]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 01ch]
            fmul dword ptr [eax]Vector.y
            xor eax, eax
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.z
        }
    }

    // Shared InverseRotate/TransposeTransform body. Each
    // output float is stored before the next component reads the source.
    // Retail: 0x06f718f0
    void MulVecByTranspose(Vector& dst, const Matrix& mat, const Vector& source)
    {
        float* resultVector = &dst.x;
        const float* matrixValues = &mat.e[0][0];
        const float* sourceVector = &source.x;
        __asm
        {
            mov ecx, matrixValues
            mov eax, sourceVector
            mov edx, resultVector
            fld dword ptr [ecx + 018h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 0ch]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fld dword ptr [ecx]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.x
            fld dword ptr [ecx + 01ch]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 010h]
            fmul dword ptr [eax]Vector.y
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.y
            fld dword ptr [ecx + 020h]
            fmul dword ptr [eax]Vector.z
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax]Vector.x
            faddp st(1), st(0)
            fld dword ptr [ecx + 014h]
            fmul dword ptr [eax]Vector.y
            xor eax, eax
            faddp st(1), st(0)
            fstp dword ptr [edx]Vector.z
        }
    }

    void TransposeMatrix(Matrix& dst, const Matrix& source)
    {
        dst.e[0][0] = source.e[0][0];
        dst.e[0][1] = source.e[1][0];
        dst.e[0][2] = source.e[2][0];
        dst.e[1][0] = source.e[0][1];
        dst.e[1][1] = source.e[1][1];
        dst.e[1][2] = source.e[2][1];
        dst.e[2][0] = source.e[0][2];
        dst.e[2][1] = source.e[1][2];
        dst.e[2][2] = source.e[2][2];
    }

    // Apply the scale to each cofactor as it is written, one column at a time.
    void WriteAdjugate(Matrix& dst, const Matrix& source, float scale)
    {
        dst.e[0][0] = (source.e[1][1] * source.e[2][2] - source.e[1][2] * source.e[2][1]) * scale;
        dst.e[1][0] = -(source.e[1][0] * source.e[2][2] - source.e[1][2] * source.e[2][0]) * scale;
        dst.e[2][0] = (source.e[1][0] * source.e[2][1] - source.e[1][1] * source.e[2][0]) * scale;
        dst.e[0][1] = -(source.e[0][1] * source.e[2][2] - source.e[0][2] * source.e[2][1]) * scale;
        dst.e[1][1] = (source.e[0][0] * source.e[2][2] - source.e[0][2] * source.e[2][0]) * scale;
        dst.e[2][1] = -(source.e[0][0] * source.e[2][1] - source.e[0][1] * source.e[2][0]) * scale;
        dst.e[0][2] = (source.e[0][1] * source.e[1][2] - source.e[0][2] * source.e[1][1]) * scale;
        dst.e[1][2] = -(source.e[0][0] * source.e[1][2] - source.e[0][2] * source.e[1][0]) * scale;
        dst.e[2][2] = (source.e[0][0] * source.e[1][1] - source.e[0][1] * source.e[1][0]) * scale;
    }

    // Dot product with one matrix row. Each coefficient is classed as zero, one or other, and
    // the class triple picks one of FAST_DOT_KERNEL_COUNT kernels that skip the needless multiplies and adds.
    // Only TransformListMatrix and TransformListXform use it. A kernel takes the vector and
    // leaves its result on the x87 stack.
    struct FastDot
    {
        float a;
        float b;
        float c;
        float (FastDot::*kernel)(const Vector* vec);
        int savedOps;

        float FastDotZZZ(const Vector* vec);
        float FastDotZZO(const Vector* vec);
        float FastDotZZG(const Vector* vec);
        float FastDotZOZ(const Vector* vec);
        float FastDotZOO(const Vector* vec);
        float FastDotZOG(const Vector* vec);
        float FastDotZGZ(const Vector* vec);
        float FastDotZGO(const Vector* vec);
        float FastDotZGG(const Vector* vec);
        float FastDotOZZ(const Vector* vec);
        float FastDotOZO(const Vector* vec);
        float FastDotOZG(const Vector* vec);
        float FastDotOOZ(const Vector* vec);
        float FastDotOOO(const Vector* vec);
        float FastDotOOG(const Vector* vec);
        float FastDotOGZ(const Vector* vec);
        float FastDotOGO(const Vector* vec);
        float FastDotOGG(const Vector* vec);
        float FastDotGZZ(const Vector* vec);
        float FastDotGZO(const Vector* vec);
        float FastDotGZG(const Vector* vec);
        float FastDotGOZ(const Vector* vec);
        float FastDotGOO(const Vector* vec);
        float FastDotGOG(const Vector* vec);
        float FastDotGGZ(const Vector* vec);
        float FastDotGGO(const Vector* vec);
        float FastDotGGG(const Vector* vec);
    };

    typedef float (FastDot::*FastDotKernel)(const Vector* vec);

    // The class of a row coefficient: one digit of the kernel index, zero (Z), one (O) or
    // general (G).
    enum LaneClass
    {
        LANE_ZERO = 0,
        LANE_ONE = 1,
        LANE_GENERAL = 2,
        LANE_CLASS_COUNT = 3
    };

    // One kernel per class triple.
    constexpr int FAST_DOT_KERNEL_COUNT = LANE_CLASS_COUNT * LANE_CLASS_COUNT * LANE_CLASS_COUNT;

    // The kernels are used when the three rows together save at least this many operations.
    constexpr int FAST_DOT_MIN_SAVED_OPS = 4;

    int ClassifyLane(float x)
    {
        if (x == 0.0f)
            return LANE_ZERO;
        if (x == 1.0f)
            return LANE_ONE;
        return LANE_GENERAL;
    }

    // All three coefficients are zero: the result is +0.0.
    __declspec(naked) float FastDot::FastDotZZZ(const Vector* /*Vec*/)
    {
        __asm
        {
            fldz
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZZO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZZG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZOZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZOO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZOG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZGZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZGO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            fadd dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotZGG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            faddp st(1), st
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOZZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOZO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOZG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOOZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOOO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.y
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOOG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fadd dword ptr [eax]Vector.y
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOGZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOGO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            fadd dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotOGG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            faddp st(1), st
            fadd dword ptr [eax]Vector.x
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGZZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGZO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            fadd dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGZG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            faddp st(1), st
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGOZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGOO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            fadd dword ptr [eax]Vector.z
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGOG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            faddp st(1), st
            fadd dword ptr [eax]Vector.y
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGGZ(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            faddp st(1), st
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGGO(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            faddp st(1), st
            fadd dword ptr [eax]Vector.z
            ret 4
        }
    }
    __declspec(naked) float FastDot::FastDotGGG(const Vector* /*Vec*/)
    {
        __asm
        {
            mov eax, dword ptr [esp + 4]
            fld dword ptr [eax]Vector.z
            fmul dword ptr [ecx]FastDot.c
            fld dword ptr [eax]Vector.y
            fmul dword ptr [ecx]FastDot.b
            faddp st(1), st
            fld dword ptr [eax]Vector.x
            fmul dword ptr [ecx]FastDot.a
            faddp st(1), st
            ret 4
        }
    }

    const FastDotKernel FAST_DOT_KERNELS[FAST_DOT_KERNEL_COUNT] = {
        &FastDot::FastDotZZZ, &FastDot::FastDotZZO, &FastDot::FastDotZZG, &FastDot::FastDotZOZ,
        &FastDot::FastDotZOO, &FastDot::FastDotZOG, &FastDot::FastDotZGZ, &FastDot::FastDotZGO,
        &FastDot::FastDotZGG, &FastDot::FastDotOZZ, &FastDot::FastDotOZO, &FastDot::FastDotOZG,
        &FastDot::FastDotOOZ, &FastDot::FastDotOOO, &FastDot::FastDotOOG, &FastDot::FastDotOGZ,
        &FastDot::FastDotOGO, &FastDot::FastDotOGG, &FastDot::FastDotGZZ, &FastDot::FastDotGZO,
        &FastDot::FastDotGZG, &FastDot::FastDotGOZ, &FastDot::FastDotGOO, &FastDot::FastDotGOG,
        &FastDot::FastDotGGZ, &FastDot::FastDotGGO, &FastDot::FastDotGGG};

    const int FAST_DOT_SAVED_OPS[FAST_DOT_KERNEL_COUNT] = {5, 5, 4, 5, 4, 3, 4, 3, 2, 5, 4, 3, 4, 3, 2, 3, 2, 1, 4, 3, 2, 3, 2, 1, 2, 1, 0};

    static_assert(sizeof(FastDotKernel) == 4, "MSVC simple-class member pointer is a code address");

    // The kernel's result is stored straight to dst.
    void StoreKernelPlain(FastDot& dot, const Vector* src, float* dst)
    {
        *dst = (dot.*dot.kernel)(src);
    }

    void StoreKernelAdd(FastDot& dot, const Vector* src, float* dst, const float* addend)
    {
        *dst = (dot.*dot.kernel)(src) + *addend;
    }

    // Select the row's kernel and the number of arithmetic operations it saves per vector.
    // Retail: 0x06f71af0
    void BindFastDot(FastDot& dot, float a, float b, float c)
    {
        dot.a = a;
        dot.b = b;
        dot.c = c;
        const int kernelID = ClassifyLane(a) * (LANE_CLASS_COUNT * LANE_CLASS_COUNT) +
                             ClassifyLane(b) * LANE_CLASS_COUNT + ClassifyLane(c);
        dot.savedOps = FAST_DOT_SAVED_OPS[kernelID];
        dot.kernel = FAST_DOT_KERNELS[kernelID];
    }

    // Use specialized kernels only when the three rows together save at least four operations.
    void TransformListFast(Vector* dst, const Matrix& mat, const Vector* source, int count,
                           const Vector* translation)
    {
        FastDot row0;
        FastDot row1;
        FastDot row2;
        BindFastDot(row0, mat.e[0][0], mat.e[0][1], mat.e[0][2]);
        BindFastDot(row1, mat.e[1][0], mat.e[1][1], mat.e[1][2]);
        BindFastDot(row2, mat.e[2][0], mat.e[2][1], mat.e[2][2]);

        const Vector* end = source + count;
        const Vector* src = source;
        Vector* out = dst;

        if (row0.savedOps + row1.savedOps + row2.savedOps < FAST_DOT_MIN_SAVED_OPS)
        {
            while (src < end)
            {
                const float x = src->x;
                const float y = src->y;
                const float z = src->z;
                if (translation != nullptr)
                {
                    // Row 0 adds X/Z/Y. Rows 1 and 2 add Z/Y/X.
                    // Each destination is written before reading the next row.
                    out->x = ((x * mat.e[0][0] + z * mat.e[0][2]) +
                              y * mat.e[0][1]) + translation->x;
                    out->y = ((z * mat.e[1][2] + y * mat.e[1][1]) +
                              x * mat.e[1][0]) + translation->y;
                    out->z = ((z * mat.e[2][2] + y * mat.e[2][1]) +
                              x * mat.e[2][0]) + translation->z;
                }
                else
                {
                    // Z/Y/X addition order, one final float store.
                    *out = {(z * mat.e[0][2] + y * mat.e[0][1]) + x * mat.e[0][0],
                            (z * mat.e[1][2] + y * mat.e[1][1]) + x * mat.e[1][0],
                            (z * mat.e[2][2] + y * mat.e[2][1]) + x * mat.e[2][0]};
                }
                ++src;
                ++out;
            }
            return;
        }

        if (translation != nullptr)
        {
            while (src < end)
            {
                StoreKernelAdd(row0, src, &out->x, &translation->x);
                StoreKernelAdd(row1, src, &out->y, &translation->y);
                StoreKernelAdd(row2, src, &out->z, &translation->z);
                ++src;
                ++out;
            }
            return;
        }

        while (src < end)
        {
            StoreKernelPlain(row0, src, &out->x);
            StoreKernelPlain(row1, src, &out->y);
            StoreKernelPlain(row2, src, &out->z);
            ++src;
            ++out;
        }
    }
} // namespace

struct CMathEngine final : CI3DMathEngine, IComponentFactory
{
    Genresult DACOM_API QueryInterface(const char* /*Iid*/, void** out) override
    {
        if (out != nullptr)
            *out = nullptr;
        return GR_GENERIC;
    }

    unsigned long DACOM_API AddRef() override { return 1; }
    unsigned long DACOM_API Release() override { return 1; }

    // The factory returns its own math interface for an unspecified implementation or x86.
    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
    {
        if (instance == nullptr)
            return GR_INVALID_PARMS;
        *instance = nullptr;

        MathDesc* info = static_cast<MathDesc*>(desc);
        if (info == nullptr || info->InterfaceName == nullptr)
            return GR_INVALID_PARMS;

        if (info->Size != sizeof(MathDesc) ||
            std::memcmp(info->InterfaceName, COMPONENT_NAME, COMPONENT_NAME_BYTES) != 0)
            return GR_INTERFACE_UNSUPPORTED;

        if (info->implementation != nullptr && CallDacomStricmp(info->implementation, s_ImplementationID) != 0)
            return GR_INTERFACE_UNSUPPORTED;

        AddRef();
        *instance = static_cast<CI3DMathEngine*>(this);
        return GR_OK;
    }

    // Leave the unscaled adjugate in dst when the determinant fails the threshold test.
    Genresult DACOM_API Inverse(Matrix& dst, const Matrix& source) override
    {
        const float determinant = Det(source);
        if (std::fabs(determinant) > MIN_DET)
        {
            WriteAdjugate(dst, source, 1.0f / determinant);
            return GR_OK;
        }
        WriteAdjugate(dst, source, 1.0f);
        return GR_INVALID_PARMS;
    }

    Genresult DACOM_API Scale(Matrix& dst, const Matrix& source, float scale) override
    {
        for (int row = 0; row < 3; ++row)
        {
            for (int col = 0; col < 3; ++col)
                dst.e[row][col] = source.e[row][col] * scale;
        }
        return GR_OK;
    }

    float DACOM_API Det(const Matrix& source) override
    {
        return source.e[0][0] * source.e[1][1] * source.e[2][2] +
               source.e[0][1] * source.e[1][2] * source.e[2][0] +
               source.e[0][2] * source.e[1][0] * source.e[2][1] -
               source.e[0][0] * source.e[1][2] * source.e[2][1] -
               source.e[0][1] * source.e[1][0] * source.e[2][2] -
               source.e[0][2] * source.e[1][1] * source.e[2][0];
    }

    Genresult DACOM_API MulQuat(Quaternion& dst, const Quaternion& a, const Quaternion& b) override
    {
        dst.w = a.w * b.w - (a.x * b.x + a.y * b.y + a.z * b.z);
        dst.x = a.w * b.x + b.w * a.x + (a.y * b.z - a.z * b.y);
        dst.y = a.w * b.y + b.w * a.y + (a.z * b.x - a.x * b.z);
        dst.z = a.w * b.z + b.w * a.z + (a.x * b.y - a.y * b.x);
        return GR_OK;
    }

    // Retail: 0x06f716f0
    Genresult DACOM_API MulTransform(Transform& dst, const Transform& a, const Transform& b) override
    {
        // Rows and translation interleave in a fixed order, with a fixed x87 sum order.
        // Input words are read after each output store, also when the arguments alias.
        float* resultTransform = &dst.rotation.e[0][0];
        const float* leftTransform = &a.rotation.e[0][0];
        const float* rightTransform = &b.rotation.e[0][0];
        __asm
        {
            mov eax, leftTransform
            mov ecx, rightTransform
            mov edx, resultTransform
            fld dword ptr [eax]
            fmul dword ptr [ecx]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 0ch]
            faddp st(1), st(0)
            fld dword ptr [ecx + 018h]
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fstp dword ptr [edx]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 010h]
            fld dword ptr [ecx + 01ch]
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax]
            faddp st(1), st(0)
            fstp dword ptr [edx + 4]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 014h]
            fld dword ptr [ecx + 020h]
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax]
            faddp st(1), st(0)
            fstp dword ptr [edx + 8]
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx]Transform.translation.y
            fld dword ptr [ecx]Transform.translation.z
            fmul dword ptr [eax + 8]
            faddp st(1), st(0)
            fld dword ptr [ecx]Transform.translation.x
            fmul dword ptr [eax]
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.x
            fstp dword ptr [edx]Transform.translation.x
            fld dword ptr [eax + 010h]
            fmul dword ptr [ecx + 0ch]
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx]
            faddp st(1), st(0)
            fld dword ptr [eax + 014h]
            fmul dword ptr [ecx + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 0ch]
            fld dword ptr [eax + 014h]
            fmul dword ptr [ecx + 01ch]
            fld dword ptr [eax + 010h]
            fmul dword ptr [ecx + 010h]
            faddp st(1), st(0)
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx + 4]
            faddp st(1), st(0)
            fstp dword ptr [edx + 010h]
            fld dword ptr [eax + 014h]
            fmul dword ptr [ecx + 020h]
            fld dword ptr [eax + 010h]
            fmul dword ptr [ecx + 014h]
            faddp st(1), st(0)
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx + 8]
            faddp st(1), st(0)
            fstp dword ptr [edx + 014h]
            fld dword ptr [ecx]Transform.translation.z
            fmul dword ptr [eax + 014h]
            fld dword ptr [ecx]Transform.translation.y
            fmul dword ptr [eax + 010h]
            faddp st(1), st(0)
            fld dword ptr [ecx]Transform.translation.x
            fmul dword ptr [eax + 0ch]
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.y
            fstp dword ptr [edx]Transform.translation.y
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx + 0ch]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx + 018h]
            faddp st(1), st(0)
            fld dword ptr [ecx]
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 018h]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx + 01ch]
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx + 010h]
            faddp st(1), st(0)
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 01ch]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx + 020h]
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx + 014h]
            faddp st(1), st(0)
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fstp dword ptr [edx + 020h]
            fld dword ptr [eax + 020h]
            fmul dword ptr [ecx]Transform.translation.z
            fld dword ptr [eax + 01ch]
            fmul dword ptr [ecx]Transform.translation.y
            faddp st(1), st(0)
            fld dword ptr [ecx]Transform.translation.x
            fmul dword ptr [eax + 018h]
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.z
            xor eax, eax
            fstp dword ptr [edx]Transform.translation.z
        }
        return GR_OK;
    }

    // Retail: 0x06f71670
    Genresult DACOM_API MulMatrix(Matrix& dst, const Matrix& a, const Matrix& b) override
    {
        // x87 loop in a fixed product, add and store order; when the arguments alias, each
        // result write is visible to the reads after it.
        float* resultMatrix = &dst.e[0][0];
        const float* leftMatrix = &a.e[0][0];
        const float* rightMatrix = &b.e[0][0];
        __asm
        {
            mov edx, resultMatrix
            mov ecx, rightMatrix
            mov edi, leftMatrix
            mov esi, edx
            sub esi, edi
            lea eax, [edi + 4]
            mov edi, 3
        MatrixRowLoop:
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx + 18h]
            fld dword ptr [ecx + 0ch]
            fmul dword ptr [eax]
            add eax, 0ch
            add edx, 0ch
            dec edi
            faddp st(1), st(0)
            fld dword ptr [eax - 10h]
            fmul dword ptr [ecx]
            faddp st(1), st(0)
            fstp dword ptr [edx - 0ch]
            fld dword ptr [ecx + 4]
            fmul dword ptr [eax - 10h]
            fld dword ptr [eax - 8]
            fmul dword ptr [ecx + 1ch]
            faddp st(1), st(0)
            fld dword ptr [ecx + 10h]
            fmul dword ptr [eax - 0ch]
            faddp st(1), st(0)
            fstp dword ptr [esi + eax - 0ch]
            fld dword ptr [ecx + 8]
            fmul dword ptr [eax - 10h]
            fld dword ptr [eax - 8]
            fmul dword ptr [ecx + 20h]
            faddp st(1), st(0)
            fld dword ptr [ecx + 14h]
            fmul dword ptr [eax - 0ch]
            faddp st(1), st(0)
            fstp dword ptr [edx - 4]
            jnz MatrixRowLoop
        }
        return GR_OK;
    }

    // Multiply the source vector by the quaternion on the left and its conjugate on the right.
    Genresult DACOM_API TransformQuat(Vector& dst, const Quaternion& quat, const Vector& source) override
    {
        const float dotVv = quat.x * quat.x + quat.y * quat.y + quat.z * quat.z;
        const float scale = quat.w * quat.w - dotVv;
        const float dotQv = quat.x * source.x + quat.y * source.y + quat.z * source.z;
        const float crossX = quat.y * source.z - quat.z * source.y;
        const float crossY = quat.z * source.x - quat.x * source.z;
        const float crossZ = quat.x * source.y - quat.y * source.x;
        dst.x = source.x * scale + quat.x * (2.0f * dotQv) + crossX * (quat.w * 2.0f);
        dst.y = source.y * scale + quat.y * (2.0f * dotQv) + crossY * (quat.w * 2.0f);
        dst.z = source.z * scale + quat.z * (2.0f * dotQv) + crossZ * (quat.w * 2.0f);
        return GR_OK;
    }

    // Retail: 0x06f71890
    Genresult DACOM_API TransformXform(Vector& dst, const Transform& xform, const Vector& source) override
    {
        // The translation is added while each dot product is still in extended precision,
        // then that component is stored before the next source read.
        float* resultVector = &dst.x;
        const float* transformValues = &xform.rotation.e[0][0];
        const float* sourceVector = &source.x;
        __asm
        {
            mov eax, transformValues
            mov ecx, sourceVector
            mov edx, resultVector
            fld dword ptr [eax + 8]
            fmul dword ptr [ecx]Vector.z
            fld dword ptr [eax + 4]
            fmul dword ptr [ecx]Vector.y
            faddp st(1), st(0)
            fld dword ptr [eax]
            fmul dword ptr [ecx]Vector.x
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.x
            fstp dword ptr [edx]Vector.x
            fld dword ptr [eax + 14h]
            fmul dword ptr [ecx]Vector.z
            fld dword ptr [eax + 0ch]
            fmul dword ptr [ecx]Vector.x
            faddp st(1), st(0)
            fld dword ptr [eax + 10h]
            fmul dword ptr [ecx]Vector.y
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.y
            fstp dword ptr [edx]Vector.y
            fld dword ptr [eax + 20h]
            fmul dword ptr [ecx]Vector.z
            fld dword ptr [eax + 18h]
            fmul dword ptr [ecx]Vector.x
            faddp st(1), st(0)
            fld dword ptr [eax + 1ch]
            fmul dword ptr [ecx]Vector.y
            faddp st(1), st(0)
            fadd dword ptr [eax]Transform.translation.z
            fstp dword ptr [edx]Vector.z
        }
        return GR_OK;
    }

    Genresult DACOM_API TransformMatrix(Vector& dst, const Matrix& mat, const Vector& source) override
    {
        MulVecByMatrix(dst, mat, source);
        return GR_OK;
    }

    Genresult DACOM_API Rotate(Vector& dst, const Transform& xform, const Vector& source) override
    {
        MulVecByMatrix(dst, xform.rotation, source);
        return GR_OK;
    }

    Genresult DACOM_API InverseRotate(Vector& dst, const Transform& xform, const Vector& source) override
    {
        MulVecByTranspose(dst, xform.rotation, source);
        return GR_OK;
    }

    Genresult DACOM_API TransposeTransform(Vector& dst, const Matrix& mat, const Vector& source) override
    {
        MulVecByTranspose(dst, mat, source);
        return GR_OK;
    }

    Genresult DACOM_API InverseTransform(Vector& dst, const Transform& xform, const Vector& source) override
    {
        const Vector delta = {source.x - xform.translation.x, source.y - xform.translation.y,
                               source.z - xform.translation.z};
        MulVecByTranspose(dst, xform.rotation, delta);
        return GR_OK;
    }

    // An exact zero translation selects the matrix path, which has its own addition order.
    // Retail: 0x06f71fb0
    Genresult DACOM_API TransformListXform(Vector* dst, const Transform& xform, const Vector* source,
                                           int count) override
    {
        if (xform.translation.x == 0.0f && xform.translation.y == 0.0f && xform.translation.z == 0.0f)
            return TransformListMatrix(dst, xform.rotation, source, count);

        TransformListFast(dst, xform.rotation, source, count, &xform.translation);
        return GR_OK;
    }

    // Retail: 0x06f719b0
    Genresult DACOM_API TransformListMatrix(Vector* dst, const Matrix& mat, const Vector* source,
                                            int count) override
    {
        TransformListFast(dst, mat, source, count, nullptr);
        return GR_OK;
    }

    Genresult DACOM_API TransposeTransformList(Vector* dst, const Matrix& mat, const Vector* source,
                                               int count) override
    {
        Matrix transposed;
        TransposeMatrix(transposed, mat);
        return TransformListMatrix(dst, transposed, source, count);
    }

    // Rotate the negative translation once for the whole list.
    Genresult DACOM_API InverseTransformList(Vector* dst, const Transform& xform, const Vector* source,
                                             int count) override
    {
        Vector negTranslation = {-xform.translation.x, -xform.translation.y, -xform.translation.z};
        Vector invTranslation;
        MulVecByTranspose(invTranslation, xform.rotation, negTranslation);

        Transform inverse;
        std::memset(&inverse, 0, sizeof(inverse));
        TransposeMatrix(inverse.rotation, xform.rotation);
        inverse.translation = invTranslation;
        return TransformListXform(dst, inverse, source, count);
    }

    // A positive trace gives the scalar component first. Otherwise start with the largest
    // diagonal entry to avoid dividing by a near-zero scalar for a half turn.
    // Retail: 0x06f72290
    Genresult DACOM_API MatrixToQuaternion(Quaternion& dst, const Matrix& source) override
    {
        const Matrix* sourceMatrix = &source;
        Quaternion* destinationQuat = &dst;
        const float zero = 0.0f;
        const float one = 1.0f;
        const float half = 0.5f;
        static const int nextAxis[3] = {1, 2, 0};
        // The trace, root and reciprocal stay on x87; only the four destination writes round
        // to float. Each of the three comparisons takes the not-greater branch, which includes
        // unordered. Each branch keeps its own store and read order for an aliased source and
        // output.
        __asm
        {
            mov ecx, sourceMatrix
            mov edi, destinationQuat
            fld dword ptr [ecx + 10h]
            fadd dword ptr [ecx]
            fadd dword ptr [ecx + 20h]
            fcom zero
            fnstsw ax
            and eax, 4100h
            jnz MatrixQuatNotPositive
            fadd one
            fsqrt
            fld half
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.w
            fdivr half
            fld dword ptr [ecx + 1ch]
            fsub dword ptr [ecx + 14h]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.x
            fld dword ptr [ecx + 8]
            fsub dword ptr [ecx + 18h]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.y
            fld dword ptr [ecx + 0ch]
            fsub dword ptr [ecx + 4]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.z
            fstp st(0)
            jmp MatrixQuatDone
        MatrixQuatNotPositive:
            fstp st(0)
            fld dword ptr [ecx + 10h]
            fcomp dword ptr [ecx]
            xor edx, edx
            fnstsw ax
            and eax, 4100h
            jnz MatrixQuatSecondDiagonal
            mov edx, 1
        MatrixQuatSecondDiagonal:
            fld dword ptr [ecx + 20h]
            mov eax, edx
            shl eax, 4
            fcomp dword ptr [ecx + eax]
            fnstsw ax
            and eax, 4100h
            jnz MatrixQuatIndices
            mov edx, 2
        MatrixQuatIndices:
            mov eax, dword ptr nextAxis[edx * 4]
            mov esi, dword ptr nextAxis[eax * 4]
            mov ebx, esi
            shl ebx, 4
            fld dword ptr [ecx + ebx]
            mov ebx, eax
            shl ebx, 4
            fadd dword ptr [ecx + ebx]
            mov ebx, edx
            shl ebx, 4
            fsubr dword ptr [ecx + ebx]
            fadd one
            fsqrt
            fld half
            fmul st(0), st(1)
            fstp dword ptr [edi + edx * 4]Quaternion.x
            fdivr half
            lea ebx, [esi + esi * 2]
            add ebx, eax
            fld dword ptr [ecx + ebx * 4]
            lea ebx, [eax + eax * 2]
            add ebx, esi
            fsub dword ptr [ecx + ebx * 4]
            fmul st(0), st(1)
            fstp dword ptr [edi]Quaternion.w
            lea ebx, [edx + edx * 2]
            add ebx, eax
            fld dword ptr [ecx + ebx * 4]
            lea ebx, [eax + eax * 2]
            add ebx, edx
            fadd dword ptr [ecx + ebx * 4]
            fmul st(0), st(1)
            fstp dword ptr [edi + eax * 4]Quaternion.x
            lea ebx, [edx + edx * 2]
            add ebx, esi
            fld dword ptr [ecx + ebx * 4]
            lea ebx, [esi + esi * 2]
            add ebx, edx
            fadd dword ptr [ecx + ebx * 4]
            fmul st(0), st(1)
            fstp dword ptr [edi + esi * 4]Quaternion.x
            fstp st(0)
        MatrixQuatDone:
        }
        return GR_OK;
    }

    // Scale products by two divided by the quaternion's squared length.
    // Retail: 0x06f723c0
    Genresult DACOM_API QuaternionToMatrix(Matrix& dst, const Quaternion& quat) override
    {
        // S, Xs and selected products stay on x87; the
        // asymmetric float scratch stores are part of the arithmetic contract.
        float scratch[5];
        float zs;
        const float one = 1.0f;
        const float two = 2.0f;
        __asm
        {
            mov eax, quat
            lea edx, scratch
            fld dword ptr [eax]Quaternion.z
            fld dword ptr [eax]Quaternion.y
            fld dword ptr [eax]Quaternion.x
            fld dword ptr [eax]Quaternion.w
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fld st(4)
            fmul st(0), st(5)
            faddp st(1), st(0)
            fdivr two
            fstp st(4)
            fstp st(0)
            fstp st(0)
            fstp st(0)
            fld st(0)
            fmul dword ptr [eax]Quaternion.x
            fld st(1)
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [edx]
            fxch st(1)
            fmul dword ptr [eax]Quaternion.z
            fstp zs
            fld st(0)
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx]
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [edx + 8]
            fld zs
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [edx + 4]
            fmul dword ptr [eax]Quaternion.x
            fld dword ptr [edx]
            fmul dword ptr [eax]Quaternion.x
            fld zs
            fmul dword ptr [eax]Quaternion.x
            fld dword ptr [edx]
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [edx + 10h]
            fld zs
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [edx]
            fld zs
            fmul dword ptr [eax]Quaternion.z
            fld dword ptr [edx + 10h]
            // Every quaternion input read precedes the first output write.
            mov eax, dst
            fadd st(0), st(1)
            fsubr one
            fstp dword ptr [eax]
            fld st(2)
            fsub dword ptr [edx + 4]
            fstp dword ptr [eax + 4]
            fld st(1)
            fadd dword ptr [edx + 8]
            fstp dword ptr [eax + 8]
            fxch st(2)
            fadd dword ptr [edx + 4]
            fstp dword ptr [eax + 0ch]
            fxch st(1)
            fadd st(0), st(2)
            fsubr one
            fstp dword ptr [eax + 10h]
            fld dword ptr [edx]
            fsub dword ptr [edx + 0ch]
            fstp dword ptr [eax + 14h]
            fsub dword ptr [edx + 8]
            fstp dword ptr [eax + 18h]
            fld dword ptr [edx]
            fadd dword ptr [edx + 0ch]
            fstp dword ptr [eax + 1ch]
            fld dword ptr [edx + 10h]
            fadd st(0), st(1)
            fsubr one
            fstp dword ptr [eax + 20h]
            fstp st(0)
        }
        return GR_OK;
    }

    // Blend toward b or -b according to the dot product, then normalize the linear blend.
    // Retail: 0x06f724d0
    Genresult DACOM_API QuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, float t) override
    {
        // Normalized linear interpolation with fixed x87 terms, component store order and NaN
        // hemisphere selection. Inputs may alias dst. t is read from its own stack slot at each
        // multiply, so the word the caller pushed reaches the multiplies unchanged.
        static const float zero = 0.0f;
        static const float one = 1.0f;
        __asm
        {
            lea esi, t
            mov ecx, a
            mov edx, b
            fld dword ptr [ecx]Quaternion.y
            fmul dword ptr [edx]Quaternion.y
            fld dword ptr [ecx]Quaternion.x
            fmul dword ptr [edx]Quaternion.x
            faddp st(1), st(0)
            fld dword ptr [edx]Quaternion.z
            fmul dword ptr [ecx]Quaternion.z
            faddp st(1), st(0)
            fld dword ptr [ecx]Quaternion.w
            fmul dword ptr [edx]Quaternion.w
            faddp st(1), st(0)
            fcomp zero
            fnstsw ax
            test ah, 05h
            mov eax, dst
            // Less=01h (odd parity) falls through. Nonnegative=00h and
            // unordered=05h (even parity) take the forward branch.
            jp QuatForwardHemisphere
            fld dword ptr [ecx]Quaternion.w
            fadd dword ptr [edx]Quaternion.w
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.w
            fstp dword ptr [eax]Quaternion.w
            fld dword ptr [ecx]Quaternion.x
            fadd dword ptr [edx]Quaternion.x
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.x
            fstp dword ptr [eax]Quaternion.x
            fld dword ptr [ecx]Quaternion.y
            fadd dword ptr [edx]Quaternion.y
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.y
            fstp dword ptr [eax]Quaternion.y
            fld dword ptr [edx]Quaternion.z
            fadd dword ptr [ecx]Quaternion.z
            fmul dword ptr [esi]
            fsubr dword ptr [ecx]Quaternion.z
            jmp QuatNormalize
        QuatForwardHemisphere:
            fld dword ptr [edx]Quaternion.w
            fsub dword ptr [ecx]Quaternion.w
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.w
            fstp dword ptr [eax]Quaternion.w
            fld dword ptr [edx]Quaternion.x
            fsub dword ptr [ecx]Quaternion.x
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.x
            fstp dword ptr [eax]Quaternion.x
            fld dword ptr [edx]Quaternion.y
            fsub dword ptr [ecx]Quaternion.y
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.y
            fstp dword ptr [eax]Quaternion.y
            fld dword ptr [edx]Quaternion.z
            fsub dword ptr [ecx]Quaternion.z
            fmul dword ptr [esi]
            fadd dword ptr [ecx]Quaternion.z
        QuatNormalize:
            fstp dword ptr [eax]Quaternion.z
            fld dword ptr [eax]Quaternion.z
            fld dword ptr [eax]Quaternion.y
            fld dword ptr [eax]Quaternion.x
            fld dword ptr [eax]Quaternion.w
            fld st(0)
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fld st(4)
            fmul st(0), st(5)
            faddp st(1), st(0)
            fsqrt
            fstp st(4)
            fstp st(0)
            fstp st(0)
            fstp st(0)
            fdivr one
            fld st(0)
            fmul dword ptr [eax]Quaternion.w
            fstp dword ptr [eax]Quaternion.w
            fld st(0)
            fmul dword ptr [eax]Quaternion.x
            fstp dword ptr [eax]Quaternion.x
            fld st(0)
            fmul dword ptr [eax]Quaternion.y
            fstp dword ptr [eax]Quaternion.y
            fmul dword ptr [eax]Quaternion.z
            fstp dword ptr [eax]Quaternion.z
        }
        return GR_OK;
    }

    // Compute w from a separate expansion of the determinant. On failure, write all outputs
    // without dividing by the determinant.
    Genresult DACOM_API GeneralInverse(Transform& dst, float& w, const Transform& source) override
    {
        const float determinant = source.rotation.e[0][0] * (source.rotation.e[1][1] * source.rotation.e[2][2] -
                                                             source.rotation.e[2][1] * source.rotation.e[1][2]) -
                                  source.rotation.e[0][1] * (source.rotation.e[1][0] * source.rotation.e[2][2] -
                                                             source.rotation.e[2][0] * source.rotation.e[1][2]) +
                                  source.rotation.e[0][2] * (source.rotation.e[1][0] * source.rotation.e[2][1] -
                                                             source.rotation.e[2][0] * source.rotation.e[1][1]);

        Genresult result = GR_OK;
        float invDet = 1.0f;
        if (std::fabs(determinant) > MIN_DET)
            invDet = 1.0f / determinant;
        else
            result = GR_INVALID_PARMS;

        WriteAdjugate(dst.rotation, source.rotation, invDet);

        const Matrix& m = source.rotation;
        const Vector& t = source.translation;
        dst.translation.x = -(m.e[0][1] * m.e[1][2] * t.z + m.e[1][1] * m.e[2][2] * t.x + m.e[2][1] * m.e[0][2] * t.y -
                              m.e[0][1] * m.e[2][2] * t.y - m.e[1][1] * m.e[0][2] * t.z - m.e[2][1] * m.e[1][2] * t.x) *
                            invDet;
        dst.translation.y = (m.e[0][0] * m.e[1][2] * t.z + m.e[1][0] * m.e[2][2] * t.x + m.e[2][0] * m.e[0][2] * t.y -
                             m.e[0][0] * m.e[2][2] * t.y - m.e[1][0] * m.e[0][2] * t.z - m.e[2][0] * m.e[1][2] * t.x) *
                            invDet;
        dst.translation.z = -(m.e[0][0] * m.e[1][1] * t.z + m.e[1][0] * m.e[2][1] * t.x + m.e[2][0] * m.e[0][1] * t.y -
                              m.e[0][0] * m.e[2][1] * t.y - m.e[1][0] * m.e[0][1] * t.z - m.e[2][0] * m.e[1][1] * t.x) *
                            invDet;

        w = (m.e[0][0] * m.e[1][1] * m.e[2][2] + m.e[1][0] * m.e[2][1] * m.e[0][2] + m.e[2][0] * m.e[0][1] * m.e[1][2] -
             m.e[2][0] * m.e[1][1] * m.e[0][2] - m.e[0][0] * m.e[2][1] * m.e[1][2] - m.e[1][0] * m.e[0][1] * m.e[2][2]) *
            invDet;
        return result;
    }

    Genresult DACOM_API InvSqrt(float& dst, float x) override
    {
        dst = TableInvSqrt(x);
        return GR_OK;
    }

    Genresult DACOM_API Sqrt(float& dst, float x) override
    {
        dst = TableInvSqrt(x) * x;
        return GR_OK;
    }
};

CMathEngine* g_Engine = nullptr;

// Build the shared engine and its reciprocal square root table before registration.
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(module);
    // On a failed allocation the engine stays null, attach still succeeds and the InvSqrt
    // table is not built.
    void* memory = ::operator new(sizeof(CMathEngine), std::nothrow);
    if (memory == nullptr)
    {
        g_Engine = nullptr;
        return TRUE;
    }
    g_Engine = new (memory) CMathEngine();
    BuildInvSqrtTable();
    // A null DACOM_Acquire skips registration silently.
    ICOManager* dacom = DACOM_Acquire();
    if (dacom != nullptr)
    {
        dacom->RegisterComponent(static_cast<IComponentFactory*>(g_Engine), COMPONENT_NAME,
                                 reinterpret_cast<void*>(REGISTER_PRIORITY));
    }
    return TRUE;
}
