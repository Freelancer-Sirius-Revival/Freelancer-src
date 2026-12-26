// CECloakingDevice.
//
// Retail: Common.dll, class CECloakingDevice.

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

// Constants local to this file.
namespace
{
    // A shorter fade has no duration.
    constexpr double INSTANT_FADE_SECONDS = 0.001;
} // namespace

// Helpers local to this file.
namespace
{
    bool s_CloakStartsActive = true;

    const DecompExtended::Key CLOAK_KEYS[] = {
        DecompExtended::Bool("Cloak", "starts_active", &s_CloakStartsActive, true,
                           DecompExtended::SIDE_MUST_MATCH,
                           "On: a cloaking device starts switched on, its ship fully cloaked, "
                           "when the ship is built. Off: it starts switched off."),
    };

    DecompExtended::Registration s_CloakKeysRegistration(CLOAK_KEYS);
} // namespace

// Retail: 0x06294460
CECloakingDevice::CECloakingDevice(CEqObj* ownerObj, unsigned short equipID,
                                   const Archetype::CCloakingDeviceArchetype* archObj, bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_CLOAK, ownerObj, equipID, archObj, missionFlag)
    , m_FadeTarget(0)
    , m_BaselineState(0)
{
    // The first Update ends this fade.
    Activate(s_CloakStartsActive);
    m_CloakTimer = CloakArch()->CloakOutTime;
}

// Retail: 0x06294520
CECloakingDevice::~CECloakingDevice()
{
    CExternalEquip::Destroy();
}

// The owner receives the fraction in every step of a fade, also in the last one.
// Retail: 0x06294660
bool CECloakingDevice::Update(float dt, unsigned flags)
{
    if (!IsDestroyed() && m_FadeTarget != m_BaselineState)
    {
        const Archetype::CCloakingDeviceArchetype* cloakingArch = CloakArch();
        const float total = (m_FadeTarget != 0) ? cloakingArch->CloakOutTime : cloakingArch->CloakInTime;
        const double elapsed = (double)dt + (double)m_CloakTimer;
        m_CloakTimer = (float)elapsed;
        if (elapsed > total)
        {
            m_BaselineState = m_FadeTarget;
            m_CloakTimer = 0.0f;
        }
        if (m_Owner != nullptr)
            m_Owner->SetCloakPercent((float)CloakPercent());
    }
    if (IsDestroyed() && GetDebris() != nullptr)
        return true;
    return CExternalEquip::Update(dt, flags);
}

// A fade that turns back starts from the current fraction.
// Retail: 0x06294770
bool CECloakingDevice::Activate(bool active)
{
    if (IsActive() == active)
        return active;

    const bool result = CEquip::Activate(active);
    const unsigned char newFadeTarget = this->m_Active;
    const unsigned char oldFadeTarget = m_FadeTarget;
    if (oldFadeTarget == newFadeTarget)
        return result;
    if (oldFadeTarget == m_BaselineState)
    {
        m_FadeTarget = newFadeTarget;
        m_CloakTimer = 0.0f;
        return result;
    }
    const Archetype::CCloakingDeviceArchetype* cloakingArch = CloakArch();
    const double frac = CloakPercent();
    if (oldFadeTarget != 0)
        m_CloakTimer = (float)((1.0 - frac) * (double)cloakingArch->CloakInTime);
    else
        m_CloakTimer = (float)(frac * (double)cloakingArch->CloakOutTime);
    m_FadeTarget = newFadeTarget;
    return result;
}

// CloakOutTime is the time to become invisible.
// Retail: 0x062945d0
double CECloakingDevice::CloakPercent() const
{
    if (m_FadeTarget == m_BaselineState)
        return (m_BaselineState != 0) ? 1.0f : 0.0f;
    const Archetype::CCloakingDeviceArchetype* cloakingArch = CloakArch();
    if (m_FadeTarget != 0)
    {
        if (cloakingArch->CloakOutTime > INSTANT_FADE_SECONDS)
            return (double)m_CloakTimer / (double)cloakingArch->CloakOutTime;
        return 1.0f;
    }
    double frac = 0.0f;
    if (cloakingArch->CloakInTime > INSTANT_FADE_SECONDS)
        frac = (double)m_CloakTimer / (double)cloakingArch->CloakInTime;
    return 1.0 - frac;
}

const Archetype::CCloakingDeviceArchetype* CECloakingDevice::CloakArch() const
{
    return static_cast<const Archetype::CCloakingDeviceArchetype*>(m_Arch);
}

CECloakingDevice* __cdecl CECloakingDevice::Cast(CEquip* equip)
{
    if (equip == nullptr || equip->GetType() != EQUIP_TYPE_CLOAK)
        return nullptr;
    return static_cast<CECloakingDevice*>(equip);
}

const CECloakingDevice* __cdecl CECloakingDevice::Cast(const CEquip* equip)
{
    return Cast(const_cast<CEquip*>(equip));
}
