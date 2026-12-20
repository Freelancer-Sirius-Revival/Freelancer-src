// Csys, a coordinate frame (position plus orientation), and the matrix helpers around it: look,
// Euler and rotation matrix builders, column accessors and frame interpolation.
//
// Also the bridges to the engine, DALibEngineGetCsys and DALibEngineSetCsys, and
// Acquire3DMathEngine. The classes are declared in Csys.h.
//
// Retail: Common.dll, class Csys.

#include "Common/Csys.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <math.h>
#include <stdlib.h>  // abs(int) -- GetDirectionMatrix truncates the dot product through it

// Constants local to this file.
namespace
{
    // LookMatrix: a direction at most this long gives the default look.
    constexpr double MIN_LOOK_LENGTH = 1e-4;
    // LookMatrixYup: the same test on the squared length.
    constexpr double MIN_LOOK_LENGTH_SQ = 1e-4;
    // A look component below this magnitude counts as zero when the side axis is chosen.
    constexpr double NEAR_ZERO_COMPONENT = 1e-4;
    // GetDirectionMatrix: a dot product above this makes column 1 too parallel to the direction.
    constexpr double PARALLEL_DOT_LIMIT = 0.98;
} // namespace

// Helpers local to this file.
namespace
{
    void CopyVector(Vector& dst, Vector const& src)
    {
        dst.x = src.x;
        dst.y = src.y;
        dst.z = src.z;
    }

    void CopyMatrix(Matrix& dst, Matrix const& src)
    {
        unsigned row = 0;
        for (; row < 3; ++row)
        {
            unsigned col = 0;
            for (; col < 3; ++col)
                dst.e[row][col] = src.e[row][col];
        }
    }

    void TransposeMatrix(Matrix& dst, Matrix const& src)
    {
        unsigned row = 0;
        for (; row < 3; ++row)
        {
            unsigned col = 0;
            for (; col < 3; ++col)
                dst.e[row][col] = src.e[col][row];
        }
    }

} // namespace

void CsysFromPosOrient(Csys& out, Vector const& pos, Matrix const& orient)
{
    out.Pos.x = pos.x;
    out.Pos.y = pos.y;
    out.Pos.z = pos.z;
    unsigned cell = 0;
    for (; cell < 9; ++cell)
        out.Orient.e[cell / 3][cell % 3] = orient.e[cell / 3][cell % 3];
}

Csys::Csys()
{
}

void Csys::SetIdentity()
{
    Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(Orient);
}

void Csys::Init(Vector const& newPos, Matrix const& newOrient)
{
    CopyVector(Pos, newPos);
    CopyMatrix(Orient, newOrient);
}

Transform Csys::GetTransform() const
{
    Transform out;
    CopyMatrix(out.rotation, Orient);
    CopyVector(out.translation, Pos);
    return out;
}

void Csys::SetTransform(Transform const& xform)
{
    CopyVector(Pos, xform.translation);
    CopyMatrix(Orient, xform.rotation);
}

// The Csys transforms go through the 3DMathEngine (Acquire3DMathEngine); its return codes are
// ignored.

// TransformMatrix, then + Pos.
// Retail: 0x06307490
Vector Csys::TransFromFrame(Vector const& local) const
{
    Vector rotated;
    Acquire3DMathEngine()->TransformMatrix(rotated, Orient, local);
    Vector out;
    out.x = rotated.x + Pos.x;
    out.y = rotated.y + Pos.y;
    out.z = rotated.z + Pos.z;
    return out;
}

// MulMatrix.
// Retail: 0x06307500
Matrix Csys::TransFromFrame(Matrix const& local) const
{
    Matrix out;
    Acquire3DMathEngine()->MulMatrix(out, Orient, local);
    return out;
}

// The two members above, in this order.
// Retail: 0x06307550
Csys Csys::TransFromFrame(Csys const& local) const
{
    Csys out;
    out.Pos = TransFromFrame(local.Pos);
    out.Orient = TransFromFrame(local.Orient);
    return out;
}

// world - Pos, then TransposeTransform.
// Retail: 0x06307610
Vector Csys::TransToFrame(Vector const& world) const
{
    Vector delta;
    delta.x = world.x - Pos.x;
    delta.y = world.y - Pos.y;
    delta.z = world.z - Pos.z;
    Vector out;
    Acquire3DMathEngine()->TransposeTransform(out, Orient, delta);
    return out;
}

// Transpose Orient, then MulMatrix.
// Retail: 0x06307680
Matrix Csys::TransToFrame(Matrix const& world) const
{
    Matrix transposed;
    TransposeMatrix(transposed, Orient);
    Matrix out;
    Acquire3DMathEngine()->MulMatrix(out, transposed, world);
    return out;
}

// The two members above, in this order.
// Retail: 0x06307710
Csys Csys::TransToFrame(Csys const& world) const
{
    Csys out;
    out.Pos = TransToFrame(world.Pos);
    out.Orient = TransToFrame(world.Orient);
    return out;
}

// Pos' = -TransposeTransform(Orient, Pos); Orient' = transpose(Orient).
// Retail: 0x063079b0
Csys Csys::GetInverse() const
{
    Vector back;
    Acquire3DMathEngine()->TransposeTransform(back, Orient, Pos);
    Csys out;
    out.Pos.x = -back.x;
    out.Pos.y = -back.y;
    out.Pos.z = -back.z;
    TransposeMatrix(out.Orient, Orient);
    return out;
}

Csys __cdecl CsysIdentity()
{
    Csys out;
    out.SetIdentity();
    return out;
}

Csys __cdecl CsysInit(Vector const& pos, Matrix const& orient)
{
    Csys out;
    out.Init(pos, orient);
    return out;
}

// TransFromFrame(Csys) with left as `this`.
// Retail: 0x06307a80
Csys __cdecl operator*(Csys const& left, Csys const& right)
{
    return left.TransFromFrame(right);
}

// x87 stack values are double here, stored floats are float.
// - Degenerate look (1, 0, 0) unless the length is strictly greater than 1e-4 (unordered takes
//   the degenerate arm).
// - side = (0, 1) only when |lookX| and |lookY| are both strictly below 1e-4; otherwise
//   (-lookX, lookY), NaN included.
// - The *0.0 terms are real multiplies (they carry NaN / infinity), and the normalisation has
//   no length guard.
// Retail: 0x063038b0
Matrix __cdecl LookMatrix(Vector const& direction)
{
    Matrix out;

    const double x = direction.x;
    const double y = direction.y;
    const double z = direction.z;
    const double length = sqrt((x * x + y * y) + z * z);

    float lookX;
    float lookY;
    float lookZ;
    if (length > MIN_LOOK_LENGTH)
    {
        const double inv = -1.0 / length;
        lookX = (float)(inv * direction.x);
        lookY = (float)(inv * direction.y);
        lookZ = (float)(inv * direction.z);
    }
    else
    {
        lookX = 1.0f;
        lookY = 0.0f;
        lookZ = 0.0f;
    }

    double sideX;
    double sideY;
    if (!(fabs((double)lookX) < NEAR_ZERO_COMPONENT) || !(fabs((double)lookY) < NEAR_ZERO_COMPONENT))
    {
        sideX = -(double)lookX;
        sideY = lookY;
    }
    else
    {
        sideX = 0.0;
        sideY = 1.0;
    }

    const float c0 = (float)((double)lookY * 0.0 - (double)lookZ * sideX);
    const float c1 = (float)((double)lookZ * sideY - (double)lookX * 0.0);
    const float c2 = (float)(sideX * lookX - sideY * lookY);

    const float invN = (float)(1.0 / sqrt(((double)c2 * c2 + (double)c1 * c1) + (double)c0 * c0));
    const double c0N = (double)c0 * invN;
    const double c1N = (double)c1 * invN;
    const float c2N = (float)((double)c2 * invN);

    out.e[2][2] = lookZ;
    out.e[2][1] = c2N;
    out.e[0][0] = (float)((double)lookZ * c1N - (double)c2N * lookY);
    out.e[1][0] = (float)((double)c2N * lookX - (double)lookZ * c0N);
    out.e[2][0] = (float)(c0N * lookY - c1N * lookX);
    out.e[0][1] = (float)c0N;
    out.e[1][1] = (float)c1N;
    out.e[0][2] = lookX;
    out.e[1][2] = lookY;
    return out;
}

// Build a Y-up frame with its negative Z axis along the supplied direction.
// Retail: 0x06303a60
Matrix __cdecl LookMatrixYup(Vector const& direction)
{
    // x87 stack values are double here, stored floats are float.
    Matrix out;

    // Note the test is on the squared length, unlike LookMatrix. Degenerate look (0, 0, -1)
    // unless strictly greater (unordered takes the degenerate arm).
    const double x = direction.x;
    const double y = direction.y;
    const double z = direction.z;
    const double lenSq = (x * x + y * y) + z * z;
    float lookX;
    float lookY;
    float lookZ;
    if (lenSq > MIN_LOOK_LENGTH_SQ)
    {
        const double inv = -1.0 / sqrt(lenSq);
        lookX = (float)(inv * x);
        lookY = (float)(inv * y);
        lookZ = (float)(inv * z);
    }
    else
    {
        lookX = 0.0f;
        lookY = 0.0f;
        lookZ = -1.0f;
    }

    // ref = (0, 0, 1) only when |lookX| and |lookZ| are both strictly below 1e-4; otherwise
    // (-lookX, 0, lookZ), NaN included.
    const double lx = lookX;
    const double ly = lookY;
    const double lz = lookZ;
    double refX;
    double refZ;
    if (!(fabs(lx) < NEAR_ZERO_COMPONENT) || !(fabs(lz) < NEAR_ZERO_COMPONENT))
    {
        refX = -lx;
        refZ = lz;
    }
    else
    {
        refX = 0.0;
        refZ = 1.0;
    }

    // The up vector is the cross product of look with (refZ, 0, refX). Its Y component is
    // refZ*lookZ - refX*lookX (still perpendicular to look). The *0.0f terms are real
    // multiplies (they carry NaN / infinity).
    const double upX = (float)(refX * ly - lz * 0.0f);
    const double upY = (float)(refZ * lz - refX * lx);
    const double upZ = (float)(lx * 0.0f - ly * refZ);

    // No length guard. upX and upY scaled stay unrounded; upZ is stored.
    const float upInv = (float)(1.0f / sqrt((upZ * upZ + upY * upY) + upX * upX));
    const double upXn = upX * upInv;
    const double upYn = upY * upInv;
    const double upZn = (float)(upZ * upInv);

    // Column 2 = Look, column 1 = Up, column 0 = Up x Look.
    out.e[2][2] = lookZ;
    out.e[2][1] = (float)upZn;
    out.e[0][0] = (float)(lz * upYn - upZn * ly);
    out.e[1][0] = (float)(upZn * lx - upXn * lz);
    out.e[2][0] = (float)(ly * upXn - upYn * lx);
    out.e[0][1] = (float)upXn;
    out.e[1][1] = (float)upYn;
    out.e[0][2] = lookX;
    out.e[1][2] = lookY;
    return out;
}

// Compose roll about Z, yaw about Y and pitch about X as Rz * Ry * Rx.
// Retail: 0x06304230
Matrix __cdecl EulerMatrix(Vector const& anglesDegrees)
{
    // The angles are stored as floats (degrees * DEGREES_TO_RADIANS_FLOAT); the x87 sin / cos
    // results stay unrounded (cos(yaw) is spilled as a double). Only sinR*cosP and cosR*cosP are
    // rounded to float; each element is one double expression rounded at its store.
    const float pitch = anglesDegrees.x * DEGREES_TO_RADIANS_FLOAT;
    const float yaw = anglesDegrees.y * DEGREES_TO_RADIANS_FLOAT;
    const float roll = anglesDegrees.z * DEGREES_TO_RADIANS_FLOAT;

    const double sinP = X87Sin((double)pitch);
    const double cosP = X87Cos((double)pitch);
    const double sinY = X87Sin((double)yaw);
    const double cosY = X87Cos((double)yaw);
    const double sinR = X87Sin((double)roll);
    const double cosR = X87Cos((double)roll);

    const double sinYSinP = sinY * sinP;
    const double sinRCosP = (float)(sinR * cosP);
    const double cosRCosP = (float)(cosR * cosP);

    Matrix out;
    out.e[0][0] = (float)(cosR * cosY);
    out.e[0][1] = (float)(sinYSinP * cosR - sinRCosP);
    out.e[0][2] = (float)(cosRCosP * sinY + sinR * sinP);
    out.e[1][0] = (float)(sinR * cosY);
    out.e[1][1] = (float)(sinYSinP * sinR + cosRCosP);
    out.e[1][2] = (float)(sinRCosP * sinY - cosR * sinP);
    out.e[2][0] = (float)(-sinY);
    out.e[2][1] = (float)(cosY * sinP);
    out.e[2][2] = (float)(cosY * cosP);
    return out;
}

// Multiply the Y, X and Z rotations in that order, skipping angles within 0.01 degrees.
// Retail: 0x06303fe0
Matrix __cdecl RotateMatrix(Vector const& anglesDegrees)
{
    // Starting from identity, the axes are folded in Y, X, Z, each by a MulMatrix with the
    // engine's return code ignored. An axis whose |angle| is not strictly greater than 0.01
    // degrees (unordered included) is skipped.
    // Y and Z take cos/sin of the float-rounded angle. For X, cos uses the unrounded x*k and
    // sin the float-rounded copy.
    static const double ANGLE_EPSILON = 0.01;      // compared against fabs()

    Matrix accum;
    MatrixSetIdentity(accum);
    Matrix tmp;

    if (fabs((double)anglesDegrees.y) > ANGLE_EPSILON)
    {
        const float angle = anglesDegrees.y * DEGREES_TO_RADIANS_FLOAT;
        const float cos = X87CosF((double)angle);
        const float sin = X87SinF((double)angle);
        Matrix rot;
        rot.e[0][0] = cos;  rot.e[0][1] = 0.0f; rot.e[0][2] = sin;
        rot.e[1][0] = 0.0f; rot.e[1][1] = 1.0f; rot.e[1][2] = 0.0f;
        rot.e[2][0] = -sin; rot.e[2][1] = 0.0f; rot.e[2][2] = cos;
        Acquire3DMathEngine()->MulMatrix(tmp, accum, rot);
        CopyMatrix(accum, tmp);
    }

    if (fabs((double)anglesDegrees.x) > ANGLE_EPSILON)
    {
        const double angleExact = (double)anglesDegrees.x * DEGREES_TO_RADIANS_FLOAT;
        const float angleRounded = (float)angleExact;
        const float cos = X87CosF(angleExact);
        const float sin = X87SinF((double)angleRounded);
        Matrix rot;
        rot.e[0][0] = 1.0f; rot.e[0][1] = 0.0f; rot.e[0][2] = 0.0f;
        rot.e[1][0] = 0.0f; rot.e[1][1] = cos;  rot.e[1][2] = -sin;
        rot.e[2][0] = 0.0f; rot.e[2][1] = sin;  rot.e[2][2] = cos;
        Acquire3DMathEngine()->MulMatrix(tmp, accum, rot);
        CopyMatrix(accum, tmp);
    }

    if (fabs((double)anglesDegrees.z) > ANGLE_EPSILON)
    {
        const float angle = anglesDegrees.z * DEGREES_TO_RADIANS_FLOAT;
        const float cos = X87CosF((double)angle);
        const float sin = X87SinF((double)angle);
        Matrix rot;
        rot.e[0][0] = cos;  rot.e[0][1] = -sin; rot.e[0][2] = 0.0f;
        rot.e[1][0] = sin;  rot.e[1][1] = cos;  rot.e[1][2] = 0.0f;
        rot.e[2][0] = 0.0f; rot.e[2][1] = 0.0f; rot.e[2][2] = 1.0f;
        Acquire3DMathEngine()->MulMatrix(tmp, accum, rot);
        CopyMatrix(accum, tmp);
    }

    return accum;
}

// Aim the transform's negative Z axis at the target, keeping the old rotation at zero distance.
// Retail: 0x06303c10
Matrix __cdecl GetDirectionMatrix(Transform const& xform, Vector const& target)
{
    Matrix base = xform.rotation;

    Vector delta;
    delta.x = xform.translation.x - target.x;
    delta.y = xform.translation.y - target.y;
    delta.z = xform.translation.z - target.z;

    // Only three exact zeros return the rotation unchanged (NaN rebuilds).
    if (delta.x == 0.0f && delta.y == 0.0f && delta.z == 0.0f)
        return base;

    // x87 stack values are double below, stored floats are float.
    const double dx = delta.x;
    const double dy = delta.y;
    const double dz = delta.z;
    const double invLen = 1.0 / sqrt((dz * dz + dy * dy) + dx * dx);
    Vector dir;
    dir.x = (float)(dx * invLen);
    dir.y = (float)(dy * invLen);
    dir.z = (float)(invLen * dz);

    // How parallel column 1 already is to dir. The dot product is truncated to an integer and
    // the integer abs is taken before the PARALLEL_DOT_LIMIT compare, so only |dot| >= 1 picks column 0.
    const double dot = ((double)base.e[1][1] * dir.y + (double)base.e[2][1] * dir.z) +
                       (double)base.e[0][1] * dir.x;
    const int truncated = abs((int)(long long)dot);

    Vector col0;
    Vector col1;
    if ((double)truncated <= PARALLEL_DOT_LIMIT)
    {
        // Reference axis: column 1 of the incoming rotation.
        Vector ref;
        ref.x = base.e[0][1];
        ref.y = base.e[1][1];
        ref.z = base.e[2][1];

        // ortho = ref - dir * along, one float product each.
        const float along = (float)(((double)ref.z * dir.z + (double)ref.y * dir.y) + (double)ref.x * dir.x);
        Vector ortho;
        ortho.x = ref.x - along * dir.x;
        ortho.y = ref.y - along * dir.y;
        ortho.z = ref.z - along * dir.z;

        // The reciprocal stays unrounded.
        const double ox = ortho.x;
        const double oy = ortho.y;
        const double oz = ortho.z;
        const double inv = 1.0f / sqrt((ox * ox + oy * oy) + oz * oz);
        col1.x = (float)(ox * inv);
        col1.y = (float)(oy * inv);
        col1.z = (float)(oz * inv);

        // col0 = col1 x dir.
        col0.z = (float)((double)col1.x * dir.y - (double)col1.y * dir.x);
        col0.y = (float)((double)col1.z * dir.x - (double)col1.x * dir.z);
        col0.x = (float)((double)col1.y * dir.z - (double)col1.z * dir.y);
    }
    else
    {
        // Reference axis: column 0 instead.
        Vector ref;
        ref.x = base.e[0][0];
        ref.y = base.e[1][0];
        ref.z = base.e[2][0];

        const float along = (float)(((double)ref.z * dir.z + (double)ref.y * dir.y) + (double)ref.x * dir.x);
        Vector ortho;
        ortho.x = ref.x - along * dir.x;
        ortho.y = ref.y - along * dir.y;
        ortho.z = ref.z - along * dir.z;

        const double ox = ortho.x;
        const double oy = ortho.y;
        const double oz = ortho.z;
        const double inv = 1.0f / sqrt((ox * ox + oy * oy) + oz * oz);
        col0.x = (float)(ox * inv);
        col0.y = (float)(oy * inv);
        col0.z = (float)(oz * inv);

        // dir x col0, the opposite order from the other arm, so the basis stays right-handed.
        col1.x = (float)((double)col0.z * dir.y - (double)col0.y * dir.z);
        col1.y = (float)((double)col0.x * dir.z - (double)col0.z * dir.x);
        col1.z = (float)((double)col0.y * dir.x - (double)col0.x * dir.y);
    }

    // The three vectors are written as columns.
    Matrix out;
    out.e[0][0] = col0.x; out.e[1][0] = col0.y; out.e[2][0] = col0.z;
    out.e[0][1] = col1.x; out.e[1][1] = col1.y; out.e[2][1] = col1.z;
    out.e[0][2] = dir.x;  out.e[1][2] = dir.y;  out.e[2][2] = dir.z;
    return out;
}

// Retail: 0x062d3af0
Vector __cdecl MatrixColumn2(Matrix const& m)
{
    // Raw column 2, no sign flip -- unlike the inlined "Forward = -E[*][2]" call sites
    // elsewhere.
    Vector out;
    out.x = m.e[0][2];
    out.y = m.e[1][2];
    out.z = m.e[2][2];
    return out;
}

// Retail: 0x062e0480
Vector __cdecl MatrixColumn0(Matrix const& m)
{
    // Raw column 0, no sign flip.
    Vector out;
    out.x = m.e[0][0];
    out.y = m.e[1][0];
    out.z = m.e[2][0];
    return out;
}

// Retail: 0x062e04a0
Vector __cdecl MatrixColumn1(Matrix const& m)
{
    // Raw column 1, no sign flip.
    Vector out;
    out.x = m.e[0][1];
    out.y = m.e[1][1];
    out.z = m.e[2][1];
    return out;
}

// Retail: 0x062e3710
void __cdecl MatrixSetColumn2(Matrix& m, Vector const& src)
{
    // The setter mirror of MatrixColumn2.
    m.e[0][2] = src.x;
    m.e[1][2] = src.y;
    m.e[2][2] = src.z;
}

// Retail: 0x06307900
Csys __cdecl DALibEngineGetCsys(long handle)
{
    // GetInstanceTransform repacked as a Csys. Nothing is tested.
    Transform const* const xform =
        DALib::g_Engine->GetInstanceTransform(handle);

    Csys out;
    out.Pos = xform->translation;
    out.Orient = xform->rotation;
    return out;
}


// The largest |a - b| over the position and the nine matrix elements. A NaN
// difference is never taken.
// Retail: 0x06307cc0
float __cdecl CsysError(Csys const& a, Csys const& b)
{
    float error = 0.0f;
    float const deltaX = fabs(a.Pos.x - b.Pos.x);
    float const deltaY = fabs(a.Pos.y - b.Pos.y);
    float const deltaZ = fabs(a.Pos.z - b.Pos.z);

    if (error < deltaX) error = deltaX;
    if (error < deltaY) error = deltaY;
    if (error < deltaZ) error = deltaZ;

    unsigned row = 0;
    for (; row < 3; ++row)
    {
        unsigned col = 0;
        for (; col < 3; ++col)
        {
            float const delta = fabs(a.Orient.e[row][col] - b.Orient.e[row][col]);
            if (error < delta) error = delta;
        }
    }
    return error;
}

// x87: dx, dy, dy*t and dz*t stay unrounded; dz and dx*t are rounded to float. Orientation:
// MatrixToQuaternion of b then a, QuatSlerp, a temporary copy, QuaternionToMatrix; return
// codes are ignored.
// Retail: 0x06307b40
Csys __cdecl CsysInterpolate(Csys a, Csys b, float t)
{
    double const dx = (double)b.Pos.x - (double)a.Pos.x;
    double const dy = (double)b.Pos.y - (double)a.Pos.y;
    float const dzF = (float)((double)b.Pos.z - (double)a.Pos.z);
    float const dxTF = (float)(dx * (double)t);
    double const dyT = dy * (double)t;
    double const dzT = (double)dzF * (double)t;

    Csys result;
    result.Pos.x = (float)((double)dxTF + (double)a.Pos.x);
    result.Pos.y = (float)(dyT + (double)a.Pos.y);
    result.Pos.z = (float)(dzT + (double)a.Pos.z);

    Quaternion quatB;
    Quaternion quatA;
    Quaternion quatOut;
    Acquire3DMathEngine()->MatrixToQuaternion(quatB, b.Orient);
    Acquire3DMathEngine()->MatrixToQuaternion(quatA, a.Orient);
    Acquire3DMathEngine()->QuatSlerp(quatOut, quatA, quatB, t);
    Quaternion const quatTmp = quatOut;
    Acquire3DMathEngine()->QuaternionToMatrix(result.Orient, quatTmp);
    return result;
}

// The Csys as a Transform, to SetInstanceMatrix.
// Retail: 0x06307960
void __cdecl DALibEngineSetCsys(long handle, Csys const& csys)
{
    Transform xform = csys.GetTransform();
    DALib::g_Engine->SetInstanceMatrix(handle, &xform);
}

// Caches the engine in one static, so the process holds one reference to it, which is never
// released. The cache relies on CreateInstance returning a shared instance.
// Retail: 0x06391cf0
CI3DMathEngine* __cdecl Acquire3DMathEngine()
{
    static CI3DMathEngine* cachedEngine = nullptr;
    if (cachedEngine != nullptr)
        return cachedEngine;

    cachedEngine = Create3DMathEngine();
    return cachedEngine;
}
