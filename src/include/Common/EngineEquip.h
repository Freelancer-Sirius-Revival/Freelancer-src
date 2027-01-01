// The power plant and the engine.
//
// Retail: Common.dll, classes CEPower, CPhysControllerEquip and CEEngine.

#pragma once

#include "Common/Equip.h"
#include "Common/PhySys.h"
#include "Common/RoomData.h"

// A power plant. It recharges the power of its owner and the thrust power of a ship.
class COMMON_API CEPower : public CInternalEquip
{
public:
    CEPower(CEqObj* ownerObj, unsigned short equipID, const Archetype::CPowerArchetype* arch,
            bool missionFlag);
    virtual ~CEPower();

    virtual bool Update(float dt, unsigned flags) override;
    // These are 0 for a destroyed power plant.
    float GetChargeRate() const;
    float GetCapacity() const;
    float GetThrustCapacity() const;
    float GetThrustChargeRate() const;
    static CEPower* Cast(CEquip* equip) { return EquipCast<CEPower>(equip, EQUIP_TYPE_POWER); }
    static const CEPower* Cast(const CEquip* equip) { return EquipCast<CEPower>(equip, EQUIP_TYPE_POWER); }

protected:
    const Archetype::CPowerArchetype* PowerArch() const;
};

// The base of equipment that is also a physics controller. The destructor unregisters the
// controller.
class COMMON_API CPhysControllerEquip : public PhySys::CController
{
public:
    CPhysControllerEquip();
    virtual ~CPhysControllerEquip();

    virtual bool EnableController() = 0;
    // Returns false.
    virtual bool DisableController();
    virtual bool IsControllerEnabled() const;

protected:
    // Registers the controller for the object and wakes it. A registered controller keeps its
    // object. Returns true.
    virtual bool ControlObject(CObject* object);

public:
    bool GetControllerEnabled() const { return m_ControllerEnabled; }

private:
    bool m_ControllerEnabled;
};

enum CruiseState : int
{
    CRUISE_STATE_OFF = 0,
    CRUISE_STATE_DISRUPTED = 1,  // off, and charging is blocked for CRUISE_DISRUPT_TIME
    CRUISE_STATE_CHARGING = 2,
    CRUISE_STATE_CHARGED = 3,
};

// The engine of a ship. Its thrust and the cruise thrust act in every physics step.
class COMMON_API CEEngine : public CInternalEquip, public CPhysControllerEquip
{
public:
    CEEngine(CShip* ownerShip, unsigned short equipID, const Archetype::CEngineArchetype* arch,
             bool missionFlag);
    virtual ~CEEngine();

    static CEEngine* Cast(CEquip* equip) { return EquipCast<CEEngine>(equip, EQUIP_TYPE_ENGINE); }
    static const CEEngine* Cast(const CEquip* equip) { return EquipCast<CEEngine>(equip, EQUIP_TYPE_ENGINE); }
    const Archetype::CEngineArchetype* EngineArch() const;

    // "HpEngine0" and the index. Index 10 gives "HpEngine010".
    static void __cdecl BuildNozzleHPName(int index, CacheString& out);

    // False without an exhaust nozzle, unless the archetype is indestructible.
    virtual bool IsFunctioning() const override;
    // Switching off also ends cruise.
    virtual bool Activate(bool on) override;
    // Counts the cruise charge time.
    virtual bool Update(float dt, unsigned flags) override;
    // Starts or ends cruise and returns whether cruise is on. Both set the throttle to 1. With
    // instant, cruise starts without charging, and ends with a disruption.
    bool EngageCruise(bool engage, bool instant);
    // False if the engine is off.
    virtual bool EnableController() override;
    virtual bool DisableController() override;
    // Removes the nozzles on the destroyed group.
    virtual void NotifyArchGroupDestroyed(unsigned short subObjID) override;

    float GetLinearDrag() const;
    // The drag of the engine and CRUISE_DRAG.
    double GetCruiseDrag() const;
    // A negative throttle gives the reverse thrust.
    float GetThrust(float throttle) const;
    // In a second, 0 if the engine does not work.
    float GetPowerDraw(float throttle) const;
    // In m/s: cruise_speed of the engine, or CRUISING_SPEED if that is not above 0.
    float GetCruiseSpeed() const;
    // The thrust that holds the cruise speed, times the throttle.
    float GetCruiseThrust(float throttle) const;
    // In a second.
    float GetCruisePowerDraw() const;
    bool IsCruiseEngaged() const;
    virtual bool IsControllerEnabled() const override;
    float GetCruiseChargeTimeElapsed() const;
    float GetCruiseChargeTime() const;

protected:
    // One physics step: takes the power and pushes the ship forward. Without enough power there is
    // no thrust.
    virtual void do_simulation_controller(IVP_Event_Sim* eventSim,
                                          IVP_U_Vector<IVP_Core>* coreList) override;

public:
    const std::vector<ExhaustNozzleInfo>& NozzleInfos() const { return m_Nozzles; }

private:
    // The nozzles that are not destroyed.
    std::vector<ExhaustNozzleInfo> m_Nozzles;
    float m_LastWakeThrottle;
    // In seconds. After the charge the cruise thrust grows from the engine's normal thrust to its
    // full value within CRUISE_ACCEL_TIME.
    float m_CruiseRampElapsed;
    // In seconds. Cruise is charged when it reaches the archetype's CruiseChargeTime. A disruption
    // sets it to -CRUISE_DISRUPT_TIME.
    float m_CruiseChargeTimeElapsed;
    // Also true while cruise charges.
    bool m_CruiseActive;
};
