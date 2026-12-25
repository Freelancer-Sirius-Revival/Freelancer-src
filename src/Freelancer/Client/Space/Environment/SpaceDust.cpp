// Space dust: particle effects that follow the camera.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp.

#include "SpaceDust.h"

#include "Space/Effects/EffectTypeBucket.h"
#include "Core/GameOptions.h"
#include "Space/Effects/ParticleEffect.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/OpenGL.h"
#include "Common/Graphics/EffectArch.h"

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

namespace
{
    float const DUST_DETAIL_THRESHOLD = 0.75f;
    float const DUST_INTENSITY_PER_PARTICLE = 0.002f;
    float const FADE_CUTOFF = 1e-5f;
    float const SYSTEM_DUST_INTENSITY_SCALE = 0.002f;
    int const DEFAULT_ZONE_DUST_PARTICLES = 50;
    unsigned const PROP_DUST_ZONE_MASK = Universe::ZONE_PROP_SPACEDUST;

    // The dust effect is this far ahead of the camera, in metres.
    int const SPACE_DUST_OFFSET_Z = -60;

    CacheString MakeClearedCacheString()
    {
        CacheString result;
        result.Clear();
        return result;
    }

    CacheString s_SystemDust = MakeClearedCacheString();
    CacheString s_ZoneDust = MakeClearedCacheString();

    int s_SystemDustAtFullDetail = 0;         // of the current system
    int s_SystemDustAtZeroDetail = 0;
    // Particles in the dust of a system.
    int s_SystemDustFullDetail = 80;
    int s_SystemDustZeroDetail = 30;
    int s_ZoneDustParticles = 0;
    int s_FadingDustParticles = 0;
    CParticleEffect* s_SystemDustEffect = nullptr;
    CParticleEffect* s_ZoneDustEffect = nullptr;
    CParticleEffect* s_FadingDustEffect = nullptr; // of the zone before

    const DecompExtended::Key SPACE_DUST_KEYS[] = {
        DecompExtended::Int("SpaceDust", "system_dust", &s_SystemDustFullDetail, 80,
                          DecompExtended::SIDE_CLIENT, "amount",
                          "Amount of a system's space dust at full dust detail; the dust "
                          "effect's intensity is the amount times 0.002 (500 is full "
                          "intensity), blended with system_dust_low_detail by the dust "
                          "detail.")
            .Range(0.0, 500.0),
        DecompExtended::Int("SpaceDust", "system_dust_low_detail", &s_SystemDustZeroDetail, 30,
                          DecompExtended::SIDE_CLIENT, "amount",
                          "Amount of a system's space dust at the lowest dust detail.")
            .Range(0.0, 500.0),
    };

    DecompExtended::Registration s_SpaceDustKeysRegistration(SPACE_DUST_KEYS);

    // Retail: 0x0054bdc0
    void ReleaseDustEffect(CParticleEffect** slot)
    {
        if (*slot != nullptr)
        {
            (*slot)->Kill();
            (*slot)->Release();
            *slot = nullptr;
        }
    }

    // Logs an error for an unknown effect.
    void CreateDustEffect(CParticleEffect** slot, char const* name)
    {
        *slot = new CParticleEffect(0);
        unsigned const nicknameID = CreateID(name);
        EffectArch const* const arch = FindEffectArch(&nicknameID);
        if (arch != nullptr)
        {
            (*slot)->Start(arch);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: no archetype found for effect named \"%s\" in space dust",
                  __FILE__, __LINE__, name);
        }
    }

    void PlaceDustEffect(CParticleEffect* effect, Transform const& dustXform, float intensity)
    {
        effect->LocalXform = dustXform;
        effect->SetIntensity(intensity);
        effect->EffectFlags |= EFFECT_FLAG_LIVE;
        effect->LinkToTypeList();
    }

    void DropZoneDust()
    {
        ReleaseDustEffect(&s_FadingDustEffect);
        ReleaseDustEffect(&s_ZoneDustEffect);
        s_ZoneDust.Clear();
        s_ZoneDustParticles = 0;
        s_FadingDustParticles = 0;
    }

    // The smallest dust zone counts. Its dust gets denser with the immersion, while the dust of the
    // zone before fades out.
    void UpdateZoneDust(Universe::ISystem const* system, Transform const& dustXform)
    {
        Vector const& dustPos = dustXform.translation;
        CacheString name;
        name.Clear();
        int particles = 0;
        float blend = 1.0f;
        if (system != nullptr)
        {
            Universe::IZone const* const zone = system->GetSmallestZoneWithPropertiesAt(&dustPos, PROP_DUST_ZONE_MASK);
            if (zone != nullptr)
            {
                if (!zone->GetSpacedust(name.Value, particles))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", __FILE__, __LINE__,
                          "zone flagged as PROP_DUST_ZONE but has no dust");
                }
                if (particles == 0)
                    particles = DEFAULT_ZONE_DUST_PARTICLES;
                blend = (float)zone->GetImmersion(dustPos);
            }
        }

        // Cached strings with the same text have the same address.
        if (name.Value != s_ZoneDust.Value)
        {
            s_ZoneDust.Value = name.Value;
            if (s_FadingDustEffect != nullptr)
            {
                s_FadingDustEffect->Kill();
                s_FadingDustEffect->Release();
            }
            s_FadingDustEffect = s_ZoneDustEffect;
            s_FadingDustParticles = s_ZoneDustParticles;
            s_ZoneDustEffect = nullptr;
            if (name.Value[0] != '\0')
                CreateDustEffect(&s_ZoneDustEffect, name.Value);
        }

        // Until it is invisible.
        s_ZoneDustParticles = particles;
        if (s_FadingDustEffect != nullptr)
        {
            float const fade =
                (float)s_FadingDustParticles * DUST_INTENSITY_PER_PARTICLE * (1.0f - blend);
            if (fade > FADE_CUTOFF)
            {
                PlaceDustEffect(s_FadingDustEffect, dustXform, fade);
            }
            else
            {
                s_FadingDustEffect->Kill();
                s_FadingDustEffect->Release();
                s_FadingDustEffect = nullptr;
            }
        }

        if (s_ZoneDustEffect != nullptr)
        {
            PlaceDustEffect(s_ZoneDustEffect, dustXform,
                            (float)s_ZoneDustParticles * DUST_INTENSITY_PER_PARTICLE * blend);
        }
    }
} // namespace

// The first update creates the effect.
// Retail: 0x0054bde0
void SpaceDustSetSystemDust(CacheString const* dust)
{
    s_SystemDust.Value = dust->Value;
    s_SystemDustAtFullDetail = s_SystemDustFullDetail;
    s_SystemDustAtZeroDetail = s_SystemDustZeroDetail;
    s_ZoneDust.Clear();
    s_ZoneDustParticles = 0;
    s_FadingDustParticles = 0;
}

// Retail: 0x0054be20
void SpaceDustShutdown()
{
    DropZoneDust();
    ReleaseDustEffect(&s_SystemDustEffect);
    s_SystemDust.Clear();
}

// Taken at a point ahead of the camera.
// Retail: 0x0054beb0
void SpaceDustUpdate(Universe::ISystem const* system, ICamera const* camera)
{
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) == 0 &&
        (s_SystemDustEffect != nullptr || s_ZoneDustEffect != nullptr ||
         s_FadingDustEffect != nullptr))
    {
        DropZoneDust();
        ReleaseDustEffect(&s_SystemDustEffect);
    }

    Transform offset;
    Win3DIdentityRotation3X3(&offset.rotation);
    offset.translation = {0.0f, 0.0f, (float)SPACE_DUST_OFFSET_Z};
    Transform const camXform = camera->GetTransform();
    Transform const dustXform = MultiplyTransforms(camXform, offset);

    // Only at a high detail.
    if (GetPerfSpaceDustDetail() > DUST_DETAIL_THRESHOLD)
    {
        UpdateZoneDust(system, dustXform);
    }
    else
    {
        DropZoneDust();
    }

    if (s_SystemDustEffect != nullptr)
    {
        float const detail = GetPerfSpaceDustDetail();
        float const particles = (1.0f - detail) * (float)s_SystemDustAtZeroDetail +
                                detail * (float)s_SystemDustAtFullDetail;
        PlaceDustEffect(s_SystemDustEffect, dustXform, particles * SYSTEM_DUST_INTENSITY_SCALE);
        return;
    }
    if (s_SystemDust.Value[0] != '\0')
        CreateDustEffect(&s_SystemDustEffect, s_SystemDust.Value);
}
