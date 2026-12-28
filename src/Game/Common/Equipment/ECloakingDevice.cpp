// CECloakingDevice.
//
// Retail: Common.dll, class CECloakingDevice.

#include "Common/UtilityEquip.h"
#include "Common/DecompExtended.h"
#include "Common/EqObj.h"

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
                                   Archetype::CCloakingDeviceArchetype const* archObj, bool missionFlag)
    : CAttachedEquip(EQUIP_TYPE_CLOAK, ownerObj, equipID, archObj, missionFlag)
    , m_Cloaking(false)
    , m_WasCloaked(false)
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
    if (!IsDestroyed() && m_Cloaking != m_WasCloaked)
    {
        Archetype::CCloakingDeviceArchetype const* cloakingArch = CloakArch();
        float const total = m_Cloaking ? cloakingArch->CloakOutTime : cloakingArch->CloakInTime;
        double const elapsed = (double)dt + (double)m_CloakTimer;
        m_CloakTimer = (float)elapsed;
        if (elapsed > total)
        {
            m_WasCloaked = m_Cloaking;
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

    bool const result = CEquip::Activate(active);
    if (m_Cloaking == m_Active)
        return result;
    if (m_Cloaking == m_WasCloaked)
    {
        m_Cloaking = m_Active;
        m_CloakTimer = 0.0f;
        return result;
    }
    Archetype::CCloakingDeviceArchetype const* cloakingArch = CloakArch();
    double const frac = CloakPercent();
    if (m_Cloaking)
        m_CloakTimer = (float)((1.0 - frac) * (double)cloakingArch->CloakInTime);
    else
        m_CloakTimer = (float)(frac * (double)cloakingArch->CloakOutTime);
    m_Cloaking = m_Active;
    return result;
}

// CloakOutTime is the time to become invisible.
// Retail: 0x062945d0
double CECloakingDevice::CloakPercent() const
{
    if (m_Cloaking == m_WasCloaked)
        return m_WasCloaked ? 1.0f : 0.0f;
    Archetype::CCloakingDeviceArchetype const* cloakingArch = CloakArch();
    if (m_Cloaking)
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

Archetype::CCloakingDeviceArchetype const* CECloakingDevice::CloakArch() const
{
    return static_cast<Archetype::CCloakingDeviceArchetype const*>(m_Arch);
}

