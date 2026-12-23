// The effect of a thruster.
//
// Retail: freelancer.exe, Client\Space\CliThruster.cpp.

#include "CliThrusterEquipFX.h"

#include "Common/CliArch.h"
#include "Common/Hardpoint.h"
#include "NeuroNet/NNMessaging.h"
#include "ParticleEffect.h"
#include "Space/Objects/GameObj.h"
#include "Space/PlayerSpawn.h"

// Constants local to this file.
namespace
{
    unsigned const THRUSTER_DESTROYED_ID = CreateID("thruster_destroyed");
} // namespace

// Retail: 0x0052ec40
CCliThrusterEquipFX::CCliThrusterEquipFX(CEquip* equip, CClientGameobj* host)
    : CClientEquip(equip, host)
{
    Archetype::CCliEQThrusterArchetype const* const comp =
        static_cast<Archetype::CCliEQThrusterArchetype const*>(equip->EquipArch()->Companion);
    char const* const hpName = comp->GetHPParticles().Value;
    if (hpName[0] == '\0')
        return;
    IDString const* const particles = &comp->GetParticles();
    if (particles->IsEmpty())
        return;
    long const root = static_cast<CAttachedEquip*>(equip)->GetRootIndex();
    long hpHandle;
    HardpointInfo hpInfo;
    if (!FindHardpointPS(root, hpName, hpHandle, hpInfo))
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Thruster hardpoint not found: %s\n",
              __FILE__, __LINE__, hpName);
        return;
    }
    Transform xform;
    xform.rotation = hpInfo.Orient;
    xform.translation = hpInfo.Position;
    CliCreateEffectOneShot(FindEffectArch(&particles->ID), host, (int)root, &xform, &Companion);
}

// Retail: 0x0052edc0
CCliThrusterEquipFX::~CCliThrusterEquipFX()
{
    Companion.Clear();
}

// Without power, the thrusters of the player's ship switch off.
// Retail: 0x0052ee40
void CCliThrusterEquipFX::Notify(Event code, void* param)
{
    switch (code)
    {
    case EQUIP_DESTROYING:
        if (HostIsLivePlayer(CObject::CLASS_SHIP))
            NNVoiceEnqueue(THRUSTER_DESTROYED_ID, false);
        m_Host->RemoveEffect(&Companion);
        break;
    case EQUIP_ACTIVATING:
    case EQUIP_DEACTIVATING:
    {
        CEffectBase* const effect = Companion.Effect;
        if (effect != nullptr)
        {
            effect->SetIntensity(code == EQUIP_ACTIVATING ? 1.0f : 0.0f);
        }
        break;
    }
    case NOT_ENOUGH_POWER:
    {
        // An object that is not a CSimple counts as the player's.
        CObject* const obj = m_Host->GetObject();
        unsigned const owner =
            (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
                ? static_cast<CSimple const*>(obj)->GetOwnerPlayer()
                : GetPlayerConnectionID();
        if (owner == GetPlayerConnectionID())
            static_cast<IObjAffect*>(m_Host)->ToggleThrusters(
                false, (int)GetPlayerConnectionID());
        break;
    }
    default:
        break;
    }
    CClientEquip::Notify(code, param);
}
