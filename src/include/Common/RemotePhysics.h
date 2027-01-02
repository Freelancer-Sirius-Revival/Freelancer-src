// CRemotePhysicsSimulation computes the movement of a remote object from the samples of the
// network. CRemotePhysicsController moves the body.
//
// Retail: Common.dll, CRemotePhysicsSimulation and CRemotePhysicsController.

#pragma once

#include "Exports.h"
#include "Csys.h"
#include "Object.h"
#include "Common/DeadReckonedVector.h"
#include "IVP/ivp_controller.h"
#include "IVP/ivp_listener_psi.h"

#include <cmath>
#include <new>

// The inline members are compiled into each module. The others are only in Common.dll.
class SHARED_INLINE_API CRemotePhysicsSimulation
{
public:
    CRemotePhysicsSimulation();

    virtual ~CRemotePhysicsSimulation();
    // A new sample. timestamp is in seconds.
    virtual void RemoteUpdate(const Vector& position, const Quaternion& orientation,
                              double timestamp);

    // The distance to the tracked position.
    double CalcPositionError(const Vector& point) const
    {
        const Vector& tracked = m_PositionDRV.GetTrackedPosition();
        const double dx = (double)point.x - tracked.x;
        const double dy = (double)point.y - tracked.y;
        const double dz = (double)point.z - tracked.z;
        return sqrt((dx * dx + dz * dz) + dy * dy);
    }

    // The newest sample.
    Vector GetLatestUpdate() const
    {
        return m_PositionDRV.GetSample(0);
    }

    // 0 is the newest sample, 2 the oldest.
    Vector GetSample(int index) const
    {
        return m_PositionDRV.GetSample(index);
    }

    unsigned long GetSampleCount() const
    {
        return m_SampleCount;
    }

    double GetSimulationTime() const
    {
        return m_SimulationTime;
    }

    void SetLogging(bool enable)
    {
        m_Logging = enable;
    }

    // Moves on by dt seconds.
    void Doit(double dt);

    // Whether the object needs a new sample. position and orientation are its real pose. A larger
    // distance to observerPosition allows a larger error.
    bool CheckForSync(const Vector& observerPosition, const Vector& position, const Quaternion& orientation);

    // The samples and m_Logging stay.
    void Reset();

    // Only with SetLogging(true). A server writes c:\flservertrace.txt, a client appends to
    // c:\client.updates.

    void Tracef(const char* format, ...);  // retail: tracef

    const Vector& GetVelocity() const { return m_Velocity; }

private:
    // The two axes are the first columns of the orientation's matrix.
    CDeadReckonedVector m_PositionDRV;
    CDeadReckonedVector m_OrientAxisXDRV;
    CDeadReckonedVector m_OrientAxisYDRV;

protected:
    // The velocity after the last Doit.
    Vector m_Velocity;

private:
    // The velocity at the last sample.
    Vector m_BlendFromVelocity;
    // The velocity at the end of m_ConvergeWindow.
    Vector m_BlendToVelocity;

protected:
    Quaternion m_Orientation;
    Vector m_ProjectedPosition;
    unsigned long m_SampleCount;

private:
    double m_SimulationTime;
    // In seconds.
    double m_ConvergeWindow;
    // In seconds. CheckForSync is true when the last sample is older.
    double m_SyncBackoff;
    bool m_Logging;
};

// The controller of a remote object. PhySys::RCBegin makes it.
class CRemotePhysicsController : public IVP_Controller_Golem, public CRemotePhysicsSimulation,
                                 public IVP_Listener_PSI
{
public:
    CRemotePhysicsController(IVP_Real_Object* body, const FLControllerGolemParms& parms,
                             const Vector& position, const Quaternion& orientation,
                             const Vector& velocity);

    virtual ~CRemotePhysicsController();

    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* affectedCores) override;

    virtual int beam_to_target(const IVP_Event_Sim* eventSim, BeamReason reason) override;

    virtual void RemoteUpdate(const Vector& position, const Quaternion& orientation,
                              double timestamp) override;

    virtual void event_PSI(IVP_Event_PSI* event) override;

    virtual void environment_will_be_deleted(IVP_Environment* environment) override;

private:
    // The speed that the last step of the controller gave the body.
    Vector m_BodySpeed;
    // The change of speed by collisions that the computed movement does not show yet.
    Vector m_CollisionSpeed;
};
