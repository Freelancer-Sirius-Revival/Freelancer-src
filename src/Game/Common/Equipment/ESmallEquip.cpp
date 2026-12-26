// Armor, cargo pods, repair droids and trade lane equipment.
//
// Retail: Common.dll.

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

CEArmor::CEArmor(CEqObj* ownerObj, unsigned short equipID, const Archetype::CArmorArchetype* archObj,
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

const Archetype::CArmorArchetype* CEArmor::ArmorArch() const
{
    return static_cast<const Archetype::CArmorArchetype*>(m_Arch);
}

CECargoPod::CECargoPod(CEqObj* ownerObj, unsigned short equipID, const Archetype::CCargoPodArchetype* archObj,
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

CECargoPod* __cdecl CECargoPod::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CARGO_POD)
        return nullptr;
    return static_cast<CECargoPod*>(equip);
}

const CECargoPod* __cdecl CECargoPod::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

// Retail: 0x0629fbc0
CERepairDroid::CERepairDroid(CEqObj* ownerObj, unsigned short equipID,
                             const Archetype::CRepairDroidArchetype* archObj, bool missionFlag)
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

CERepairDroid* __cdecl CERepairDroid::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_REPAIR_DROID)
        return nullptr;
    return static_cast<CERepairDroid*>(equip);
}

const CERepairDroid* __cdecl CERepairDroid::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

CETradeLaneEquip::CETradeLaneEquip(CEqObj* ownerObj, unsigned short equipID,
                                   const Archetype::CTradeLaneEquipArchetype* archObj, bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_TRADE_LANE, ownerObj, equipID, archObj, missionFlag)
{
}

// Retail: 0x06294ef0
CETradeLaneEquip::~CETradeLaneEquip()
{
    CEquip::Destroy();
}

// Retail: 0x0629fca0
CETradeLaneEquip* __cdecl CETradeLaneEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_TRADE_LANE)
        return nullptr;
    return static_cast<CETradeLaneEquip*>(equip);
}

// Retail: 0x0629fca0
const CETradeLaneEquip* __cdecl CETradeLaneEquip::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

const Archetype::CTradeLaneEquipArchetype* CETradeLaneEquip::TradeLaneArch() const
{
    return static_cast<const Archetype::CTradeLaneEquipArchetype*>(m_Arch);
}

const Archetype::CRepairDroidArchetype* CERepairDroid::RepairDroidArch() const
{
    return static_cast<const Archetype::CRepairDroidArchetype*>(m_Arch);
}

CEArmor* __cdecl CEArmor::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ARMOR)
        return nullptr;
    return static_cast<CEArmor*>(equip);
}

const CEArmor* __cdecl CEArmor::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

const CECargo* CECargoPod::GetContents() const
{
    return m_Cargo;
}
