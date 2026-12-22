// Csys, a position with an orientation.
//
// The position comes first; in Transform the matrix does.
//
// Retail: Common.dll, class Csys.

#pragma once

#include "Exports.h"

#include "Math/Math3D.h"

class COMMON_API Csys
{
public:
    // Without values.
    Csys();

    void SetIdentity();  // retail: set_identity
    void Init(Vector const& newPos, Matrix const& newOrient);  // retail: init
    Transform GetTransform() const;  // retail: get_transform
    void SetTransform(Transform const& xform);  // retail: set_transform

    Vector TransFromFrame(Vector const& local) const;  // retail: trans_from_frame
    Matrix TransFromFrame(Matrix const& local) const;  // retail: trans_from_frame
    Csys TransFromFrame(Csys const& local) const;  // retail: trans_from_frame

    Vector TransToFrame(Vector const& world) const;  // retail: trans_to_frame
    Matrix TransToFrame(Matrix const& world) const;  // retail: trans_to_frame
    Csys TransToFrame(Csys const& world) const;  // retail: trans_to_frame

    Csys GetInverse() const;  // retail: get_inverse

    Vector Pos;
    Matrix Orient;
};

static_assert(sizeof(Vector) == 0x0C, "Vector 3 float");
static_assert(sizeof(Matrix) == 0x24, "Matrix 3x3");
static_assert(sizeof(Transform) == 0x30, "Transform matrix+pos");

COMMON_API Csys __cdecl CsysIdentity();  // retail: Csys_identity
COMMON_API Csys __cdecl CsysInit(Vector const& pos, Matrix const& orient);  // retail: Csys_init
COMMON_API Csys __cdecl operator*(Csys const& left, Csys const& right);

void CsysFromPosOrient(Csys& out, Vector const& pos, Matrix const& orient);

// The negative z axis points along direction. A direction that is too short gives (1, 0, 0).
COMMON_API Matrix __cdecl LookMatrix(Vector const& direction);

// The same with y up. A direction that is too short gives (0, 0, -1).
COMMON_API Matrix __cdecl LookMatrixYup(Vector const& direction);

COMMON_API Csys __cdecl DALibEngineGetCsys(long handle);  // retail: DALib_Engine_get_csys

// The negative z axis points from xform to target. If both are at the same position, the rotation
// of xform stays.
COMMON_API Matrix __cdecl GetDirectionMatrix(Transform const& xform, Vector const& target);

// The raw columns. The forward direction of an object is the negative of column 2.
Vector __cdecl MatrixColumn2(Matrix const& m);
Vector __cdecl MatrixColumn0(Matrix const& m);
Vector __cdecl MatrixColumn1(Matrix const& m);
void __cdecl MatrixSetColumn2(Matrix& m, Vector const& src);

// In degrees, as Ry * Rx * Rz. EulerMatrix has another order.
COMMON_API Matrix __cdecl RotateMatrix(Vector const& anglesDegrees);

// In degrees: pitch, yaw, roll.
COMMON_API Matrix __cdecl EulerMatrix(Vector const& anglesDegrees);

// The largest difference between two values.
COMMON_API float __cdecl CsysError(Csys const& a, Csys const& b);  // retail: Csys_error
COMMON_API Csys __cdecl CsysInterpolate(Csys a, Csys b, float t);  // retail: Csys_interpolate
// retail: DALib_Engine_set_csys
COMMON_API void __cdecl DALibEngineSetCsys(long handle, Csys const& csys);
