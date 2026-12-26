// The mine and counter-measure droppers.
//
// Retail: Common.dll, classes CEMineDropper and CECounterMeasureDropper.

#include "Common/Equip.h"
#include "Common/ELauncher.h"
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
#include "Common/DecompExtended.h"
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

// Helpers local to this file.
namespace
{
    bool s_MinesDropInCruise = false;
    bool s_CountermeasureWatchWhenInactive = false;

    const DecompExtended::Key DROPPER_KEYS[] = {
        DecompExtended::Bool("Weapons", "mines_drop_in_cruise", &s_MinesDropInCruise, false,
                           DecompExtended::SIDE_MUST_MATCH,
                           "On: mine droppers drop mines while the ship cruises."),
        DecompExtended::Bool("Countermeasure", "watch_when_inactive",
                           &s_CountermeasureWatchWhenInactive, false, DecompExtended::SIDE_BOTH,
                           "On: a countermeasure dropper that is switched off still drops a "
                           "countermeasure by itself when a missile comes at its ship within "
                           "the dropper's AI range; a disabled or destroyed dropper does not."),
    };

    DecompExtended::Registration s_DropperKeysRegistration(DROPPER_KEYS);
} // namespace

CEMineDropper::CEMineDropper(CEqObj* ownerObj, unsigned short equipID,
                             const Archetype::CMineDropperArchetype* archObj, bool missionFlag)
    : CELauncher(EQUIP_TYPE_MINE_DROPPER, ownerObj, equipID, archObj, missionFlag)
{
}

CEMineDropper::~CEMineDropper()
{
}

// Retail: 0x0629a270
FireResult CEMineDropper::CanFire(const Vector& target) const
{
    FireResult result = CELauncher::CanFire(target);
    if (result == FIRE_OK && !s_MinesDropInCruise && m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        const CShip* ship = static_cast<CShip*>(m_Owner);
        if (ship->IsCruiseActive())
            return FIRE_CRUISE;
    }
    return result;
}

CEMineDropper* __cdecl CEMineDropper::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_MINE_DROPPER)
        return nullptr;
    return static_cast<CEMineDropper*>(equip);
}

const CEMineDropper* __cdecl CEMineDropper::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

CECounterMeasureDropper::CECounterMeasureDropper(CEqObj* ownerObj, unsigned short equipID,
                                                 const Archetype::CCounterMeasureDropperArchetype* archObj,
                                                 bool missionFlag)
    : CELauncher(EQUIP_TYPE_CM_DROPPER, ownerObj, equipID, archObj, missionFlag)
{
}

// Retail: 0x06296bb0
CECounterMeasureDropper::~CECounterMeasureDropper()
{
}

// One missile is enough for the event.
// Retail: 0x0629a320
bool CECounterMeasureDropper::Update(float dt, unsigned flags)
{
    // The volatile read takes the value from memory, not the compile-time constant.
    const bool watching =
        s_CountermeasureWatchWhenInactive ? !IsDisabled() && !IsDestroyed() : IsFunctioning();
    if (watching &&
        (flags & *reinterpret_cast<const unsigned int volatile*>(&CObject::NO_COUNTERMEASURE_AI)) == 0)
    {
        const Archetype::CCounterMeasureDropperArchetype* cmArch = static_cast<const Archetype::CCounterMeasureDropperArchetype*>(m_Arch);
        if (cmArch->AIRangeSq > 0.0f)
        {
            const CEScanner* scanner = static_cast<const CEScanner*>(m_Owner->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
            // A ship without a scanner sees no missiles.
            const int scanCount = scanner != nullptr ? scanner->Scans.GetCount() : 0;
            for (int index = 0; index < scanCount; ++index)
            {
                const IObjRW* tracked = WatchedObject(scanner->Scans.GetEntries()[index]);
                if (tracked == nullptr)
                    continue;

                unsigned kind = 0;
                tracked->GetType(kind);
                if (kind != OBJ_GUIDED)
                    continue;

                IObjRW* missileTarget = nullptr;
                tracked->GetTarget(missileTarget);
                if (missileTarget == nullptr)
                    continue;
                if (missileTarget->GetID() != m_Owner->GetID())
                    continue;

                Vector dropperPos;
                GetCenterOfMass(dropperPos);
                const Vector& trackedPos = tracked->GetPosition();

                const double dx = (double)trackedPos.x - dropperPos.x;
                const double dy = (double)trackedPos.y - dropperPos.y;
                const double dz = (double)trackedPos.z - dropperPos.z;
                if (dz * dz + dy * dy + dx * dx < cmArch->AIRangeSq)
                {
                    Notify(INotify::INCOMING_MISSILE_DETECTED, nullptr);
                    break;
                }
            }
        }
    }

    return CELauncher::Update(dt, flags);
}

CECounterMeasureDropper* __cdecl CECounterMeasureDropper::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CM_DROPPER)
        return nullptr;
    return static_cast<CECounterMeasureDropper*>(equip);
}

const CECounterMeasureDropper* __cdecl CECounterMeasureDropper::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629fb90
const Archetype::CMineDropperArchetype* CEMineDropper::MineDropperArch()
{
    return static_cast<const Archetype::CMineDropperArchetype*>(m_Arch);
}

// Retail: 0x062969c0
const Archetype::CMineArchetype* CEMineDropper::MineArch()
{
    return static_cast<const Archetype::CMineArchetype*>(GetProjectile());
}

// Retail: 0x0629fb90
const Archetype::CCounterMeasureDropperArchetype* CECounterMeasureDropper::CounterMeasureDropperArch()
{
    return static_cast<const Archetype::CCounterMeasureDropperArchetype*>(m_Arch);
}

// Retail: 0x062969c0
const Archetype::CCounterMeasureArchetype* CECounterMeasureDropper::CounterMeasureArch()
{
    return static_cast<const Archetype::CCounterMeasureArchetype*>(GetProjectile());
}
