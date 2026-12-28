// CEThruster.
//
// Retail: Common.dll, class CEThruster.

#include "Common/UtilityEquip.h"
#include "Common/Ship.h"
#include "ivp_physics/ivp_controller.h"

// Retail: 0x0629d120
CEThruster::CEThruster(CEqObj* ownerObj, unsigned short equipID, Archetype::CThrusterArchetype const* archObj,
                       bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_THRUSTER, ownerObj, equipID, archObj, missionFlag)
    , CPhysControllerEquip()
{
    m_CouldThrust = false;
    CPhysControllerEquip::ControlObject(m_Owner);
}

// Retail: 0x0629d1b0
CEThruster::~CEThruster()
{
    CExternalEquip::Destroy();
}

// Retail: 0x0629d2a0
float CEThruster::GetThrust() const
{
    return ThrusterArch()->MaxThrust;
}

// Retail: 0x0629d2b0
float CEThruster::GetPowerDraw() const
{
    return ThrusterArch()->PowerUsage;
}

// Retail: 0x0629d2c0
bool CEThruster::CouldThrust() const
{
    return m_CouldThrust;
}

// Retail: 0x0629d2d0
void CEThruster::do_simulation_controller(IVP_Event_Sim* eventSim, IVP_U_Vector<IVP_Core>* coreList)
{
    // Client and server must get the same thrust power: the difference is rounded to float once.
    (void)coreList;
    m_CouldThrust = false;
    if (!IsFunctioning())
        return;

    CShip* const ship = ObjectCast<CShip>(m_Owner, CObject::CLASS_SHIP);

    Archetype::CThrusterArchetype const* thrustArch = ThrusterArch();
    double const cost = (double)thrustArch->PowerUsage * (double)eventSim->delta_time;
    double const pool = ship->GetThrustPower();
    if (cost > pool)
    {
        Notify(INotify::NOT_ENOUGH_POWER, nullptr);
        return;
    }
    ship->SetThrustPower((float)(pool - cost));

    Vector dir;
    dir.x = -m_Owner->GetOrientation().e[0][2];
    dir.y = -m_Owner->GetOrientation().e[1][2];
    dir.z = -m_Owner->GetOrientation().e[2][2];
    Push(dir, thrustArch->MaxThrust * eventSim->delta_time);
    m_CouldThrust = true;
}

// Retail: 0x0629d290
bool CEThruster::IsControllerEnabled() const
{
    return GetControllerEnabled();
}

// Retail: 0x0629d240
bool CEThruster::Activate(bool on)
{
    if (CEquip::Activate(on))
    {
        Wakeup();
        return true;
    }
    m_CouldThrust = false;
    return false;
}

// Retail: 0x0629d270
bool CEThruster::EnableController()
{
    return ControlObject(m_Owner);
}

// Retail: 0x0629d280
bool CEThruster::DisableController()
{
    return CPhysControllerEquip::DisableController();
}

Archetype::CThrusterArchetype const* CEThruster::ThrusterArch() const
{
    return static_cast<Archetype::CThrusterArchetype const*>(m_Arch);
}
