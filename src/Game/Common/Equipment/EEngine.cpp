// CEEngine.
//
// Retail: Common.dll, class CEEngine.

#include "Common/EngineEquip.h"
#include "Common/Constants.h"
#include "Common/DecompExtended.h"
#include "Common/Hierarchy.h"
#include "Common/IBehaviorManager.h"
#include "Common/Ship.h"
#include "Decomp/TextBuffer.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdint>
#include <math.h>

// Retail: 0x06295c40
CEEngine::CEEngine(CShip* ownerObj, unsigned short equipID, const Archetype::CEngineArchetype* archObj,
                   bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_ENGINE, ownerObj, equipID, archObj, missionFlag)
    , CPhysControllerEquip()
{
    m_LastWakeThrottle = 0.0f;
    m_CruiseRampElapsed = 0.0f;
    m_CruiseChargeTimeElapsed = 0.0f;
    m_CruiseActive = false;

    // One nozzle for each existing hardpoint HpEngine01, HpEngine02, ...
    CacheString hpName;
    long hpHandle = INVALID_INSTANCE_INDEX;
    HardpointInfo info;
    const Archetype::CShipArchetype* shipArch = static_cast<Archetype::CShipArchetype*>(ownerObj->GetArchetype());
    const int numNozzles = shipArch->NumExhaustNozzles;
    for (int index = 1; index <= numNozzles; ++index)
    {
        BuildNozzleHPName(index, hpName);
        if (!FindHardpointOS(m_Owner->GetIndex(), hpName.Value, hpHandle, info))
            continue;

        unsigned short subObjID = ownerObj->InstToSubobjID(hpHandle);

        m_Nozzles.push_back(ExhaustNozzleInfo());
        ExhaustNozzleInfo& newRecord = m_Nozzles.back();
        newRecord.SubObjID = subObjID;
        newRecord.ParentInstance = hpHandle;
        newRecord.Offset.rotation = info.Orient;
        newRecord.Offset.translation = info.Position;
    }

    if (CEquip::Activate(true))
        EnableController();
    else
        DisableController();
}

// Retail: 0x06295e40
CEEngine::~CEEngine()
{
    Destroy();
}

// Retail: 0x06296600
void __cdecl CEEngine::BuildNozzleHPName(int index, CacheString& out)
{
    char scratch[0x100];
    FormatToBuffer(scratch, "HpEngine0%d", index);
    out.Value = StringAlloc(scratch, false);
}

// Retail: 0x06295ee0
bool CEEngine::IsFunctioning() const
{
    bool hasNozzleOrIndestructible;
    if (!m_Nozzles.empty())
    {
        hasNozzleOrIndestructible = true;
    }
    else
    {
        const Archetype::CEngineArchetype* engineArch = static_cast<Archetype::CEngineArchetype*>(m_Arch);
        hasNozzleOrIndestructible = engineArch->Indestructible;
    }
    return IsActive() && !IsDisabled() && !IsDestroyed() && IsControllerEnabled() &&
           hasNozzleOrIndestructible;
}

// Retail: 0x06295f60
bool CEEngine::Activate(bool on)
{
    if (!on)
    {
        EngageCruise(false, false);
    }
    if (CEquip::Activate(on))
    {
        EnableController();
        return true;
    }
    DisableController();
    return false;
}

// Retail: 0x062961a0
bool CEEngine::EnableController()
{
    if (!IsActive())
        return false;
    return ControlObject(m_Owner);
}

// Retail: 0x062961c0
bool CEEngine::DisableController()
{
    return CPhysControllerEquip::DisableController();
}

namespace
{
    CShip* OwnerShipOrNull(CEqObj* owner)
    {
        return ObjectCast<CShip>(owner, CObject::CLASS_SHIP);
    }

    bool s_CruiseEnabled = true;

    bool s_DropCruiseOnEmptyPower = false;

    const DecompExtended::Key ENGINE_KEYS[] = {
        DecompExtended::Bool("Cruise", "enabled", &s_CruiseEnabled, true,
                           DecompExtended::SIDE_MUST_MATCH,
                           "Ships can use their cruise engines. false: no ship can, neither "
                           "player nor NPC."),
        DecompExtended::Bool("Cruise", "drop_on_empty_power", &s_DropCruiseOnEmptyPower, false,
                           DecompExtended::SIDE_MUST_MATCH,
                           "true: ships leave cruise when their power runs out, also while the "
                           "cruise engine charges. false: they stay in cruise without thrust "
                           "until they have power again."),
    };

    DecompExtended::Registration s_EngineKeysRegistration(ENGINE_KEYS);
} // namespace

// Retail: 0x06295fa0
bool CEEngine::Update(float dt, unsigned flags)
{
    if (!IsFunctioning())
        return CEquip::Update(dt, flags);

    const Archetype::CEngineArchetype* const engineArch = EngineArch();
    if (m_CruiseActive)
    {
        if (m_CruiseChargeTimeElapsed < engineArch->CruiseChargeTime)
        {
            const float prev = m_CruiseChargeTimeElapsed;
            const double next = (double)dt + prev;
            m_CruiseChargeTimeElapsed = (float)next;
            if (prev < 0.0f)
            {
                if (next >= 0.0)
                {
                    CruiseState code = CRUISE_STATE_CHARGING;
                    if (engineArch->CruiseChargeTime <= 0.0f)
                        code = CRUISE_STATE_CHARGED;
                    Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
                }
            }
            else if (prev < engineArch->CruiseChargeTime &&
                     next >= (double)engineArch->CruiseChargeTime)
            {
                CruiseState code = CRUISE_STATE_CHARGED;
                Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
            }
        }
    }
    else if (m_CruiseChargeTimeElapsed < 0.0f)
    {
        // The disruption goes on while cruise is off.
        const double next = (double)dt + m_CruiseChargeTimeElapsed;
        m_CruiseChargeTimeElapsed = (next < 0.0) ? (float)next : 0.0f;
    }

    // The controller sleeps until the throttle changes.
    if ((CObject::NO_DYNAMICS & flags) == 0)
    {
        const float throttle = OwnerShipOrNull(m_Owner)->GetThrottle();
        if (throttle != m_LastWakeThrottle && throttle != 0.0f)
        {
            Wakeup();
            m_LastWakeThrottle = throttle;
        }
    }
    return CEquip::Update(dt, flags);
}

// Retail: 0x06296250
bool CEEngine::EngageCruise(bool engage, bool instant)
{
    if (!s_CruiseEnabled || !IsActive() || m_CruiseActive == engage)
        return m_CruiseActive;
    m_CruiseActive = engage;

    const Archetype::CEngineArchetype* const engineArch = EngineArch();
    if (engage)
    {
        OwnerShipOrNull(m_Owner)->SetThrottle(1.0f);
        if (instant)
        {
            m_CruiseChargeTimeElapsed = engineArch->CruiseChargeTime;
            CruiseState code = CRUISE_STATE_CHARGED;
            Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
            Wakeup();
            return m_CruiseActive;
        }
        // The ramp starts where the cruise thrust equals the engine's normal thrust. The quotient
        // is rounded to float once.
        const float thrust = engineArch->ThrustMultiplier;
        const double drag = (double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                            GetCruiseSpeed();
        m_CruiseRampElapsed = (float)((double)g_EngineEquipConsts.CruiseAccelTime * thrust / drag);
        // During a disruption cruise is on but does not charge yet, so there is no event.
        if (m_CruiseChargeTimeElapsed >= 0.0f)
        {
            CruiseState code = CRUISE_STATE_CHARGING;
            Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
        }
        Wakeup();
        return m_CruiseActive;
    }

    OwnerShipOrNull(m_Owner)->SetThrottle(1.0f);
    CruiseState code;
    if (instant)
    {
        m_CruiseChargeTimeElapsed = -g_EngineEquipConsts.CruiseDisruptTime;
        code = CRUISE_STATE_DISRUPTED;
    }
    else
    {
        if (m_CruiseChargeTimeElapsed > 0.0f)
            m_CruiseChargeTimeElapsed = 0.0f;
        code = CRUISE_STATE_OFF;
    }
    Notify(INotify::ENGINE_CRUISE_STATE_CHANGED, &code);
    m_CruiseRampElapsed = 0.0f;
    Wakeup();
    return m_CruiseActive;
}

// Retail: 0x06296120
void CEEngine::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    std::vector<ExhaustNozzleInfo>::iterator it = m_Nozzles.begin();
    while (it != m_Nozzles.end())
    {
        if (it->SubObjID == subObjID)
        {
            it = m_Nozzles.erase(it);
            Notify(INotify::ARCH_GROUP_DESTROYED, (void*)(uintptr_t)subObjID);
        }
        else
        {
            ++it;
        }
    }
}

// Retail: 0x062961e0
float CEEngine::GetLinearDrag() const
{
    return EngineArch()->LinearDrag;
}

// Retail: 0x062963e0
double CEEngine::GetCruiseDrag() const
{
    const Archetype::CEngineArchetype* const engineArch = EngineArch();
    return (double)engineArch->LinearDrag + g_EngineEquipConsts.CruiseDrag;
}

// Rounded to float once, at the end: the physics uses it.
// Retail: 0x062961f0
float CEEngine::GetThrust(float throttle) const
{
    const Archetype::CEngineArchetype* const engineArch = EngineArch();
    double result = throttle;
    if (throttle < 0.0f)
        result = result * engineArch->ReverseFraction;
    return (float)(result * engineArch->ThrustMultiplier);
}

// Retail: 0x06296220
float CEEngine::GetPowerDraw(float throttle) const
{
    if (!IsFunctioning())
        return 0.0f;

    return fabsf(throttle) * EngineArch()->PowerDrawFactor;
}

float CEEngine::GetCruiseSpeed() const
{
    const float cruiseSpeed = EngineArch()->CruiseSpeed;
    return cruiseSpeed > 0.0f ? cruiseSpeed : g_EngineEquipConsts.CruisingSpeed;
}

// Retail: 0x062963f0
float CEEngine::GetCruiseThrust(float throttle) const
{
    return (float)((double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                              GetCruiseSpeed() * throttle);
}

// Retail: 0x06296420
float CEEngine::GetCruisePowerDraw() const
{
    return EngineArch()->CruisePowerUsage;
}

// Retail: 0x06295a10
bool CEEngine::IsCruiseEngaged() const
{
    return m_CruiseActive;
}

// Retail: 0x062961d0
bool CEEngine::IsControllerEnabled() const
{
    return GetControllerEnabled();
}

// Retail: 0x0629ba30
float CEEngine::GetCruiseChargeTimeElapsed() const
{
    return m_CruiseChargeTimeElapsed;
}

// Retail: 0x06295a20
float CEEngine::GetCruiseChargeTime() const
{
    return EngineArch()->CruiseChargeTime;
}

// The cruise ramp goes on without enough power. Client and server must get the same bits here: the
// products are rounded only where they are stored in a float.
// Retail: 0x06296430
void CEEngine::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    (void)coreList;
    if (!IsFunctioning())
        return;

    CShip* const ship = OwnerShipOrNull(m_Owner);

    const Archetype::CEngineArchetype* engineArch = EngineArch();
    const float dt = eventSim->delta_time;
    float force;
    double powerRate;
    if (m_CruiseActive)
    {
        if (m_CruiseChargeTimeElapsed < engineArch->CruiseChargeTime)
        {
            force = GetThrust(ship->GetThrottle());
        }
        else
        {
            float ramp = 1.0f;
            const double accel = (double)m_CruiseRampElapsed + dt;
            m_CruiseRampElapsed = (float)accel;
            if (accel < g_EngineEquipConsts.CruiseAccelTime)
                ramp = (float)(accel / g_EngineEquipConsts.CruiseAccelTime);
            const float throttle = ship->GetThrottle();
            force = (float)((double)(OwnerShipOrNull(m_Owner)->GetLinearDrag()) *
                                       GetCruiseSpeed() * throttle * ramp);
        }
        powerRate = engineArch->CruisePowerUsage;
    }
    else
    {
        const float throttle = ship->GetThrottle();
        powerRate = (double)(fabsf(throttle)) * engineArch->PowerDrawFactor;
        force = GetThrust(throttle);
    }

    const double newPower = (double)ship->GetPower() - powerRate * dt;
    // Also true for NaN.
    if (!(newPower >= 0.0))
    {
        if (s_DropCruiseOnEmptyPower && m_CruiseActive)
        {
            IBehaviorManager* const behavior = ship->GetBehaviorInterface();
            if (behavior != nullptr)
                behavior->UpdateCurrentBehaviorCruise(false);
        }
        return;
    }
    ship->SetPower((float)newPower);
    if (force == 0.0f)
        return;

    Vector dir;
    dir.x = ship->GetOrientation().e[0][2];
    dir.y = ship->GetOrientation().e[1][2];
    dir.z = ship->GetOrientation().e[2][2];
    Push(dir, -(force * dt));
}

// Retail: 0x0629fb90
const Archetype::CEngineArchetype* CEEngine::EngineArch() const
{
    return static_cast<const Archetype::CEngineArchetype*>(m_Arch);
}
