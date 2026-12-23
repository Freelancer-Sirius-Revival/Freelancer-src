// The effect of a tractor beam equipment.
//
// Retail: freelancer.exe (the source file name is not known).

#include "CliTractorEquipFX.h"

#include "CliTractorBeam.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Common/CliArch.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Loot.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "Space/Objects/GameObj.h"
#include "Space/PlayerBehavior.h"

// Constants local to this file.
namespace
{
    unsigned const TRACTOR_FAILURE_VOICE_ID = CreateID("nnv_tractor_failure");
    unsigned const TARGET_OUT_OF_RANGE_VOICE_ID = CreateID("target_out_of_range");
} // namespace

// Retail: 0x0052f540
CCliTractorEquipFX::CCliTractorEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
    , m_OperatingEffect(nullptr)
    , m_CompleteSound(nullptr)
{
    Archetype::CCliTractorArchetype const* const comp = static_cast<Archetype::CCliTractorArchetype const*>(
        m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
    IDString const* const operating = &comp->GetOperatingEffect();
    if (!operating->IsEmpty())
    {
        m_OperatingEffect = FindEffectArch(&operating->ID);
        if (m_OperatingEffect != nullptr)
            m_OperatingEffect->AddRef();
    }
    IDString const* const complete = &comp->GetCompleteSound();
    if (!complete->IsEmpty())
    {
        m_CompleteSound = LookupClientSoundArch(complete);
        if (m_CompleteSound != nullptr)
            m_CompleteSound->Acquire();
    }
}

// Retail: 0x0052f660
CCliTractorEquipFX::~CCliTractorEquipFX()
{
    if (m_OperatingEffect != nullptr)
        m_OperatingEffect->Release();
    if (m_CompleteSound != nullptr)
        m_CompleteSound->Release();
    m_OperatingCompanion.Clear();
    m_BeamCompanion.Clear();
}

// Retail: 0x0052fa10
bool CCliTractorEquipFX::StartBeam()
{
    CCliTractorBeam* const beam = new CCliTractorBeam();
    bool const ok = beam->Init(this);
    if (ok)
    {
        EffectCompanion local = {nullptr, nullptr, beam, nullptr};
        m_Host->InsertEffect(&local);

        m_BeamCompanion.Clear();
        m_BeamCompanion.Effect = beam;
        beam->AddRef();
    }
    beam->Release();
    return ok;
}

// The tractor lets go of loot of which nothing is left.
// Retail: 0x0052f9a0
void CCliTractorEquipFX::DropLoot(unsigned lootID, int units)
{
    if (m_Equip == nullptr || m_Equip->IsDestroyed())
        return;
    CETractor* const tractor = static_cast<CETractor*>(m_Equip);
    TractorArm const* const arm = tractor->GetTractorArm(lootID);
    if (arm == nullptr)
        return;
    CLoot const* const loot = arm->GetTarget();
    if (loot != nullptr && (int)loot->GetUnits() - units > 0)
        return;
    // In single player only for the player's ship.
    if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW() && SinglePlayer())
        return;
    tractor->RemoveTarget(lootID);
}

// Retail: 0x0052f740
void CCliTractorEquipFX::Notify(Event code, void* param)
{
    switch (code)
    {
    case EQUIP_DESTROYING:
        m_Host->RemoveEffect(&m_BeamCompanion);
        m_Host->RemoveEffect(&m_OperatingCompanion);
        break;
    case EQUIP_ACTIVATING:
        StartBeam();
        if (m_OperatingEffect != nullptr)
        {
            Transform identity;
            TransformSetIdentity(identity);
            long const index = m_Host->GetIndex();
            CliCreateEffectOneShot(m_OperatingEffect, m_Host, (int)index, &identity,
                                   &m_OperatingCompanion);
        }
        break;
    case EQUIP_DEACTIVATING:
    {
        // At the place of the tractor.
        Vector const source = static_cast<CETractor*>(m_Equip)->GetSourcePos();
        SoundPlayKey key = {};
        key.Flags = MakeSoundKeyFlags(0, 1, 0);
        key.Position = source;
        PlayClientSoundArch(m_CompleteSound, &key, nullptr, false);
        m_Host->RemoveEffect(&m_BeamCompanion);
        m_Host->RemoveEffect(&m_OperatingCompanion);
        break;
    }
    case TRACTOR_TARGET_REJECTED:
    {
        // The player hears it only when no other arm is working.
        CETractor* const tractor = static_cast<CETractor*>(m_Equip);
        if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW())
            break;
        if (tractor->CountActiveArms() != 0)
            break;
        int const failure = *static_cast<int const*>(param);
        if (failure == TRACTOR_OUT_OF_RANGE)
            NNVoiceEnqueue(TARGET_OUT_OF_RANGE_VOICE_ID, false);
        else if (failure > TRACTOR_OUT_OF_RANGE && failure <= TRACTOR_AMMO_FULL)
            NNVoiceEnqueue(TRACTOR_FAILURE_VOICE_ID, false);
        break;
    }
    case TRACTOR_ARM_FAILED:
    {
        // The arm that failed still counts as active.
        CETractor* const tractor = static_cast<CETractor*>(m_Equip);
        if (static_cast<IObjRW*>(m_Host) != GetPlayerObjRW())
            break;
        if (tractor->CountActiveArms() != 1)
            break;
        int const failure = (int)static_cast<TractorArm const*>(param)->ErrorCode;
        if (failure == TRACTOR_OUT_OF_RANGE)
            NNVoiceEnqueue(TARGET_OUT_OF_RANGE_VOICE_ID, false);
        else if (failure > TRACTOR_OUT_OF_RANGE && failure <= TRACTOR_AMMO_FULL)
            NNVoiceEnqueue(TRACTOR_FAILURE_VOICE_ID, false);
        break;
    }
    default:
        break;
    }
    CClientEquip::Notify(code, param);
}
