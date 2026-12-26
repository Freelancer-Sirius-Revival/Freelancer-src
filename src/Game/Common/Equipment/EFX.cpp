// The lights and effects.
//
// Retail: Common.dll, classes CELightEquip, CEAttachedFX and CEInternalFX.

#include "Common/Equip.h"
#include "X86Math/X86Math.h"

#include "Common/AnimDB.h"

#include "Common/Object.h"
#include "Common/Hierarchy.h"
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

// Retail: 0x0629f180
CELightEquip::CELightEquip(CEqObj* ownerObj, unsigned short equipID, const Archetype::CLightArchetype* archObj,
                           bool missionFlag)
    : CExternalEquip(EQUIP_TYPE_LIGHT, ownerObj, equipID, archObj, missionFlag)
{
    if (archObj->AlwaysOn)
        CEquip::Activate(true);
}

// Retail: 0x0629f210
CELightEquip::~CELightEquip()
{
    CEquip::Destroy();
    Disconnect();
}

CELightEquip* __cdecl CELightEquip::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_LIGHT)
        return nullptr;
    return static_cast<CELightEquip*>(equip);
}

const CELightEquip* __cdecl CELightEquip::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

CEAttachedFX::CEAttachedFX(CEqObj* ownerObj, unsigned short equipID,
                           const Archetype::CAttachedFXEquipArchetype* archObj,
                           bool missionFlag)
    : CExternalEquip(EQUIP_TYPE_ATTACHED_FX, ownerObj, equipID, archObj, missionFlag)
{
}

// Retail: 0x0629f0b0
CEAttachedFX::~CEAttachedFX()
{
    CEquip::Destroy();
    Disconnect();
}

// Retail: 0x0629f160
CEAttachedFX* __cdecl CEAttachedFX::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ATTACHED_FX)
        return nullptr;
    return static_cast<CEAttachedFX*>(equip);
}

// Retail: 0x0629f160
const CEAttachedFX* __cdecl CEAttachedFX::Cast(const CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_ATTACHED_FX)
        return nullptr;
    return static_cast<const CEAttachedFX*>(equip);
}

// Retail: 0x0629fcc0
CEInternalFX::CEInternalFX(CEqObj* ownerObj, unsigned short equipID,
                           const Archetype::CInternalFXEquipArchetype* archObj,
                           bool missionFlag)
    : CInternalEquip(EQUIP_TYPE_INTERNAL_FX, ownerObj, equipID, archObj, missionFlag)
{
    // The use_animation key names the animation.
    const Archetype::CInternalFXEquipArchetype* const fxArch = archObj;
    const char* const animName = fxArch->UseAnimation.Value;
    if (animName[0] == '\0')
        return;

    if (m_Anim.Open(*ownerObj, animName))
        m_Anim.Play(PLAY_FLAG_LOOP);
}

// Retail: 0x0629fda0
CEInternalFX::~CEInternalFX()
{
    m_Anim.Stop();
    CEquip::Destroy();
}

// Retail: 0x0629fe70
void CEInternalFX::Destroy()
{
    m_Anim.Stop();
    CEquip::Destroy();
}

CEInternalFX* __cdecl CEInternalFX::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_INTERNAL_FX)
        return nullptr;
    return static_cast<CEInternalFX*>(equip);
}

const CEInternalFX* __cdecl CEInternalFX::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}

const Archetype::CLightArchetype* CELightEquip::LightArch() const
{
    return static_cast<const Archetype::CLightArchetype*>(m_Arch);
}

const Archetype::CAttachedFXEquipArchetype* CEAttachedFX::FXArch() const
{
    return static_cast<const Archetype::CAttachedFXEquipArchetype*>(m_Arch);
}

const Archetype::CInternalFXEquipArchetype* CEInternalFX::InternalFXArch() const
{
    return static_cast<const Archetype::CInternalFXEquipArchetype*>(m_Arch);
}

// Retail: 0x0629f110
void CELightEquip::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    if (!IsConnected())
        return;
    const long groupInst = m_Owner->SubObjIDToInst(subObjID);
    if (groupInst == INVALID_INSTANCE_INDEX)
        return;
    if (!IsDescendant(groupInst, GetConnectionIndex()))
        return;
    Disconnect();
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}

// Retail: 0x0629f110
void CEAttachedFX::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    if (!IsConnected())
        return;
    const long groupInst = m_Owner->SubObjIDToInst(subObjID);
    if (groupInst == INVALID_INSTANCE_INDEX)
        return;
    if (!IsDescendant(groupInst, GetConnectionIndex()))
        return;
    Disconnect();
    Notify(INotify::EQUIP_DESTROYING, (void*)(uintptr_t)m_ID);
}
