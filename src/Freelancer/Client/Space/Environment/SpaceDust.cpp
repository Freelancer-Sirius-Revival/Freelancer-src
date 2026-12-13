// Space dust: the particle effects that follow the camera, their static init, per-frame update
// and zone switching.
//
// The state is declared in SpaceDust.h.
//
// Retail: freelancer.exe, Client\Space\SpaceDust.cpp.

#include "SpaceDust.h"

#include "Space/Effects/EffectTypeBucket.h"
#include "Core/GameOptions.h"
#include "Space/Effects/ParticleEffect.h"
#include "Core/PerfOptions.h"
#include "Common/Graphics/OpenGL.h"
#include "Common/Graphics/VisEffectArch.h"

#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/DecompExtended.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "X86Math/X86Math.h"

// Helpers local to this file.
namespace
{
    char const SPACE_DUST_CPP_PATH[] = "E:\\FL\\Scratch\\Source\\Client\\Space\\SpaceDust.cpp";

    // Retail constants.
    float const DUST_DETAIL_THRESHOLD = 0.75f;
    float const DUST_INTENSITY_PER_PARTICLE = 0.002f;
    float const ONE_F = 1.0f;
    double const FADE_CUTOFF = 1e-5;
    double const ONE_D = 1.0;
    double const SYSTEM_DUST_INTENSITY_SCALE = 0.002;
    int const DEFAULT_ZONE_DUST_PARTICLES = 50;
    unsigned const PROP_DUST_ZONE_MASK = Universe::ZONE_PROP_SPACEDUST;

    // The dust frame sits this far along the camera's Z axis.
    int const SPACE_DUST_OFFSET_Z = -60;

    CacheString MakeClearedCacheString()
    {
        CacheString result;
        result.Clear();
        return result;
    }

    // Both names start cleared.
    CacheString s_SystemDust = MakeClearedCacheString();
    CacheString s_ZoneDust = MakeClearedCacheString();

    CI3DMathEngine* s_SpaceDustMath = nullptr; // ComposeDustXform's lazily acquired engine

    int s_SystemDustAtFullDetail = 0;         // s_SystemDustFullDetail after [Dust]
    int s_SystemDustAtZeroDetail = 0;         // s_SystemDustZeroDetail after [Dust]
    // The system dust amounts SpaceDustSetSystemDust sets, at full and at zero dust detail.
    int s_SystemDustFullDetail = 80;
    int s_SystemDustZeroDetail = 30;
    int s_ZoneDustParticles = 0;
    int s_FadingDustParticles = 0;
    CParticleEffect* s_SystemDustEffect = nullptr;
    CParticleEffect* s_ZoneDustEffect = nullptr;
    CParticleEffect* s_FadingDustEffect = nullptr; // the previous zone's, fading out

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

    // out = camXform * offset through the file's own lazily acquired 3DMathEngine.
    // Retail: 0x0054c320
    void ComposeDustXform(Transform const* camXform, Transform* out, Transform const* offset)
    {
        Transform local;
        MathEngineCached(s_SpaceDustMath)->MulTransform(local, *camXform, *offset);
        *out = local;
    }

    // Inlined twice in SpaceDustUpdate: allocate, then start it on the archetype named name,
    // or log an error.
    void CreateDustEffect(CParticleEffect** slot, char const* name)
    {
        *slot = ParticleEffectCreate();
        unsigned const nicknameID = CreateID(name);
        EffectArch* const arch = FindEffectArch(&nicknameID);
        if (arch != nullptr)
        {
            (*slot)->Start(arch);
        }
        else
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: no archetype found for effect named \"%s\" in space dust",
                  SPACE_DUST_CPP_PATH, 0x49, name);
        }
    }

    // Inlined three times in SpaceDustUpdate: place the effect on the dust frame, set its
    // intensity, mark it live and link it into its type list.
    void PlaceDustEffect(CParticleEffect* effect, Transform const& dustXform, float intensity)
    {
        effect->LocalXform = dustXform;
        effect->SetIntensity(intensity);
        effect->EffectFlags |= EFFECT_FLAG_LIVE;
        effect->LinkToTypeList();
    }
} // namespace

// Remember the system defaults and clear zone counts. The first update starts the effect.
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
    // The same release sequence as ReleaseDustEffect, inlined.
    ReleaseDustEffect(&s_FadingDustEffect);
    ReleaseDustEffect(&s_ZoneDustEffect);
    s_ZoneDust.Clear();
    s_ZoneDustParticles = 0;
    s_FadingDustParticles = 0;
    ReleaseDustEffect(&s_SystemDustEffect);
    s_SystemDust.Clear();
    s_SystemDustAtFullDetail = 0;
}

// Sample dust ahead of the camera. Zone immersion crossfades the previous and current effects.
// Retail: 0x0054beb0
void SpaceDustUpdate(Universe::ISystem const* system, ICamera* camera)
{

    // Background option off -- drop every dust effect (no early return).
    if (GetGameOption(GAME_OPT_BACKGROUND_GROUP) == 0 &&
        (s_SystemDustEffect != nullptr || s_ZoneDustEffect != nullptr ||
         s_FadingDustEffect != nullptr))
    {
        ReleaseDustEffect(&s_FadingDustEffect);
        ReleaseDustEffect(&s_ZoneDustEffect);
        s_ZoneDust.Clear();
        s_ZoneDustParticles = 0;
        s_FadingDustParticles = 0;
        ReleaseDustEffect(&s_SystemDustEffect);
    }

    Transform offset;
    Win3DIdentityRotation3X3(&offset.rotation);
    offset.translation = {0.0f, 0.0f, (float)SPACE_DUST_OFFSET_Z};
    Transform const camXform = camera->GetTransform();
    Transform dustXform;
    ComposeDustXform(&camXform, &dustXform, &offset);
    Vector const& dustPos = dustXform.translation;

    // The zone dust runs only when detail > 0.75 (not when unordered).
    if (GetPerfSpaceDustDetail() > DUST_DETAIL_THRESHOLD)
    {
        CacheString name;
        name.Clear();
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
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", SPACE_DUST_CPP_PATH, 0xa8,
                          "zone flagged as PROP_DUST_ZONE but has no dust");
                }
                if (particles == 0)
                    particles = DEFAULT_ZONE_DUST_PARTICLES;
                blend = zone->GetImmersion(dustPos);
            }
        }

        // A different zone dust name (pointer compare, as retail) moves the current zone effect
        // to the fading slot and starts the new one.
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

        // The fading effect dies once its level reaches 1e-5.
        s_ZoneDustParticles = particles;
        if (s_FadingDustEffect != nullptr)
        {
            double const fade =
                ((double)s_FadingDustParticles *
                 (double)DUST_INTENSITY_PER_PARTICLE) *
                ((double)ONE_F - (double)blend);
            // It stays when fade > 1e-5 or unordered.
            if (!(fade <= FADE_CUTOFF))
            {
                PlaceDustEffect(s_FadingDustEffect, dustXform, (float)fade);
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
            float const level = (float)(
                ((double)s_ZoneDustParticles *
                 (double)DUST_INTENSITY_PER_PARTICLE) *
                (double)blend);
            PlaceDustEffect(s_ZoneDustEffect, dustXform, level);
        }
    }
    else
    {
        ReleaseDustEffect(&s_FadingDustEffect);
        ReleaseDustEffect(&s_ZoneDustEffect);
        s_ZoneDust.Clear();
        s_ZoneDustParticles = 0;
        s_FadingDustParticles = 0;
    }

    // The system's own dust.
    if (s_SystemDustEffect != nullptr)
    {
        double const detail = (double)GetPerfSpaceDustDetail();
        float const level = (float)(
            ((ONE_D - detail) * (double)s_SystemDustAtZeroDetail +
             (double)s_SystemDustAtFullDetail * detail) *
            SYSTEM_DUST_INTENSITY_SCALE);
        PlaceDustEffect(s_SystemDustEffect, dustXform, level);
        return;
    }
    if (s_SystemDust.Value[0] != '\0')
        CreateDustEffect(&s_SystemDustEffect, s_SystemDust.Value);
}
