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
    void Init(const Vector& newPos, const Matrix& newOrient);  // retail: init
    Transform GetTransform() const;  // retail: get_transform
    void SetTransform(const Transform& xform);  // retail: set_transform

    Vector TransFromFrame(const Vector& local) const;  // retail: trans_from_frame
    Matrix TransFromFrame(const Matrix& local) const;  // retail: trans_from_frame
    Csys TransFromFrame(const Csys& local) const;  // retail: trans_from_frame

    Vector TransToFrame(const Vector& world) const;  // retail: trans_to_frame
    Matrix TransToFrame(const Matrix& world) const;  // retail: trans_to_frame
    Csys TransToFrame(const Csys& world) const;  // retail: trans_to_frame

    Csys GetInverse() const;  // retail: get_inverse

    Vector Pos;
    Matrix Orient;
};

COMMON_API Csys __cdecl CsysIdentity();  // retail: Csys_identity
COMMON_API Csys __cdecl CsysInit(const Vector& pos, const Matrix& orient);  // retail: Csys_init
COMMON_API Csys __cdecl operator*(const Csys& left, const Csys& right);

void CsysFromPosOrient(Csys& out, const Vector& pos, const Matrix& orient);

// The negative z axis points along direction. A direction that is too short gives (1, 0, 0).
COMMON_API Matrix __cdecl LookMatrix(const Vector& direction);

// The same with y up. A direction that is too short gives (0, 0, -1).
COMMON_API Matrix __cdecl LookMatrixYup(const Vector& direction);

COMMON_API Csys __cdecl DALibEngineGetCsys(long handle);  // retail: DALib_Engine_get_csys

// The negative z axis points from xform to target. If both are at the same position, the rotation
// of xform stays.
COMMON_API Matrix __cdecl GetDirectionMatrix(const Transform& xform, const Vector& target);

// The raw columns. The forward direction of an object is the negative of column 2.
Vector __cdecl MatrixColumn2(const Matrix& m);
inline Vector ForwardDirection(const Matrix& orientation) { return -MatrixColumn2(orientation); }
Vector __cdecl MatrixColumn0(const Matrix& m);
Vector __cdecl MatrixColumn1(const Matrix& m);
void __cdecl MatrixSetColumn2(Matrix& m, const Vector& src);

// In degrees, as Ry * Rx * Rz. EulerMatrix has another order.
COMMON_API Matrix __cdecl RotateMatrix(const Vector& anglesDegrees);

// In degrees: pitch, yaw, roll.
COMMON_API Matrix __cdecl EulerMatrix(const Vector& anglesDegrees);

// The largest difference between two values.
COMMON_API float __cdecl CsysError(const Csys& a, const Csys& b);  // retail: Csys_error
COMMON_API Csys __cdecl CsysInterpolate(Csys a, Csys b, float t);  // retail: Csys_interpolate
// retail: DALib_Engine_set_csys
COMMON_API void __cdecl DALibEngineSetCsys(long handle, const Csys& csys);
