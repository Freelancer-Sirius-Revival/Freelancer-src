// The mine and counter-measure droppers.
//
// Retail: Common.dll, classes CEMineDropper and CECounterMeasureDropper.

#include "Common/ELauncher.h"
#include "Common/DecompExtended.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Ship.h"
#include "Common/UtilityEquip.h"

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
                             Archetype::CMineDropperArchetype const* archObj, bool missionFlag)
    : CELauncher(EQUIP_TYPE_MINE_DROPPER, ownerObj, equipID, archObj, missionFlag)
{
}

CEMineDropper::~CEMineDropper()
{
}

// Retail: 0x0629a270
FireResult CEMineDropper::CanFire(Vector const& target) const
{
    FireResult result = CELauncher::CanFire(target);
    if (result == FIRE_OK && !s_MinesDropInCruise && m_Owner != nullptr &&
        IsObjectClass(m_Owner, CObject::CLASS_SHIP))
    {
        CShip const* ship = static_cast<CShip*>(m_Owner);
        if (ship->IsCruiseActive())
            return FIRE_CRUISE;
    }
    return result;
}

CECounterMeasureDropper::CECounterMeasureDropper(CEqObj* ownerObj, unsigned short equipID,
                                                 Archetype::CCounterMeasureDropperArchetype const* archObj,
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
    bool const watching =
        s_CountermeasureWatchWhenInactive ? !IsDisabled() && !IsDestroyed() : IsFunctioning();
    if (watching && (flags & CObject::NO_COUNTERMEASURE_AI) == 0)
    {
        Archetype::CCounterMeasureDropperArchetype const* cmArch = CounterMeasureDropperArch();
        if (cmArch->AIRangeSq > 0.0f)
        {
            CEScanner const* scanner = CEScanner::Cast(m_Owner->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
            // A ship without a scanner sees no missiles.
            int const scanCount = scanner != nullptr ? scanner->Scans.GetCount() : 0;
            for (int index = 0; index < scanCount; ++index)
            {
                IObjRW const* tracked = WatchedObject(scanner->Scans.GetEntries()[index]);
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
                Vector const& trackedPos = tracked->GetPosition();

                double const dx = (double)trackedPos.x - dropperPos.x;
                double const dy = (double)trackedPos.y - dropperPos.y;
                double const dz = (double)trackedPos.z - dropperPos.z;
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
Archetype::CMineDropperArchetype const* CEMineDropper::MineDropperArch() const
{
    return static_cast<Archetype::CMineDropperArchetype const*>(m_Arch);
}

// Retail: 0x062969c0
Archetype::CMineArchetype const* CEMineDropper::MineArch() const
{
    return static_cast<Archetype::CMineArchetype const*>(GetProjectile());
}

// Retail: 0x0629fb90
Archetype::CCounterMeasureDropperArchetype const* CECounterMeasureDropper::CounterMeasureDropperArch() const
{
    return static_cast<Archetype::CCounterMeasureDropperArchetype const*>(m_Arch);
}

// Retail: 0x062969c0
Archetype::CCounterMeasureArchetype const* CECounterMeasureDropper::CounterMeasureArch() const
{
    return static_cast<Archetype::CCounterMeasureArchetype const*>(GetProjectile());
}
