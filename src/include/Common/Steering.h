// The controllers that turn a ship and push it sideways.
//
// Retail: Common.dll, classes CSteering, CNudgeEngine and CStrafeEngine.

#pragma once

#include "Common/EngineEquip.h"
#include "Common/StrafeDir.h"
#include "IVP/ivp_controller.h"

// Turns the ship by the axis throttle.
class COMMON_API CSteering : public CPhysControllerEquip
{
public:
    CSteering();
    virtual ~CSteering();

    virtual bool EnableController() override;

    bool Activate(bool on);
    bool IsActive() const;
    double GetAxisSteeringTorque(unsigned axis, float factor) const;
    const Vector& GetAxisThrottle() const;
    void SetAxisThrottle(const Vector& throttle);
    void SetOwner(CShip* ship);

protected:
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    static const float AXIS_CHANGE_THRESHOLD;

private:
    CShip* m_OwnerShip;
    bool m_Active;
    Vector m_AxisThrottle;
};

// Pushes the ship with a small force, the nudge vector in ship space.
class COMMON_API CNudgeEngine : public CPhysControllerEquip
{
public:
    CNudgeEngine();
    virtual ~CNudgeEngine();

    virtual bool EnableController() override;

    bool Activate(bool on);
    bool IsActive() const;
    Vector GetNudgeVec() const;
    // Limits the vector to a length of 1.
    void SetNudgeVec(const Vector& vec);
    void SetOwner(CShip* ship);

protected:
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

    static const float NUDGE_CHANGE_THRESHOLD;

private:
    CShip* m_OwnerShip;
    bool m_Active;
    Vector m_CurrentNudge;
};

// Pushes the ship to the side, up or down with its thrust power.
class COMMON_API CStrafeEngine : public CPhysControllerEquip
{
public:
    CStrafeEngine();
    virtual ~CStrafeEngine();

    virtual bool EnableController() override;

    StrafeDir GetStrafe() const;
    void SetStrafe(StrafeDir dir);
    void SetOwner(CShip* ship);

protected:
    // Without enough thrust power the strafe ends.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

private:
    CShip* m_OwnerShip;
    StrafeDir m_CurrentStrafe;
};
