// Remote correction: the body of a remote object follows the positions that the server sends.
//
// PhySys::RCBegin, RCSet and RCEnd start, feed and stop it. The classes are declared in
// Common/RemotePhysics.h.
//
// Retail: Common.dll, classes CRemotePhysicsController and CRemotePhysicsSimulation.

#include "PhySysInternal.h"
#include "Common/RemotePhysics.h"
#include "X86Math/X86Math.h"

#include <algorithm>

using namespace CmnPhySys;

namespace
{
    // In seconds. How fast a remote body loses the speed of its collisions.
    constexpr float COLLISION_SPEED_DECAY_TIME = 2.0f;
}

// The start pose does not count as a sample.
CRemotePhysicsController::CRemotePhysicsController(IVP_Real_Object* body,
                                                   const FLControllerGolemParms& parms,
                                                   const Vector& position,
                                                   const Quaternion& orientation,
                                                   const Vector& velocity)
    : IVP_Controller_Golem(body, parms)
    , CRemotePhysicsSimulation()
    , m_BodySpeed(body->core->Speed)
    , m_CollisionSpeed{0.0f, 0.0f, 0.0f}
{
    RemoteUpdate(position, orientation, 0.0);

    m_Velocity = velocity;
    m_SampleCount = 0;

    Environment->psi_listeners.Add(this);
}

// Retail: 0x06285aa0
CRemotePhysicsController::~CRemotePhysicsController()
{
    if (Environment->psi_listeners.Contains(this))
        Environment->psi_listeners.RemoveElement(this);
}

// Collects what collisions have changed since the last step. The controllers of the step, such as the
// engines of the ship, have not run yet.
void CRemotePhysicsController::event_PSI(IVP_Event_PSI* event)
{
    (void)event;

    // IVP has reduced the speed of the body itself.
    const float maxSpeed = Environment->anomaly_limits->MaxVelocity;
    if (Dot(m_BodySpeed, m_BodySpeed) >= maxSpeed * maxSpeed)
    {
        m_CollisionSpeed = Vector{0.0f, 0.0f, 0.0f};
        return;
    }

    // SpeedChange holds the pushes that the step has still to add.
    m_CollisionSpeed += Core->Speed + Core->SpeedChange - m_BodySpeed;
}

void CRemotePhysicsController::environment_will_be_deleted(IVP_Environment* environment)
{
    environment->psi_listeners.RemoveElement(this);
}

// Retail: 0x062923a0
void CRemotePhysicsController::RemoteUpdate(const Vector& position,
                                            const Quaternion& orientation,
                                            double timestamp)
{
    CRemotePhysicsSimulation::RemoteUpdate(position, orientation, timestamp);
    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);
}

// Unlike the golem, the body jumps to the computed pose in every step.
// Retail: 0x062923e0
void CRemotePhysicsController::do_simulation_controller(IVP_Event_Sim* eventSim,
                                                        IVP_U_Vector<IVP_Core>* affectedCores)
{
    (void)affectedCores;

    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);

    CRemotePhysicsSimulation::Doit((double)eventSim->delta_time);

    CurrentTargetPosition.k[0] = m_ProjectedPosition.x;
    CurrentTargetPosition.k[1] = m_ProjectedPosition.y;
    CurrentTargetPosition.k[2] = m_ProjectedPosition.z;

    TargetSpeed.k[0] = m_Velocity.x;
    TargetSpeed.k[1] = m_Velocity.y;
    TargetSpeed.k[2] = m_Velocity.z;

    // IVP_U_Quat ends with w, Quaternion starts with it.
    CurrentTargetQuat.x = m_Orientation.x;
    CurrentTargetQuat.y = m_Orientation.y;
    CurrentTargetQuat.z = m_Orientation.z;
    CurrentTargetQuat.w = m_Orientation.w;

    // Without the speed of its collisions the body would hit with its full speed again in every step of
    // a contact and push even a much heavier ship away.
    m_CollisionSpeed *= (std::max)(0.0f, 1.0f - eventSim->delta_time / COLLISION_SPEED_DECAY_TIME);

    beam_to_current_target(eventSim);

    // The jump sets the speed to 0. The original leaves it there, so a collision counts this body as
    // standing still (CB-352). The spin of a collision does not belong to the computed pose.
    m_BodySpeed = m_Velocity + m_CollisionSpeed;
    Core->Speed = m_BodySpeed;
    Core->RotSpeed = Vector{0.0f, 0.0f, 0.0f};
}

// Retail: 0x06292570
int CRemotePhysicsController::beam_to_target(const IVP_Event_Sim* eventSim, BeamReason reason)
{
    IVP_Controller_Manager_Ensure_Core_To_Be_In_Simulation(Core);

    if (reason == BEAM_POSITION_ERROR || reason == BEAM_ORIENTATION_ERROR)
        beam_to_current_target(eventSim);
    return 0;
}

// angVel has no effect.
// Retail: 0x06285900
void __cdecl PhySys::RCBegin(CSimple* object, const Vector& pos, const Vector& vel,
                             const Quaternion& orient, const Vector& angVel)
{
    (void)angVel;

    FLControllerGolemParms parms;

    parms.MaxTranslationForce[0] = 1.0e12f;
    parms.MaxTranslationForce[1] = 1.0e12f;
    parms.MaxTranslationForce[2] = 1.0e12f;
    parms.MaxDeltaPosition = g_PhySysConsts.RcMaxDeltaPosition;
    parms.DeltaOrientation = g_PhySysConsts.RcMaxDeltaOrientation;
    parms.ForceFactor = 1.0f;
    parms.DampFactor = 1.0f;
    parms.TorqueFactor = 1.0f;
    parms.AngularDampFactor = 1.0f;
    parms.MaxTorque = 1.0e12f;

    IVP_Real_Object* const body = object->BodyPtr;
    CRemotePhysicsController* const controller =
        new (std::nothrow) CRemotePhysicsController(body, parms, pos, orient, vel);

    IVP_Controller* const asController = controller;
    object->GolemController = asController;
}

// The controller of object must be the one from RCBegin, or null.
// Retail: 0x06285b00
void __cdecl PhySys::RCSet(CSimple* object, const Vector& pos, const Quaternion& orient, double time)
{
    IVP_Controller* const rc = object->GolemController;
    if (rc != nullptr)
    {
        CRemotePhysicsSimulation* const sim =
            static_cast<CRemotePhysicsController*>(rc);
        sim->RemoteUpdate(pos, orient, time);
    }
}

// Retail: 0x06285b30
void __cdecl PhySys::RCEnd(CSimple* object)
{
    IVP_Controller* const rc = object->GolemController;
    if (rc != nullptr)
    {
        delete rc;
        object->GolemController = nullptr;
    }
}

namespace
{
    // In seconds.
    constexpr double INITIAL_SYNC_BACKOFF = 5.0;
    // In metres. Above this distance the tolerances grow.
    constexpr double BLEND_SCALE_START_DISTANCE = 500.0;
    // Per metre.
    constexpr double BLEND_SCALE_PER_DISTANCE = 0.002;
    constexpr double MAX_BLEND_SCALE = 10.0;
} // namespace

namespace
{
    // In metres.
    double s_RemoteSyncPositionTolerance = 2.0;
    double s_RemoteSyncOrientTolerance   = 0.5;

    FILE* s_RemotePhysTraceFile = nullptr;
} // namespace

// Nothing calls it.
// Retail: 0x06291bb0
void CRemotePhysicsSimulation::Tracef(const char* format, ...)
{
    if (!m_Logging)
        return;

    char buffer[0x400];
    va_list args;
    va_start(args, format);
    _vsnprintf_s(buffer, _TRUNCATE, format, args);
    va_end(args);

    if (!IsMPServer())
    {
        // The root of c: is often not writable. The text is then lost.
        FILE* file = fopen("c:\\client.updates", "a+");
        if (file == nullptr)
            return;
        fprintf(file, "%s", buffer);
        fclose(file);
        return;
    }

    // On a server the file stays open.
    if (s_RemotePhysTraceFile == nullptr)
        s_RemotePhysTraceFile = fopen("c:\\flservertrace.txt", "wt");
    if (s_RemotePhysTraceFile == nullptr)
        return;
    fputs(buffer, s_RemotePhysTraceFile);
    fflush(s_RemotePhysTraceFile);
}

// Reset leaves m_Logging as it is.
// Retail: 0x06291c70
CRemotePhysicsSimulation::CRemotePhysicsSimulation()
    : m_Logging(false)
{
    Reset();
}

// Retail: 0x06291d50
CRemotePhysicsSimulation::~CRemotePhysicsSimulation()
{
}

// The samples, m_Orientation and m_Logging stay.
// Retail: 0x06291d70
void CRemotePhysicsSimulation::Reset()
{
    Vec3Assign(&m_Velocity, 0.0f, 0.0f, 0.0f);
    Vec3Assign(&m_BlendFromVelocity, 0.0f, 0.0f, 0.0f);
    Vec3Assign(&m_BlendToVelocity, 0.0f, 0.0f, 0.0f);
    Vec3Assign(&m_ProjectedPosition, 0.0f, 0.0f, 0.0f);

    m_SampleCount = 0;
    m_ConvergeWindow = 0.0;
    m_SimulationTime = 0.0;
    m_SyncBackoff = INITIAL_SYNC_BACKOFF;
}

// The orientation goes in as the first two columns of its matrix.
// Retail: 0x06291e10
void CRemotePhysicsSimulation::RemoteUpdate(const Vector& position,
                                            const Quaternion& orientation,
                                            double timestamp)
{
    const Matrix basis = QuaternionToMatrix(orientation);

    m_PositionDRV.AddSample(position, timestamp);

    Vector axisX;
    axisX.x = basis.e[0][0];
    axisX.y = basis.e[1][0];
    axisX.z = basis.e[2][0];
    m_OrientAxisXDRV.AddSample(axisX, timestamp);

    Vector axisY;
    axisY.x = basis.e[0][1];
    axisY.y = basis.e[1][1];
    axisY.z = basis.e[2][1];
    m_OrientAxisYDRV.AddSample(axisY, timestamp);

    ++m_SampleCount;

    m_BlendFromVelocity = m_Velocity;

    const double windowD = m_PositionDRV.ConvergeTime();
    const float windowF = (float)windowD;

    const Vector& accel = m_PositionDRV.GetAcceleration();
    const Vector& velocity = m_PositionDRV.GetVelocity();

    const float halfAccelX = accel.x * 0.5f;
    const float halfAccelY = accel.y * 0.5f;
    const float halfAccelZ = accel.z * 0.5f;

    const float scaledX = (float)(halfAccelX * windowD);
    const float scaledY = (float)(halfAccelY * windowD);
    const float scaledZ = (float)(halfAccelZ * windowD);

    const float productY = scaledY * windowF;
    const float productZ = scaledZ * windowF;
    Vec3Assign(&m_BlendToVelocity,
               (float)((double)scaledX * windowF + velocity.x),
               productY + velocity.y,
               productZ + velocity.z);

    m_ConvergeWindow = m_PositionDRV.ConvergeTime();
    m_SimulationTime = 0.0;
}

// Moves the position and both axes on by dt, makes the axes perpendicular unit vectors again and
// computes the velocity.
// Retail: 0x06291fe0
void CRemotePhysicsSimulation::Doit(double dt)
{
    m_SimulationTime += dt;
    m_PositionDRV.Doit(dt);
    m_OrientAxisXDRV.Doit(dt);
    m_OrientAxisYDRV.Doit(dt);

    m_OrientAxisXDRV.NormalizeProjectedPosition();
    m_OrientAxisXDRV.NormalizeTrackedPosition();
    m_OrientAxisYDRV.NormalizeProjectedPosition();
    m_OrientAxisYDRV.NormalizeTrackedPosition();

    const Vector& u = m_OrientAxisXDRV.GetProjectedPosition();
    const Vector& w = m_OrientAxisYDRV.GetProjectedPosition();

    const double dot = ((double)w.z * u.z + (double)w.y * u.y) + (double)w.x * u.x;

    Vector proj;
    Vec3Assign(&proj, (float)(u.x * dot), (float)(u.y * dot), (float)(u.z * dot));

    Vector perp;
    Vec3Assign(&perp, w.x - proj.x, w.y - proj.y, w.z - proj.z);

    const double invPerpLen =
        1.0f / sqrt(((double)perp.x * perp.x + (double)perp.y * perp.y) + (double)perp.z * perp.z);
    Vector v;
    Vec3Assign(&v, (float)(perp.x * invPerpLen), (float)(perp.y * invPerpLen),
               (float)(perp.z * invPerpLen));

    Vector cross;
    Vec3Assign(&cross,
               (float)((double)v.z * u.y - (double)u.z * v.y),
               (float)((double)u.z * v.x - (double)v.z * u.x),
               (float)((double)v.y * u.x - (double)u.y * v.x));

    const Matrix basis(u.x, v.x, cross.x,
                       u.y, v.y, cross.y,
                       u.z, v.z, cross.z);

    m_Orientation = MatrixToQuaternion(basis);

    m_ProjectedPosition = m_PositionDRV.GetProjectedPosition();

    // Within the window the velocity goes over from the old value to the new one.
    Vector published;
    if (m_SimulationTime < m_ConvergeWindow)
    {
        const float t = (float)(m_SimulationTime / m_ConvergeWindow);
        const Vector& from = m_BlendFromVelocity;
        const Vector& to = m_BlendToVelocity;
        Vec3Assign(&published,
                   (float)(((double)to.x - from.x) * t + from.x),
                   (float)(((double)to.y - from.y) * t + from.y),
                   (float)(((double)to.z - from.z) * t + from.z));
    }
    else
    {
        published = m_PositionDRV.ProjectVelocity(m_SimulationTime);
    }
    m_Velocity = published;
}

// True after m_SyncBackoff seconds, which doubles the wait for the next time. Also true if the
// position or an axis is too far off, which sets the wait back to INITIAL_SYNC_BACKOFF.
// Retail: 0x062925c0
bool CRemotePhysicsSimulation::CheckForSync(const Vector& observerPosition,
                                            const Vector& position,
                                            const Quaternion& orientation)
{
    if (m_SimulationTime > m_SyncBackoff)
    {
        m_SyncBackoff += m_SyncBackoff;
        return true;
    }

    // A larger distance to the observer allows a larger error.
    double blendScale = 1.0;
    {
        const double dx = (double)observerPosition.x - position.x;
        const double dy = (double)observerPosition.y - position.y;
        const double dz = (double)observerPosition.z - position.z;
        const double sampleDist = sqrt((dz * dz + dx * dx) + dy * dy);
        if (sampleDist > BLEND_SCALE_START_DISTANCE)
        {
            blendScale = sampleDist * BLEND_SCALE_PER_DISTANCE;
            if (blendScale > MAX_BLEND_SCALE)
                blendScale = MAX_BLEND_SCALE;
        }
    }

    bool forceSync = false;
    {
        const Vector& tracked = m_PositionDRV.GetTrackedPosition();
        const float ex = position.x - tracked.x;
        const float ey = position.y - tracked.y;
        const float ez = position.z - tracked.z;
        const double posError = sqrt(((double)ey * ey + (double)ez * ez) + (double)ex * ex);
        if (posError > s_RemoteSyncPositionTolerance * blendScale)
            forceSync = true;
    }

    if (!forceSync)
    {
        const Matrix basis = QuaternionToMatrix(orientation);

        const double axisThreshold = s_RemoteSyncOrientTolerance * blendScale;

        const Vector& axisXTracked = m_OrientAxisXDRV.GetTrackedPosition();
        const float xx = basis.e[0][0] - axisXTracked.x;
        const float xy = basis.e[1][0] - axisXTracked.y;
        const float xz = basis.e[2][0] - axisXTracked.z;
        const double axisXError = sqrt(((double)xy * xy + (double)xz * xz) + (double)xx * xx);
        if (axisXError > axisThreshold)
        {
            forceSync = true;
        }
        else
        {
            const Vector& axisYTracked = m_OrientAxisYDRV.GetTrackedPosition();
            const float yx = basis.e[0][1] - axisYTracked.x;
            const double yy = (double)basis.e[1][1] - axisYTracked.y;
            const double yz = (double)basis.e[2][1] - axisYTracked.z;
            const double axisYError = sqrt((yz * yz + yy * yy) + (double)yx * yx);
            if (axisYError > axisThreshold)
                forceSync = true;
        }
    }

    if (forceSync)
    {
        m_SyncBackoff = INITIAL_SYNC_BACKOFF;
    }
    return forceSync;
}
