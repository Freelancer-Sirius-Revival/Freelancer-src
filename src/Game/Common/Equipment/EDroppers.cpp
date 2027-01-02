// The mine and counter-measure droppers.
//
// Retail: Common.dll, classes CEMineDropper and CECounterMeasureDropper.

#include "Common/ELauncher.h"
#include "Common/IObjInspectImpl.h"
#include "Common/EqObj.h"
#include "Common/UtilityEquip.h"

CEMineDropper::CEMineDropper(CEqObj* ownerObj, unsigned short equipID,
                             const Archetype::CMineDropperArchetype* archObj, bool missionFlag)
    : CELauncher(EQUIP_TYPE_MINE_DROPPER, ownerObj, equipID, archObj, missionFlag)
{
}

CEMineDropper::~CEMineDropper()
{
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
    if (IsFunctioning() && (flags & CObject::NO_COUNTERMEASURE_AI) == 0)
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
