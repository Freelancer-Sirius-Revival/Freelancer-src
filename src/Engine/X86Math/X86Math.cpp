// The 3DMathEngine component: matrix, transform, quaternion and vector operations behind
// CI3DMathEngine, with a fast reciprocal square root table.
//
// One object serves both CI3DMathEngine and the component factory (two vtables). The module is
// compiled for the x87 unit, and the results reach physics: the order of the products and sums
// and the places where a value is rounded to float are part of the result. The ABI is
// src/include/X86Math/X86Math.h and Math3D.h; docs/re/x86math.md describes how callers obtain the engine.
//
// Retail: x86math.dll.

#include "X86Math/X86Math.h"
#include "Decomp/BitCast.h"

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
    const float MIN_DETERMINANT = 1e-8f;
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

    // Called from DllMain. Fills every entry: 1.0 divided by the square root in double, rounded to
    // float, then (bits + INV_SQRT_BYTE_ROUNDING) >> INV_SQRT_BYTE_SHIFT.
    // Retail: 0x06f71010
    void BuildInvSqrtTable()
    {
        for (unsigned int index = 0; index < INV_SQRT_TABLE_SIZE; ++index)
        {
            const float sample = BitCast<float>((index | INV_SQRT_SAMPLE_HIGH_BITS) << INV_SQRT_INDEX_SHIFT);
            const float reciprocalRoot = (float)(1.0 / std::sqrt((double)sample));
            const unsigned int recipBits = BitCast<unsigned int>(reciprocalRoot);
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

    // a0 * b0 + a1 * b1 + a2 * b2, added from the left and not rounded to float.
    inline double SumOfProducts(float a0, float b0, float a1, float b1, float a2, float b2)
    {
        return ((double)a0 * b0 + (double)a1 * b1) + (double)a2 * b2;
    }

    // Body shared by Rotate and TransformMatrix. Each component is stored before the next one
    // reads the source, also when dst aliases source.
    // Retail: 0x06f71830
    void MulVecByMatrix(Vector& dst, const Matrix& mat, const Vector& source)
    {
        dst.x = (float)SumOfProducts(mat.e[0][2], source.z, mat.e[0][1], source.y, mat.e[0][0], source.x);
        dst.y = (float)SumOfProducts(mat.e[1][2], source.z, mat.e[1][0], source.x, mat.e[1][1], source.y);
        dst.z = (float)SumOfProducts(mat.e[2][2], source.z, mat.e[2][0], source.x, mat.e[2][1], source.y);
    }

    // Shared InverseRotate/TransposeTransform body. Each
    // output float is stored before the next component reads the source.
    // Retail: 0x06f718f0
    void MulVecByTranspose(Vector& dst, const Matrix& mat, const Vector& source)
    {
        dst.x = (float)SumOfProducts(mat.e[2][0], source.z, mat.e[1][0], source.y, mat.e[0][0], source.x);
        dst.y = (float)SumOfProducts(mat.e[2][1], source.z, mat.e[0][1], source.x, mat.e[1][1], source.y);
        dst.z = (float)SumOfProducts(mat.e[2][2], source.z, mat.e[0][2], source.x, mat.e[1][2], source.y);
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

    // The transposed matrix of the cofactors, each times scale.
    Matrix ScaledAdjugate(Matrix const& matrix, float scale)
    {
        Matrix const& m = matrix;
        Matrix result;
        result.e[0][0] = (m.e[1][1] * m.e[2][2] - m.e[1][2] * m.e[2][1]) * scale;
        result.e[0][1] = -(m.e[0][1] * m.e[2][2] - m.e[0][2] * m.e[2][1]) * scale;
        result.e[0][2] = (m.e[0][1] * m.e[1][2] - m.e[0][2] * m.e[1][1]) * scale;
        result.e[1][0] = -(m.e[1][0] * m.e[2][2] - m.e[1][2] * m.e[2][0]) * scale;
        result.e[1][1] = (m.e[0][0] * m.e[2][2] - m.e[0][2] * m.e[2][0]) * scale;
        result.e[1][2] = -(m.e[0][0] * m.e[1][2] - m.e[0][2] * m.e[1][0]) * scale;
        result.e[2][0] = (m.e[1][0] * m.e[2][1] - m.e[1][1] * m.e[2][0]) * scale;
        result.e[2][1] = -(m.e[0][0] * m.e[2][1] - m.e[0][1] * m.e[2][0]) * scale;
        result.e[2][2] = (m.e[0][0] * m.e[1][1] - m.e[0][1] * m.e[1][0]) * scale;
        return result;
    }
} // namespace

// Retail: 0x06f71830
Vector RotateVector(Matrix const& rotation, Vector const& vector)
{
    Matrix const& m = rotation;
    Vector result;
    result.x = (float)SumOfProducts(m.e[0][2], vector.z, m.e[0][1], vector.y, m.e[0][0], vector.x);
    result.y = (float)SumOfProducts(m.e[1][2], vector.z, m.e[1][0], vector.x, m.e[1][1], vector.y);
    result.z = (float)SumOfProducts(m.e[2][2], vector.z, m.e[2][0], vector.x, m.e[2][1], vector.y);
    return result;
}

// Retail: 0x06f718f0
Vector InverseRotateVector(Matrix const& rotation, Vector const& vector)
{
    Matrix const& m = rotation;
    Vector result;
    result.x = (float)SumOfProducts(m.e[2][0], vector.z, m.e[1][0], vector.y, m.e[0][0], vector.x);
    result.y = (float)SumOfProducts(m.e[2][1], vector.z, m.e[0][1], vector.x, m.e[1][1], vector.y);
    result.z = (float)SumOfProducts(m.e[2][2], vector.z, m.e[0][2], vector.x, m.e[1][2], vector.y);
    return result;
}

// The vector times the quaternion on the left and its conjugate on the right.
Vector RotateVectorByQuaternion(Quaternion const& rotation, Vector const& vector)
{
    Quaternion const& q = rotation;
    float const squaredAxis = q.x * q.x + q.y * q.y + q.z * q.z;
    float const scale = q.w * q.w - squaredAxis;
    float const dot = q.x * vector.x + q.y * vector.y + q.z * vector.z;
    float const crossX = q.y * vector.z - q.z * vector.y;
    float const crossY = q.z * vector.x - q.x * vector.z;
    float const crossZ = q.x * vector.y - q.y * vector.x;
    Vector result;
    result.x = vector.x * scale + q.x * (2.0f * dot) + crossX * (q.w * 2.0f);
    result.y = vector.y * scale + q.y * (2.0f * dot) + crossY * (q.w * 2.0f);
    result.z = vector.z * scale + q.z * (2.0f * dot) + crossZ * (q.w * 2.0f);
    return result;
}

// The translation is added before the sum is rounded.
// Retail: 0x06f71890
Vector TransformPoint(Transform const& transform, Vector const& point)
{
    Matrix const& m = transform.rotation;
    Vector const& offset = transform.translation;
    Vector result;
    result.x = (float)(SumOfProducts(m.e[0][2], point.z, m.e[0][1], point.y, m.e[0][0], point.x) + offset.x);
    result.y = (float)(SumOfProducts(m.e[1][2], point.z, m.e[1][0], point.x, m.e[1][1], point.y) + offset.y);
    result.z = (float)(SumOfProducts(m.e[2][2], point.z, m.e[2][0], point.x, m.e[2][1], point.y) + offset.z);
    return result;
}

Vector InverseTransformPoint(Transform const& transform, Vector const& point)
{
    return InverseRotateVector(transform.rotation, point - transform.translation);
}

// Retail: 0x06f719b0
void RotateVectors(Vector* results, Matrix const& rotation, Vector const* vectors, int count)
{
    for (int index = 0; index < count; ++index)
        results[index] = RotateVector(rotation, vectors[index]);
}

void InverseRotateVectors(Vector* results, Matrix const& rotation, Vector const* vectors, int count)
{
    for (int index = 0; index < count; ++index)
        results[index] = InverseRotateVector(rotation, vectors[index]);
}

// Retail: 0x06f71fb0
void TransformPoints(Vector* results, Transform const& transform, Vector const* points, int count)
{
    for (int index = 0; index < count; ++index)
        results[index] = TransformPoint(transform, points[index]);
}

void InverseTransformPoints(Vector* results, Transform const& transform, Vector const* points, int count)
{
    for (int index = 0; index < count; ++index)
        results[index] = InverseTransformPoint(transform, points[index]);
}

// Retail: 0x06f71670
Matrix MultiplyMatrices(Matrix const& a, Matrix const& b)
{
    Matrix result;
    for (int row = 0; row < 3; ++row)
    {
        float const* const left = a.e[row];
        result.e[row][0] = (float)SumOfProducts(left[2], b.e[2][0], b.e[1][0], left[1], left[0], b.e[0][0]);
        result.e[row][1] = (float)SumOfProducts(b.e[0][1], left[0], left[2], b.e[2][1], b.e[1][1], left[1]);
        result.e[row][2] = (float)SumOfProducts(b.e[0][2], left[0], left[2], b.e[2][2], b.e[1][2], left[1]);
    }
    return result;
}

// Each element has its own order of the three products.
// Retail: 0x06f716f0
Transform MultiplyTransforms(Transform const& a, Transform const& b)
{
    Matrix const& left = a.rotation;
    Matrix const& right = b.rotation;
    Vector const& offset = b.translation;
    Transform product;
    Matrix& result = product.rotation;
    result.e[0][0] = (float)SumOfProducts(left.e[0][0], right.e[0][0], left.e[0][1], right.e[1][0], right.e[2][0], left.e[0][2]);
    result.e[0][1] = (float)SumOfProducts(left.e[0][1], right.e[1][1], right.e[2][1], left.e[0][2], right.e[0][1], left.e[0][0]);
    result.e[0][2] = (float)SumOfProducts(left.e[0][1], right.e[1][2], right.e[2][2], left.e[0][2], right.e[0][2], left.e[0][0]);
    result.e[1][0] = (float)SumOfProducts(left.e[1][1], right.e[1][0], left.e[1][0], right.e[0][0], left.e[1][2], right.e[2][0]);
    result.e[1][1] = (float)SumOfProducts(left.e[1][2], right.e[2][1], left.e[1][1], right.e[1][1], left.e[1][0], right.e[0][1]);
    result.e[1][2] = (float)SumOfProducts(left.e[1][2], right.e[2][2], left.e[1][1], right.e[1][2], left.e[1][0], right.e[0][2]);
    result.e[2][0] = (float)SumOfProducts(left.e[2][1], right.e[1][0], left.e[2][2], right.e[2][0], right.e[0][0], left.e[2][0]);
    result.e[2][1] = (float)SumOfProducts(left.e[2][2], right.e[2][1], left.e[2][1], right.e[1][1], right.e[0][1], left.e[2][0]);
    result.e[2][2] = (float)SumOfProducts(left.e[2][2], right.e[2][2], left.e[2][1], right.e[1][2], right.e[0][2], left.e[2][0]);
    product.translation.x = (float)(SumOfProducts(left.e[0][1], offset.y, offset.z, left.e[0][2], offset.x, left.e[0][0]) +
                                    a.translation.x);
    product.translation.y = (float)(SumOfProducts(offset.z, left.e[1][2], offset.y, left.e[1][1], offset.x, left.e[1][0]) +
                                    a.translation.y);
    product.translation.z = (float)(SumOfProducts(left.e[2][2], offset.z, left.e[2][1], offset.y, offset.x, left.e[2][0]) +
                                    a.translation.z);
    return product;
}

Matrix ScaleMatrix(Matrix const& matrix, float scale)
{
    Matrix result;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            result.e[row][column] = matrix.e[row][column] * scale;
    }
    return result;
}

float Determinant(Matrix const& matrix)
{
    Matrix const& m = matrix;
    return m.e[0][0] * m.e[1][1] * m.e[2][2] + m.e[0][1] * m.e[1][2] * m.e[2][0] +
           m.e[0][2] * m.e[1][0] * m.e[2][1] - m.e[0][0] * m.e[1][2] * m.e[2][1] -
           m.e[0][1] * m.e[1][0] * m.e[2][2] - m.e[0][2] * m.e[1][1] * m.e[2][0];
}

bool InvertMatrix(Matrix const& matrix, Matrix& inverse)
{
    float const determinant = Determinant(matrix);
    bool const invertible = std::fabs(determinant) > MIN_DETERMINANT;
    inverse = ScaledAdjugate(matrix, invertible ? 1.0f / determinant : 1.0f);
    return invertible;
}

// The determinant is expanded by the first row, not in the order of Determinant.
bool InvertAffineTransform(Transform const& transform, Transform& inverse)
{
    Matrix const& m = transform.rotation;
    Vector const& t = transform.translation;
    float const determinant = m.e[0][0] * (m.e[1][1] * m.e[2][2] - m.e[2][1] * m.e[1][2]) -
                              m.e[0][1] * (m.e[1][0] * m.e[2][2] - m.e[2][0] * m.e[1][2]) +
                              m.e[0][2] * (m.e[1][0] * m.e[2][1] - m.e[2][0] * m.e[1][1]);
    bool const invertible = std::fabs(determinant) > MIN_DETERMINANT;
    float const scale = invertible ? 1.0f / determinant : 1.0f;

    Transform result;
    result.rotation = ScaledAdjugate(m, scale);
    result.translation.x = -(m.e[0][1] * m.e[1][2] * t.z + m.e[1][1] * m.e[2][2] * t.x + m.e[2][1] * m.e[0][2] * t.y -
                             m.e[0][1] * m.e[2][2] * t.y - m.e[1][1] * m.e[0][2] * t.z - m.e[2][1] * m.e[1][2] * t.x) *
                           scale;
    result.translation.y = (m.e[0][0] * m.e[1][2] * t.z + m.e[1][0] * m.e[2][2] * t.x + m.e[2][0] * m.e[0][2] * t.y -
                            m.e[0][0] * m.e[2][2] * t.y - m.e[1][0] * m.e[0][2] * t.z - m.e[2][0] * m.e[1][2] * t.x) *
                           scale;
    result.translation.z = -(m.e[0][0] * m.e[1][1] * t.z + m.e[1][0] * m.e[2][1] * t.x + m.e[2][0] * m.e[0][1] * t.y -
                             m.e[0][0] * m.e[2][1] * t.y - m.e[1][0] * m.e[0][1] * t.z - m.e[2][0] * m.e[1][1] * t.x) *
                           scale;
    inverse = result;
    return invertible;
}

Quaternion MultiplyQuaternions(Quaternion const& a, Quaternion const& b)
{
    Quaternion result;
    result.w = a.w * b.w - (a.x * b.x + a.y * b.y + a.z * b.z);
    result.x = a.w * b.x + b.w * a.x + (a.y * b.z - a.z * b.y);
    result.y = a.w * b.y + b.w * a.y + (a.z * b.x - a.x * b.z);
    result.z = a.w * b.z + b.w * a.z + (a.x * b.y - a.y * b.x);
    return result;
}

// A positive trace gives the scalar component first. Otherwise start with the largest
// diagonal entry to avoid dividing by a near-zero scalar for a half turn. A NaN fails each of
// the three comparisons. Only the four components of the result round to float.
// Retail: 0x06f72290
Quaternion MatrixToQuaternion(Matrix const& rotation)
{
    Matrix const& m = rotation;
    Quaternion result;
    double const trace = ((double)m.e[1][1] + m.e[0][0]) + m.e[2][2];
    if (trace > 0.0)
    {
        double const root = std::sqrt(trace + 1.0);
        result.w = (float)(0.5 * root);
        double const scale = 0.5 / root;
        result.x = (float)(((double)m.e[2][1] - m.e[1][2]) * scale);
        result.y = (float)(((double)m.e[0][2] - m.e[2][0]) * scale);
        result.z = (float)(((double)m.e[1][0] - m.e[0][1]) * scale);
        return result;
    }

    static const int NEXT_AXIS[3] = {1, 2, 0};
    int i = m.e[1][1] > m.e[0][0] ? 1 : 0;
    if (m.e[2][2] > m.e[i][i])
        i = 2;
    int const j = NEXT_AXIS[i];
    int const k = NEXT_AXIS[j];

    float* const axes = &result.x;
    double const root = std::sqrt(((double)m.e[i][i] - ((double)m.e[k][k] + m.e[j][j])) + 1.0);
    axes[i] = (float)(0.5 * root);
    double const scale = 0.5 / root;
    result.w = (float)(((double)m.e[k][j] - m.e[j][k]) * scale);
    axes[j] = (float)(((double)m.e[i][j] + m.e[j][i]) * scale);
    axes[k] = (float)(((double)m.e[i][k] + m.e[k][i]) * scale);
    return result;
}

// The products are scaled by two divided by the squared length of the quaternion. The products
// held as float are rounded, the others are not.
// Retail: 0x06f723c0
Matrix QuaternionToMatrix(Quaternion const& rotation)
{
    Quaternion const& q = rotation;
    double const scale = 2.0 / ((((double)q.w * q.w + (double)q.x * q.x) + (double)q.y * q.y) + (double)q.z * q.z);
    double const xs = scale * q.x;
    float const ys = (float)(scale * q.y);
    float const zs = (float)(scale * q.z);
    float const wx = (float)(xs * q.w);
    float const wy = (float)((double)ys * q.w);
    float const wz = (float)((double)zs * q.w);
    double const xx = xs * q.x;
    double const xy = (double)ys * q.x;
    double const xz = (double)zs * q.x;
    float const yy = (float)((double)ys * q.y);
    float const yz = (float)((double)zs * q.y);
    double const zz = (double)zs * q.z;

    Matrix result;
    result.e[0][0] = (float)(1.0 - (yy + zz));
    result.e[0][1] = (float)(xy - wz);
    result.e[0][2] = (float)(xz + wy);
    result.e[1][0] = (float)(xy + wz);
    result.e[1][1] = (float)(1.0 - (zz + xx));
    result.e[1][2] = (float)((double)yz - wx);
    result.e[2][0] = (float)(xz - wy);
    result.e[2][1] = (float)((double)yz + wx);
    result.e[2][2] = (float)(1.0 - (yy + xx));
    return result;
}

// Blends toward b or -b according to the dot product, then normalizes. A NaN dot product blends
// toward b. A zero length is not tested.
// Retail: 0x06f724d0
Quaternion BlendQuaternions(Quaternion const& a, Quaternion const& b, float t)
{
    double const dot = SumOfProducts(a.y, b.y, a.x, b.x, b.z, a.z) + (double)a.w * b.w;
    Quaternion result;
    if (dot < 0.0)
    {
        result.w = (float)(a.w - ((double)a.w + b.w) * t);
        result.x = (float)(a.x - ((double)a.x + b.x) * t);
        result.y = (float)(a.y - ((double)a.y + b.y) * t);
        result.z = (float)(a.z - ((double)b.z + a.z) * t);
    }
    else
    {
        result.w = (float)(((double)b.w - a.w) * t + a.w);
        result.x = (float)(((double)b.x - a.x) * t + a.x);
        result.y = (float)(((double)b.y - a.y) * t + a.y);
        result.z = (float)(((double)b.z - a.z) * t + a.z);
    }

    double const length =
        std::sqrt((((double)result.w * result.w + (double)result.x * result.x) + (double)result.y * result.y) +
                  (double)result.z * result.z);
    double const scale = 1.0 / length;
    result.w = (float)(scale * result.w);
    result.x = (float)(scale * result.x);
    result.y = (float)(scale * result.y);
    result.z = (float)(scale * result.z);
    return result;
}

// Two Newton steps from a first guess made of the exponent and a table byte.
float FastInverseSqrt(float x)
{
    unsigned int const bits = BitCast<unsigned int>(x);
    unsigned int const exponent = (bits >> FLOAT_EXPONENT_SHIFT) & FLOAT_EXPONENT_MASK;
    unsigned int const tableIndex = (bits >> INV_SQRT_INDEX_SHIFT) & INV_SQRT_INDEX_MASK;
    unsigned int guess = (INV_SQRT_GUESS_EXPONENT_BASE - (exponent << (FLOAT_EXPONENT_SHIFT - 1))) &
                         FLOAT_SIGN_EXPONENT_MASK;
    guess |= (unsigned int)s_InvSqrtTable[tableIndex] << INV_SQRT_BYTE_SHIFT;
    float y = BitCast<float>(guess);
    y = (3.0f - y * y * x) * y * 0.5f;
    y = (3.0f - y * y * x) * y * 0.5f;
    return y;
}

float FastSqrt(float x)
{
    return FastInverseSqrt(x) * x;
}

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
        if (std::fabs(determinant) > MIN_DETERMINANT)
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

    // Rows and translation interleave in a fixed order. Input words are read after each output
    // store, also when the arguments alias.
    // Retail: 0x06f716f0
    Genresult DACOM_API MulTransform(Transform& dst, const Transform& a, const Transform& b) override
    {
        Matrix& result = dst.rotation;
        const Matrix& left = a.rotation;
        const Matrix& right = b.rotation;
        const Vector& offset = b.translation;
        result.e[0][0] = (float)SumOfProducts(left.e[0][0], right.e[0][0], left.e[0][1], right.e[1][0], right.e[2][0], left.e[0][2]);
        result.e[0][1] = (float)SumOfProducts(left.e[0][1], right.e[1][1], right.e[2][1], left.e[0][2], right.e[0][1], left.e[0][0]);
        result.e[0][2] = (float)SumOfProducts(left.e[0][1], right.e[1][2], right.e[2][2], left.e[0][2], right.e[0][2], left.e[0][0]);
        dst.translation.x = (float)(SumOfProducts(left.e[0][1], offset.y, offset.z, left.e[0][2], offset.x, left.e[0][0]) +
                                    a.translation.x);
        result.e[1][0] = (float)SumOfProducts(left.e[1][1], right.e[1][0], left.e[1][0], right.e[0][0], left.e[1][2], right.e[2][0]);
        result.e[1][1] = (float)SumOfProducts(left.e[1][2], right.e[2][1], left.e[1][1], right.e[1][1], left.e[1][0], right.e[0][1]);
        result.e[1][2] = (float)SumOfProducts(left.e[1][2], right.e[2][2], left.e[1][1], right.e[1][2], left.e[1][0], right.e[0][2]);
        dst.translation.y = (float)(SumOfProducts(offset.z, left.e[1][2], offset.y, left.e[1][1], offset.x, left.e[1][0]) +
                                    a.translation.y);
        result.e[2][0] = (float)SumOfProducts(left.e[2][1], right.e[1][0], left.e[2][2], right.e[2][0], right.e[0][0], left.e[2][0]);
        result.e[2][1] = (float)SumOfProducts(left.e[2][2], right.e[2][1], left.e[2][1], right.e[1][1], right.e[0][1], left.e[2][0]);
        result.e[2][2] = (float)SumOfProducts(left.e[2][2], right.e[2][2], left.e[2][1], right.e[1][2], right.e[0][2], left.e[2][0]);
        dst.translation.z = (float)(SumOfProducts(left.e[2][2], offset.z, left.e[2][1], offset.y, offset.x, left.e[2][0]) +
                                    a.translation.z);
        return GR_OK;
    }

    // When the arguments alias, each result write is visible to the reads after it.
    // Retail: 0x06f71670
    Genresult DACOM_API MulMatrix(Matrix& dst, const Matrix& a, const Matrix& b) override
    {
        for (int row = 0; row < 3; ++row)
        {
            const float* left = a.e[row];
            dst.e[row][0] = (float)SumOfProducts(left[2], b.e[2][0], b.e[1][0], left[1], left[0], b.e[0][0]);
            dst.e[row][1] = (float)SumOfProducts(b.e[0][1], left[0], left[2], b.e[2][1], b.e[1][1], left[1]);
            dst.e[row][2] = (float)SumOfProducts(b.e[0][2], left[0], left[2], b.e[2][2], b.e[1][2], left[1]);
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

    // The translation is added before the sum is rounded; each component is stored before the
    // next source read.
    // Retail: 0x06f71890
    Genresult DACOM_API TransformXform(Vector& dst, const Transform& xform, const Vector& source) override
    {
        const Matrix& mat = xform.rotation;
        dst.x = (float)(SumOfProducts(mat.e[0][2], source.z, mat.e[0][1], source.y, mat.e[0][0], source.x) +
                        xform.translation.x);
        dst.y = (float)(SumOfProducts(mat.e[1][2], source.z, mat.e[1][0], source.x, mat.e[1][1], source.y) +
                        xform.translation.y);
        dst.z = (float)(SumOfProducts(mat.e[2][2], source.z, mat.e[2][0], source.x, mat.e[2][1], source.y) +
                        xform.translation.z);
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

    // The list functions apply the function for one vector to each entry of source.
    // Retail: 0x06f71fb0
    Genresult DACOM_API TransformListXform(Vector* dst, const Transform& xform, const Vector* source,
                                           int count) override
    {
        for (int index = 0; index < count; ++index)
            TransformXform(dst[index], xform, source[index]);
        return GR_OK;
    }

    // Retail: 0x06f719b0
    Genresult DACOM_API TransformListMatrix(Vector* dst, const Matrix& mat, const Vector* source,
                                            int count) override
    {
        for (int index = 0; index < count; ++index)
            MulVecByMatrix(dst[index], mat, source[index]);
        return GR_OK;
    }

    Genresult DACOM_API TransposeTransformList(Vector* dst, const Matrix& mat, const Vector* source,
                                               int count) override
    {
        for (int index = 0; index < count; ++index)
            MulVecByTranspose(dst[index], mat, source[index]);
        return GR_OK;
    }

    Genresult DACOM_API InverseTransformList(Vector* dst, const Transform& xform, const Vector* source,
                                             int count) override
    {
        for (int index = 0; index < count; ++index)
            InverseTransform(dst[index], xform, source[index]);
        return GR_OK;
    }

    // A positive trace gives the scalar component first. Otherwise start with the largest
    // diagonal entry to avoid dividing by a near-zero scalar for a half turn. A NaN fails each of
    // the three comparisons. Only the four destination writes round to float; they keep their
    // order for a source that aliases the output.
    // Retail: 0x06f72290
    Genresult DACOM_API MatrixToQuaternion(Quaternion& dst, const Matrix& source) override
    {
        const double trace = ((double)source.e[1][1] + source.e[0][0]) + source.e[2][2];
        if (trace > 0.0)
        {
            const double root = std::sqrt(trace + 1.0);
            dst.w = (float)(0.5 * root);
            const double scale = 0.5 / root;
            dst.x = (float)(((double)source.e[2][1] - source.e[1][2]) * scale);
            dst.y = (float)(((double)source.e[0][2] - source.e[2][0]) * scale);
            dst.z = (float)(((double)source.e[1][0] - source.e[0][1]) * scale);
            return GR_OK;
        }

        static const int NEXT_AXIS[3] = {1, 2, 0};
        int i = source.e[1][1] > source.e[0][0] ? 1 : 0;
        if (source.e[2][2] > source.e[i][i])
            i = 2;
        const int j = NEXT_AXIS[i];
        const int k = NEXT_AXIS[j];

        float* const axes = &dst.x;
        const double root =
            std::sqrt(((double)source.e[i][i] - ((double)source.e[k][k] + source.e[j][j])) + 1.0);
        axes[i] = (float)(0.5 * root);
        const double scale = 0.5 / root;
        dst.w = (float)(((double)source.e[k][j] - source.e[j][k]) * scale);
        axes[j] = (float)(((double)source.e[i][j] + source.e[j][i]) * scale);
        axes[k] = (float)(((double)source.e[i][k] + source.e[k][i]) * scale);
        return GR_OK;
    }

    // Scale products by two divided by the quaternion's squared length. The products held as
    // float are rounded, the others are not. All reads of quat precede the first write.
    // Retail: 0x06f723c0
    Genresult DACOM_API QuaternionToMatrix(Matrix& dst, const Quaternion& quat) override
    {
        const double scale = 2.0 / ((((double)quat.w * quat.w + (double)quat.x * quat.x) + (double)quat.y * quat.y) +
                                    (double)quat.z * quat.z);
        const double xs = scale * quat.x;
        const float ys = (float)(scale * quat.y);
        const float zs = (float)(scale * quat.z);
        const float wx = (float)(xs * quat.w);
        const float wy = (float)((double)ys * quat.w);
        const float wz = (float)((double)zs * quat.w);
        const double xx = xs * quat.x;
        const double xy = (double)ys * quat.x;
        const double xz = (double)zs * quat.x;
        const float yy = (float)((double)ys * quat.y);
        const float yz = (float)((double)zs * quat.y);
        const double zz = (double)zs * quat.z;

        dst.e[0][0] = (float)(1.0 - (yy + zz));
        dst.e[0][1] = (float)(xy - wz);
        dst.e[0][2] = (float)(xz + wy);
        dst.e[1][0] = (float)(xy + wz);
        dst.e[1][1] = (float)(1.0 - (zz + xx));
        dst.e[1][2] = (float)((double)yz - wx);
        dst.e[2][0] = (float)(xz - wy);
        dst.e[2][1] = (float)((double)yz + wx);
        dst.e[2][2] = (float)(1.0 - (yy + xx));
        return GR_OK;
    }

    // Blend toward b or -b according to the dot product, then normalize the linear blend. A NaN
    // dot product blends toward b. Inputs may alias dst.
    // Retail: 0x06f724d0
    Genresult DACOM_API QuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, float t) override
    {
        const double dot = SumOfProducts(a.y, b.y, a.x, b.x, b.z, a.z) + (double)a.w * b.w;
        if (dot < 0.0)
        {
            dst.w = (float)(a.w - ((double)a.w + b.w) * t);
            dst.x = (float)(a.x - ((double)a.x + b.x) * t);
            dst.y = (float)(a.y - ((double)a.y + b.y) * t);
            dst.z = (float)(a.z - ((double)b.z + a.z) * t);
        }
        else
        {
            dst.w = (float)(((double)b.w - a.w) * t + a.w);
            dst.x = (float)(((double)b.x - a.x) * t + a.x);
            dst.y = (float)(((double)b.y - a.y) * t + a.y);
            dst.z = (float)(((double)b.z - a.z) * t + a.z);
        }

        const double length = std::sqrt((((double)dst.w * dst.w + (double)dst.x * dst.x) + (double)dst.y * dst.y) +
                                        (double)dst.z * dst.z);
        const double scale = 1.0 / length;
        dst.w = (float)(scale * dst.w);
        dst.x = (float)(scale * dst.x);
        dst.y = (float)(scale * dst.y);
        dst.z = (float)(scale * dst.z);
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
        if (std::fabs(determinant) > MIN_DETERMINANT)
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
        return TRUE;
    g_Engine = new (memory) CMathEngine();
    BuildInvSqrtTable();
    // A null DACOM_Acquire skips registration silently.
    ICOManager* dacom = DACOM_Acquire();
    if (dacom != nullptr)
    {
        dacom->RegisterComponent(static_cast<IComponentFactory*>(g_Engine), COMPONENT_NAME,
                                 DACOM_REGISTER_PRIORITY_LOWER);
    }
    return TRUE;
}
