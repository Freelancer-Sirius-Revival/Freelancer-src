// The effect of a light equipment.
//
// Retail: freelancer.exe, Client\Space\EquippedObj.cpp and FlashLight.cpp.

#include "CliLightEquipFX.h"

#include "Common/CliArch.h"
#include "Common/DecompExtended.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Common/Graphics/ShapeDB.h"
#include "Core/GameOptions.h"
#include "EffectTypes.h"
#include "SoundManager/SoundManager.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Objects/GameObj.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>

// Constants and helpers local to this file.
namespace
{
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
} // namespace

// Retail: 0x004fd9d0
CCliEquipLight::CCliEquipLight(bool lightSource) : CEffectBase(EFT_FLASHLIGHT)
{
    CCliEquipLight* const self = this;
    self->m_LightSource = lightSource;
    self->m_EngineLight = nullptr;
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
