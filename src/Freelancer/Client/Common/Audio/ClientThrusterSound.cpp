// The sound of a ship's thrusters.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp.

#include "ClientSoundArch.h"
#include "ClientSoundSource.h"

#include "Common/Constants.h"
#include "Common/Equip.h"
#include "Common/FLIDMaker.h"
#include "Common/Object.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Effects/ClientEquipFX.h"
#include "Space/Objects/EquippedObj.h"
#include "Space/PlayerSpawn.h"

#include <math.h>

namespace
{
    // The sound of all thrusters of a ship: outside at their mean position or, for the player's own
    // ship in the first-person camera, inside without a position.
    struct CThrusterSoundSource : CSoundSource
    {
        // Retail: 0x0052f3d0
        bool DACOM_API Is3d() const override { return m_Exterior; }
        // Retail: 0x0052f3e0
        Genresult DACOM_API GetPosition(Vector* out) override
        {
            *out = m_ThrusterPosition;
            return GR_OK;
        }
        // Retail: 0x0052f430
        Genresult DACOM_API GetConeAngles(unsigned long* inside, unsigned long* outside) override
        {
            *inside = (unsigned long)(int)g_ThrusterEquipConsts.InsideConeAngle;
            *outside = (unsigned long)(int)g_ThrusterEquipConsts.OutsideConeAngle;
            return GR_OK;
        }
        // Retail: 0x0052f460
        Genresult DACOM_API GetConeOrientation(Vector* out) override
        {
            const Transform& xform = m_Ship->GetTransform();
            out->x = xform.rotation.e[0][2];
            out->y = xform.rotation.e[1][2];
            out->z = xform.rotation.e[2][2];
            return GR_OK;
        }
        // Retail: 0x0052f4b0
        Genresult DACOM_API GetConeOutsideVolume(float* out) override
        {
            *out = g_ThrusterEquipConsts.OutsideConeAttenuation;
            return GR_OK;
        }
        // Retail: 0x0052f400
        Genresult DACOM_API GetVelocity(Vector* out) override
        {
            *out = m_Ship->GetVelocity();
            return GR_OK;
        }
        // Retail: 0x0052f0a0
        ~CThrusterSoundSource() override
        {
            if (m_ExteriorArch != nullptr)
                m_ExteriorArch->Release();
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Release();
        }

        // Create sets the archetypes.
        explicit CThrusterSoundSource(CClientEquippedObj* ship)
            : CSoundSource(true), m_Ship(ship), m_Exterior(true),
              m_InteriorArch(nullptr), m_ExteriorArch(nullptr)
        {
            m_ThrusterPosition = {0.0f, 0.0f, 0.0f};
        }

        // The other archetype when the wanted one is missing.
        Archetype::ISound* CurrentArch() const;
        // The next Tick starts the interior sound.
        void SwitchToInterior();
        static ISoundSource* Create(CClientEquippedObj* ship);
        void Tick();

    private:
        CClientEquippedObj* m_Ship;
        Vector m_ThrusterPosition;
        bool m_Exterior;                 // false: inside
        Archetype::ISound* m_InteriorArch; // only for this client's own ship
        Archetype::ISound* m_ExteriorArch;
    };

    Archetype::ISound* ThrusterLookupArch(const IDString& name)
    {
        return LookupClientSoundArch(&name);
    }

    Archetype::ISound* CThrusterSoundSource::CurrentArch() const
    {
        if (m_Exterior)
            return m_ExteriorArch != nullptr ? m_ExteriorArch : m_InteriorArch;
        return m_InteriorArch != nullptr ? m_InteriorArch : m_ExteriorArch;
    }

    void CThrusterSoundSource::SwitchToInterior()
    {
        m_Exterior = false;
        if (m_InteriorArch == nullptr)
        {
            m_InteriorArch = ThrusterLookupArch(g_ThrusterEquipConsts.InteriorSoundName);
            // Without an interior sound, CurrentArch keeps the exterior one.
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Acquire();
        }
        Stop();
    }
} // namespace

// Retail: 0x0052efb0
ISoundSource* CThrusterSoundSource::Create(CClientEquippedObj* ship)
{
    CThrusterSoundSource* const self = new CThrusterSoundSource(ship);

    self->m_ExteriorArch = ThrusterLookupArch(g_ThrusterEquipConsts.ExteriorSoundName);
    if (self->m_ExteriorArch != nullptr)
        self->m_ExteriorArch->Acquire();

    // An object that is not a CSimple counts as this client's.
    const CObject* const obj = ship->GetObject();
    const GameClientID owner =
        (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            ? static_cast<const CSimple*>(obj)->GetOwnerPlayer()
            : GetPlayerConnectionID();
    if (owner == GetPlayerConnectionID())
    {
        self->m_InteriorArch = ThrusterLookupArch(g_ThrusterEquipConsts.InteriorSoundName);
        if (self->m_InteriorArch != nullptr)
            self->m_InteriorArch->Acquire();
    }

    self->Looping = true;
    return self;
}

ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship)
{
    return CThrusterSoundSource::Create(ship);
}

// A change of the view stops the sound; the next call starts the other one.
// Retail: 0x0052f110
void CThrusterSoundSource::Tick()
{
    if (CurrentArch() == nullptr)
        return;

    Vector positionSum = {0.0f, 0.0f, 0.0f};
    float sumThrust = 0.0f;
    int count = 0;
    for (const CClientEquip* const wrapper : m_Ship->EquipFX)
    {
        CEquip* const equip = wrapper->GetEquip();
        if (equip->GetType() != EQUIP_TYPE_THRUSTER)
            continue;
        if (!equip->IsFunctioning())
            continue;
        const CEThruster* const thruster = static_cast<CEThruster*>(equip);
        if (!thruster->CouldThrust())
            continue;
        Vector where;
        equip->GetConnectionPosition(&where, nullptr);
        ++count;
        positionSum += where;
        sumThrust += thruster->GetThrust();
    }

    if (count == 0 || sumThrust <= 0.0f)
    {
        Stop();
        return;
    }

    m_ThrusterPosition = positionSum * (1.0f / count);

    if (!IsActive())
        Start(CurrentArch(), 0);

    // The volume rises with the thrust between MIN_VOLUME_FORCE and MAX_VOLUME_FORCE.
    const float rampLength = g_ThrusterEquipConsts.MaxVolumeForce - g_ThrusterEquipConsts.MinVolumeForce;
    float level;
    if (sumThrust < g_ThrusterEquipConsts.MinVolumeForce)
        level = 0.0f;
    else if (sumThrust > g_ThrusterEquipConsts.MaxVolumeForce)
        level = 1.0f;
    else
        level = (sumThrust - g_ThrusterEquipConsts.MinVolumeForce) / rampLength;
    SetAttenuation(10.0f * log10f(level * 0.8f + 0.2f));

    if (m_Ship->GetID() == GetPlayerCharacterID() && IsFirstPersonCameraCurrent())
    {
        if (!m_Exterior)
            return;
        SwitchToInterior();
        return;
    }

    if (!m_Exterior)
    {
        m_Exterior = true;
        Stop();
    }
}

void TickClientThrusterSound(ISoundSource* sound, float /*Dt*/)
{
    static_cast<CThrusterSoundSource*>(sound)->Tick();
}
