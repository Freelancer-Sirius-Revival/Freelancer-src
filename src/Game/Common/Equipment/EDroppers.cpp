// The mine and counter-measure droppers.
//
// Retail: Common.dll, classes CEMineDropper and CECounterMeasureDropper.

#include "Common/ELauncher.h"
#include "Common/DecompExtended.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Ship.h"
#include "Common/UtilityEquip.h"

namespace
{
    bool s_MinesDropInCruise = false;
    bool s_CountermeasureWatchWhenInactive = false;

    const DecompExtended::Key DROPPER_KEYS[] = {
        DecompExtended::Bool("Weapons", "mines_drop_in_cruise", &s_MinesDropInCruise, false,
                           DecompExtended::SIDE_MUST_MATCH,
                           "true: mines can be dropped in cruise."),
        DecompExtended::Bool("Countermeasure", "watch_when_inactive",
                           &s_CountermeasureWatchWhenInactive, false, DecompExtended::SIDE_BOTH,
                           "true: countermeasure droppers that are switched off still drop "
                           "countermeasures by themselves when a missile comes within their AI "
                           "range. Disabled or destroyed droppers do not."),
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
    const bool watching =
        s_CountermeasureWatchWhenInactive ? !IsDisabled() && !IsDestroyed() : IsFunctioning();
    if (watching && (flags & CObject::NO_COUNTERMEASURE_AI) == 0)
    {
        const Archetype::CCounterMeasureDropperArchetype* cmArch = CounterMeasureDropperArch();
        if (cmArch->AIRangeSq > 0.0f)
        {
            const CEScanner* scanner = CEScanner::Cast(m_Owner->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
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

// Retail: 0x0629fb90
const Archetype::CMineDropperArchetype* CEMineDropper::MineDropperArch() const
{
    return static_cast<const Archetype::CMineDropperArchetype*>(m_Arch);
}

// Retail: 0x062969c0
const Archetype::CMineArchetype* CEMineDropper::MineArch() const
{
    return static_cast<const Archetype::CMineArchetype*>(GetProjectile());
}

// Retail: 0x0629fb90
const Archetype::CCounterMeasureDropperArchetype* CECounterMeasureDropper::CounterMeasureDropperArch() const
{
    return static_cast<const Archetype::CCounterMeasureDropperArchetype*>(m_Arch);
}

// Retail: 0x062969c0
const Archetype::CCounterMeasureArchetype* CECounterMeasureDropper::CounterMeasureArch() const
{
    return static_cast<const Archetype::CCounterMeasureArchetype*>(GetProjectile());
}
