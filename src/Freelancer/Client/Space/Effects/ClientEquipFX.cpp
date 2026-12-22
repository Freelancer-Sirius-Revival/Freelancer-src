// The equipment effect wrappers (one per equipment type: light, shield, cloak, thruster, engine,
// tractor, trade lane ring, ...) and the factory that builds them for a game object.
//
// CClientGameobj::CreateEquipFX switches on the equipment type, ClearEquipFX and RebuildEquipFX
// maintain the per-object list. The wrappers derive from CClientEquip (ClientEquipFX.h).
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp, CliThruster.cpp, FlashLight.cpp.

#include "ClientEquipFX.h"
#include "Common/EShield.h"

#include "CliLauncher.h"
#include "Common/Loot.h"
#include "Common/Projectile.h"
#include "CliTractorBeam.h"
#include "EffectBase.h"
#include "EffectTypes.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "ParticleEffect.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Space/Objects/EquippedObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/AnimDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/DecompExtended.h"
#include "Common/Csys.h"
#include "ClientFuse.h"
#include "Common/Constants.h"
#include "GameFlow/ObjectShip.h"
#include "Common/CmnMisc.h"
#include "Core/GameOptions.h"
#include "NeuroNet/NNMessaging.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IFLAppearance.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Space/Cameras/SpaceCamera.h"
#include "SoundManager/SoundManager.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/VisEffectArch.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <vector>
#include <windows.h>
#include "Common/ColorRGB.h"
#include "X86Math/X86Math.h"

namespace
{
    struct CCliEquipGameLight;

    // The blinking light of a light equipment. The effect list of the owner sets EFFECT_FLAG_LIVE
    // every frame.
    struct CCliEquipLight : CEffectBase
    {
        explicit CCliEquipLight(bool lightSource);
        ~CCliEquipLight() override;
        float GetWorldPos(Vector* out) override;
        bool IsAlive() override;
        bool UpdateVisibility(float dt, CSpaceCamera* cam) override;
        bool TickDraw(float dt, CSpaceCamera* cam) override;
        bool BuildGeometry(CSpaceCamera* cam) override;

    private:
        Archetype::ICliObj* m_Companion;      // the light archetype
        float m_BlinkDuty;
        float m_BlinkRate;
        float m_BlinkPhase;
        float m_BlinkBrightness;
        bool m_LightSource;                  // also lights its surroundings
        TextureFrame m_TexFrame;             // of the texture "shine"
        bool m_HasShine = false;              // false when the texture is missing
        CCliEquipGameLight* m_EngineLight;    // null without a real light

    public:
        // Creates the real light for a light source with an intensity above 0.
        bool Init(Archetype::ICliObj* companion);

    private:
        bool DrawFlare(CSpaceCamera* cam);
    };

    // Lights the surroundings and follows the light equipment.
    struct CCliEquipGameLight : CGameLight
    {
        void Tick(float dt) override;

        void SetOwner(CCliEquipLight* value) { m_Owner = value; }

    private:
        CCliEquipLight* m_Owner;
    };

} // namespace

// A fuse that burns already is lit again. Only a new copy gets random actions and overrideLifetime.
// Retail: 0x00534240
bool CClientEquippedObj::LightFuse(unsigned sourceID, IDString const* fuseNickname,
                                   unsigned short subObjID, float atT, float overrideLifetime)
{
    IDString const& fuseID = *fuseNickname;

    for (CClientFuse& fuse : Fuses)
    {
        if (fuse.Name().ID == fuseID.ID)
        {
            fuse.IgniteAt(sourceID, subObjID, atT);
            return true;
        }
    }

    CClientFuse* proto = ClientFuseDB::Find(fuseID.ID);
    if (proto == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Fuse(%s) not found in FuseDB. Aborting.",
              __FILE__, __LINE__,
              fuseID.GetLogString());
        return false;
    }

    CClientFuse& live = Fuses.emplace_back(*proto);
    live.BindHost(this);
    live.RandomizeActions();
    if (overrideLifetime != FUSE_KEEP_LIFETIME)
        live.OverrideLifetime(overrideLifetime);
    live.IgniteAt(sourceID, subObjID, atT);
    return true;
}

namespace
{
    // The light equipment.
    struct CCliLightEquipFX : CClientEquip
    {
        CCliLightEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliLightEquipFX() override;

        void Notify(Event code, void* param) override;
        // Adds a new light to the effects of the host.
        bool Activate();

    private:
        // Only the effect is set.
        EffectCompanion m_Companion = {};
    };

    constexpr float RAND_UNIT = 3.0517578125e-05f;
    constexpr float BLINK_JITTER_SCALE = 0.2f;
    constexpr float BLINK_JITTER_BASE = 0.9f;
    constexpr float FULL_CONE_DEGREES = 180.0f;
    constexpr float BLINK_PEAK = 2.0f;

    // [EquipmentLights] flare_glow_scale: the brightness of a flare.
    float s_FlareGlowScale = 1.0f;
    // The light equipment of every ship lights its surroundings, not only that of the player's
    // ship.
    bool s_LightSourcesOnEveryShip = false;

    const DecompExtended::Key EQUIPMENT_LIGHT_KEYS[] = {
        DecompExtended::Float("EquipmentLights", "flare_glow_scale", &s_FlareGlowScale, 1.0f,
                            DecompExtended::SIDE_CLIENT, "factor",
                            "Scale the glow colour of running lights "
                            "where the flare cone does not attenuate "
                            "it. Colour channels above 1 overflow.")
            .AtLeast(0.0),
        DecompExtended::Bool("EquipmentLights", "light_sources_on_every_ship",
                           &s_LightSourcesOnEveryShip, false, DecompExtended::SIDE_CLIENT,
                           "Equipment lights of all ships light nearby surfaces: spotlights with "
                           "lightsource_cone, otherwise point lights, steady even if the flare "
                           "blinks. Off, only the player's ship does."),
    };

    DecompExtended::Registration s_EquipmentLightKeysRegistration(EQUIPMENT_LIGHT_KEYS);

    // Whether host is the player's ship, checked by id (CB-175): while the ship is created,
    // which is when its lights are activated, GetPlayerObjRW does not answer it yet.
    bool IsPlayerShipHost(IObjRW* host)
    {
        unsigned const hostID = host->GetID();
        return hostID != 0 && hostID == GetPlayerCharacterID();
    }

    unsigned char LightColorByte(float component)
    {
        return (unsigned char)(int)(component * 255.0f + 0.5f);
    }

    // Retail: 0x004fd920
    CCliEquipLight::~CCliEquipLight()
    {
        CCliEquipLight* const self = this;
        if (self->m_EngineLight != nullptr)
        {
            self->m_EngineLight->Disable();
            self->m_EngineLight->Release();
            self->m_EngineLight = nullptr;
        }
    }

    // Retail: 0x004fd9d0
    CCliEquipLight::CCliEquipLight(bool lightSource) : CEffectBase(EFT_FLASHLIGHT)
    {
        CCliEquipLight* const self = this;
        self->m_LightSource = lightSource;
        self->m_EngineLight = nullptr;
    }

    // Retail: 0x004fda00
    bool CCliEquipLight::Init(Archetype::ICliObj* companion)
    {
        m_Companion = companion;
        m_BlinkRate = 0.0f;
        m_BlinkDuty = 1.0f;
        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(m_Companion);

        // 10% shorter to 10% longer than avg_delay.
        float const period =
            ((float)rand() * RAND_UNIT * BLINK_JITTER_SCALE + BLINK_JITTER_BASE) * view->AvgDelay;
        if (period > 0.0f)
        {
            m_BlinkRate = 1.0f / period;
            m_BlinkDuty = std::min<float>(view->BlinkDuration, period) / period;
        }

        m_BlinkBrightness = 1.0f;
        m_BlinkPhase = (float)rand() * RAND_UNIT;

        // Without the shape there is no flare.
        TexShape* const shine = g_EffectShapeDB.Find("shine");
        m_HasShine = shine != nullptr;
        if (m_HasShine)
            DALib::g_TextureLib->GetTextureFrame(shine->Texture, 0, &m_TexFrame);

        if (!(view->Intensity > 0.0f))
            return true;

        if (m_BlinkRate != 0.0f)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                  "CliEquipLight: real light sources so no longer blink");
        }

        if (!m_LightSource)
            return true;

        void* const mem = GameLightHeapAlloc(sizeof(CCliEquipGameLight));
        CCliEquipGameLight* light = nullptr;
        if (mem != nullptr)
        {
            light = ::new (mem) CCliEquipGameLight();
            light->SetOwner(this);
        }
        m_EngineLight = light;

        unsigned char rgb[3];
        rgb[0] = LightColorByte(view->Color.r);
        rgb[1] = LightColorByte(view->Color.g);
        rgb[2] = LightColorByte(view->Color.b);
        light->SetColorBytes(rgb);
        light->SetRadius(view->Intensity);

        // A full cone is a point light.
        if (view->LightsourceCone < FULL_CONE_DEGREES)
        {
            light->SetType(LIGHT_SPOT, true);
            light->SetConeAngle(view->LightsourceCone);
        }
        else
        {
            light->SetType(LIGHT_POINT, true);
        }

        if (!light->Enable())
        {
            m_EngineLight->Release();
            m_EngineLight = nullptr;
        }
        return true;
    }

    // Retail: 0x004fdda0
    bool CCliEquipLight::DrawFlare(CSpaceCamera* cam)
    {
        if (!m_HasShine)
            return true;
        Transform world;
        GetWorldTransform(&world);
        ScreenQuadBeginBatchFrame(&m_TexFrame, SCREEN_QUAD_BLEND_ONE_ONE, true);

        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(m_Companion);
        float fade = s_FlareGlowScale;
        if (view->FlareConeCos[0] > view->FlareConeCos[1])
        {
            Vector const direction = Normalize(world.translation - *AsCamera(cam)->GetPosition());
            float const cosAngle = Dot(direction, GetMatrixColumn(world.rotation, 2));

            // Between the two cosines the flare fades.
            if (cosAngle < view->FlareConeCos[1])
            {
                fade = 0.0f;
            }
            else if (cosAngle < view->FlareConeCos[0])
            {
                fade = (cosAngle - view->FlareConeCos[1]) /
                       (view->FlareConeCos[0] - view->FlareConeCos[1]);
            }
        }

        ColorRGB const glow = view->GlowColor * (m_BlinkBrightness * fade);
        ColorRGB const bulb = view->MinColor * (1.0f - m_BlinkBrightness) +
                              view->Color * m_BlinkBrightness;
        ScreenQuadEnqueueFlare(AsCamera(cam), &world.translation, &bulb, &glow, view->BulbSize,
                               view->GlowSize);
        return true;
    }

    // Returns the larger one of bulb_size and glow_size.
    // Retail: 0x004fe040
    float CCliEquipLight::GetWorldPos(Vector* out)
    {
        CCliEquipLight* const self = this;
        Transform world;
        self->GetWorldTransform(&world);
        *out = world.translation;
        Archetype::CCliEQLightArchetype const* const view =
            static_cast<Archetype::CCliEQLightArchetype const*>(self->m_Companion);
        if (view->BulbSize < view->GlowSize)
            return view->GlowSize;
        return view->BulbSize;
    }

    // Retail: 0x004fd990
    bool CCliEquipLight::IsAlive()
    {
        CCliEquipLight* const self = this;
        return (self->EffectFlags & EFFECT_FLAG_LIVE) != 0;
    }

    // The owner must set EFFECT_FLAG_LIVE again before the next frame.
    // Retail: 0x004fdcf0
    bool CCliEquipLight::UpdateVisibility(float /*Dt*/, CSpaceCamera* /*Cam*/)
    {
        CCliEquipLight* const self = this;
        unsigned char const flags = self->EffectFlags;
        self->EffectFlags = (unsigned char)(flags & ~EFFECT_FLAG_LIVE);
        return (flags & EFFECT_FLAG_LIVE) != 0;
    }

    // Retail: 0x004fdd00
    bool CCliEquipLight::TickDraw(float dt, CSpaceCamera* cam)
    {
        CCliEquipLight* const self = this;
        if (self->m_BlinkRate == 0.0f)
            return true;

        self->m_BlinkPhase += dt * self->m_BlinkRate;
        self->m_BlinkPhase -= floorf(self->m_BlinkPhase);

        // Dark for the rest of the period.
        if (self->m_BlinkPhase > self->m_BlinkDuty)
        {
            self->m_BlinkBrightness = 0.0f;
            return true;
        }

        // Rises to 1 and falls back to 0.
        float const wave = BLINK_PEAK / self->m_BlinkDuty * self->m_BlinkPhase;
        self->m_BlinkBrightness = wave > 1.0f ? BLINK_PEAK - wave : wave;
        return true;
    }

    // Retail: 0x004fdfe0
    bool CCliEquipLight::BuildGeometry(CSpaceCamera* cam)
    {
        CCliEquipLight* const self = this;
        if (GetGameOption(GAME_OPT_FLASHLIGHTS) == 0)
            return false;
        if (self->m_BlinkBrightness < 0.0f)
            return false;
        if (GetGameOption(GAME_OPT_FLASHLIGHTS) == 1)
            return self->DrawFlare(cam);
        return true;
    }

    // Retail: 0x004fdcb0
    void CCliEquipGameLight::Tick(float dt)
    {
        CGameLight::Tick(dt);
        Transform world;
        m_Owner->GetWorldTransform(&world);
        SetTransform(&world.rotation, &world.translation);
    }

    // Retail: 0x00531b40
    CCliLightEquipFX::CCliLightEquipFX(CEquip* equip, CClientGameobj* host)
        : CClientEquip(equip, host)
    {
        if (m_Equip->IsActive())
            Activate();
    }

    // Retail: 0x005323c0
    CCliLightEquipFX::~CCliLightEquipFX()
    {
        m_Companion.Clear();
    }

    // At most one running light.
    // Retail: 0x00531c20
    void CCliLightEquipFX::Notify(Event code, void* /*param*/)
    {
        if (code == EQUIP_DEACTIVATING)
        {
            // While an effect, a sound or a light still runs.
            CEffectBase const* const effect = m_Companion.Effect;
            ISoundSource* const sound = m_Companion.Sound;
            CGameLight const* const light = m_Companion.Light;
            if ((effect != nullptr && (effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0) ||
                (sound != nullptr && sound->IsActive() != 0) ||
                (light != nullptr && light->GetAnim().Keys == nullptr))
            {
                m_Host->RemoveEffect(&m_Companion);
            }
            return;
        }

        if (code == EQUIP_ACTIVATING)
        {
            // The light runs already.
            CEffectBase const* const effect = m_Companion.Effect;
            if (effect != nullptr && (effect->EffectFlags & EFFECT_FLAG_DEACTIVATED) == 0)
                return;
            ISoundSource* const sound = m_Companion.Sound;
            if (sound != nullptr && sound->IsActive() != 0)
                return;
            CGameLight const* const light = m_Companion.Light;
            if (light != nullptr && light->GetAnim().Keys == nullptr)
                return;
            Activate();
            return;
        }

        if (code == EQUIP_DESTROYING)
        {
            m_Host->RemoveEffect(&m_Companion);
            m_Equip->NotifyDisconnecting(this);
            m_Equip = nullptr;
        }
    }

    // Retail: 0x00531cf0
    bool CCliLightEquipFX::Activate()
    {
        // The player's ship is compared by its id (CB-175).
        bool const playerShip = IsPlayerShipHost(static_cast<IObjRW*>(m_Host));
        bool const lightSource = s_LightSourcesOnEveryShip || playerShip;
        CCliEquipLight* const light = new CCliEquipLight(lightSource);

        CExternalEquip const* const external = static_cast<CExternalEquip const*>(m_Equip);
        HardpointInfo hardpoint;
        if (!external->GetHardPointInfo(hardpoint))
        {
            light->Release();
            return false;
        }

        // In the frame of the part that carries the hardpoint.
        Transform local;
        local.rotation = hardpoint.Orient;
        local.translation = hardpoint.Position;
        long const part = external->GetParentConnector(false);
        light->Attach(m_Host, (int)part, &local);

        Archetype::ICliObj* const lightArch = (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr;
        bool const ok = light->Init(lightArch);
        if (ok)
        {
            m_Companion.Clear();
            m_Companion.Effect = light;
            light->AddRef();

            m_Host->InsertEffect(&m_Companion);
        }

        light->Release();
        return ok;
    }

    void EquippedObjResolveExplosion(CClientGameobj* host)
    {
        if (host == nullptr)
            return;
        CObject* obj = host->GetObject();
        if (obj == nullptr)
            return;
        Archetype::CRootArchetype* arch = obj->GetArchetype();
        if (arch == nullptr || arch->ExplosionArch.IsEmpty())
            return;
        Archetype::Explosion* expl = Archetype::GetExplosion(arch->ExplosionArch);
        host->SetExplosionArch(expl);
        ExplosionArchAddRef(expl);
    }

    // The player's ship while it is alive.
    bool CliEquipHostIsPlayer(CClientGameobj* host)
    {
        if (static_cast<IObjRW*>(host) != GetPlayerObjRW())
            return false;
        return !host->IsDead();
    }

    bool CliEquipHostIsLivePlayer(CClientGameobj* host, CObject::Class objectClass)
    {
        if (!CliEquipHostIsPlayer(host))
            return false;
        CSimple* const simple = ObjectCast<CSimple>(host->GetObject(), objectClass);
        return simple->GetHitPts() > 0.0f;
    }

    unsigned const SHIELD_DESTROYED_ID = CreateID("shield_destroyed");

    // The shield generator.
    struct CCliShieldGenEquipFX : CClientEquip
    {
        CCliShieldGenEquipFX(CEquip* equip, CClientGameobj* host);
        void Notify(Event code, void* param) override;
    };

    // Retail: 0x0052eb10
    CCliShieldGenEquipFX::CCliShieldGenEquipFX(CEquip* equip, CClientGameobj* host)
        : CClientEquip(equip, host)
    {
    }

    // Retail: 0x0052eb60
    void CCliShieldGenEquipFX::Notify(Event code, void* param)
    {
        if (code == EQUIP_DESTROYING && CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_EQ_OBJ))
            NNVoiceEnqueue(SHIELD_DESTROYED_ID, false);
        CClientEquip::Notify(code, param);
    }

    // The cloaking device.
    struct CCliCloakEquipFX : CClientEquip
    {
        CCliCloakEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliCloakEquipFX() override;
        void Notify(Event code, void* param) override;
    };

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

    unsigned const SHIELD_DEACTIVATED_ID = CreateID("shield_deactivated");
    unsigned const SHIELD_ACTIVATED_ID = CreateID("shield_activated");
    unsigned const SHIELD_FAILED_ID = CreateID("nnv_shield_failed");
    unsigned const SHIELD_RESTORED_ID = CreateID("shield_restored");

    // The shield.
    struct CCliShieldEquipFX : CClientEquip
    {
        CCliShieldEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliShieldEquipFX() override;
        void Notify(Event code, void* param) override;
        // The sounds of the shield generator. Holds references to them.
        virtual void ReloadSounds();
        // The pointers are not cleared.
        virtual void ReleaseSounds();
        // Something hits the shield.
        virtual void OnCollisionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* other,
                                    void const* otherSubObjID);
        // A shot hits the shield.
        virtual void OnMunitionHit(ClientCollisionRecord const* hitInfo, CClientGameobj* munition);

        void LoadSounds();

    private:
        Archetype::ISound* m_CollapseSound; // of the shield generator; null without one
        Archetype::ISound* m_RebuiltSound;  // of the shield generator; null without one
    };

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
            m_CollapseSound->Acquire();
        }
        IDString const* const rebuilt = &gen->GetRebuiltSound();
        if (!rebuilt->IsEmpty())
        {
            m_RebuiltSound = LookupClientSoundArch(rebuilt);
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

    // Retail: 0x0052e2e0
    CCliShieldEquipFX::~CCliShieldEquipFX()
    {
        if (m_CollapseSound != nullptr)
            m_CollapseSound->Release();
        if (m_RebuiltSound != nullptr)
            m_RebuiltSound->Release();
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
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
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
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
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

    // The thruster.
    struct CCliThrusterEquipFX : CClientEquip
    {
        CCliThrusterEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliThrusterEquipFX() override;
        void Notify(Event code, void* param) override;

        // The particles of the exhaust.
        EffectCompanion Companion = {};
    };

    // Equipment with attached particles.
    struct CCliAttachedFXEquipFX : CClientEquip
    {
        CCliAttachedFXEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliAttachedFXEquipFX() override;
        void Notify(Event code, void* param) override;
        bool Update(float dt) override;

    private:
        EffectCompanion m_Companion = {};
    };

    // The repair droid.
    struct CCliRepairDroidEquipFX : CClientEquip
    {
        CCliRepairDroidEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliRepairDroidEquipFX() override;
        void Notify(Event code, void* param) override;

    private:
        // Runs while the droid repairs.
        EffectCompanion m_Companion = {};
    };

    // Equipment that only has a sound.
    struct CCliInternalFXEquipFX : CClientEquip
    {
        CCliInternalFXEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliInternalFXEquipFX() override;
        void Notify(Event code, void* param) override;

    private:
        ISoundSource* m_Voice; // plays use_sound in a loop
    };

    // The tractor beam.
    struct CCliTractorEquipFX : CClientEquip
    {
        CCliTractorEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliTractorEquipFX() override;
        void Notify(Event code, void* param) override;
        // Adds a new beam to the effects of the host.
        bool StartBeam();
        void DropLoot(unsigned lootID, int units);

    private:
        EffectCompanion m_BeamCompanion = {}; // the beam
        // operating_effect while the tractor works
        EffectCompanion m_OperatingCompanion = {};
        EffectArch* m_OperatingEffect; // holds a reference
        // tractor_complete_snd, holds a reference
        Archetype::ISound* m_CompleteSound;
    };

    // The exhaust of one nozzle. Holds references to its effects.
    struct CliEngineNozzle
    {
        unsigned short SubObjID;
        CParticleEffect* FlameFX = nullptr; // flame_effect
        CParticleEffect* TrailFX = nullptr; // trail_effect or trail_effect_player
    };

    // The order of Archetype::CCliEngineArchetype::SOUND_CUES.
    enum EngineSound
    {
        ENGINE_SOUND_RUMBLE = 0,
        ENGINE_SOUND_CHARACTER_START,
        ENGINE_SOUND_CHARACTER_LOOP,
        ENGINE_SOUND_KILL,
        ENGINE_SOUND_CRUISE_START,
        ENGINE_SOUND_CRUISE_LOOP,
        ENGINE_SOUND_CRUISE_STOP,
        ENGINE_SOUND_CRUISE_DISRUPT,
        ENGINE_SOUND_CRUISE_BACKFIRE,
        ENGINE_SOUND_COUNT,
    };

    // The engine: exhaust and sounds.
    struct CCliEngineEquipFX : CClientEquip
    {
        CCliEngineEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliEngineEquipFX() override;
        void Notify(Event code, void* param) override;
        bool Update(float dt) override;
        void UpdateSound(float throttle, float dt);

    private:
        std::vector<CliEngineNozzle> m_Nozzles;
        float m_FXThrottle;                // the throttle that the exhaust shows
        float m_ThrottleSteadyTime;         // seconds without a change of m_FXThrottle
        float m_CruiseTime;                 // seconds
        float m_AttenMod;                   // the attenuation of the character loop
        float m_RumbleReferenceSpeed;
        CruiseState m_CruiseState;          // the last one that the engine has reported
        ISoundSource* m_SoundEmitters[ENGINE_SOUND_COUNT];   // null for a sound that is missing
        EffectArch* m_CruiseDisruptEffect;         // holds a reference

        // Adds the average position of the nozzles in the frame of the host to outPos, which must
        // be 0. Returns how many nozzles still exist.
        int AvgNozzleLocalPos(Vector* outPos);
        void ReleaseSoundEmitters();
        // Creates the sounds at the average position of the nozzles.
        void SoundInit();
        // A flame and a trail for every nozzle.
        void AttachExhaustEffects();
        void SetActiveSounds(bool deactivating);
        void SetCruiseState(CruiseState state);
        // The steps of SetCruiseState.
        void StartIdleLoops();
        void StopNormalSounds();
        void PlayDisruptEffect();
        // The steps of UpdateSound.
        void UpdateRumble(ISoundSource* rumble);
        void UpdateCharacterLoop(ISoundSource* loop, float throttle, float dt);
        // To the average position of the nozzles that are left.
        void RepositionSounds();
    };

    bool const ENGINE_SOUND_LOOP[ENGINE_SOUND_COUNT] = {true, false, true, false, false, true, false, false, false};

    // Retail: 0x00528d70
    int CCliEngineEquipFX::AvgNozzleLocalPos(Vector* outPos)
    {
        std::vector<ExhaustNozzleInfo> const& nozzles =
            static_cast<CEEngine*>(m_Equip)->NozzleInfos();
        if (nozzles.empty())
            return 0;

        Transform hpXform;
        TransformSetIdentity(hpXform);

        int count = 0;
        for (ExhaustNozzleInfo const& nozzleInfo : nozzles)
        {
            if (!nozzleInfo.GetHardpointOffsetNS(hpXform))
                continue;
            // From the frame of the nozzle's part into the world, then into the frame of the host.
            Transform const* const instance = DALib::g_Engine->GetInstanceTransform(
                nozzleInfo.ParentInstance);
            Vector const worldPos = TransformPoint(*instance, hpXform.translation);
            *outPos += InverseTransformPoint(m_Host->GetTransform(), worldPos);
            ++count;
        }

        // The hardpoint of no nozzle was found.
        if (count == 0)
            return 0;
        *outPos /= (float)count;
        return count;
    }

    void CliEngineStartEmitter(ISoundSource* emitter)
    {
        emitter->Start(GetClientEquipSoundEmitterArch(emitter), 0);
    }

    // A sound that is still playing starts again.
    void CliEngineRestartEmitter(ISoundSource* emitter)
    {
        if (emitter->IsActive())
            emitter->SetStartOffset(0);
        else
            CliEngineStartEmitter(emitter);
    }

    // Retail: 0x005295d0
    void CCliEngineEquipFX::ReleaseSoundEmitters()
    {
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            ISoundSource* src = m_SoundEmitters[index];
            if (src == nullptr)
                continue;
            src->Stop();
            src->Release();
            m_SoundEmitters[index] = nullptr;
        }
    }

    // Retail: 0x00528f90
    void CCliEngineEquipFX::SoundInit()
    {
        // All nozzles are destroyed. An indestructible engine has sounds without a nozzle.
        Vector nozzleAvg = {0.0f, 0.0f, 0.0f};
        int const nozzleCount = AvgNozzleLocalPos(&nozzleAvg);
        if (nozzleCount == 0 &&
            !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->Indestructible)
        {
            return;
        }
        if (DALib::g_Sound == nullptr)
            return;

        Transform poseXform;
        TransformSetIdentity(poseXform);
        poseXform.translation = nozzleAvg;

        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
        float const coneInner = (float)(long long)comp->GetInsideSoundCone();
        float const coneOuter = (float)(long long)comp->GetOutsideSoundCone();
        float const coneOutsideVol = comp->GetOutsideConeAttenuation();

        // The sounds without a cone are equally loud in all directions.
        static bool const ENGINE_SOUND_CONE[ENGINE_SOUND_COUNT] = {true, true, true, false, true, true, true, false, false};
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            IDString const* const cue = &(comp->*Archetype::CCliEngineArchetype::SOUND_CUES[index]);
            ISoundSource* emitter = nullptr;
            if (!cue->IsEmpty())
            {
                Archetype::ISound* const soundArch = LookupClientSoundArch(cue);
                if (soundArch != nullptr)
                    emitter = CreateClientEquipSoundEmitter(soundArch);
            }
            m_SoundEmitters[index] = emitter;
            if (emitter == nullptr)
                continue;
            if (ENGINE_SOUND_CONE[index])
            {
                SetClientSoundSourceCone(emitter, coneInner, coneOuter);
                SetClientSoundSourceConeOutsideVolume(emitter, coneOutsideVol);
            }
            emitter->SetPose((int)m_Host->GetIndex(),
                             &poseXform);
            emitter->SetLooping(ENGINE_SOUND_LOOP[index]);
        }

        // The engine can already be in cruise.
        if (static_cast<CEEngine*>(m_Equip)->IsCruiseEngaged())
        {
            if (m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP]);
            return;
        }
        if (m_SoundEmitters[ENGINE_SOUND_RUMBLE] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_RUMBLE]);
        if (m_SoundEmitters[ENGINE_SOUND_CHARACTER_START] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CHARACTER_START]);
        if (m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
            CliEngineStartEmitter(m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP]);
    }

    // Retail: 0x00528980
    void CCliEngineEquipFX::AttachExhaustEffects()
    {
        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
        EffectArch* flameArch = nullptr;
        EffectArch* npcTrailArch = nullptr;
        EffectArch* playerTrailArch = nullptr;
        IDString const* const flameID = &comp->GetFlameEffect();
        if (!flameID->IsEmpty())
            flameArch = FindEffectArch(&flameID->ID);
        // The player's ship has a trail of its own.
        if (m_Host->GetID() != GetPlayerCharacterID())
        {
            IDString const* const trailID = &comp->GetTrailEffect();
            if (!trailID->IsEmpty())
                npcTrailArch = FindEffectArch(&trailID->ID);
        }
        else
        {
            IDString const* const trailPlayerID = &comp->GetTrailEffectPlayer();
            if (!trailPlayerID->IsEmpty())
                playerTrailArch = FindEffectArch(&trailPlayerID->ID);
        }
        if (flameArch == nullptr && npcTrailArch == nullptr && playerTrailArch == nullptr)
            return;

        Transform hpXform;
        TransformSetIdentity(hpXform);
        std::vector<ExhaustNozzleInfo> const& nozzles =
            static_cast<CEEngine*>(m_Equip)->NozzleInfos();
        for (ExhaustNozzleInfo const& nozzleInfo : nozzles)
        {
            if (!nozzleInfo.GetHardpointOffsetNS(hpXform))
                continue;

            m_Nozzles.push_back(CliEngineNozzle{nozzleInfo.SubObjID});
            CliEngineNozzle& nozzle = m_Nozzles.back();
            Transform const* const local = &hpXform;
            int const part = (int)nozzleInfo.ParentInstance;

            if (flameArch != nullptr)
            {
                CParticleEffect* const effect = new CParticleEffect(0);
                effect->Attach(m_Host, part, local);
                if (effect->Start(flameArch))
                    nozzle.FlameFX = effect;
                else
                    effect->Release();
            }
            // The trail of the other ships follows the cruise engine.
            EffectArch* trailArch = nullptr;
            CParticleEffect* trail = nullptr;
            if (npcTrailArch != nullptr)
            {
                trail = new CParticleEffectCruise();
                trailArch = npcTrailArch;
            }
            else if (playerTrailArch != nullptr)
            {
                trail = new CParticleEffect(0);
                trailArch = playerTrailArch;
            }
            if (trailArch == nullptr)
                continue;

            trail->Attach(m_Host, part, local);
            if (trail->Start(trailArch))
                nozzle.TrailFX = trail;
            else
                trail->Release();
        }
    }

    struct CCliTradeLaneEquipFX;

    // Turns one ring of a trade lane ring.
    struct CTradeLaneRingChannel : AnimDB::CVChannel
    {
        // Sets the angle of the joint. dt is not used.
        void Tick(float dt) override;
        int GetID() const override;

        int ChildIndex = INVALID_INSTANCE_INDEX;
        CCliTradeLaneEquipFX* Owner = nullptr;  // null until FindTlrHardpoints
    };

    // The trade lane ring: its two turning rings and its effects.
    struct CCliTradeLaneEquipFX : CClientEquip
    {
        CCliTradeLaneEquipFX(CEquip* equip, CClientGameobj* host);
        ~CCliTradeLaneEquipFX() override;
        bool Update(float dt) override;

        float GetSpinAngle() const { return m_SpinAngle; }
        int GetDisruptionCount() const { return m_DisruptionCount; }
        void AddDisruption() { ++m_DisruptionCount; }
        void RemoveDisruption() { --m_DisruptionCount; }

    private:
        CTradeLaneRingChannel m_TlrLeft;
        CTradeLaneRingChannel m_TlrRight;
        float m_SpinAngle;                        // degrees
        float m_SpinSpeed;                        // degrees per second
        // How many shields of the ring are offline. The rings turn only at 0.
        int m_DisruptionCount;

    public:
        // The joints TLR_Left and TLR_Right.
        void FindTlrHardpoints();
        // The effects of the lane and of the shield.
        void AttachLaneEffects();
    };

    // Retail: 0x00516cd0
    void CTradeLaneRingChannel::Tick(float /*Dt*/)
    {
        float const radians = Owner->GetSpinAngle() * DEGREES_TO_RADIANS_FLOAT;
        int const id = GetID();
        DALib::g_Engine->SetJointParams(id, 0,
                                      &radians);
    }

    // Retail: 0x004313f0
    int CTradeLaneRingChannel::GetID() const
    {
        return ChildIndex;
    }

    // Retail: 0x00516af0
    void CCliTradeLaneEquipFX::FindTlrHardpoints()
    {
        if (m_Equip == nullptr || DALib::g_Engine == nullptr)
            return;
        CEqObj* owner = m_Equip->GetOwner();
        if (owner == nullptr)
            return;
        InstanceIndex root = owner->GetIndex();
        InstanceIndex child = DALib::g_Engine->GetRelatedInstance(
            root, RELATED_DESCENDANTS, INVALID_INSTANCE_INDEX);
        while (child != 0 && child != INVALID_INSTANCE_INDEX)
        {
            NameKey nameOut = {};
            NameKey* name = DALib::g_Engine->GetInstanceName(&nameOut, child);
            char const* text = "";
            if (name != nullptr && name->Name != nullptr)
                text = name->Name;
            int const childID = (int)child;
            if (std::strcmp(text, "TLR_Right") == 0)
            {
                m_TlrRight.ChildIndex = childID;
                m_TlrRight.Owner = this;
                if (m_TlrLeft.ChildIndex != INVALID_INSTANCE_INDEX)
                    return;
            }
            else if (std::strcmp(text, "TLR_Left") == 0)
            {
                m_TlrLeft.ChildIndex = childID;
                m_TlrLeft.Owner = this;
                if (m_TlrRight.ChildIndex != INVALID_INSTANCE_INDEX)
                    return;
            }
            child = DALib::g_Engine->GetRelatedInstance(root, RELATED_DESCENDANTS, child);
        }
    }

    // The lane effect at HpRightLane and HpLeftLane, the shield effect at HpShield01.
    // Retail: 0x00516d10
    void CCliTradeLaneEquipFX::AttachLaneEffects()
    {
        CClientGameobj* const host = m_Host;
        long const root = host->GetIndex();
        Archetype::CCliTradeLaneArchetype* const comp =
            static_cast<Archetype::CCliTradeLaneArchetype*>(m_Equip->EquipArch()->Companion);

        EffectArch* const laneFX = FindEffectArch(&comp->RingTube.ID);
        if (laneFX != nullptr)
        {
            long hpHandle = 0;
            HardpointInfo hpInfo;
            Transform xform;
            if (FindHardpointPS(root, "HpRightLane", hpHandle, hpInfo))
            {
                xform.rotation = hpInfo.Orient;
                xform.translation = hpInfo.Position;
                CliCreateEffectOneShot(laneFX, host, (int)root, &xform, nullptr);
            }
            if (FindHardpointPS(root, "HpLeftLane", hpHandle, hpInfo))
            {
                xform.rotation = hpInfo.Orient;
                xform.translation = hpInfo.Position;
                CliCreateEffectOneShot(laneFX, host, (int)root, &xform, nullptr);
            }
        }

        EffectArch* const shieldFX = FindEffectArch(&comp->RingShield.ID);
        if (shieldFX == nullptr)
            return;

        long hpHandle = 0;
        HardpointInfo hpInfo;
        if (!FindHardpointPS(root, "HpShield01", hpHandle, hpInfo))
            return;

        Transform xform;
        xform.rotation = hpInfo.Orient;
        xform.translation = hpInfo.Position;
        CliCreateEffectOneShot(shieldFX, host, (int)root, &xform, nullptr);
    }

    // Retail: 0x00532800
    CCliRepairDroidEquipFX::CCliRepairDroidEquipFX(CEquip* equip, CClientGameobj* host)
        : CClientEquip(equip, host)
    {
    }

    unsigned const REPAIR_DROID_ACTIVATED_ID = CreateID("repair_droid_activated");
    unsigned const REPAIR_DROID_DEACTIVATED_ID = CreateID("repair_droid_deactivated");
    unsigned const REPAIR_DROID_EXHAUSTED_ID = CreateID("repair_droid_exhausted");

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
            if (CliEquipHostIsPlayer(m_Host))
                NNVoiceEnqueue(REPAIR_DROID_ACTIVATED_ID, false);
            return;
        }
        if (code == EQUIP_DEACTIVATING)
        {
            m_Host->RemoveEffect(&m_Companion);
            if (!CliEquipHostIsPlayer(m_Host))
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

    // Retail: 0x0052e200
    CCliShieldEquipFX::CCliShieldEquipFX(CEquip* equip, CClientGameobj* host)
        : CClientEquip(equip, host)
        , m_CollapseSound(nullptr)
        , m_RebuiltSound(nullptr)
    {
        LoadSounds();
    }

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
            m_OperatingEffect->AddRef(1);
        }
        IDString const* const complete = &comp->GetCompleteSound();
        if (!complete->IsEmpty())
        {
            m_CompleteSound = LookupClientSoundArch(complete);
            m_CompleteSound->Acquire();
        }
    }

    unsigned const TRACTOR_FAILURE_VOICE_ID = CreateID("nnv_tractor_failure");
    unsigned const TARGET_OUT_OF_RANGE_VOICE_ID = CreateID("target_out_of_range");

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
        // hpHandle is the part that carries the hardpoint, but xform is in the frame of the root
        // part.
        CliCreateEffectOneShot(FindEffectArch(&particles->ID), host, (int)hpHandle,
                               &xform, &Companion);
    }

    unsigned const THRUSTER_DESTROYED_ID = CreateID("thruster_destroyed");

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
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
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

    // Retail: 0x00527b80
    CCliEngineEquipFX::CCliEngineEquipFX(CEquip* equip, CClientGameobj* host)
        : CClientEquip(equip, host)
        , m_FXThrottle(0.0f)
        , m_ThrottleSteadyTime(0.0f)
        , m_CruiseTime(0.0f)
        , m_AttenMod(0.0f)
        , m_RumbleReferenceSpeed(0.0f)
        , m_CruiseState(CRUISE_STATE_OFF)
        , m_SoundEmitters{}
        , m_CruiseDisruptEffect(nullptr)
    {
        CShip* const ship =
            (m_Host != nullptr)
                ? ObjectCast<CShip>(m_Host->GetObject(), CObject::CLASS_SHIP)
                : nullptr;
        m_RumbleReferenceSpeed = ship->GetSpeed(1.0f, THRUST_EQUIP_ENGINE);
        // [AUDIO] at 2: relative to the speed with thrusters.
        if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 2)
        {
            CShip* const thrusterShip =
                (m_Host != nullptr)
                    ? ObjectCast<CShip>(m_Host->GetObject(), CObject::CLASS_SHIP)
                    : nullptr;
            m_RumbleReferenceSpeed = thrusterShip->GetSpeed(1.0f, THRUST_EQUIP_THRUSTER);
        }

        Archetype::CCliEngineArchetype const* const comp = static_cast<Archetype::CCliEngineArchetype const*>(
            m_Equip != nullptr ? m_Equip->EquipArch()->Companion : nullptr);
        IDString const* const cruiseDisruptID = &comp->GetCruiseDisruptEffect();
        if (!cruiseDisruptID->IsEmpty())
        {
            m_CruiseDisruptEffect = FindEffectArch(&cruiseDisruptID->ID);
            m_CruiseDisruptEffect->AddRef(0);
        }

        AttachExhaustEffects();
        SoundInit();
    }

    // Retail: 0x00516c30
    CCliTradeLaneEquipFX::CCliTradeLaneEquipFX(CEquip* equip, CClientGameobj* host)
        : CClientEquip(equip, host)
        , m_SpinAngle(0.0f)
        // The rings start at full speed.
        , m_SpinSpeed(static_cast<Archetype::CCliTradeLaneArchetype const*>(equip->EquipArch()->Companion)->SpinMax)
        , m_DisruptionCount(0)
    {
        FindTlrHardpoints();
        AttachLaneEffects();
        Archetype::CliTradeLaneAddEffectRef(equip->EquipArch()->Companion);
    }

    float const TRADE_LANE_FULL_TURN = 360.0f;

    // The rings slow down while a shield is offline.
    // Retail: 0x00516ea0
    bool CCliTradeLaneEquipFX::Update(float dt)
    {
        if (GetGameOption(GAME_OPT_TRADE_LANES) == 0)
            return true;

        Archetype::CCliTradeLaneArchetype const* const comp =
            static_cast<Archetype::CCliTradeLaneArchetype const*>(m_Equip->EquipArch()->Companion);
        float const step = comp->SpinAccel * dt;
        if (m_DisruptionCount == 0)
            m_SpinSpeed = std::min<float>(m_SpinSpeed + step, comp->SpinMax);
        else
            m_SpinSpeed = std::max<float>(m_SpinSpeed - step, 0.0f);

        m_SpinAngle += dt * m_SpinSpeed;
        while (m_SpinAngle > TRADE_LANE_FULL_TURN)
            m_SpinAngle -= TRADE_LANE_FULL_TURN;

        // The animation of this frame.
        if (m_TlrLeft.ChildIndex != INVALID_INSTANCE_INDEX)
            AnimDB::Add(&m_TlrLeft);
        if (m_TlrRight.ChildIndex != INVALID_INSTANCE_INDEX)
            AnimDB::Add(&m_TlrRight);
        return true;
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

    unsigned const ENGINE_DESTROYED_ID = CreateID("engine_destroyed");

    // Ends and releases the effect and clears the pointer.
    void CliEngineKillParticle(CParticleEffect*& effect)
    {
        if (effect == nullptr)
            return;
        effect->Kill();
        effect->Release();
        effect = nullptr;
    }

    // Retail: 0x005288a0
    void CCliEngineEquipFX::SetActiveSounds(bool deactivating)
    {
        ISoundSource** const snd = m_SoundEmitters;
        if (deactivating)
        {
            if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
                snd[ENGINE_SOUND_RUMBLE]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
            if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
                snd[ENGINE_SOUND_CHARACTER_START]->Stop();
            // The end of cruise replaces the kill sound.
            if (snd[ENGINE_SOUND_CRUISE_STOP] != nullptr && snd[ENGINE_SOUND_CRUISE_STOP]->IsActive())
                return;
            if (snd[ENGINE_SOUND_KILL] == nullptr)
                return;
            CliEngineRestartEmitter(snd[ENGINE_SOUND_KILL]);
            return;
        }
        if (snd[ENGINE_SOUND_KILL] != nullptr)
            snd[ENGINE_SOUND_KILL]->Stop();
        if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
            CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
        if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
            CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
        if (snd[ENGINE_SOUND_CHARACTER_START] == nullptr)
            return;
        CliEngineRestartEmitter(snd[ENGINE_SOUND_CHARACTER_START]);
    }

    void CCliEngineEquipFX::StartIdleLoops()
    {
        ISoundSource** const snd = m_SoundEmitters;
        if (snd[ENGINE_SOUND_RUMBLE] != nullptr && !snd[ENGINE_SOUND_RUMBLE]->IsActive())
            CliEngineStartEmitter(snd[ENGINE_SOUND_RUMBLE]);
        if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr && !snd[ENGINE_SOUND_CHARACTER_LOOP]->IsActive())
            CliEngineStartEmitter(snd[ENGINE_SOUND_CHARACTER_LOOP]);
    }

    void CCliEngineEquipFX::StopNormalSounds()
    {
        ISoundSource** const snd = m_SoundEmitters;
        if (snd[ENGINE_SOUND_RUMBLE] != nullptr)
            snd[ENGINE_SOUND_RUMBLE]->Stop();
        if (snd[ENGINE_SOUND_CHARACTER_START] != nullptr)
            snd[ENGINE_SOUND_CHARACTER_START]->Stop();
        if (snd[ENGINE_SOUND_CHARACTER_LOOP] != nullptr)
            snd[ENGINE_SOUND_CHARACTER_LOOP]->Stop();
        if (snd[ENGINE_SOUND_KILL] != nullptr)
            snd[ENGINE_SOUND_KILL]->Stop();
    }

    // The cruise disrupt effect at every nozzle.
    void CCliEngineEquipFX::PlayDisruptEffect()
    {
        if (m_CruiseDisruptEffect == nullptr)
            return;
        Transform xform;
        TransformSetIdentity(xform);
        std::vector<ExhaustNozzleInfo> const& nozzles =
            static_cast<CEEngine*>(m_Equip)->NozzleInfos();
        for (ExhaustNozzleInfo const& nozzleInfo : nozzles)
        {
            if (nozzleInfo.GetHardpointOffsetNS(xform))
            {
                CliCreateEffectOneShot(m_CruiseDisruptEffect, m_Host,
                                       (int)nozzleInfo.ParentInstance,
                                       &xform, nullptr);
            }
        }
    }

    // Retail: 0x00528560
    void CCliEngineEquipFX::SetCruiseState(CruiseState state)
    {
        ISoundSource** const snd = m_SoundEmitters;
        switch (state)
        {
        case CRUISE_STATE_OFF:
        {
            CruiseState const old = m_CruiseState;
            if (old != CRUISE_STATE_CHARGED && old != CRUISE_STATE_CHARGING)
                break;
            if (old == CRUISE_STATE_CHARGED)
            {
                if (snd[ENGINE_SOUND_CRUISE_STOP] != nullptr)
                    CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_STOP]);
                if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_LOOP]->Stop();
            }
            else
            {
                if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_START]->Stop();
            }
            StartIdleLoops();
            break;
        }
        case CRUISE_STATE_DISRUPTED:
        {
            if (m_CruiseState == CRUISE_STATE_CHARGED)
            {
                if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_LOOP]->Stop();
                if (snd[ENGINE_SOUND_CRUISE_DISRUPT] != nullptr)
                    CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_DISRUPT]);
            }
            else
            {
                if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                    snd[ENGINE_SOUND_CRUISE_START]->Stop();
                if (snd[ENGINE_SOUND_CRUISE_BACKFIRE] != nullptr)
                    CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_BACKFIRE]);
            }
            StartIdleLoops();
            PlayDisruptEffect();
            break;
        }
        case CRUISE_STATE_CHARGING:
            StopNormalSounds();
            if (snd[ENGINE_SOUND_CRUISE_START] != nullptr)
                CliEngineRestartEmitter(snd[ENGINE_SOUND_CRUISE_START]);
            break;
        case CRUISE_STATE_CHARGED:
            // m_CruiseTime keeps its value.
            StopNormalSounds();
            if (snd[ENGINE_SOUND_CRUISE_LOOP] != nullptr)
                CliEngineStartEmitter(snd[ENGINE_SOUND_CRUISE_LOOP]);
            m_CruiseState = state;
            return;
        default:
            break;
        }
        m_CruiseTime = 0.0f;
        m_CruiseState = state;
    }

    // Without nozzles all sounds end, except for an indestructible engine.
    // Retail: 0x005296d0
    void CCliEngineEquipFX::RepositionSounds()
    {
        Vector avg = {0.0f, 0.0f, 0.0f};
        int const count = AvgNozzleLocalPos(&avg);
        if (count == 0 &&
            !static_cast<Archetype::CEngineArchetype const*>(m_Equip->EquipArch())->Indestructible)
        {
            ReleaseSoundEmitters();
        }
        Transform pose;
        TransformSetIdentity(pose);
        pose.translation = avg;
        for (int index = 0; index < ENGINE_SOUND_COUNT; ++index)
        {
            ISoundSource* const emitter = m_SoundEmitters[index];
            if (emitter != nullptr)
            {
                emitter->SetPose((int)m_Host->GetIndex(),
                                 &pose);
            }
        }
    }

    // Without a collision group only the effects of its nozzles end.
    // Retail: 0x00527e70
    void CCliEngineEquipFX::Notify(Event code, void* param)
    {
        switch (code)
        {
        case EQUIP_DESTROYING:
        {
            for (CliEngineNozzle& nozzle : m_Nozzles)
            {
                CliEngineKillParticle(nozzle.FlameFX);
                CliEngineKillParticle(nozzle.TrailFX);
            }
            m_Nozzles.clear();
            ReleaseSoundEmitters();
            if (CliEquipHostIsLivePlayer(m_Host, CObject::CLASS_SHIP))
                NNVoiceEnqueue(ENGINE_DESTROYED_ID, false);
            break;
        }
        case EQUIP_ACTIVATING:
            SetActiveSounds(false);
            break;
        case EQUIP_DEACTIVATING:
            SetActiveSounds(true);
            break;
        case ARCH_GROUP_DESTROYED:
        {
            // param is the id of the collision group.
            unsigned short const subObjID =
                (unsigned short)reinterpret_cast<uintptr_t>(param);
            for (CliEngineNozzle& nozzle : m_Nozzles)
            {
                if (nozzle.SubObjID != subObjID)
                    continue;
                CliEngineKillParticle(nozzle.FlameFX);
                CliEngineKillParticle(nozzle.TrailFX);
            }
            RepositionSounds();
            break;
        }
        case ENGINE_CRUISE_STATE_CHANGED:
            SetCruiseState(*static_cast<CruiseState const*>(param));
            break;
        default:
            break;
        }
        CClientEquip::Notify(code, param);
    }

    // Retail: 0x00527d10
    CCliEngineEquipFX::~CCliEngineEquipFX()
    {
        for (CliEngineNozzle& nozzle : m_Nozzles)
        {
            CliEngineKillParticle(nozzle.FlameFX);
            CliEngineKillParticle(nozzle.TrailFX);
        }
        ReleaseSoundEmitters();
        if (m_CruiseDisruptEffect != nullptr)
            m_CruiseDisruptEffect->Release();
    }

    float const ENGINE_FX_FULL = 1.0f;
    float const ENGINE_RUMBLE_MIN_SPEED = 0.001f;

    // Below cruise at most MAX_ENGINE_FX_THROTTLE. While the cruise engine charges it rises to 1.
    float ExhaustIntensity(CEEngine const* engine, float throttle)
    {
        float const maxFX = EngineEquipConsts::g_MaxEngineFXThrottle;
        if (!engine->IsCruiseEngaged())
            return throttle * maxFX;

        float const elapsed = engine->GetCruiseChargeTimeElapsed();
        if (!(elapsed > 0.0f))
            return throttle * maxFX;

        float const charge = engine->EngineArch()->CruiseChargeTime;
        if (!(charge > 0.0f))
            return throttle;

        return throttle * maxFX + elapsed / charge * (ENGINE_FX_FULL - maxFX);
    }

    // Retail: 0x00528020
    bool CCliEngineEquipFX::Update(float dt)
    {
        if (m_Equip == nullptr)
            return CClientEquip::Update(dt);

        CShip const* ship = nullptr;
        if (m_Host != nullptr && m_Host->GetObject() != nullptr &&
            IsObjectClass(m_Host->GetObject(), CObject::CLASS_SHIP))
        {
            ship = static_cast<CShip const*>(m_Host->GetObject());
        }
        CEEngine const* const engine = static_cast<CEEngine const*>(m_Equip);

        float target = 0.0f;
        if (m_Equip->IsActive())
            target = engine->IsCruiseEngaged() ? ENGINE_FX_FULL : ship->GetThrottle();

        // Changes by at most MAX_DELTA_FX_THROTTLE per second.
        float const diff = (target - m_FXThrottle) * dt;
        float const step = dt * EngineEquipConsts::g_MaxDeltaFXThrottle;
        float newThrottle = target;
        if (step <= std::fabs(diff))
            newThrottle = diff > 0.0f ? m_FXThrottle + step : m_FXThrottle - step;

        if (newThrottle == m_FXThrottle)
            m_ThrottleSteadyTime += dt;
        else
            m_ThrottleSteadyTime = 0.0f;

        float const intensity = ExhaustIntensity(engine, newThrottle);

        float const particleIntensity = (intensity > 0.0f) ? intensity : 0.0f;
        for (CliEngineNozzle const& nozzle : m_Nozzles)
        {
            if (nozzle.FlameFX != nullptr)
                nozzle.FlameFX->SetIntensity(particleIntensity);
            if (nozzle.TrailFX != nullptr)
                nozzle.TrailFX->SetIntensity(particleIntensity);
        }

        UpdateSound(newThrottle, dt);
        m_FXThrottle = newThrottle;
        return CClientEquip::Update(dt);
    }

    void CCliEngineEquipFX::UpdateRumble(ISoundSource* rumble)
    {
        // Not in a trade lane.
        bool usingTradelane = false;
        m_Host->IsUsingTradelane(&usingTradelane);
        float const speed = Length(m_Host->GetVelocity());
        if (speed > ENGINE_RUMBLE_MIN_SPEED && !usingTradelane)
        {
            if (rumble->IsActive() == 0)
                rumble->Start(GetClientEquipSoundEmitterArch(rumble), 0);

            // [AUDIO] at 2: never above 1.
            float ratio = speed / m_RumbleReferenceSpeed;
            if (GetGameOption(GAME_OPT_AUDIO_GROUP) == 2 && !(ratio < ENGINE_FX_FULL))
                ratio = ENGINE_FX_FULL;

            Archetype::CCliEngineArchetype const* const ranges = static_cast<Archetype::CCliEngineArchetype const*>(
                (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr);
            int const pitchSpan = ranges->GetRumblePitchRange()[1] - ranges->GetRumblePitchRange()[0];
            rumble->SetPitch((float)pitchSpan * ratio + (float)ranges->GetRumblePitchRange()[0]);
            int const attenSpan = ranges->GetRumbleAttenRange()[1] - ranges->GetRumbleAttenRange()[0];
            rumble->SetAttenuation((float)attenSpan * ratio +
                                   (float)ranges->GetRumbleAttenRange()[0]);
        }
        else if (rumble->IsActive() != 0)
        {
            rumble->Stop();
        }
    }

    // The pitch follows the throttle.
    void CCliEngineEquipFX::UpdateCharacterLoop(ISoundSource* loop, float throttle, float dt)
    {
        if (loop->IsActive() == 0)
            loop->Start(GetClientEquipSoundEmitterArch(loop), 0);
        if (loop->IsActive() != 0)
        {
            Archetype::CCliEngineArchetype const* const ranges = static_cast<Archetype::CCliEngineArchetype const*>(
                (m_Equip != nullptr) ? m_Equip->EquipArch()->Companion : nullptr);
            int const pitchSpan =
                ranges->GetCharacterPitchRange()[1] - ranges->GetCharacterPitchRange()[0];
            loop->SetPitch((float)pitchSpan * throttle +
                           (float)ranges->GetCharacterPitchRange()[0]);
        }

        // The loop is louder while the throttle changes and gets quieter once it is steady.
        if (m_ThrottleSteadyTime < EngineEquipConsts::g_ThrottleSteadyTime)
        {
            m_AttenMod += dt * EngineEquipConsts::g_DeltaThrottleAttenModChanging;
            m_AttenMod = std::min<float>(m_AttenMod, 0.0f);
        }
        else
        {
            m_AttenMod += dt * EngineEquipConsts::g_DeltaThrottleAttenModSteady;
            m_AttenMod =
                std::max<float>(m_AttenMod, -EngineEquipConsts::g_ThrottleAttenModRange);
        }
        loop->SetAttenuation(m_AttenMod);
    }

    // Retail: 0x00528240
    void CCliEngineEquipFX::UpdateSound(float throttle, float dt)
    {
        if (!m_Equip->IsActive())
            return;
        CEEngine const* const engine = static_cast<CEEngine const*>(m_Equip);
        ISoundSource* const rumble = m_SoundEmitters[ENGINE_SOUND_RUMBLE];
        ISoundSource* const characterLoop = m_SoundEmitters[ENGINE_SOUND_CHARACTER_LOOP];
        ISoundSource* const cruiseLoop = m_SoundEmitters[ENGINE_SOUND_CRUISE_LOOP];

        if (!engine->IsCruiseEngaged())
        {
            if (rumble != nullptr)
                UpdateRumble(rumble);
            if (characterLoop != nullptr)
                UpdateCharacterLoop(characterLoop, throttle, dt);
            return;
        }

        // After CRUISE_STEADY_TIME the cruise loop gets quieter down to CRUISE_ATTEN_MOD_RANGE.
        if (cruiseLoop != nullptr && cruiseLoop->IsActive() != 0)
        {
            m_CruiseTime += dt;
            float atten = 0.0f;
            if (m_CruiseTime > EngineEquipConsts::g_CruiseSteadyTime)
            {
                atten = std::max<float>((m_CruiseTime - EngineEquipConsts::g_CruiseSteadyTime) *
                                            EngineEquipConsts::g_DeltaCruiseAttenModSteady,
                                        -EngineEquipConsts::g_CruiseAttenModRange);
            }
            cruiseLoop->SetAttenuation(atten);
            return;
        }
        m_CruiseTime = 0.0f;
    }

    // Retail: 0x00516bb0
    CCliTradeLaneEquipFX::~CCliTradeLaneEquipFX()
    {
        Archetype::CliTradeLaneReleaseEffectRef(m_Equip->EquipArch()->Companion);
    }

    void EquippedObjScanFuseIgnitions(CClientGameobj* host)
    {
        // Lights the fuses whose hit point limit is reached, and loads the archetypes of all fuses.
        CObject* const obj = host->GetEqObject();
        Archetype::CEqObjArchetype const* const eqArch =
            static_cast<Archetype::CEqObjArchetype const*>(obj->GetArchetype());
        for (Archetype::GroupFuse const& node : eqArch->Fuses)
        {
            if (static_cast<CSimple*>(obj)->GetHitPts() <= node.HitPointThreshold)
            {
                static_cast<CClientEquippedObj*>(host)->LightFuse(0, &node.Fuse, SUBOBJ_ID_ROOT,
                                                               node.StartOffset, FUSE_KEEP_LIFETIME);
            }
            CClientFuse* proto = ClientFuseDB::Find(node.Fuse.ID);
            if (proto != nullptr)
                proto->Load();
        }

        CEqObj* eq = static_cast<CEqObj*>(obj);
        ArchGrpTraverser trav;
        ArchGroup* group = eq->GetArchGroups().Traverse(trav);
        while (group != nullptr)
        {
            for (Archetype::GroupFuse const& node : group->FuseIgnitions())
            {
                if (group->GetHitPoints() <= node.HitPointThreshold)
                {
                    static_cast<CClientEquippedObj*>(host)->LightFuse(
                        0, &node.Fuse, group->GetID(), node.StartOffset, FUSE_KEEP_LIFETIME);
                }
                CClientFuse* proto = ClientFuseDB::Find(node.Fuse.ID);
                if (proto != nullptr)
                    proto->Load();
            }
            group = eq->GetArchGroups().Traverse(trav);
        }
    }

} // namespace

// Retail: 0x00533080
void CClientGameobj::ClearEquipFX()
{
    std::list<CClientEquip*>& wrappers = static_cast<CClientEquippedObj*>(this)->EquipFX;
    for (CClientEquip*& wrapper : wrappers)
    {
        delete wrapper;
        wrapper = nullptr;
    }
    wrappers.clear();
}

// Retail: 0x00533160
void CClientGameobj::CreateEquipFX(unsigned short equipID)
{
    CEqObj* eq = GetEqObject();
    if (eq == nullptr)
        return;
    CEquip* equip = eq->GetEquipManager().FindByID(equipID);
    if (equip == nullptr)
        return;
    unsigned const type = equip->GetType();
    CClientEquip* wrapper = nullptr;

    if (type == (unsigned)EQUIP_TYPE_LIGHT)
        wrapper = new CCliLightEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_GUN)
        wrapper = new CCliGunFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_ATTACHED_FX)
        wrapper = new CCliAttachedFXEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_ENGINE)
        wrapper = new CCliEngineEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_SHIELD_GEN)
        wrapper = new CCliShieldGenEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_THRUSTER)
        wrapper = new CCliThrusterEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_TRACTOR)
        wrapper = new CCliTractorEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_MINE_DROPPER)
        wrapper = new CCliMineDropperFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_CM_DROPPER)
        wrapper = new CCliCmDropperFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_SHIELD)
        wrapper = new CCliShieldEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_CLOAK)
        wrapper = new CCliCloakEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_REPAIR_DROID)
        wrapper = new CCliRepairDroidEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_INTERNAL_FX)
        wrapper = new CCliInternalFXEquipFX(equip, this);
    else if (type == (unsigned)EQUIP_TYPE_TRADE_LANE)
        wrapper = new CCliTradeLaneEquipFX(equip, this);
    else
    {
        return;
    }
    static_cast<CClientEquippedObj*>(this)->EquipFX.push_back(wrapper);
}

// Retail: 0x00533e10
void CClientGameobj::RebuildEquipFX()
{
    ClearEquipFX();
    CEqObj* eq = GetEqObject();
    EquipTraverser walk;
    CEquip* equip = eq->GetEquipManager().Traverse(walk);
    while (equip != nullptr)
    {
        CreateEquipFX(equip->GetID());
        equip = eq->GetEquipManager().Traverse(walk);
    }
    EquippedObjScanFuseIgnitions(this);
    EquippedObjResolveExplosion(this);
}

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

int CliTradeLaneEquipFXDisruptionCount(CClientEquip* wrapper)
{
    return static_cast<CCliTradeLaneEquipFX*>(wrapper)->GetDisruptionCount();
}

void CliTradeLaneEquipFXStepDisruptionCount(CClientEquip* wrapper, bool shieldOnline)
{
    if (shieldOnline)
        static_cast<CCliTradeLaneEquipFX*>(wrapper)->RemoveDisruption();
    else
        static_cast<CCliTradeLaneEquipFX*>(wrapper)->AddDisruption();
}

void CliTradeLaneEquipFXAttachLaneEffects(CClientEquip* wrapper)
{
    static_cast<CCliTradeLaneEquipFX*>(wrapper)->AttachLaneEffects();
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

// Retail: 0x00533100
CClientEquip* CClientGameobj::FindEquipFX(unsigned short equipID)
{
    // Only ships and solars have equipment.
    CEqObj* const eq = GetEqObject();
    if (eq == nullptr)
        return nullptr;
    CEquip const* const equip = eq->GetEquipManager().FindByID(equipID);
    for (CClientEquip* const wrapper : static_cast<CClientEquippedObj*>(this)->EquipFX)
    {
        if (wrapper->GetEquip() == equip)
            return wrapper;
    }
    return nullptr;
}

void CliTractorEquipFXDropLoot(CClientEquip* wrapper, unsigned lootID, int units)
{
    // The id can name other equipment.
    if (CETractor::Cast(wrapper->GetEquip()) == nullptr)
        return;
    static_cast<CCliTractorEquipFX*>(wrapper)->DropLoot(lootID, units);
}

void CliShieldEquipFXCollisionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                  CClientGameobj* other, void const* otherSubObjID)
{
    static_cast<CCliShieldEquipFX*>(wrapper)->OnCollisionHit(hitInfo, other, otherSubObjID);
}

void CliShieldEquipFXMunitionHit(CClientEquip* wrapper, ClientCollisionRecord const* hitInfo,
                                 CClientGameobj* munition)
{
    static_cast<CCliShieldEquipFX*>(wrapper)->OnMunitionHit(hitInfo, munition);
}
