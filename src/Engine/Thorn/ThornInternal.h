// Declarations shared by the Thorn sources: the registration of the components, the quaternion helpers of the
// spline paths, and the Lua state.
//
// The public interfaces are in src/include/Thorn/Thorn.h.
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
    virtual unsigned long DACOM_API GetPointCount() const = 0;
    virtual Genresult DACOM_API GetPoint(unsigned int index, Vector* outPoint) = 0;
    virtual Genresult DACOM_API GetPointTime(unsigned int index, float* outTime) = 0;
    virtual Genresult DACOM_API SetClosed(bool closed) = 0;
    virtual bool DACOM_API IsClosed() const = 0;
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

// The names that a script uses for the types of entities and events and for the axes. The loader
// defines them as Lua numbers and the saver writes them.

// Indexed by the type of the entity.
inline const char* const THORN_ENTITY_TYPE_NAMES[] = {
    "UNKNOWN_ENTITY", "COMPOUND",    "DEFORMABLE", "CAMERA",     "MONITOR",
    "LIGHT",          "SOUND",       "MARKER",     "HARDPOINT",  "SCENE",
    "SUB_SCENE",      "MOTION_PATH", "DELETED",    "PSYS"};

// Indexed by ThornAxis.
inline const char* const THORN_AXIS_NAMES[] = {"X_AXIS",     "Y_AXIS",     "Z_AXIS",
                                               "NEG_X_AXIS", "NEG_Y_AXIS", "NEG_Z_AXIS"};

constexpr int UNDEFINED_EVENT = 0;

struct ThornEventTypeName
{
    const char* Name;
    int Type;
};

inline const ThornEventTypeName THORN_EVENT_TYPE_NAMES[] = {
    {"UNDEFINED_EVENT", UNDEFINED_EVENT},
    {"START_MOTION", THORN_TYPE_START_MOTION},
    {"START_SOUND", THORN_TYPE_START_SOUND},
    {"START_IK", THORN_TYPE_START_IK},
    {"START_PATH_ANIMATION", THORN_TYPE_PATH_ANIM},
    {"ATTACH_ENTITY", THORN_TYPE_ATTACH_ENTITY},
    {"START_LIGHT_PROP_ANIM", THORN_TYPE_LIGHT_PROP_ANIM},
    {"START_CAMERA_PROP_ANIM", THORN_TYPE_CAMERA_PROP_ANIM},
    {"START_SPATIAL_PROP_ANIM", THORN_TYPE_SPATIAL_PROP_ANIM},
    {"SET_CAMERA", THORN_TYPE_SET_CAMERA},
    {"CONNECT_HARDPOINTS", THORN_TYPE_CONNECT_HARDPOINTS},
    {"START_SUB_SCENE", THORN_TYPE_START_SUB_SCENE},
    {"USER_EVENT", THORN_TYPE_USER_EVENT},
    {"START_PSYS", THORN_TYPE_START_PSYS},
    {"START_PSYS_PROP_ANIM", THORN_TYPE_PSYS_PROP_ANIM},
    {"START_AUDIO_PROP_ANIM", THORN_TYPE_AUDIO_PROP_ANIM},
    {"START_FOG_PROP_ANIM", THORN_TYPE_FOG_PROP_ANIM},
    {"START_REVERB_PROP_ANIM", THORN_TYPE_REVERB_PROP_ANIM},
    {"START_FLR_HEIGHT_ANIM", THORN_TYPE_FLOOR_HEIGHT_ANIM},
    {"SUBTITLE", THORN_TYPE_SUBTITLE},
};

// Releases a component at the end of the scope. Pass Object as the output of QueryInterface.
template <typename ComponentType>
struct ScopedComponent
{
    ComponentType* Object;

    explicit ScopedComponent(ComponentType* object = nullptr) : Object(object) {}
    ScopedComponent(const ScopedComponent&) = delete;
    ScopedComponent& operator=(const ScopedComponent&) = delete;
    ~ScopedComponent()
    {
        if (Object != nullptr)
            Object->Release();
    }

    // Takes over the reference of object, or none for null.
    void Reset(ComponentType* object)
    {
        if (Object != nullptr)
            Object->Release();
        Object = object;
    }
};
