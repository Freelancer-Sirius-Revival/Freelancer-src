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

// The Catmull-Rom orientation between q1 and q2 at u.
void EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                        const Quaternion& q3, float u, Quaternion& out);

// The Lua state exists as long as the DLL is loaded.
bool ThornLuaOpen();
void ThornLuaClose();
IThornLoadParser* ThornCreateLuaLoadParser();

// A motion path as a list of points.
struct ICRSpline : IDAComponent
{
    virtual Genresult DACOM_API SetPoint(unsigned int index, const Vector* point) = 0;
    virtual Genresult DACOM_API LoadPoints(const Vector* points, unsigned long count) = 0;
    virtual unsigned long DACOM_API GetPointCount() = 0;
    virtual Genresult DACOM_API GetPoint(unsigned int index, Vector* outPoint) = 0;
    virtual Genresult DACOM_API GetPointTime(unsigned int index, float* outTime) = 0;
    virtual Genresult DACOM_API SetClosed(bool closed) = 0;
    virtual bool DACOM_API IsClosed() = 0;
    // The functions below return SPLINE_POSITION_ONLY for a path without orientations.
    virtual Genresult DACOM_API SetOrientation(unsigned int index,
                                               const Quaternion* orientation) = 0;
    virtual Genresult DACOM_API SetOrientations(unsigned int count,
                                                const Quaternion* orientations) = 0;
    virtual Genresult DACOM_API GetOrientation(unsigned int index, Quaternion* outOrientation) = 0;
    virtual Genresult DACOM_API SetTransform(unsigned int index, const Transform* transform) = 0;
    virtual Genresult DACOM_API SetTransforms(unsigned int count, const Transform* transforms) = 0;
    // Returns GR_GENERIC even after a successful read.
    virtual Genresult DACOM_API GetTransform(unsigned int index, Transform* outTransform) = 0;
};

const char* ThornEventTypeDebugName(unsigned int type);
