// The effects of a shield and of its generator.
//
// Retail: freelancer.exe (the source file name is not known).

#include "CliShieldEquipFX.h"

#include "Common/Audio/ClientSoundArch.h"
#include "Common/CliArch.h"
#include "Common/Constants.h"
#include "Common/EShield.h"
#include "Common/Projectile.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "Space/Objects/EquippedObj.h"
#include "Space/PlayerBehavior.h"

// Constants and helpers local to this file.
namespace
{
    unsigned const SHIELD_DESTROYED_ID = CreateID("shield_destroyed");
    unsigned const SHIELD_DEACTIVATED_ID = CreateID("shield_deactivated");
    unsigned const SHIELD_ACTIVATED_ID = CreateID("shield_activated");
    unsigned const SHIELD_FAILED_ID = CreateID("nnv_shield_failed");
    unsigned const SHIELD_RESTORED_ID = CreateID("shield_restored");

    // The archetype of the shield generator that decides for the shield; null without one.
    Archetype::ICliObj* CliShieldGenCompanion(CEquip* equip)
    {
        if (equip == nullptr)
            return nullptr;
        Archetype::CShieldGeneratorArchetype* const gen = static_cast<CEShield*>(equip)->GetDominantGenArch();
        if (gen == nullptr)
            return nullptr;
        return gen->Companion;
    }

    // The sound stays at pos in the world.
    void CliShieldPlayAt(Archetype::ISound* sound, Vector const& pos)
    {
        SoundPlayKey key = {};
        key.Flags = MakeSoundKeyFlags(0, 1, 0);
        key.Position = pos;
        PlayClientSoundArch(sound, &key, nullptr, false);
    }

    Transform const* CliShieldWorldFrame(CEquip* equip)
    {
        CEShield* const shield = CEShield::Cast(equip);
        long const root = shield->GetRootIndex();
        return DALib::g_Engine->GetInstanceTransform(
            root);
    }
} // namespace

// Retail: 0x0052eb10
CCliShieldGenEquipFX::CCliShieldGenEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
{
}

// Retail: 0x0052eb60
void CCliShieldGenEquipFX::Notify(Event code, void* param)
{
    if (code == EQUIP_DESTROYING && HostIsLivePlayer(CObject::CLASS_EQ_OBJ))
        NNVoiceEnqueue(SHIELD_DESTROYED_ID, false);
    CClientEquip::Notify(code, param);
}

// Retail: 0x0052e200
CCliShieldEquipFX::CCliShieldEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_CollapseSound(nullptr)
    , m_RebuiltSound(nullptr)
{
    LoadSounds();
}

// Retail: 0x0052e2e0
CCliShieldEquipFX::~CCliShieldEquipFX()
{
    if (m_CollapseSound != nullptr)
        m_CollapseSound->Release();
    if (m_RebuiltSound != nullptr)
        m_RebuiltSound->Release();
}

void CCliShieldEquipFX::LoadSounds()
{
    Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
    if (comp == nullptr)
        return;
    Archetype::CCliShieldGeneratorArchetype const* const gen =
        static_cast<Archetype::CCliShieldGeneratorArchetype const*>(comp);
    IDString const* const collapse = &gen->GetCollapseSound();
    if (!collapse->IsEmpty())
    {
        m_CollapseSound = LookupClientSoundArch(collapse);
        if (m_CollapseSound != nullptr)
            m_CollapseSound->Acquire();
    }
    IDString const* const rebuilt = &gen->GetRebuiltSound();
    if (!rebuilt->IsEmpty())
    {
        m_RebuiltSound = LookupClientSoundArch(rebuilt);
        if (m_RebuiltSound != nullptr)
            m_RebuiltSound->Acquire();
    }
}

// Retail: 0x0052e350
void CCliShieldEquipFX::ReloadSounds()
{
    LoadSounds();
}

// Retail: 0x0052e3c0
void CCliShieldEquipFX::ReleaseSounds()
{
    if (m_CollapseSound != nullptr)
        m_CollapseSound->Release();
    if (m_RebuiltSound != nullptr)
        m_RebuiltSound->Release();
}

// The host gets SHIELD_ONLINE_STATE_CHANGED as well.
// Retail: 0x0052e3e0
void CCliShieldEquipFX::Notify(Event code, void* param)
{
    switch (code)
    {
    case EQUIP_ACTIVATING:
        if (static_cast<IObjRW*>(m_Host) == GetPlayerObjRW())
            NNVoiceEnqueue(SHIELD_ACTIVATED_ID, false);
        break;
    case EQUIP_DEACTIVATING:
    {
        CClientGameobj* const owner = m_Host;
        if (static_cast<IObjRW*>(owner) != GetPlayerObjRW())
            break;
        CShip* const ship = (owner != nullptr)
                                ? ObjectCast<CShip>(owner->GetObject(), CObject::CLASS_SHIP)
                                : nullptr;
        if (!ship->IsLaunching())
            NNVoiceEnqueue(SHIELD_DEACTIVATED_ID, false);
        break;
    }
    case SHIELD_GENERATOR_SET_CHANGED:
        ReleaseSounds();
        ReloadSounds();
        break;
    case SHIELD_ONLINE_STATE_CHANGED:
    {
        bool const online = *static_cast<bool const*>(param);
        if (online && m_RebuiltSound != nullptr)
        {
            CliShieldPlayAt(m_RebuiltSound, CliShieldWorldFrame(m_Equip)->translation);
        }
        static_cast<INotify*>(static_cast<CClientEquippedObj*>(m_Host))->Notify(code, param);
        break;
    }
    case SHIELD_WENT_OFFLINE:
    {
        if (m_Host->IsExploding())
            break;
        if (HostIsLivePlayer(CObject::CLASS_SHIP))
            NNVoiceEnqueue(SHIELD_FAILED_ID, false);
        Transform const* const frame = CliShieldWorldFrame(m_Equip);
        // The effect keeps the speed of the owner.
        Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
        if (comp != nullptr)
        {
            IDString const* const particle =
                &static_cast<Archetype::CCliShieldGeneratorArchetype const*>(comp)->GetCollapseParticle();
            Vector const velocity = m_Equip->GetOwner()->GetVelocity();
            if (!particle->IsEmpty())
            {
                CliCreateEffectWorldOneShot(FindEffectArch(&particle->ID), frame, &velocity,
                                            nullptr);
            }
        }
        if (m_CollapseSound != nullptr)
            CliShieldPlayAt(m_CollapseSound, frame->translation);
        break;
    }
    case SHIELD_CAN_REACTIVATE:
        if (HostIsLivePlayer(CObject::CLASS_SHIP))
            NNVoiceEnqueue(SHIELD_RESTORED_ID, false);
        break;
    default:
        break;
    }
    CClientEquip::Notify(code, nullptr);
}

// The effect depends on the closing speed and the mass of the other object.
// Retail: 0x0052e760
void CCliShieldEquipFX::OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* other,
                                       void const* /*otherSubObjID*/)
{
    Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
    if (comp == nullptr)
        return;
    Vector const hostVelocity = m_Host->GetVelocity();
    Vector const otherVelocity = other->GetVelocity();
    float const speed = Length(otherVelocity - hostVelocity);
    float const damage = other->GetMass() * g_CollisionDamageFactor * speed;
    EffectArch* const hitArch = Archetype::CliShieldGeneratorPickHitEffect(comp, damage);
    EffectCompanion companion = {nullptr, nullptr, nullptr, nullptr};
    m_Host->SpawnSurfaceHitEffect(other->GetID(), hitArch, &hitInfo->Point, &hitInfo->SurfaceNormal, &companion);
    // SpawnSurfaceHitEffect does not write companion, so the effect is always null.
    CEffectBase* const effect = companion.Effect;
    if (effect != nullptr)
    {
        effect->SetIntensity(m_Equip->GetRelativeHealth());
    }
    companion.Clear();
}

// The hit counts for the owner of the shot.
// Retail: 0x0052e8c0
void CCliShieldEquipFX::OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* munition)
{
    Archetype::ICliObj* const comp = CliShieldGenCompanion(m_Equip);
    if (comp == nullptr)
        return;
    CObject* const munObject = munition->GetObject();
    CObject* const projectile = ObjectCast<CObject>(munObject, CObject::CLASS_PROJECTILE);
    Archetype::CMunitionArchetype const* const munArch =
        static_cast<Archetype::CMunitionArchetype const*>(projectile->GetArchetype());
    float const damage =
        munArch->HullDamage * ShieldEquipConsts::g_HullDamageFactor + munArch->EnergyDamage;
    EffectArch* const hitArch = Archetype::CliShieldGeneratorPickHitEffect(comp, damage);
    EffectCompanion companion = {nullptr, nullptr, nullptr, nullptr};
    CProjectile const* const shot = ObjectCast<CProjectile>(munObject, CObject::CLASS_MUNITION);
    m_Host->SpawnSurfaceHitEffect(shot->GetOwner(), hitArch, &hitInfo->Point, &hitInfo->SurfaceNormal, &companion);
    // Always null, see OnCollisionHit.
    CEffectBase* const effect = companion.Effect;
    if (effect != nullptr)
    {
        effect->SetIntensity(m_Equip->GetRelativeHealth());
    }
    // One of the effects of the shot at random.
    EffectArch* const liveEffect =
        Archetype::CliMunitionPickLiveEffect(projectile->GetArchetype()->Companion);
    CObject* const object = ObjectCast<CObject>(munObject, CObject::CLASS_OBJECT);
    Vector const velocity = object->GetVelocity();
    m_Host->SpawnSplashHitEffect(liveEffect, &hitInfo->Point, &hitInfo->SurfaceNormal, &velocity, nullptr);
    companion.Clear();
}
