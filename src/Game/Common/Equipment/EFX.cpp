// The lights and effects.
//
// Retail: Common.dll, classes CELightEquip, CEAttachedFX and CEInternalFX.

#include "Common/UtilityEquip.h"
#include "Common/AnimDB.h"
#include "Common/EqObj.h"
#include "EngBase/EngBase.h"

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

void CELightEquip::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    DisconnectFromGroup(subObjID);
}

void CEAttachedFX::NotifyArchGroupDestroyed(unsigned short subObjID)
{
    DisconnectFromGroup(subObjID);
}
