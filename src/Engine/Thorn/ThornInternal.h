// Declarations shared by the Thorn sources: the component creation descriptors, the aggregation
// helper, the math-engine wrappers and the spline and curve factory entry points.
//
// CDacomInnerUnknown (DACOM/DacomInnerUnknown.h) is the non-delegating inner unknown that the
// spline path and the script engine embed. The public contracts are in src/include/Thorn/Thorn.h.
// docs/re/thorn.md has the architecture.
//
// Retail: Thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomInnerUnknown.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

static const char* const NAME_SCRIPT_ENGINE = "IScriptEngine";

static const unsigned long THORN_REGISTER_PRIORITY = 0x40000000;
static const unsigned long AGG_DESC_SIZE_THORN = 0x14;

// The COM aggregation shared by the spline path object and the script engine object, set up by
// their factories:
//   * every public facet's QueryInterface/AddRef/Release is a pure forward to
//     the controlling unknown;
//   * the controlling unknown is the descriptor's Outer when the caller aggregates,
//     otherwise the object's own embedded inner unknown (reference count 1, owner);
//   * the inner unknown is the NON-delegating implementation: its QueryInterface walks
//     the IID table and AddRefs the facet through the facet's own (delegating) AddRef;
//     its Release is a saturating decrement that, on reaching zero, parks the count at 1
//     and destroys the owner.
// CDacomInnerUnknown<Owner> is that embedded inner unknown, a member rather than a base class,
// after the data; the owner supplies NonDelegatingQueryInterface and DestroyFromInner. The
// owners' facets are real bases.

// Raw CI3DMathEngine* from x86math CreateInstance — do not QI (docs/re/thorn.md).
// Its ABI is x86math.dll's published one.

void ThornFdump(const char* message);
bool ThornNameEqual(const char* left, const char* right);

IDAComponent* ThornCreateParamCurve(const char* factoryName, bool deadSecondLinear);
// Constructs the script engine object and runs the aggregation step (ScriptEngine.cpp); null
// when allocation fails.
// *outInnerUnknown receives the embedded inner unknown, as for ThornCreateSplinePath.
IDAComponent* ThornCreateScriptEngine(IDAComponent* outer, IDAComponent** outInnerUnknown);
// Constructs a spline path object and runs the aggregation step: the new object's
// controlling unknown becomes outer (or its own inner unknown when outer is
// null); *outInnerUnknown receives the embedded non-delegating inner unknown.
IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown);

// The math engine of all Thorn code (Thorn.cpp), created on first use and never released.
CI3DMathEngine* AcquireThornMathEngine();

// The quaternion core of the spline paths (SplinePath.cpp): the slerp of quaternion
// interpolation. The orientation evaluator built on it is in SplineQuaternion.cpp.
void CoreQuatSlerpWithMath(CI3DMathEngine* math, Quaternion& dst,
    const Quaternion& a, const Quaternion& b, const float* t);
void CoreQuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, const float* t);
// Catmull-Rom quaternion between q1 and q2 at u. No inner math result is tested and
// the function always succeeds.
bool EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                       const Quaternion& q3, float u, Quaternion& out);

// The Lua 3.2 state, opened when the DLL loads and closed when it unloads. See
// ThornLuaLoadParser.cpp.
class ThornScene;

bool ThornLuaOpen();
void ThornLuaClose();
IThornLoadParser* ThornCreateLuaLoadParser(ThornScene* scene);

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
