// CETractor.
//
// Retail: Common.dll, class CETractor.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Loot.h"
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

// Constants local to this file.
namespace
{
    // This range has no limit.
    constexpr float UNLIMITED_TRACTOR_RANGE = 0.0f;
} // namespace

// Helpers local to this file.
namespace
{
// The source of the beam in world space.
// Retail: 0x0629de50
Transform ResolveTractorSourceXform(CEqObj const* owner, Transform const& localXform)
{
    Transform const& ownerXform = owner->GetTransform();

    return MultiplyTransforms(ownerXform, localXform);
}
}  // namespace

// Retail: 0x0629e030
CETractor::CETractor(CShip* ownerObj, unsigned short equipID, Archetype::CTractorArchetype const* archObj,
                     bool missionFlagIn)
    : CInternalEquip(EQUIP_TYPE_TRACTOR, ownerObj, equipID, archObj, missionFlagIn)
    , m_Arms()
{
    // Without the hardpoint HPTractorSource the beam starts at the centre of the ship.
    TransformSetIdentity(m_HPXform);

    if (ownerObj == nullptr || !IsObjectClass(ownerObj, CObject::CLASS_SHIP))
        return;

    Archetype::CShipArchetype const* shipArch = static_cast<Archetype::CShipArchetype const*>(ownerObj->GetArchetype());
    long discardHandle = 0;
    HardpointInfo info;
    if (FindHardpointPS(ownerObj->GetIndex(), shipArch->HPTractorSource.Value,
                         discardHandle, info))
    {
        m_HPXform.rotation = info.Orient;
        m_HPXform.translation = info.Position;
    }
}

// Retail: 0x0629e170
CETractor::~CETractor()
{
    CEquip::Destroy();
}

// Retail: 0x0629e440
bool CETractor::Update(float dt, unsigned flags)
{
    if (IsFunctioning())
    {
        int activeCount = 0;
        for (TractorArm& arm : m_Arms)
        {
            arm.Update(dt);
            if (arm.GetMode() != TractorArm::MODE_OFF)
                ++activeCount;
        }
        if (activeCount == 0)
            Activate(false);
    }
    return CEquip::Update(dt, flags);
}

// Retail: 0x0629e790
float CETractor::GetRange() const
{
    return static_cast<Archetype::CTractorArchetype const*>(EquipArch())->MaxLength;
}

// Retail: 0x0629e240
int CETractor::CountActiveArms() const
{
    int count = 0;
    for (TractorArm const& arm : m_Arms)
        if (arm.GetMode() != TractorArm::MODE_OFF)
            ++count;
    return count;
}

// Retail: 0x0629e270
TractorFailureCode CETractor::AddTarget(CLoot* target)
{
    TractorFailureCode code = VerifyTarget(target);
    if (code != TRACTOR_OK)
    {
        Notify(INotify::TRACTOR_TARGET_REJECTED, &code);
        return code;
    }

    TractorArm* slot = nullptr;
    for (TractorArm& arm : m_Arms)
    {
        if (arm.GetMode() == TractorArm::MODE_OFF)
        {
            slot = &arm;
            break;
        }
    }

    if (slot == nullptr)
    {
        m_Arms.insert(m_Arms.end(), 1, TractorArm(this));
        slot = &m_Arms.back();
    }

    slot->SetTarget(target);

    if (!IsActive())
        Activate(true);

    return TRACTOR_OK;
}

// Retail: 0x0629e3d0
void CETractor::RemoveTarget(WorldObjectID targetID)
{
    int remainingActive = 0;
    for (TractorArm& arm : m_Arms)
    {
        if (arm.GetMode() == TractorArm::MODE_OFF)
            continue;
        CLoot const* target = arm.GetTarget();
        if (target == nullptr || target->GetID() != targetID)
        {
            ++remainingActive;
        }
        else
        {
            arm.TurnOff();
        }
    }
    if (remainingActive == 0)
        Activate(false);
}

// Retail: 0x0629e4a0
TractorFailureCode CETractor::VerifyTarget(CLoot const* target) const
{
    if (target == nullptr || target->GetUnits() == 0)
        return TRACTOR_NO_CONTENTS;

    Vector const sourcePos = GetSourcePos();
    Vector const delta{target->GetPosition().x - sourcePos.x, target->GetPosition().y - sourcePos.y,
                        target->GetPosition().z - sourcePos.z};
    float const range = GetRange();
    if (range != UNLIMITED_TRACTOR_RANGE)
    {
        double const distSq = (double)delta.y * delta.y + (double)delta.z * delta.z +
                              (double)delta.x * delta.x;
        if ((double)range * range < distSq)
            return TRACTOR_OUT_OF_RANGE;
    }

    CShip const* const shipOwner = ObjectCast<CShip>(m_Owner, CObject::CLASS_SHIP);

    Archetype::CEquipmentArchetype const* contentsArch = target->ContentsArch();
    float const volume = contentsArch->Volume;
    if (volume > 0.0f && shipOwner->GetCargoHoldRemaining() < volume)
        return TRACTOR_CARGO_FULL;

    switch (contentsArch->GetClassType())
    {
    case Archetype::A_CLASS_REPAIR_KIT:
        if (shipOwner->GetRepairKitCapacityRemaining() == 0)
            return TRACTOR_REPAIR_KIT_FULL;
        break;
    case Archetype::A_CLASS_SHIELD_BATTERY:
        if (shipOwner->GetShieldBatteryCapacityRemaining() == 0)
            return TRACTOR_SHIELD_BATT_FULL;
        break;
    case Archetype::A_CLASS_MUNITION:
    case Archetype::A_CLASS_MINE:
    case Archetype::A_CLASS_COUNTER_MEASURE:
        if (shipOwner->GetAmmoCapacityRemaining(contentsArch) == 0)
            return TRACTOR_AMMO_FULL;
        break;
    default:
        break;
    }

    return TRACTOR_OK;
}

// Retail: 0x0629e730
Vector CETractor::GetSourcePos() const
{
    return ResolveTractorSourceXform(m_Owner, m_HPXform).translation;
}

// Retail: 0x0629e660
bool CETractor::CanSeeTarget(CLoot const* target) const
{
    Vector const sourcePos = GetSourcePos();
    double const dx = (double)target->GetPosition().x - sourcePos.x;
    double const dy = (double)target->GetPosition().y - sourcePos.y;
    double const dz = (double)target->GetPosition().z - sourcePos.z;
    float const range = GetRange();
    if (range != UNLIMITED_TRACTOR_RANGE && (double)range * range < dz * dz + dy * dy + dx * dx)
        return false;
    return true;
}

// Retail: 0x0629e7a0
TractorArm const* CETractor::GetTractorArm(WorldObjectID targetID) const
{
    for (TractorArm const& arm : m_Arms)
    {
        CLoot const* target = arm.GetTarget();
        if (target != nullptr && target->GetID() == targetID)
            return &arm;
    }
    return nullptr;
}

Archetype::CTractorArchetype const* CETractor::TractorArch() const
{
    return static_cast<Archetype::CTractorArchetype const*>(m_Arch);
}

// Retail: 0x0629e7e0
CETractor* __cdecl CETractor::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_TRACTOR)
        return nullptr;
    return static_cast<CETractor*>(equip);
}

CETractor const* __cdecl CETractor::Cast(CEquip const* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}
