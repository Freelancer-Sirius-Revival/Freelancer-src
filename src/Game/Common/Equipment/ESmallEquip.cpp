// Armor, cargo pods, repair droids and trade lane equipment.
//
// Retail: Common.dll.

#include "Common/UtilityEquip.h"

CEArmor::CEArmor(CEqObj* ownerObj, unsigned short equipID, Archetype::CArmorArchetype const* archObj,
                 bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_ARMOR, ownerObj, equipID, archObj, missionFlag)
{
    Activate(true);
}

// Retail: 0x062951d0
CEArmor::~CEArmor()
{
    CEquip::Destroy();
}

Archetype::CArmorArchetype const* CEArmor::ArmorArch() const
{
    return static_cast<Archetype::CArmorArchetype const*>(m_Arch);
}

CECargoPod::CECargoPod(CEqObj* ownerObj, unsigned short equipID, Archetype::CCargoPodArchetype const* archObj,
                       bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_CARGO_POD, ownerObj, equipID, archObj, missionFlag)
{
    m_Cargo = nullptr;
    Activate(true);
}

// Retail: 0x062958f0
CECargoPod::~CECargoPod()
{
    EmptyPod();
    CExternalEquip::Destroy();
}

// Retail: 0x06295980
void CECargoPod::FillPod(CECargo* cargoObj)
{
    m_Cargo = cargoObj;
    cargoObj->SetCargoPod(this);
}

// The cargo stays in the ship.
// Retail: 0x06295990
void CECargoPod::EmptyPod()
{
    if (m_Cargo != nullptr)
    {
        m_Cargo->SetCargoPod(nullptr);
        m_Cargo = nullptr;
    }
}

// Retail: 0x06295950
bool CECargoPod::IsLootable() const
{
    return m_Cargo != nullptr && m_Cargo->GetCount() != 0;
}

// Retail: 0x0629fbc0
CERepairDroid::CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                             Archetype::CRepairDroidArchetype const* archObj, bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_REPAIR_DROID, ownerObj, equipID, archObj, missionFlag)
{
    m_HitPts = 0.0f;
}

// Retail: 0x0629fbf0
CERepairDroid::~CERepairDroid()
{
    CEquip::Destroy();
}

// Retail: 0x06294df0
float CERepairDroid::GetHitPoints() const
{
    return m_HitPts;
}

// More hit points do not switch it on again.
// Retail: 0x0629fc50
void CERepairDroid::SetHitPoints(float hit)
{
    m_HitPts = hit;
    if (hit <= 0.0f)
        Activate(false);
}

CETradeLaneEquip::CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                                   Archetype::CTradeLaneEquipArchetype const* archObj, bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_TRADE_LANE, ownerObj, equipID, archObj, missionFlag)
{
}

// Retail: 0x06294ef0
CETradeLaneEquip::~CETradeLaneEquip()
{
    CEquip::Destroy();
}

Archetype::CTradeLaneEquipArchetype const* CETradeLaneEquip::TradeLaneArch() const
{
    return static_cast<Archetype::CTradeLaneEquipArchetype const*>(m_Arch);
}

Archetype::CRepairDroidArchetype const* CERepairDroid::RepairDroidArch() const
{
    return static_cast<Archetype::CRepairDroidArchetype const*>(m_Arch);
}

CECargo const* CECargoPod::GetContents() const
{
    return m_Cargo;
}
