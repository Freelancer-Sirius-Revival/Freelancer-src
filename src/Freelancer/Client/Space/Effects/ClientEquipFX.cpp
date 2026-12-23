// The base class of the equipment effects, and the effects of cloaking devices, attached particles,
// repair droids and equipment with a sound.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp.

#include "ClientEquipFX.h"

#include "CliLauncher.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/CliArch.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "Render/IFLAppearance.h"
#include "SoundManager/SoundManager.h"
#include "Space/Objects/GameObj.h"
#include "Space/PlayerBehavior.h"

// Constants local to this file.
namespace
{
    unsigned const REPAIR_DROID_ACTIVATED_ID = CreateID("repair_droid_activated");
    unsigned const REPAIR_DROID_DEACTIVATED_ID = CreateID("repair_droid_deactivated");
    unsigned const REPAIR_DROID_EXHAUSTED_ID = CreateID("repair_droid_exhausted");
} // namespace

// Retail: 0x00531a30
CClientEquip::CClientEquip(CEquip* equip, CClientGameobj* host)
    : m_Equip(equip)
    , m_Host(host)
    , m_SeparationExplosion(nullptr)
{
    equip->ConnectClientEquip(this);
    CAttachedEquip* const attached = CAttachedEquip::Cast(equip);
    if (attached == nullptr ||
        attached->AttachedEquipArch()->SeparationExplosion.IsEmpty())
        return;

    m_SeparationExplosion =
        Archetype::GetExplosion(attached->AttachedEquipArch()->SeparationExplosion);
    if (m_SeparationExplosion != nullptr)
        ExplosionArchAddRef(m_SeparationExplosion);
}

// Retail: 0x00531af0
CClientEquip::~CClientEquip()
{
    if (m_Equip != nullptr)
        m_Equip->NotifyDisconnecting(this);
    if (m_SeparationExplosion != nullptr)
        ExplosionArchRelease(m_SeparationExplosion);
}

// Retail: 0x00532000
bool CClientEquip::Update(float /*Dt*/)
{
    return m_Equip != nullptr;
}

// Retail: 0x00531b20
void CClientEquip::Notify(Event code, void* /*param*/)
{
    if (code == EQUIP_DESTROYING)
    {
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

bool CClientEquip::HostIsPlayer() const
{
    if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW())
        return false;
    return !m_Host->IsDead();
}

bool CClientEquip::HostIsLivePlayer(CObject::Class objectClass) const
{
    if (!HostIsPlayer())
        return false;
    CSimple* const simple = ObjectCast<CSimple>(m_Host->GetObject(), objectClass);
    return simple->GetHitPts() > 0.0f;
}

// Retail: 0x00531e80
CCliCloakEquipFX::CCliCloakEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
{
}

// Retail: 0x00531f30
CCliCloakEquipFX::~CCliCloakEquipFX()
{
    long const index = m_Host->GetIndex();
    RemoveAppearanceInstanceValue((int)index);
}

// The effect of cloaking moves with the ship, the effect of uncloaking stays in the world.
// Retail: 0x00532010
void CCliCloakEquipFX::Notify(Event code, void* /*param*/)
{
    CEquip* const device = m_Equip;
    if (code == EQUIP_ACTIVATING)
    {
        // cloakout_fx
        Transform identity;
        TransformSetIdentity(identity);
        long const root = static_cast<CAttachedEquip*>(device)->GetRootIndex();
        CClientGameobj* const owner = m_Host;
        IDString fxID;
        fxID.ID = static_cast<CECloakingDevice*>(device)->CloakArch()->CloakOutFX;
        if (!fxID.IsEmpty())
        {
            CliCreateEffectOneShot(FindEffectArch(&fxID.ID), owner, (int)root,
                                   &identity, nullptr);
        }
        return;
    }
    if (code == EQUIP_DEACTIVATING)
    {
        // cloakin_fx
        RemoveAppearanceInstanceValue((int)m_Host->GetIndex());
        Vector const velocity = m_Host->GetVelocity();
        Transform const& hostXform = m_Host->GetTransform();
        IDString fxID;
        fxID.ID = static_cast<CECloakingDevice*>(device)->CloakArch()->CloakInFX;
        if (!fxID.IsEmpty())
        {
            CliCreateEffectWorldOneShot(FindEffectArch(&fxID.ID),
                                        &hostXform,
                                        &velocity, nullptr);
        }
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        device->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// Retail: 0x00532800
CCliRepairDroidEquipFX::CCliRepairDroidEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
{
}

// Retail: 0x005328e0
CCliRepairDroidEquipFX::~CCliRepairDroidEquipFX()
{
    m_Companion.Clear();
}

// Retail: 0x00532980
void CCliRepairDroidEquipFX::Notify(Event code, void* /*param*/)
{
    if (code == EQUIP_ACTIVATING)
    {
        CliEffectCompanionArmStop(&m_Companion);
        m_Companion.Clear();
        Transform identity;
        TransformSetIdentity(identity);
        Archetype::CCliRepairDroidArchetype const* const comp = static_cast<Archetype::CCliRepairDroidArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
        long const index = m_Host->GetIndex();
        CClientGameobj* const owner = m_Host;
        IDString const* const fxID = &comp->GetActiveEffect();
        if (!fxID->IsEmpty())
        {
            CliCreateEffectOneShot(FindEffectArch(&fxID->ID), owner, (int)index,
                                   &identity, &m_Companion);
        }
        if (HostIsPlayer())
            NNVoiceEnqueue(REPAIR_DROID_ACTIVATED_ID, false);
        return;
    }
    if (code == EQUIP_DEACTIVATING)
    {
        m_Host->RemoveEffect(&m_Companion);
        if (!HostIsPlayer())
            return;

        // Without hit points the droid is used up.
        if (m_Equip->GetHitPoints() > 0.0f)
            NNVoiceEnqueue(REPAIR_DROID_DEACTIVATED_ID, false);
        else
            NNVoiceEnqueue(REPAIR_DROID_EXHAUSTED_ID, false);
        return;
    }
    if (code == EQUIP_DESTROYING)
    {
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// Retail: 0x00532210
CCliAttachedFXEquipFX::CCliAttachedFXEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
{
    Archetype::ICliObj* const comp = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
    Archetype::CCliEQAttachedFXArchetype const* const view =
        static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp);
    if (view->GetParticles().IsEmpty())
        return;

    CExternalEquip const* const external = static_cast<CExternalEquip const*>(m_Equip);
    HardpointInfo hardpoint;
    external->GetHardPointInfo(hardpoint);
    Transform local;
    local.rotation = hardpoint.Orient;
    local.translation = hardpoint.Position;

    long const part = external->GetParentConnector(false);
    CliCreateEffectOneShot(FindEffectArch(&view->GetParticles().ID), m_Host, (int)part,
                           &local, &m_Companion);
}

// Retail: 0x005323c0
CCliAttachedFXEquipFX::~CCliAttachedFXEquipFX()
{
    m_Companion.Clear();
}

// Retail: 0x00532460
void CCliAttachedFXEquipFX::Notify(Event code, void* /*param*/)
{
    if (code == EQUIP_DESTROYING)
    {
        m_Host->RemoveEffect(&m_Companion);
        m_Equip->NotifyDisconnecting(this);
        m_Equip = nullptr;
    }
}

// Retail: 0x00532490
bool CCliAttachedFXEquipFX::Update(float /*Dt*/)
{
    // use_throttle: the effect follows the throttle of the ship.
    if (m_Equip != nullptr && !m_Equip->IsDestroyed() && m_Companion.Effect != nullptr)
    {
        Archetype::ICliObj* const comp = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
        if (static_cast<Archetype::CCliEQAttachedFXArchetype const*>(comp)->IsThrottleUsed() && m_Host != nullptr &&
            m_Host->GetObject() != nullptr &&
            IsObjectClass(m_Host->GetObject(), CObject::CLASS_SHIP))
        {
            CShip const* const ship = static_cast<CShip const*>(m_Host->GetObject());
            CEffectBase* const effect = m_Companion.Effect;
            effect->SetIntensity(ship->GetThrottle());
        }
    }
    return m_Equip != nullptr;
}

// Retail: 0x00532530
CCliInternalFXEquipFX::CCliInternalFXEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_Voice(nullptr)
{
    Archetype::CCliInternalFXArchetype const* const comp = static_cast<Archetype::CCliInternalFXArchetype const*>(
        m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
    IDString const* const soundID = &comp->GetUseSound();
    if (soundID->IsEmpty())
        return;
    Archetype::ISound* const soundArch = LookupClientSoundArch(soundID);
    if (soundArch == nullptr)
        return;

    ISoundSource* const voice = CreateClientSoundSource3D();
    m_Voice = voice;
    voice->SetLooping(true);
    Transform identityXform;
    TransformSetIdentity(identityXform);
    voice->SetPose((int)host->GetIndex(),
                   &identityXform);
    voice->Start(soundArch, 0);
}

// Retail: 0x00532740
CCliInternalFXEquipFX::~CCliInternalFXEquipFX()
{
    if (m_Voice != nullptr)
    {
        m_Voice->Stop();
        m_Voice->Release();
        m_Voice = nullptr;
    }
}

// Retail: 0x005327d0
void CCliInternalFXEquipFX::Notify(Event code, void* /*param*/)
{
    if (code != EQUIP_DESTROYING)
        return;

    if (m_Voice != nullptr)
        m_Voice->Stop();
    m_Equip->NotifyDisconnecting(this);
    m_Equip = nullptr;
}

// Retail: 0x00532170
bool RemoveAppearanceInstanceValue(int key)
{
    IFLAppearance* ifl = nullptr;
    if (DALib::g_Engine->QueryInterface(IID_IFLAppearance, reinterpret_cast<void**>(&ifl)) < 0)
    {
        if (ifl != nullptr)
            ifl->Release();
        return false;
    }
    bool const ok = ifl->RemoveInstanceValue(key) >= 0;
    if (ifl != nullptr)
        ifl->Release();
    return ok;
}
