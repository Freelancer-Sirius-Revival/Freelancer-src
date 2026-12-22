// Declarations shared by the Thorn sources: the registration of the components, the quaternion helpers of the
// spline paths, and the Lua state.
//
// The public contracts are in src/include/Thorn/Thorn.h. docs/re/thorn.md has the architecture.
//
// Retail: Thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

static const char* const NAME_SCRIPT_ENGINE = "IScriptEngine";

void ThornFdump(const char* message);

// Each registers the components of its source file with DACOM.
Genresult RegisterScriptEngine(); // ScriptEngine.cpp
void RegisterParamCurves();       // ParamCurve.cpp
void RegisterSplinePaths();       // SplinePath.cpp

// The quaternion core of the spline paths (SplinePath.cpp): the slerp of quaternion
// interpolation. The orientation evaluator built on it is in SplineQuaternion.cpp.
// Catmull-Rom quaternion between q1 and q2 at u.
void EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                        const Quaternion& q3, float u, Quaternion& out);

// The Lua 3.2 state, opened when the DLL loads and closed when it unloads. See
// ThornLuaLoadParser.cpp.
bool ThornLuaOpen();
void ThornLuaClose();
IThornLoadParser* ThornCreateLuaLoadParser();

// The Catmull-Rom spline interface of the spline paths.
struct ICRSpline : IDAComponent
{
    // The index operations validate the index against the inner spline and forward to it.
    virtual Genresult DACOM_API SetPoint(unsigned int index, const Vector* point) = 0;
    virtual Genresult DACOM_API LoadPoints(const Vector* points, unsigned long count) = 0;
    virtual unsigned long DACOM_API GetPointCount() = 0;
    virtual Genresult DACOM_API GetPoint(unsigned int index, Vector* outPoint) = 0;
    virtual Genresult DACOM_API GetPointTime(unsigned int index, float* outTime) = 0;
    virtual Genresult DACOM_API SetClosed(bool closed) = 0;
    virtual bool DACOM_API IsClosed() = 0;
    // Orientation-spline extension, implemented by the orientation variant; the position
    // variant returns -7. SetOrientation and SetOrientations write one or all orientations.
    virtual Genresult DACOM_API SetOrientation(unsigned int index,
                                               const Quaternion* orientation) = 0;
    virtual Genresult DACOM_API SetOrientations(unsigned int count,
                                                const Quaternion* orientations) = 0;
    virtual Genresult DACOM_API GetOrientation(unsigned int index, Quaternion* outOrientation) = 0;
    // Set the point and orientation from a transform; the position variant returns -7.
    virtual Genresult DACOM_API SetTransform(unsigned int index, const Transform* transform) = 0;
    virtual Genresult DACOM_API SetTransforms(unsigned int count, const Transform* transforms) = 0;
    // The position variant returns -7; the orientation variant is the inverse of SetTransform --
    // it writes the indexed point's rotation and position into outTransform and always returns
    // -1.
    virtual Genresult DACOM_API GetTransform(unsigned int index, Transform* outTransform) = 0;
};

// Diagnostic name of an event type (separate from the THN save names).
const char* ThornEventTypeDebugName(unsigned int type);
