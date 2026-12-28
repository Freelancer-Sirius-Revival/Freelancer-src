// CFLControllerGolem pulls a physics body to a target pose.
//
// CObject::GolemController holds the controller. Forces move the body, or it jumps to the target if
// it is too far away. CRemotePhysicsController (RemotePhysics.cpp) has the same base.
//
// Retail: Common.dll, class FLControllerGolem.

#include "PhySysInternal.h"
#include "Common/Hierarchy.h"
#include "X86Math/X86Math.h"

using namespace CmnPhySys;

// Constants local to this file.
namespace
{
    // How far the hull grows after a jump.
    constexpr float HULL_MARGIN_STEP = 0.01f;
    constexpr int HULL_LISTENER_LOOP_LIMIT = 100;
    // In seconds.
    constexpr float HULL_RESET_INTERVAL = 10.0f;
} // namespace

// Retail: 0x06343020
FLControllerGolemParms::FLControllerGolemParms()
{
    ForceFactor = 0.8f;
    DampFactor = 1.0f;
    TorqueFactor = 0.8f;
    AngularDampFactor = 1.0f;
    MaxTranslationForce[0] = 1.0e6f;
    MaxTranslationForce[1] = 1.0e6f;
    MaxTranslationForce[2] = 1.0e6f;
    MaxTorque = 1.0e6f;

    MaxDeltaPosition = 10.0f;
    DeltaOrientation = HALF_PI_FLOAT;
}

// The targets have time stamps. Each step moves them on to the current time and puts the result
// into CurrentTargetPosition and CurrentTargetQuat.

class CFLControllerGolem : public IVP_Controller_Golem  // retail: FLControllerGolem
{
public:
    CFLControllerGolem(IVP_Real_Object* body, FLControllerGolemParms const& parms)
        : IVP_Controller_Golem(body, parms)
    {
    }

    virtual ~CFLControllerGolem() {}

    // Called when the error is too large for the forces.
    virtual int beam_to_target(IVP_Event_Sim const* eventSim, BeamReason reason) override;
};

// Retail: 0x06343050
IVP_Controller_Golem::IVP_Controller_Golem(IVP_Real_Object* body,
                                           FLControllerGolemParms const& parms)
    : IVP_Controller_Motion(body, parms)
{
    InvRotDeltaTime = 1.0f;
    bHasTargetRotQuat = 0;

    TargetQuat.x = 0.0f;
    TargetQuat.y = 0.0f;
    TargetQuat.z = 0.0f;
    TargetQuat.w = 1.0f;
    TargetRotQuat.x = 0.0f;
    TargetRotQuat.y = 0.0f;
    TargetRotQuat.z = 0.0f;
    TargetRotQuat.w = 1.0f;

    TargetPosition.set(0.0f, 0.0f, 0.0f);
    TargetSpeed.set(0.0f, 0.0f, 0.0f);

    MaxDeltaPosition = parms.MaxDeltaPosition;
    DeltaOrientation = parms.DeltaOrientation;

    // The creator must set both targets at once.
    TargetPositionTime[0] = 0.0f;
    TargetPositionTime[1] = 0.0f;
    TargetQuatTime[0] = 0.0f;
    TargetQuatTime[1] = 0.0f;
}

// Retail: 0x06343120
IVP_Controller_Golem::~IVP_Controller_Golem()
{
}

// Moves the time stamp of the position back by delta. TargetQuatTime stays.
// Retail: 0x063435f0
void IVP_Controller_Golem::reset_time(IVP_Time delta)
{
    TargetPositionTime[0] -= delta.time_base;

    double offset = (double)TargetPositionTime[1] - (double)delta.time_offset;
    TargetPositionTime[1] = (float)offset;

    while (offset > 1.0)
    {
        TargetPositionTime[0] += 1.0f;
        offset = (double)TargetPositionTime[1] - 1.0;
        TargetPositionTime[1] = (float)offset;
    }

    if (TargetPositionTime[1] >= 0.0f)
        return;

    do
    {
        TargetPositionTime[0] -= 1.0f;
        offset = (double)TargetPositionTime[1] + 1.0;
        TargetPositionTime[1] = (float)offset;
    } while (offset < 0.0);
}

// Also wakes the core.
// Retail: 0x06343580
void IVP_Controller_Golem::set_target_position(Vector const& targetPosition,
                                               Vector const& targetSpeed,
                                               IVP_Time const& time)
{
    TargetPositionTime[0] = time.time_base;
    TargetPositionTime[1] = time.time_offset;

    TargetPosition.set(targetPosition.x, targetPosition.y, targetPosition.z);
    TargetSpeed.set(targetSpeed.x, targetSpeed.y, targetSpeed.z);

    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);
}

// Retail: 0x06343670
void IVP_Controller_Golem::set_target_quaternion(IVP_U_Quat const* targetQuat,
                                                 IVP_Time const& time,
                                                 IVP_U_Quat const* targetRotQuatOrNull,
                                                 float deltaTime)
{
    TargetQuat.x = targetQuat->x;
    TargetQuat.y = targetQuat->y;
    TargetQuat.z = targetQuat->z;
    TargetQuat.w = targetQuat->w;

    if (targetRotQuatOrNull != nullptr)
    {
        TargetRotQuat.x = targetRotQuatOrNull->x;
        TargetRotQuat.y = targetRotQuatOrNull->y;
        TargetRotQuat.z = targetRotQuatOrNull->z;
        TargetRotQuat.w = targetRotQuatOrNull->w;
        bHasTargetRotQuat = 1;
        InvRotDeltaTime = 1.0f / deltaTime;
    }
    else
    {
        bHasTargetRotQuat = 0;
    }

    TargetQuatTime[0] = time.time_base;
    TargetQuatTime[1] = time.time_offset;

    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);
}

// delta is the way from the body to the target, the result its squared length.
double IVP_Controller_Golem::update_position_error(IVP_U_Point& delta)
{
    delta.k[0] = CurrentTargetPosition.k[0] - Core->MWorldFCore.vv.k[0];
    delta.k[1] = CurrentTargetPosition.k[1] - Core->MWorldFCore.vv.k[1];
    delta.k[2] = CurrentTargetPosition.k[2] - Core->MWorldFCore.vv.k[2];

    if ((Body->flags & IVP_Real_Object::SHIFT_CORE_IS_ZERO_MASK) == 0)
    {
        IVP_U_Point shiftWorld;
        Core->MWorldFCore.vmult(&Body->shift_core_f_object, &shiftWorld);
        delta.subtract(&delta, &shiftWorld);
    }

    double const errorSq =
        ((double)(delta.k[1]) * delta.k[1] + (double)(delta.k[2]) * delta.k[2])
        + (double)(delta.k[0]) * delta.k[0];
    return errorSq;
}

// For each axis:
//   Speed += (ForceFactor * error + DampFactor * dt * (targetSpeed - speed)) / dt
//   RotSpeed += TorqueFactor * rotationError / dt - DampFactor * RotSpeed
// Forces and torques are limited per axis. If an error is larger than MaxDeltaPosition or
// DeltaOrientation, the body jumps to the target.
//
// The rounding and the order of the steps reach the physics.
// Retail: 0x06343150
void IVP_Controller_Golem::do_simulation_controller(IVP_Event_Sim* eventSim,
                                                    IVP_U_Vector<IVP_Core>* affectedCores)
{
    (void)affectedCores;

    float const dt = eventSim->delta_time;
    float const iDt = eventSim->i_delta_time;
    IVP_Time const& now = eventSim->environment->current_time;

    // The target at this moment.
    double const posElapsed = (((double)now.time_base - TargetPositionTime[0])
                               + now.time_offset) - TargetPositionTime[1];

    CurrentTargetPosition.k[2] = (float)(posElapsed * TargetSpeed.k[2] + TargetPosition.k[2]);
    CurrentTargetPosition.k[0] = (float)(posElapsed * TargetSpeed.k[0] + TargetPosition.k[0]);
    CurrentTargetPosition.k[1] = (float)(posElapsed * TargetSpeed.k[1] + TargetPosition.k[1]);

    if (bHasTargetRotQuat == 0)
    {
        CurrentTargetQuat = TargetQuat;
    }
    else
    {
        double const quatElapsed = (((double)now.time_base - TargetQuatTime[0])
                                    + now.time_offset) - TargetQuatTime[1];
        CurrentTargetQuat.set_interpolate_quat(&TargetQuat, &TargetRotQuat,
                                               (float)(quatElapsed * InvRotDeltaTime));
    }

    IVP_U_Point delta;
    double const deltaQuadLength = update_position_error(delta);
    if (deltaQuadLength > (double)MaxDeltaPosition * MaxDeltaPosition)
    {
        beam_to_target(eventSim, BEAM_POSITION_ERROR);
        return;
    }

    delta.k[0] *= ForceFactor;
    delta.k[1] *= ForceFactor;
    delta.k[2] *= ForceFactor;

    // The difference of the speeds.
    float const dampDt = DampFactor * dt;
    delta.k[0] = (float)((double)dampDt * TargetSpeed.k[0] + delta.k[0]);
    delta.k[1] = (float)((double)dampDt * TargetSpeed.k[1] + delta.k[1]);
    delta.k[2] = (float)((double)dampDt * TargetSpeed.k[2] + delta.k[2]);

    float const negDampDt = -(DampFactor * dt);
    delta.k[0] = (float)((double)negDampDt * Core->Speed.x + delta.k[0]);
    delta.k[1] = (float)((double)negDampDt * Core->Speed.y + delta.k[1]);
    delta.k[2] = (float)((double)negDampDt * Core->Speed.z + delta.k[2]);

    // The limit is a force, delta the step that this force causes.
    {
        double const iDtSquared = (double)iDt * iDt;
        for (int axis = 2; axis >= 0; --axis)
        {
            double const axisForce = fabs((double)Core->Mass * delta.k[axis] * iDtSquared);
            if (axisForce < MaxTranslationForce.k[axis])
                continue;

            double clamped = (double)Core->InvMass * dt * dt * MaxTranslationForce.k[axis];
            if (delta.k[axis] < 0.0f)
                clamped = -clamped;
            delta.k[axis] = (float)clamped;
        }
    }

    Core->Speed.z = (float)((double)(delta.k[2]) * iDt + Core->Speed.z);
    Core->Speed.x = (float)((double)(delta.k[0]) * iDt + Core->Speed.x);
    Core->Speed.y = (float)((double)(delta.k[1]) * iDt + Core->Speed.y);

    // The difference of the orientations as a rotation vector.
    IVP_U_Quat invTargetQuat;
    invTargetQuat.set_invert_unit(&CurrentTargetQuat);

    IVP_U_Quat relativeQuat;
    relativeQuat.set_mult_quat(&invTargetQuat, &Core->QWorldFCoreNext);

    IVP_U_Point relativeQuatXYZ;
    relativeQuatXYZ.set(relativeQuat.x, relativeQuat.y, relativeQuat.z);
    IVP_U_Point rotError;
    IVP_DoubleAsinVector(&relativeQuatXYZ, &rotError);

    double const rotQuadLength =
        ((double)(rotError.k[2]) * rotError.k[2] + (double)(rotError.k[1]) * rotError.k[1])
        + (double)(rotError.k[0]) * rotError.k[0];

    // A NaN jumps, too.
    if (!((double)DeltaOrientation * DeltaOrientation >= rotQuadLength))
    {
        beam_to_target(eventSim, BEAM_ORIENTATION_ERROR);
        return;
    }

    // q and -q are the same rotation. The sign of the dot product shows which one this is.
    double const quatDot =
        (((double)Core->QWorldFCoreNext.w * CurrentTargetQuat.w
          + (double)Core->QWorldFCoreNext.z * CurrentTargetQuat.z)
         + (double)Core->QWorldFCoreNext.y * CurrentTargetQuat.y)
        + (double)CurrentTargetQuat.x * Core->QWorldFCoreNext.x;

    double rotScale = (double)iDt * TorqueFactor;
    if (quatDot >= 0.0)
        rotScale = -rotScale;

    rotError.k[2] = (float)(rotError.k[2] * rotScale);
    rotError.k[0] = (float)(rotScale * rotError.k[0]);
    rotError.k[1] = (float)(rotError.k[1] * rotScale);

    // DampFactor again: a golem does not use AngularDampFactor.
    double const negDamp = -(double)DampFactor;
    float rotDelta[3];
    rotDelta[0] = (float)(negDamp * Core->RotSpeed.x + rotError.k[0]);
    rotDelta[1] = (float)(negDamp * Core->RotSpeed.y + rotError.k[1]);
    rotDelta[2] = (float)(negDamp * Core->RotSpeed.z + rotError.k[2]);

    // The limit is a torque, so the inertia of each axis counts.
    {
        float const rotInertiaAxis[3] = {Core->RotInertia.x, Core->RotInertia.y,
                                         Core->RotInertia.z};
        float const invRotInertiaAxis[3] = {Core->InvRotInertia.x, Core->InvRotInertia.y,
                                            Core->InvRotInertia.z};
        for (int axis = 2; axis >= 0; --axis)
        {
            double const axisTorque = (double)iDt * rotInertiaAxis[axis] * rotDelta[axis];
            if (fabs(axisTorque) < MaxTorque.k[axis])
                continue;

            double clamped = (double)invRotInertiaAxis[axis] * dt * MaxTorque.k[axis];
            if (axisTorque < 0.0)
                clamped = -clamped;
            rotDelta[axis] = (float)clamped;
        }
    }

    Core->RotSpeed.x = rotDelta[0] + Core->RotSpeed.x;
    Core->RotSpeed.y = rotDelta[1] + Core->RotSpeed.y;
    Core->RotSpeed.z = rotDelta[2] + Core->RotSpeed.z;
}

// The body jumps to the target.
// Retail: 0x06343130
void IVP_Controller_Golem::beam_to_current_target(IVP_Event_Sim const* eventSim)
{
    (void)eventSim;

    Body->beam_object_to_new_position(&CurrentTargetQuat, &CurrentTargetPosition, 1);
}

// Retail: 0x06288950
int CFLControllerGolem::beam_to_target(IVP_Event_Sim const* eventSim, BeamReason reason)
{
    (void)reason;

    beam_to_current_target(eventSim);

    return 0;
}

// Moves the body inside its core, and the core stays. A moving part that is merged into the core of
// its parent needs this. Then the hull grows, and its listeners hear of it.
//
// Retail: 0x06343cc0
bool __cdecl PhySys::BeamBodyToWorldPose(IVP_Real_Object* referenceBodyOrNull, IVP_Real_Object* object,
                                         IVP_U_Quat const* worldQuat, Vector const& worldPosition)
{

    IVP_U_Matrix localBase;
    if (referenceBodyOrNull != nullptr)
    {
        IVP_NarrowPhaseCacheSlot const* const slot = referenceBodyOrNull->get_cache_object_no_lock();
        localBase = slot->WorldTransform;
    }
    else
    {
        localBase.init();
    }

    IVP_U_Matrix worldFromObject;
    worldQuat->set_matrix(&worldFromObject);
    worldFromObject.vv.set(worldPosition.x, worldPosition.y, worldPosition.z);

    IVP_U_Matrix combined;
    localBase.mmult4(&worldFromObject, &combined);

    // The pose of the core at this moment.
    IVP_Core const* const core = object->core;
    IVP_Environment const* const env = object->environment;

    float const alpha = (float)(
        (((double)env->current_time.time_base - core->TimeOfLastPsi.time_base)
         + env->current_time.time_offset - core->TimeOfLastPsi.time_offset)
        * core->IDeltaTime);

    float const dTime = (float)(
        ((double)env->current_time.time_base - core->TimeOfLastPsi.time_base)
        + env->current_time.time_offset - core->TimeOfLastPsi.time_offset);

    IVP_U_Quat interpQuat;
    interpQuat.set_interpolate_quat(&core->QWorldFCore, &core->QWorldFCoreNext, alpha);

    IVP_U_Matrix coreWorld;
    interpQuat.set_matrix(&coreWorld);

    PhySys_Vec3AddMul((Vector&)coreWorld.vv, core->PosWorldFCore, core->DeltaWorldFCore, dTime);

    // ApplyLocalCsys takes the core in the space of the object.
    IVP_U_Matrix objectFromCore;
    combined.mimult4(&coreWorld, &objectFromCore);
    object->ApplyLocalCsys(&objectFromCore);

    IVP_Hull_Manager& hull = object->hull_manager;
    float const newOuter = (float)((double)hull.OuterValueAtNextPsi + HULL_MARGIN_STEP);
    hull.OuterGradient = 0.0f;
    hull.OuterValueAtNextPsi = newOuter;
    hull.InnerGradient = 0.0f;
    hull.OuterValueAtLastEdit = newOuter;

    IVP_Real_Object_Free_Cache_Object(object);

    object->recalc_exact_mindists();
    object->recalc_invalid_mindists();

    int guard = HULL_LISTENER_LOOP_LIMIT;
    // The test uses the unrounded value, because a tiny negative one becomes 0 as a float.
    double excessExact = (double)hull.Pool.PoolMinKey - hull.OuterValueAtNextPsi;
    float excess = (float)excessExact;
    while (excessExact < 0.0)
    {
        // An empty pool has no listener to call.
        if (hull.Pool.PoolLiveIndex == 0xffff)
            break;
        IVP_Hull_Manager::Entry const& e = hull.Pool.PoolEntries[hull.Pool.PoolLiveIndex];
        static_cast<IVP_Listener_Hull*>(e.Payload)->hull_limit_exceeded_event(&hull, excess);

        int const guardBeforeDecrement = guard;
        guard -= 1;
        if (guardBeforeDecrement < 0)
            break;

        excessExact = (double)hull.Pool.PoolMinKey - hull.OuterValueAtNextPsi;
        excess = (float)excessExact;
    }

    if ((double)(int32_t)hull.TimeOfNextReset < (double)hull.LastEditTimeHi)
    {
        hull.DrainAndShift();
        hull.TimeOfNextReset = (uint32_t)(int32_t)((double)hull.LastEditTimeHi + HULL_RESET_INTERVAL);
    }

    return true;
}

// A golem gets its controller, a merged part joins the core of its root.
// Retail: 0x06288e60
void __cdecl PhySys::AttachGolemController(CObject* object, CreateParms const& parms)
{
    if (parms.Type == PhySys::ANIM_TECHNIQUE_GOLEM)
    {
        object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_GOLEM;

        FLControllerGolemParms golemParms;

        golemParms.ForceFactor = g_PhySysConsts.GolemForceFactor;
        golemParms.DampFactor = g_PhySysConsts.GolemDampFactor;
        golemParms.TorqueFactor = g_PhySysConsts.GolemTorqueFactor;
        golemParms.AngularDampFactor = g_PhySysConsts.GolemAngularDampFactor;
        golemParms.MaxTranslationForce[0] = g_PhySysConsts.GolemMaxTranslationForce.x;
        golemParms.MaxTranslationForce[1] = g_PhySysConsts.GolemMaxTranslationForce.y;
        golemParms.MaxTranslationForce[2] = g_PhySysConsts.GolemMaxTranslationForce.z;
        golemParms.MaxTorque = g_PhySysConsts.GolemMaxTorque;
        golemParms.MaxDeltaPosition = g_PhySysConsts.GolemMaxDeltaPosition;
        golemParms.DeltaOrientation = g_PhySysConsts.GolemDeltaOrientation;

        CFLControllerGolem* const golem = new (std::nothrow) CFLControllerGolem(object->BodyPtr, golemParms);
        object->GolemController = golem;
        if (golem == nullptr)
            return;

        IVP_Time const now = PhySys::GetCurrentTime(parms.SystemID);

        Quaternion const mathQuat = MatrixToQuaternion(object->GetOrientation());

        // Quaternion starts with w, IVP_U_Quat ends with it.
        IVP_U_Quat const ivpQuat = {mathQuat.x, mathQuat.y, mathQuat.z, mathQuat.w};

        Vector const zeroSpeed = {0.0f, 0.0f, 0.0f};

        golem->set_target_position(object->GetPosition(), zeroSpeed, now);
        golem->set_target_quaternion(&ivpQuat, now, nullptr, 0.0f);
        return;
    }

    if (parms.Type != PhySys::ANIM_TECHNIQUE_MERGED)
        return;

    object->PhysicsControlMode = PhySys::ANIM_TECHNIQUE_MERGED;

    CObject const* const root = GetRoot(object);
    IVP_Merge_Object_Into_Core(root->BodyPtr, object->BodyPtr, MERGE_MEASURE_DISTANCE);
}
