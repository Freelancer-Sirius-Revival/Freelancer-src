// CEPower.
//
// Retail: Common.dll, class CEPower.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Fuse.h"
#include "Common/IObjInspectImpl.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Common/Spatial.h"
#include "Common/Timing.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ivp_physics/ivp_real_object.h"
#include "ivp_physics/ivp_controller.h"

#include <cstdarg>
#include <cstdint>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "EquipInternal.h"

using namespace CmnCequip;

CEPower::CEPower(CEqObj* ownerObj, unsigned short equipID, const Archetype::CPowerArchetype* archObj,
                 bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_POWER, ownerObj, equipID, archObj, missionFlag)
{
    CEquip::Activate(true);
}

// Retail: 0x0629f3b0
CEPower::~CEPower()
{
    CEquip::Destroy();
}

// Retail: 0x0629f410
bool CEPower::Update(float dt, unsigned flags)
{
    // Client and server must get the same power: the sum is rounded to float once.
    if (IsFunctioning())
    {
        const float chargeRate = PowerArch()->ChargeRate;
        const double newPower = (double)chargeRate * dt + m_Owner->GetPower();
        m_Owner->SetPower((newPower < m_Owner->GetMaxPower()) ? (float)newPower : m_Owner->GetMaxPower());

        if (IsObjectClass(m_Owner, CObject::CLASS_SHIP))
        {
            const float thrustChargeRate = PowerArch()->ThrustChargeRate;
            CShip* ship = static_cast<CShip*>(m_Owner);
            const double newThrust = (double)thrustChargeRate * dt + ship->GetThrustPower();
            ship->SetThrustPower((newThrust < ship->GetMaxThrustPower()) ? (float)newThrust : ship->GetMaxThrustPower());
        }
    }
    return CEquip::Update(dt, flags);
}

// Retail: 0x06294b40
float CEPower::GetChargeRate() const
{
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->ChargeRate;
}

// Retail: 0x06294b60
float CEPower::GetCapacity() const
{
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->Capacity;
}

// Retail: 0x06294ba0
float CEPower::GetThrustCapacity() const
{
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->ThrustCapacity;
}

// Retail: 0x06294b80
float CEPower::GetThrustChargeRate() const
{
    if (IsDestroyed())
        return 0.0f;
    return PowerArch()->ThrustChargeRate;
}

CEPower* __cdecl CEPower::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_POWER)
        return nullptr;
    return static_cast<CEPower*>(equip);
}

const CEPower* __cdecl CEPower::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629fb90
const Archetype::CPowerArchetype* CEPower::PowerArch() const
{
    return static_cast<const Archetype::CPowerArchetype*>(m_Arch);
}
