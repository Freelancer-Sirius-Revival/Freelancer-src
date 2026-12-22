// The client nebula: ini loading of nebula and exclusion zones, zone shells, fog and ambient
// light, and the nebula draw. The cloud puffs and the lightning are in NebulaClouds.cpp.
//
// The class is declared in NebulaEffect.h.
//
// Retail: freelancer.exe, Client\Space\Nebula.cpp.

#include "NebulaEffect.h"
#include "NebulaEffectInternal.h"
#include "Decomp/BitCast.h"
#include "Common/ColorRGB.h"

#include "Space/Effects/CliLauncher.h"
#include "Common/Graphics/MeshHolder.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIColor.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Render/IMaterial.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "StarSys.h"
#include "TexturePanels.h"
#include "Common/Graphics/ShapeDB.h"
#include "Common/Graphics/OpenGL.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"
#include "Render/RenderPipeline.h"
#include "RendComp/RendComp.h"
#include "Shading/Shading.h"
#include "Render/Slots.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <math.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "Common/DecompExtended.h"

#include <windows.h>

// Constants local to this file.
namespace
{
    // The background and dynamic lightning re-arm the countdown at
    // (rand fraction * FLASH_REARM_SPAN - FLASH_REARM_BASE) * gap: 0.8 to 1.5 gaps before the
    // next flash.
    constexpr float FLASH_REARM_SPAN = 0.7f;
    constexpr float FLASH_REARM_BASE = 1.5f;

    // [Exterior] bit_radius_random_variation is capped below 1, so the smallest bit keeps a
    // positive radius.
    constexpr float MAX_BIT_RADIUS_VARIATION = 0.9999f;

    // Range of the nebula's dynamic lightning light.
    constexpr float NEBULA_LIGHT_RANGE = 500000.0f;

    // D3DRS_AMBIENT while the fog shell, the exterior bits and the clouds draw: full white.
    constexpr int AMBIENT_WHITE = (int)D3DCOLOR_XRGB(0xff, 0xff, 0xff);

    // The exclusion shell fades in from this immersion and is opaque at 1 (scale 1 / (1 - 0.2)).
    constexpr float SHELL_FADE_START_IMMERSION = 0.2f;
    constexpr float SHELL_FADE_SCALE = 1.25f;
    // zone_shell meshes are modelled at a radius of 1000; the shell is scaled to the zone radius.
    constexpr float ZONE_SHELL_MESH_SCALE = 0.001f;

    // ZoneExteriorFactor: a squared distance from the zone centre below this counts as inside.
    constexpr float ZONE_CENTRE_DISTANCE_SQUARED = 0.1f;

    // FogFactor: the squared exterior factor is not taken below this.
    constexpr float MIN_FOG_FACTOR_SQUARED = 0.0001f;
    // FogFarClamp: the draw distance reaches this far past the fog end and the exclusion zone.
    constexpr float FOG_FAR_MARGIN = 500.0f;

    // Below this nebula detail no exterior bits are made.
    constexpr double MIN_EXTERIOR_DETAIL = 0.05;
    // One exterior bit at each pole of the zone.
    constexpr int EXTERIOR_POLE_BIT_COUNT = 2;
    // An exterior bit is re-aimed when its axis tilts out of the view plane by more than this
    // (|dot| of the view direction and the axis).
    constexpr float EXTERIOR_BIT_REAIM_DOT = 0.25f;

    // Update: the exterior bits are re-aimed every second outside the zone; the exclusion
    // zones are re-sorted after a quarter second.
    constexpr float EXTERIOR_ORIENT_INTERVAL_SECONDS = 1.0f;
    constexpr float EXCLUSION_SORT_INTERVAL_SECONDS = 0.25f;
    // The active exclusion zone is dropped once the camera's immersion falls below this.
    constexpr float EXCLUSION_LEAVE_IMMERSION = 0.0001f;
    // Clouds update inside the zone and up to this far outside it.
    constexpr double CLOUDS_UPDATE_OUTSIDE_RANGE = 300.0;

    // The two fill sheets and their edges reach this far past the zone's extent.
    constexpr float FILL_SHEET_REACH_SCALE = 1.15f;
    // Sheet A fades in as 1 - |dot| of the view and its axis rises from 0.0001 to 0.005
    // (scale 1 / 0.0049); sheet B from 0.2 to 0.4 (scale 1 / 0.2).
    constexpr float SHEET_A_FADE_START = 0.0001f;
    constexpr float SHEET_A_FADE_SCALE = 204.08163f;
    constexpr float SHEET_B_FADE_START = 0.2f;
    constexpr float SHEET_B_FADE_SCALE = 5.0f;

    // DrawExteriorBits sorts the bits back to front after this long, and swaps a pair only when
    // their squared distances differ by more than EXTERIOR_SORT_MIN_GAP_SQUARED.
    constexpr float EXTERIOR_SORT_INTERVAL_SECONDS = 1.15f;
    constexpr float EXTERIOR_SORT_MIN_GAP_SQUARED = 10.0f;
    // D3DRS_ALPHAREF while the exterior bits draw.
    constexpr int EXTERIOR_BIT_ALPHA_REF = 4;
    // Outside the zone the bits facing away fade with the fog span: none below 7000, all from
    // 10000 (scale 1 / 3000).
    constexpr float EXTERIOR_EDGE_FADE_START = 7000.0f;
    constexpr float EXTERIOR_EDGE_FADE_END = 10000.0f;
    constexpr float EXTERIOR_EDGE_FADE_SCALE = 0.00033333333f;
    // A bit whose facing dot is below this takes the edge fade.
    constexpr float EXTERIOR_EDGE_DOT = 0.1f;
    // With back-bit culling a bit facing the camera by less than this fades out (scale 1 / 0.05).
    constexpr float EXTERIOR_BACK_FADE_DOT = 0.05f;
    constexpr float EXTERIOR_BACK_FADE_SCALE = 20.0f;
    // A bit fainter than this is not drawn.
    constexpr float EXTERIOR_MIN_ALPHA = 0.01f;
} // namespace

// The zone_shell mesh an [Exclusion Zones] section loads. The ExclusionZone material
// reads the tint and faded alpha from the instance data each time the shell is drawn.
struct NebulaZoneShell
{
    CMeshHolder Handle;
    MaterialInstanceColor UserData;
    float ShellScalar;
    float MaxAlpha;
    ColorRGB Tint;

    ~NebulaZoneShell();
};

// Helpers local to this file.
namespace
{
    // Detail defaults.
    float s_NebulaDetail = 1.0f;
    float s_NebulaDetailEase = 0.707f;
    float s_NebulaDetailMix = 0.35f;
    float s_NebulaDetailFog = 0.5f;

    // A zone shell without an exclusion_tint line starts untinted, white ([Fixes]
    // nebula_shell_untinted); off, black, which draws no shell.
    bool s_FixNebulaShellUntinted = false;

    const DecompExtended::Key NEBULA_FIX_KEYS[] = {
        DecompExtended::Bool("Fixes", "nebula_shell_untinted", &s_FixNebulaShellUntinted, false,
                             DecompExtended::SIDE_CLIENT,
                             "A nebula's exclusion zone shell without an exclusion_tint line "
                             "gets no colour in the original and is drawn black, so it does not "
                             "show. On, it is drawn untinted: inside the exclusion zones of five "
                             "Kusari nebulas (systems Ku02 and Ku04) whitish, mottled wisps "
                             "cover the view."),
    };

    DecompExtended::Registration s_NebulaFixKeysRegistration(NEBULA_FIX_KEYS);

    // The two-step find every reader inlines: lower_bound, then end unless !(Key < node key).
    NebulaZoneShellMap::iterator NebulaFindZoneShell(NebulaZoneShellMap& map, unsigned key)
    {
        NebulaZoneShellMap::iterator it = map.lower_bound(key);
        if (it == map.end() || key < it->first)
            return map.end();
        return it;
    }

} // namespace

// Releases the mesh instance and both material slots of the handle.
// Retail: 0x00506eb0
NebulaZoneShell::~NebulaZoneShell()
{
    Handle.Release();
}

// Helpers local to this file.
namespace
{
    // The TexturePanels instance list and its walks (TexturePanelsDrawAll /
    // TexturePanelsApplyDetailAll) live in TexturePanels.cpp.

    // A channel from 0 to 1 as a byte.
    int ColorByte(float channel)
    {
        return std::clamp((int)(channel * 255.0f), 0, 255);
    }

    // A random negative lightning timer: the seconds until the next flash.
    float RandomFlashWait(float gap)
    {
        return (RandomFraction() * FLASH_REARM_SPAN - FLASH_REARM_BASE) * gap;
    }

} // namespace

// Sets the fog colour and the linear fog range.
// Retail: 0x00422440
void FogApplyColorAndRange(float const* rgb3, float fogStart, float fogEnd)
{
    int const r = ColorByte(rgb3[0]);
    int const g = ColorByte(rgb3[1]);
    int const b = ColorByte(rgb3[2]);

    // Queries the W-fog device ability, preset to 0.
    unsigned long wFogAbility = 0;
    DALib::g_Pipeline->QueryDeviceAbility(Render::DEVICE_ABILITY_FOG_W, &wFogAbility);
    if (wFogAbility == 0)
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_LINEAR);
    }
    else
    {
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_LINEAR);
        DALib::g_Pipeline->SetRenderState(D3DRS_FOGVERTEXMODE, D3DFOG_NONE);
        DALib::g_Pipeline->SetRenderState(D3DRS_RANGEFOGENABLE, FALSE);
    }

    unsigned packed = (unsigned)r | OPAQUE_ALPHA_SEED;
    packed = (packed << 8) | (unsigned)g;
    packed = (packed << 8) | (unsigned)b;
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGCOLOR, (int)packed);

    DALib::g_Pipeline->SetRenderState(D3DRS_FOGSTART, BitCast<int>(fogStart));
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGEND, BitCast<int>(fogEnd));
    DALib::g_Pipeline->SetRenderState(D3DRS_FOGENABLE, TRUE);
}

// Helpers local to this file.
namespace
{
    void SetMaterialBatchBinOrder(unsigned long index, long key)
    {
        DALib::g_MaterialBatcher->SetBinOrder(index, key);
    }

} // namespace

// The ambient light m_DynamicLight: position, flicker timer, colour and enable.
// Called from CNebulaEffect::Update. No test of `this` or of the position pointer.
// Retail: 0x005097c0
void CNebulaEffect::AmbientTick(Vector const* camPos3)
{
    // m_DynamicLight is the one pointer tested.
    CGameLight* const gLight = m_DynamicLight;
    if (gLight == nullptr)
        return;
    CEngineLight* const light = gLight;
    if (m_DynLightningDuration <= 0.0f)
        return;

    light->SetPosition(camPos3);

    float const previous = m_DynLightningTimer;
    m_DynLightningTimer += m_FrameDelta;

    if (previous <= 0.0f)
    {
        if (m_DynLightningTimer <= 0.0f)
            return;
    }
    // Past the period the timer re-arms and the light turns to a random direction.
    else if (m_DynLightningTimer > m_DynLightningDuration)
    {
        m_DynLightningTimer = RandomFlashWait(m_DynLightningGap);

        Vector dir;
        dir.z = RandomFraction() * 2.0f - 1.0f;
        dir.y = RandomFraction() * 2.0f - 1.0f;
        dir.x = RandomFraction() * 2.0f - 1.0f;
        dir = Normalize(dir);
        light->SetDirection(&dir);
        // An enabled light is disabled.
        if ((light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
            GameLightVirtualDisable(gLight);
        return;
    }

    float intensity = m_DynAmbientIntensity;
    if (m_BackLightningFlash)
        intensity = intensity + m_DynIntensityIncrease;

    float const flicker = RandomFraction() * RandomFraction() * intensity;
    ColorRGB const color = CapAtOne(m_DynLightningColor * flicker);

    unsigned char rgba[4];
    rgba[0] = (unsigned char)ColorByte(color.r);
    rgba[1] = (unsigned char)ColorByte(color.g);
    rgba[2] = (unsigned char)ColorByte(color.b);
    rgba[3] = 0xff;
    light->SetColorBytes(rgba);
    // A light not yet enabled is enabled.
    if ((light->GetFlags() & LIGHT_FLAG_ENABLED) == 0)
        light->Enable();
}

// Load's [Exterior] section.
void CNebulaEffect::ParseExteriorSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("bit_radius"))
        {
            m_BitRadius = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color"))
        {
            m_ExteriorColor = ReadColor255(reader);
        }
        else if (reader.IsValue("shape"))
        {
            // At most eight shapes (m_ExteriorShapes); a miss is logged and stores null, the
            // count goes up either way. Rebuild makes no bits while a shape is null.
            if (m_ExteriorShapeCount < NEBULA_SHAPE_CAPACITY)
            {
                char const* const name = reader.GetValueString();
                TexShape* const shape = m_Shapes.Find(name);
                if (shape == nullptr)
                    g_Fdump(FDUMP_ERROR,
                            "%s(%d) : *** ERROR: %s: [Exterior] shape %s is in none of the "
                            "nebula's texture panels; the nebula has no exterior bits\n",
                            __FILE__, __LINE__,
                            reader.GetFileName(), name);
                m_ExteriorShapes[m_ExteriorShapeCount] =
                    shape;
                ++m_ExteriorShapeCount;
            }
        }
        else if (reader.IsValue("shape_weights"))
        {
            // One weight per shape read so far.
            for (int i = 0; i < m_ExteriorShapeCount; ++i)
                m_ExteriorShapeWeights[i] = reader.GetValueFloat(i);
        }
        else if (reader.IsValue("fill_shape"))
        {
            char const* const name = reader.GetValueString();
            m_FillShape = m_Shapes.Find(name);
        }
        else if (reader.IsValue("plane_slices"))
        {
            m_PlaneSlices = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("min_bits"))
        {
            m_MinBits = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("max_bits"))
        {
            m_MaxBits = (int)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("bit_radius_random_variation"))
        {
            float const variation =
                std::clamp((float)reader.GetValueFloat(0), 0.0f, MAX_BIT_RADIUS_VARIATION);
            m_BitRadiusMin = 1.0f - variation;
            m_BitRadiusMax = 1.0f + variation;
        }
        else if (reader.IsValue("equator_bias"))
        {
            m_EquatorBias = 1.0f - (float)reader.GetValueFloat(0);
        }
        else if (reader.IsValue("move_bit_percent"))
        {
            m_MoveBitPercent = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("opacity"))
        {
            float const v = reader.GetValueFloat(0);
            m_Opacity = v;
            m_BitAlpha = v;
        }
    }
}

// Load's [Fog] section.
void CNebulaEffect::ParseFogSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("distance"))
        {
            m_FogDistance = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("near"))
        {
            m_FogNear = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color"))
        {
            m_FogColor = CapAtOne(ReadColor255(reader));
        }
    }
}

// Load's [BackgroundLightning] section.
void CNebulaEffect::ParseBackgroundLightningSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
        {
            float const gap = reader.GetValueFloat(0);
            m_BackLightningGap = gap;
            m_BackLightningTimer = -gap;
        }
        else if (reader.IsValue("duration"))
        {
            m_BackLightningDuration = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("color"))
        {
            m_BackLightningColor = ReadColor255(reader);
        }
        else if (reader.IsValue("intensity"))
        {
            m_BackLightningIntensity = reader.GetValueFloat(0);
        }
    }
}

// Load's [DynamicLightning] section.
void CNebulaEffect::ParseDynamicLightningSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("gap"))
            m_DynLightningGap = reader.GetValueFloat(0);
        else if (reader.IsValue("duration"))
            m_DynLightningDuration = reader.GetValueFloat(0);
        else if (reader.IsValue("color"))
            m_DynLightningColor = ReadColor255(reader);
        else if (reader.IsValue("ambient_intensity"))
            m_DynAmbientIntensity = reader.GetValueFloat(0);
        else if (reader.IsValue("intensity_increase"))
            m_DynIntensityIncrease = reader.GetValueFloat(0);
    }
}

// Load's [NebulaLight] section.
void CNebulaEffect::ParseNebulaLightSection(INIReader& reader)
{
    while (reader.ReadValue())
    {
        if (reader.IsValue("ambient"))
        {
            m_HasAmbient = true;
            m_Ambient[0] = (unsigned char)(int)reader.GetValueFloat(0);
            m_Ambient[1] = (unsigned char)(int)reader.GetValueFloat(1);
            m_Ambient[2] = (unsigned char)(int)reader.GetValueFloat(2);
        }
        else if (reader.IsValue("sun_burnthrough_intensity"))
        {
            m_SunBurnthroughIntensity = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("sun_burnthrough_scaler"))
        {
            m_SunBurnthroughScaler = reader.GetValueFloat(0);
        }
    }
}

// Helpers local to this file.
namespace
{
    // The exclusion shell with the named mesh and its default values; null when the mesh does not
    // load.
    NebulaZoneShell* LoadZoneShell(char const* name)
    {
        NebulaZoneShell* const newShell = new NebulaZoneShell;
        newShell->UserData = {{1.0f, 1.0f, 1.0f, 1.0f}, 1.0f};
        newShell->ShellScalar = 1.0f;
        newShell->MaxAlpha = 1.0f;
        // The tint of a section with no exclusion_tint line: black, which draws no
        // shell; white with [Fixes] nebula_shell_untinted, which draws it untinted.
        const float defaultTint = s_FixNebulaShellUntinted ? 1.0f : 0.0f;
        newShell->Tint.r = defaultTint;
        newShell->Tint.g = defaultTint;
        newShell->Tint.b = defaultTint;

        if (!newShell->Handle.Load(name, nullptr))
        {
            delete newShell;
            return nullptr;
        }

        DALib::g_Engine->SetInstanceUserData(newShell->Handle.EngineInstance, &newShell->UserData);
        newShell->UserData.Ambient.r = 1.0f;
        newShell->UserData.Ambient.g = 1.0f;
        newShell->UserData.Ambient.b = 1.0f;
        return newShell;
    }
} // namespace

// Load's [Exclusion Zones] section. Two locals carry across the keys: the number of
// zones this section added gates every key but "exclusion", and the current zone_shell
// receives shell_scalar / max_alpha / exclusion_tint.
void CNebulaEffect::ParseExclusionZonesSection(INIReader& reader)
{
    // The manager is created once per nebula.
    if (m_ExclusionMgr == nullptr)
        m_ExclusionMgr = new Exclusion::CNebulaExclusionZoneMgr();

    int zonesAdded = 0;
    NebulaZoneShell* shell = nullptr;
    while (reader.ReadValue())
    {
        if (reader.IsValue("exclusion"))
        {
            // An unknown zone is an FDUMP and nothing else.
            char const* const nick = reader.GetValueString();
            Universe::IZone const* const z = Universe::GetZone(nick);
            if (z == nullptr)
            {
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: AsteroidField linked to missing Exclusion Zone (%s)",
                      __FILE__, __LINE__, nick);
                continue;
            }
            m_ExclusionMgr->push_back(z, m_Zone);
            ++zonesAdded;
        }
        else if (reader.IsValue("fog_far"))
        {
            if (zonesAdded == 0)
                continue;
            Exclusion::NebulaExclusionZone* const back = m_ExclusionMgr->back();
            back->FogFar = reader.GetValueFloat(0);
        }
        else if (reader.IsValue("zone_shell"))
        {
            // The current shell is dropped first, whatever follows.
            shell = nullptr;
            if (zonesAdded == 0)
                continue;
            Exclusion::NebulaExclusionZone* const back = m_ExclusionMgr->back();
            char const* const name = reader.GetValueString();
            back->SetZoneShellName(name);
            unsigned const key = CreateID(name);

            // A mesh this nebula already loaded is reused.
            NebulaZoneShellMap& shells = m_ZoneShells;
            NebulaZoneShellMap::iterator const found = NebulaFindZoneShell(shells, key);
            if (found != shells.end())
            {
                shell = found->second;
                continue;
            }

            // On a failed load there is no current shell.
            NebulaZoneShell* const newShell = LoadZoneShell(name);
            if (newShell == nullptr)
                continue;

            // Unique insert keyed by the zone's shell id (the same CreateID), result
            // discarded.
            shells.insert(NebulaZoneShellMap::value_type(back->ZoneShellName.ID, newShell));
            shell = newShell;
        }
        else if (reader.IsValue("shell_scalar"))
        {
            // Raised to 1.0 only on an ordered "less".
            if (zonesAdded == 0 || shell == nullptr)
                continue;
            shell->ShellScalar = reader.GetValueFloat(0);
            if (shell->ShellScalar < 1.0f)
                shell->ShellScalar = 1.0f;
        }
        else if (reader.IsValue("max_alpha"))
        {
            // Capped only when strictly greater.
            if (zonesAdded == 0 || shell == nullptr)
                continue;
            shell->MaxAlpha = reader.GetValueFloat(0);
            if (shell->MaxAlpha > 1.0f)
                shell->MaxAlpha = 1.0f;
        }
        else if (reader.IsValue("exclusion_tint"))
        {
            if (zonesAdded == 0 || shell == nullptr)
                continue;
            shell->Tint = CapAtOne(ReadColor255(reader));
        }
    }
}

void CNebulaEffect::CreateDynamicLight()
{
    // Only a strictly positive period builds the light. There is no else: m_DynamicLight
    // keeps whatever it held (null from the ctor, or the pointer the last Shutdown
    // released -- Shutdown never clears it).
    float const period = m_DynLightningDuration;
    if (!(period > 0.0f))
        return;

    void* mem = GameLightHeapAlloc(sizeof(CGameLight));
    CGameLight* light = nullptr;
    if (mem != nullptr)
        light = GameLightConstruct(static_cast<CGameLight*>(mem));
    m_DynamicLight = light;
    // Type 3 = directional.
    light->SetType(LIGHT_DIRECTIONAL, false);
    Vector zero = {0.0f, 0.0f, 0.0f};
    light->SetPosition(&zero);
    unsigned char white[3] = {0xff, 0xff, 0xff};
    light->SetColorBytes(white);
    light->SetRangeRaw(NEBULA_LIGHT_RANGE);
    // Success turns it straight off again when it is enabled (AmbientTick's flicker
    // enables it).
    if (!light->Enable())
    {
        light->Release();
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Could not create nebula light of range %d",
              __FILE__, __LINE__, (int)NEBULA_LIGHT_RANGE);
        m_DynamicLight = nullptr;
    }
    else if ((light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
    {
        GameLightVirtualDisable(light);
    }
}

// Replace any loaded nebula. Resolve texture shapes as their sections appear, then
// build the exterior and set up the dynamic lightning.
// Retail: 0x00504e60
void CNebulaEffect::Load(char const* filePath, char const* zoneName)
{
    if (m_FlagLoaded)
        Shutdown();
    m_ReachPending = true;

    // A missing zone is an FDUMP error and nothing else -- the zone's GetShape is called
    // regardless.
    m_Zone = const_cast<Universe::IZone*>(Universe::GetZone(zoneName));
    if (m_Zone == nullptr)
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Nebula linked to missing Zone (%s)",
              __FILE__, __LINE__, zoneName);
    (void)m_Zone->GetShape();

    m_BitAlpha = 0.75f;
    m_Opacity = 0.75f;
    m_ExteriorShapeCount = 0;
    for (int i = 0; i < NEBULA_SHAPE_CAPACITY; ++i)
        m_ExteriorShapeWeights[i] = 1.0f;
    m_FogDistance = 10000.0f;
    m_FogNear = 0.0f;
    m_ActiveExclusionZone = nullptr;
    m_ExclusionImmersion = 0.0f;
    m_HasExclusionShell = false;
    m_ActiveExclusionShell = nullptr;
    m_BackLightningTimer = -1.0f;
    m_PlaneSlices = 1;

    INIReader reader;
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, filePath, DALib::g_DataFileSystem);
    if (!reader.Open(fullPath, false))
    {
        // An error, then the rebuild and the light as usual.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unable to open nebula file %s",
              __FILE__, __LINE__, fullPath);
    }
    else
    {
        // A header nobody names is skipped.
        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Exterior"))
            {
                ParseExteriorSection(reader);
            }
            else if (reader.IsHeader("Clouds"))
            {
                NebulaClouds& clouds = m_Clouds.emplace_back();
                clouds.SetDetail(s_NebulaDetail);
                clouds.ParseINI(reader, &m_Shapes);
                clouds.SetOwner(m_Zone);
            }
            else if (reader.IsHeader("ObjectFog"))
            {
                // Recognised and skipped -- its keys are never read.
            }
            else if (reader.IsHeader("Fog"))
            {
                ParseFogSection(reader);
            }
            else if (reader.IsHeader("TexturePanels"))
            {
                // The shape files load with no base directory.
                while (reader.ReadValue())
                {
                    if (reader.IsValue("file"))
                        m_Shapes.Load(GetFullFilename(reader.GetValueString()), nullptr);
                }
            }
            else if (reader.IsHeader("Lightning"))
            {
                m_Lightning.LoadINI(reader);
                m_Lightning.Zone = m_Zone;
            }
            else if (reader.IsHeader("BackgroundLightning"))
            {
                ParseBackgroundLightningSection(reader);
            }
            else if (reader.IsHeader("DynamicLightning"))
            {
                ParseDynamicLightningSection(reader);
            }
            else if (reader.IsHeader("NebulaLight"))
            {
                ParseNebulaLightSection(reader);
            }
            else if (reader.IsHeader("Exclusion Zones"))
            {
                ParseExclusionZonesSection(reader);
            }
        }
    }

    Rebuild();

    CreateDynamicLight();

    m_FlagLoaded = true;
}

// Screen fog fade overlay, then the lightning (m_Lightning). No test of `this` or
// Camera.
// Retail: 0x00508b00
void CNebulaEffect::DrawFogOverlay(CSpaceCamera* camera)
{
    if (!m_FlagLoaded)
        return;
    ICamera* const cam = camera;

    float const* const fadePtr = &m_InsideFade;
    bool drawOverlay = true;
    // Only an ordered "less" clears m_FullOverlayDrawn.
    if (*fadePtr < 1.0f)
        m_FullOverlayDrawn = false;
    // Otherwise a set m_FullOverlayDrawn goes straight to the lightning.
    if (!(*fadePtr < 1.0f) && m_FullOverlayDrawn)
        drawOverlay = false;
    // <= 0 or unordered skips to the lightning.
    else if (!(*fadePtr > 0.0f))
        drawOverlay = false;

    if (drawOverlay)
    {
        if (*fadePtr >= 1.0f)
            m_FullOverlayDrawn = true;

        // Copied before the state calls.
        float const alpha = *fadePtr;
        Win3DSetOrtho2DForCamera(camera);
        Win3DDisable(WIN3D_LIGHTING_CAP);
        Win3DSetDepthWrite(false);
        Win3DDisable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_TEXTURE2D); // GL_TEXTURE_2D
        Win3DEnable(WIN3D_BLEND);
        Win3DDisable(WIN3D_CULL_FACE);
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
        Win3DBegin(WIN3D_QUADS);
        ColorRGB const* rgb = &m_FogColor;
        Win3DColor4f(rgb->r, rgb->g, rgb->b, alpha);
        int const* const vp = cam->GetViewport();
        Win3DVertex3f(0.0f, 0.0f, 0.0f);
        Win3DVertex3f((float)(vp[2] - vp[0]), 0.0f, 0.0f);
        Win3DVertex3f((float)(vp[2] - vp[0]), (float)(vp[3] - vp[1]),
                      0.0f);
        Win3DVertex3f(0.0f, (float)(vp[3] - vp[1]), 0.0f);
        Win3DEnd();
        Win3DSetDepthWrite(true);
        Win3DEnable(WIN3D_DEPTH_TEST);
        Win3DDisable(WIN3D_BLEND);
        Win3DEnable(WIN3D_CULL_FACE);
        Win3DApplyCameraPerspective(cam);
    }

    // m_InsideFade is re-read; only a value strictly above 0 draws the lightning.
    if (*fadePtr > 0.0f)
        m_Lightning.Draw(camera);
}

// Fog shell (fill sheets) under the g_MaterialBatcher / depth gate. No test of
// `this`, Camera, the g_MaterialBatcher or the Pipeline.
// Retail: 0x00508cf0
void CNebulaEffect::DrawFogShell(CSpaceCamera* camera)
{
    if (!m_FlagLoaded)
        return;
    // Only an ordered "less" goes on.
    float const fade = m_InsideFade;
    if (!(fade < 1.0f))
        return;

    SetMaterialBatchBinOrder(1, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, FALSE);
    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    CEngineLight::ClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, AMBIENT_WHITE);

    ICamera* const cam = camera;
    Transform const xform = cam->GetTransform();
    // The passed camera, not the active space camera.
    Win3DApplyCamera(cam);
    DrawFillSheets(xform.translation);

    SetMaterialBatchBinOrder(1, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, TRUE);
    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_DEPTH_TEST);
}

// Fog render states + CNebulaEffect::DrawExteriorBits under the g_MaterialBatcher / depth gate.
// No guard on a zero m_FogDistance (it divides straight through).
// Retail: 0x00508e00
void CNebulaEffect::DrawExteriorBitsPass(CSpaceCamera* camera)
{
    if (!m_FlagLoaded)
        return;
    float const t = std::max<float>((m_FogStart - m_FogNear) * 20.0f / m_FogDistance, 0.0f);
    float const fogEnd = (t + 1.0f) * m_FogDistance + m_FogStart;
    FogApplyColorAndRange(&m_FogColor.r, m_FogStart, fogEnd);

    SetMaterialBatchBinOrder(1, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, FALSE);
    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    CEngineLight::ClearRegisteredList();
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, AMBIENT_WHITE);

    DrawExteriorBits(camera);

    SetMaterialBatchBinOrder(1, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, TRUE);
    Win3DSetDepthWrite(true);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG); // GL_FOG
}

// Exclusion-shell mesh draw, only while Update found a shell for the current
// exclusion zone (m_HasExclusionShell / m_ActiveExclusionShell).
// Retail: 0x00508f20
void CNebulaEffect::DrawExclusionShell(CSpaceCamera* camera)
{
    if (!m_FlagLoaded)
        return;
    if (!m_HasExclusionShell)
        return;

    // Depth test and culling are left alone.
    SetMaterialBatchBinOrder(1, -1);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, FALSE);
    CEngineLight::ClearRegisteredList();
    int savedAmbient = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_AMBIENT, &savedAmbient);
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, AMBIENT_WHITE);
    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_FOG);

    float const alpha = std::clamp(
        (m_ExclusionImmersion - SHELL_FADE_START_IMMERSION) * SHELL_FADE_SCALE, 0.0f, 1.0f);

    NebulaZoneShell* const shell = m_ActiveExclusionShell;
    shell->UserData.Ambient.r = shell->Tint.r;
    shell->UserData.Ambient.g = shell->Tint.g;
    shell->UserData.Ambient.b = shell->Tint.b;
    shell->UserData.DiffuseAlpha = alpha * shell->MaxAlpha;

    Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
    Universe::IZone const& zone = *excl->ZonePtr;
    float const scale = zone.GetRadius() * shell->ShellScalar * ZONE_SHELL_MESH_SCALE;
    Transform scaleXf = {};
    scaleXf.rotation.e[0][0] = scale;
    scaleXf.rotation.e[1][1] = scale;
    scaleXf.rotation.e[2][2] = scale;

    Transform const& zoneXf = zone.GetTransform();
    Transform scaled = MultiplyTransforms(zoneXf, scaleXf);
    DALib::g_Engine->SetInstanceMatrix(shell->Handle.EngineInstance, &scaled);

    if (shell->Handle.EngineInstance != INVALID_INSTANCE_INDEX)
    {
        DALib::g_Renderer->RenderInstance(camera, shell->Handle.EngineInstance, 1.0f, DRAW_NO_CULL | DRAW_PICK_SWITCH, nullptr,
                              nullptr);
    }

    SetMaterialBatchBinOrder(1, 1);
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
    DALib::g_Pipeline->SetRenderState(D3DRS_LIGHTING, TRUE);
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, savedAmbient);
    Win3DSetDepthWrite(true);
}

// Exterior distance factor against m_Zone, not the active exclusion zone.
// Retail: 0x00509340
float CNebulaEffect::ZoneExteriorFactor(Vector const* camPos)
{
    Universe::IZone const& zone = *this->m_Zone;
    Vector const fromCentre = *camPos - zone.GetPos();
    float const radius = zone.GetRadius();
    float const distSq = Dot(fromCentre, fromCentre);
    if (distSq > radius * radius)
        return 0.0f;
    if (distSq < ZONE_CENTRE_DISTANCE_SQUARED)
        return 1.0f;

    // The distance to the zone's surface along that direction.
    float const edge = (float)zone.GetRadiusAlong(Normalize(fromCentre)) - sqrtf(distSq);
    if (edge < 0.0f)
        return 0.0f;
    if (edge > m_FogDistance)
        return 1.0f;
    return edge / m_FogDistance;
}

// Plain float getters, no test of `this`.
// Retail: 0x00509470
float CNebulaEffect::GetInsideFade()
{
    return m_InsideFade;
}

// Retail: 0x00504bf0
float CNebulaEffect::GetSunBurnthroughIntensity()
{
    return m_SunBurnthroughIntensity;
}

// Retail: 0x00504c00
float CNebulaEffect::GetSunBurnthroughScaler()
{
    return m_SunBurnthroughScaler;
}

// Copy the fog RGB (m_FogColor); no tests. Returns outRGB3, which the space scene's
// lighting pass uses.
// Retail: 0x00509480
float* CNebulaEffect::CopyFogRGB(float* outRGB3)
{
    ColorRGB const* src = &m_FogColor;
    outRGB3[0] = src->r;
    outRGB3[1] = src->g;
    outRGB3[2] = src->b;
    return outRGB3;
}

// Fog RGB with the background-lightning flicker (or a plain copy of m_FogColor
// when idle). No test of `this` or of the out pointer; every exit returns outRGB3.
// Retail: 0x005094b0
ColorRGB* CNebulaEffect::FillFogRGB(ColorRGB* outRGB3)
{
    *outRGB3 = m_FogColor;
    if (m_BackLightningDuration <= 0.0f)
        return outRGB3;

    float const previous = m_BackLightningTimer;
    m_BackLightningFlash = false;
    m_BackLightningTimer += m_FrameDelta;

    if (previous > 0.0f)
    {
        // Past the period the timer re-arms.
        m_BackLightningFlash = true;
        if (m_BackLightningTimer > m_BackLightningDuration)
            m_BackLightningTimer = RandomFlashWait(m_BackLightningGap);
    }
    else if (m_BackLightningTimer > 0.0f)
    {
        m_BackLightningFlash = true;
    }

    if (m_BackLightningFlash)
    {
        float const flicker = RandomFraction() * RandomFraction() * m_BackLightningIntensity;
        *outRGB3 = CapAtOne(m_FogColor + m_BackLightningColor * flicker);
    }
    return outRGB3;
}

// Retail: 0x00509660
float CNebulaEffect::GetFogStart()
{
    return m_FogStart;
}

// Fog far distance, blended by the immersion while an exclusion zone is active.
// Retail: 0x00509680
float CNebulaEffect::FogFactor(Vector const* camPos)
{
    float const farZ = m_FogEnd;
    Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
    if (excl != nullptr)
    {
        // Blended between farZ and m_FogNear + m_FogDistance by the immersion.
        float const inside = (float)excl->ZonePtr->GetImmersion(*camPos);
        return (1.0f - inside) * (m_FogNear + m_FogDistance) + inside * farZ;
    }

    float const factor = ZoneExteriorFactor(camPos);
    if (factor >= 1.0f)
        return farZ;
    return farZ / std::max<float>(factor * factor, MIN_FOG_FACTOR_SQUARED);
}

// Retail: 0x00509670
float CNebulaEffect::GetFogEnd()
{
    return m_FogEnd;
}

// Allow FOG_FAR_MARGIN units beyond the fog end and any active exclusion diameter, subject to the floor.
// Retail: 0x00509710
float CNebulaEffect::FogFarClamp(float)
{
    float const fogFar = std::max<float>(GetFogEnd() + FOG_FAR_MARGIN, m_FogFarMin);
    Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
    if (excl == nullptr)
        return fogFar;

    return std::max<float>(fogFar, excl->ZonePtr->GetRadius() * 2.0f + FOG_FAR_MARGIN);
}

// The [NebulaLight] ambient bytes (m_Ambient) when m_HasAmbient is
// set, else null; no test of `this`. Reader: the space scene's ambient lerp.
// Retail: 0x00509770
unsigned char const* CNebulaEffect::GetAmbientBytes()
{
    if (!m_HasAmbient)
        return nullptr;
    return m_Ambient;
}

// Shared with the JumpShipEffect colour getter (JumpShipEffectColor,
// SceneObjDraw.cpp). No test of `this`.
// Retail: 0x00504880
Universe::IZone* CNebulaEffect::GetZone()
{
    return m_Zone;
}

// No tests of `this`, the out pointer or the zone.
// Retail: 0x00509790
float CNebulaEffect::GetZoneCenterRadius(float* outPos3)
{
    Vector const& pos = m_Zone->GetPos();
    outPos3[0] = pos.x;
    outPos3[1] = pos.y;
    outPos3[2] = pos.z;
    return m_Zone->GetRadius();
}

NebulaEffectCompanion::NebulaEffectCompanion()
{
    EffectArchetype = nullptr;
    Sound = nullptr;
    Effect = nullptr;
    Light = nullptr;
}

NebulaEffectCompanion::~NebulaEffectCompanion()
{
    Clear();
}

// Retail: 0x00504970
CNebulaEffect::CNebulaEffect()
    : m_ActiveExclusionZone(nullptr), m_ExclusionImmersion(0), m_HasExclusionShell(false),
      m_ActiveExclusionShell(nullptr)
{
    // Bytes not stored below are deliberately left untouched.
    m_Lightning.Active = false;

    m_ExteriorShapeCount = 0;
    m_Zone = nullptr;
    m_FlagLoaded = false;
    m_HasAmbient = false;
    m_EquatorBias = 0.0f;
    m_InsideFade = 0.0f;
    m_MaxCloudsReach = 0.0f;
    m_FillShape = nullptr;
    m_ExclusionMgr = nullptr;

    // The (empty) zone_shell map is cleared here.
    m_ZoneShells.clear();

    m_BackLightningFlash = false;
    m_DynamicLight = nullptr;
    m_FrameDelta = 0.0f;

    m_MinBits = 4;
    m_MaxBits = 8;
    m_BitRadiusMin = 1.0f;
    m_BitRadiusMax = 1.0f;
    m_MoveBitPercent = 0.75f;
    m_CullBackBits = true;

    m_ExclusionSortTimer = 0.1f;
    m_ExteriorSortTimer = 10.0f;
    m_ExteriorOrientTimer = 0.2f;

    m_BackLightningGap = 10.0f;
    m_BackLightningDuration = 0.5f;
    m_BackLightningTimer = -1.0f;
    m_BackLightningColor.r = 0.25f;
    m_BackLightningColor.g = 0.25f;
    m_BackLightningColor.b = 0.25f;
    m_BackLightningIntensity = 1.0f;

    m_DynLightningGap = 3.0f;
    m_DynLightningDuration = 0.5f;
    m_DynLightningTimer = -1.0f;
    m_DynLightningColor.r = 1.0f;
    m_DynLightningColor.g = 1.0f;
    m_DynLightningColor.b = 1.0f;
    m_DynAmbientIntensity = 0.25f;
    m_DynIntensityIncrease = 0.75f;

    m_SunBurnthroughIntensity = 0.5f;
    m_SunBurnthroughScaler = 1.75f;
    m_FogFarMin = 5000.0f;
}

CNebulaEffect* NebulaCreate()
{
    CNebulaEffect* const nebula = new CNebulaEffect;
    nebula->Detail(s_NebulaDetail);
    return nebula;
}

// Retail: 0x00509b70
void NebulaDestroy(CNebulaEffect* nebula)
{
    // A non-null nebula is deleted.
    if (nebula == nullptr)
        return;
    delete nebula;
}

// Regenerate each cloud layer before replacing the exterior billboards.
// Retail: 0x00509ac0
void CNebulaEffect::Detail(float detail)
{
    // The global detail is not written here (the options callback NebulaApplyGlobalDetail
    // does that).
    for (NebulaClouds& clouds : m_Clouds)
        clouds.ApplyDetail(detail);
    Rebuild();
}

// Force a camera cut so nebula and planetary ring clouds respawn at the new detail.
// Retail: 0x00509b80
void NebulaApplyGlobalDetail(float detail)
{
    // PerfOptions Nebula callback.
    CSpaceApp::RaiseActiveCameraCut(); // before the store
    s_NebulaDetail = detail;
    for (CNebulaEffect* const nebula : StarSysNebulaList())
        nebula->Detail(detail);
    TexturePanelsApplyDetailAll(detail);
}

// Realign only those billboard axes that have tilted too far out of the view plane.
// Retail: 0x00507340
void CNebulaEffect::OrientExteriorBits(Vector const& camPos)
{
    Vector const fromZone = camPos - m_Zone->GetPos();

    for (NebulaExteriorBit& bit : m_ExteriorBits)
    {
        Vector const toCamera = Normalize(fromZone - bit.Offset);
        if (fabsf(Dot(toCamera, bit.Axis)) > EXTERIOR_BIT_REAIM_DOT)
            bit.Axis = Cross(Normalize(Cross(toCamera, bit.Axis)), toCamera);
    }
}

// Helpers local to this file.
namespace
{
    // The bits of one latitude ring: endCount at the first and last slice, rising in even steps
    // to midCount at the middle one.
    int SliceBitCount(int slice, int slices, int midCount, int endCount)
    {
        int count = midCount;
        if (slices > 1)
        {
            double const mid = (slices - 1) * 0.5;
            double const w = 1.0 - fabs(slice - mid) / mid;
            count = (int)floor((1.0 - w) * endCount + w * midCount + 0.5);
        }
        return count > 0 ? count : 0;
    }
} // namespace

void CNebulaEffect::PlaceBit(NebulaExteriorBit* bit, Vector const& point) const
{
    Vector const offset = m_Zone->GetSurfacePoint(point) - m_Zone->GetPos();
    float const length = Length(offset);
    bit->Offset = offset * ((length - m_MoveBitPercent * m_BitRadius) / length);
}

// A random radius times scale, the axis sin/cos of a random angle and 0, a weighted random shape.
void CNebulaEffect::RandomizeBit(NebulaExteriorBit* bit, float scale) const
{
    bit->Radius = (RandomFraction() * (m_BitRadiusMax - m_BitRadiusMin) + m_BitRadiusMin) * scale;
    float const angle = RandomFraction() * TWO_PI_FLOAT;
    bit->Axis = {sinf(angle), cosf(angle), 0.0f};
    // A pick past the last running sum (weights that are zero or no numbers) takes the last
    // shape.
    float const pick = RandomFraction();
    int const weightCount = m_ExteriorShapeCount;
    bit->Shape = m_ExteriorShapes[weightCount - 1];
    float running = 0.0f;
    for (int j = 0; j < weightCount; ++j)
    {
        running += m_ExteriorShapeWeights[j];
        if (pick < running)
        {
            bit->Shape = m_ExteriorShapes[j];
            break;
        }
    }
}

// Scatter exterior billboards in latitude rings with one extra billboard at each pole.
// Retail: 0x00506600
void CNebulaEffect::Rebuild()
{
    m_ExteriorBits.clear();

    if (s_NebulaDetail < MIN_EXTERIOR_DETAIL || m_Zone == nullptr)
        return;

    // Every bit is drawn with a shape of [Exterior]: a nebula with no shape (no nebula file or
    // no shape line), or with one that is in none of its texture panels, has no bits.
    if (m_ExteriorShapeCount == 0)
        return;
    for (int i = 0; i < m_ExteriorShapeCount; ++i)
    {
        if (m_ExteriorShapes[i] == nullptr)
            return;
    }

    Vector const zonePos = m_Zone->GetPos();

    float const missingDetail = 1.0f - s_NebulaDetail;
    float const ease = 1.0f - missingDetail * missingDetail;
    float const scale = (s_NebulaDetailEase * (1.0f - ease) + ease) * m_BitRadius;
    float const density = missingDetail * s_NebulaDetailMix + s_NebulaDetail;
    m_BitAlpha = ((1.0f - ease) * s_NebulaDetailFog + ease) * m_Opacity;

    // Per-slice bit counts: max_bits at the middle slice, min_bits at the ends.
    int const midCount = (int)((float)m_MaxBits * density + 0.5f);
    int const endCount = (int)((float)m_MinBits * density + 0.5f);

    int const planeSlices = this->m_PlaneSlices;
    if (planeSlices <= 0)
        return;

    NormalizeWeights(m_ExteriorShapeWeights, m_ExteriorShapeCount);

    int bitTotal = 0;
    for (int slice = 0; slice < planeSlices; ++slice)
        bitTotal += SliceBitCount(slice, planeSlices, midCount, endCount);
    m_ExteriorBits.resize((size_t)(bitTotal + EXTERIOR_POLE_BIT_COUNT));
    for (NebulaExteriorBit& newBit : m_ExteriorBits)
        RandomizeBit(&newBit, scale);

    // The latitude rings. The phase carries over between slices.
    NebulaExteriorBit* bit = m_ExteriorBits.data();
    float phase = 0.0f;
    for (int slice = 0; slice < planeSlices; ++slice)
    {
        int const sliceBits = SliceBitCount(slice, planeSlices, midCount, endCount);
        if (sliceBits == 0)
            continue;
        // The rings past the middle are turned by half a step.
        if (slice * 2 > planeSlices - 1)
            phase = PI_FLOAT / (float)sliceBits;

        // The ring's height on the unit sphere, and its radius.
        float const height =
            ((float)(slice + 1) / (float)(planeSlices + 1) * 2.0f - 1.0f) * m_EquatorBias;
        float const radius = sqrtf(1.0f - height * height);
        for (int bitIndex = 0; bitIndex < sliceBits; ++bitIndex)
        {
            float const angle = (float)bitIndex * TWO_PI_FLOAT / (float)sliceBits + phase;
            Vector const direction = {cosf(angle) * radius, height, sinf(angle) * radius};
            PlaceBit(bit, zonePos + direction);
            ++bit;
        }
    }

    // The two poles.
    PlaceBit(bit, {zonePos.x, zonePos.y + 1.0f, zonePos.z});
    ++bit;
    PlaceBit(bit, {zonePos.x, zonePos.y - 1.0f, zonePos.z});
}

// m_MaxCloudsReach = the largest clouds reach, handed to CNebulaExclusionZoneMgr::SetMaxDistance.
void CNebulaEffect::UpdateCloudsReach()
{
    m_MaxCloudsReach = 0.0f;
    for (NebulaClouds const& clouds : m_Clouds)
    {
        m_MaxCloudsReach = std::max<float>(
            m_MaxCloudsReach, clouds.GetMaxDistance() * 0.5f + clouds.GetPuffRadius());
    }
    if (m_ExclusionMgr != nullptr)
        m_ExclusionMgr->SetMaxDistance(m_MaxCloudsReach);
    m_ReachPending = false;
}

// m_InsideFade from the camera's depth into the zone; returns the depth, positive outside.
float CNebulaEffect::UpdateInsideFade(Vector const& camPos)
{
    // The distance to the zone's centre minus the surface distance along that direction.
    Vector const fromCentre = camPos - m_Zone->GetPos();
    float const depth =
        Length(fromCentre) - (float)m_Zone->GetRadiusAlong(Normalize(fromCentre));
    float const fogSpan = m_FogDistance + m_FogNear;
    if (depth > 0.0f)
        m_InsideFade = 0.0f;
    else if (-depth > fogSpan)
        m_InsideFade = 1.0f;
    else
        m_InsideFade = -depth / fogSpan;
    return depth;
}

// The exclusion zone the camera is in, its immersion and its shell.
void CNebulaEffect::UpdateActiveExclusionZone(Vector const& camPos)
{
    // m_ActiveExclusionZone is dropped when the camera's immersion falls below the limit (>= and
    // unordered keep it); m_ExclusionImmersion keeps that immersion.
    Exclusion::NebulaExclusionZone** const exclSlot = &m_ActiveExclusionZone;
    if (*exclSlot != nullptr)
    {
        float const immersion = (*exclSlot)->ZonePtr->GetImmersion(camPos);
        m_ExclusionImmersion = immersion;
        if (immersion < EXCLUSION_LEAVE_IMMERSION)
        {
            *exclSlot = nullptr;
            m_ExclusionImmersion = 0.0f;
            m_HasExclusionShell = false;
            m_ActiveExclusionShell = nullptr;
        }
    }

    // With none, ask the manager straight into m_ActiveExclusionZone / m_ExclusionImmersion
    // (its bool is ignored); a zone found there looks its shell up in m_ZoneShells.
    if (*exclSlot == nullptr && m_ExclusionMgr != nullptr)
    {
        m_ExclusionMgr->IsInExclusionZone(
            camPos, exclSlot, &m_ExclusionImmersion, true);
        if (*exclSlot != nullptr)
        {
            unsigned const key = (*exclSlot)->ZoneShellName.ID;
            NebulaZoneShellMap& shells = m_ZoneShells;
            NebulaZoneShellMap::iterator const found = NebulaFindZoneShell(shells, key);
            if (found != shells.end())
            {
                m_HasExclusionShell = true;
                m_ActiveExclusionShell = found->second;
            }
        }
    }
}

// Use the previous fade for orientation and sorting, then update fog and clouds at the new depth.
// Retail: 0x00506f20
void CNebulaEffect::Update(CSpaceCamera* camera, float dt)
{
    m_FrameDelta = dt;

    if (m_ReachPending)
        UpdateCloudsReach();

    ICamera* const cam = camera;
    const Vector* const camPosPtr = cam->GetPosition();
    Vector camPos = *camPosPtr;
    // The camera's cut flag (CSpaceCamera::Cut, raised by CSpaceApp::RaiseActiveCameraCut
    // when the view jumps).
    bool const cameraCut = camera->Cut;

    // Not yet fully inside (>= and unordered skip): re-orient the exterior bits when
    // m_ExteriorOrientTimer is above the interval or the camera cut, then restart that timer.
    if (m_InsideFade < 1.0)
    {
        if (m_ExteriorOrientTimer > EXTERIOR_ORIENT_INTERVAL_SECONDS || cameraCut)
        {
            OrientExteriorBits(camPos);
            m_ExteriorOrientTimer = 0.0f;
        }
    }

    // Partly inside: the exclusion manager is sorted around the camera on a camera cut, or
    // when m_ExclusionSortTimer is above the interval and m_ExteriorOrientTimer is not zero (only an
    // ordered equal skips).
    if (m_InsideFade > 0.0)
    {
        bool sort = cameraCut;
        if (!sort)
            sort = m_ExclusionSortTimer > EXCLUSION_SORT_INTERVAL_SECONDS &&
                   !(m_ExteriorOrientTimer == 0.0f);
        if (sort && m_ExclusionMgr != nullptr)
            m_ExclusionMgr->Sort(&camPos);
    }

    float const depth = UpdateInsideFade(camPos);

    if (m_InsideFade > 0.0)
    {
        m_FogEnd = m_FogDistance + m_FogNear;
        m_FogStart = m_FogNear;

        UpdateActiveExclusionZone(camPos);

        // Inside a zone whose fog_far is beyond the near value, the far distance blends toward
        // it by the immersion.
        Exclusion::NebulaExclusionZone* const excl = m_ActiveExclusionZone;
        if (excl != nullptr && m_ExclusionImmersion > 0.0f)
        {
            float const fogFar = excl->FogFar;
            if (fogFar > m_FogStart)
            {
                m_FogEnd =
                    (1.0f - m_ExclusionImmersion) * m_FogEnd + m_ExclusionImmersion * fogFar;
            }
        }
    }
    else
    {
        // Outside, the fog range follows the depth; an enabled ambient light is switched off.
        m_FogStart = depth + m_FogNear;
        m_FogEnd = m_FogStart + m_FogDistance;
        CGameLight* const light = m_DynamicLight;
        if (light != nullptr && (light->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
            GameLightVirtualDisable(light);
    }

    // Update clouds anywhere inside the zone and less than CLOUDS_UPDATE_OUTSIDE_RANGE outside it.
    if (depth < CLOUDS_UPDATE_OUTSIDE_RANGE)
    {
        for (NebulaClouds& clouds : m_Clouds)
            clouds.Update(camera, dt, m_InsideFade, m_ExclusionMgr);
    }

    // Fully inside (< and unordered skip).
    if (m_InsideFade >= 1.0f)
        AmbientTick(&camPos);

    m_ExteriorOrientTimer = dt + m_ExteriorOrientTimer;
    m_ExclusionSortTimer = dt + m_ExclusionSortTimer;
    m_ExteriorSortTimer = dt + m_ExteriorSortTimer;
}

// Helpers local to this file.
namespace
{
    // From the middle of a fog sheet to its edge: square to its axis and to the view, as long as
    // the zone reaches that way times FILL_SHEET_REACH_SCALE.
    Vector FillSheetEdge(Universe::IZone const& zone, Vector const& look, Vector const& axis)
    {
        Vector const direction = Normalize(Cross(look, axis));
        return direction * ((float)zone.GetRadiusAlong(direction) * FILL_SHEET_REACH_SCALE);
    }

    void DrawFillSheet(TexShape const& shape, Vector const& centre, Vector const& edge,
                       Vector const& along)
    {
        Vector const corners[4] = {centre + edge - along, centre + edge + along,
                                   centre - edge + along, centre - edge - along};
        Win3DTexCoord2f(shape.u0, shape.v0);
        Win3DVertex3f(corners[0].x, corners[0].y, corners[0].z);
        Win3DTexCoord2f(shape.u1, shape.v0);
        Win3DVertex3f(corners[1].x, corners[1].y, corners[1].z);
        Win3DTexCoord2f(shape.u1, shape.v1);
        Win3DVertex3f(corners[2].x, corners[2].y, corners[2].z);
        Win3DTexCoord2f(shape.u0, shape.v1);
        Win3DVertex3f(corners[3].x, corners[3].y, corners[3].z);
    }
} // namespace

// Fade the two crossing fog sheets according to the viewing direction.
// Retail: 0x005074e0
void CNebulaEffect::DrawFillSheets(Vector const& camPos)
{
    TexShape* const shape = m_FillShape;
    if (shape == nullptr)
        return;

    Universe::IZone* const zone = this->m_Zone;
    Vector const size = zone->GetSize();
    Vector const zonePos = zone->GetPos();
    Matrix const& orient = zone->GetOrientation();

    // Sheet A runs along the longer of the zone's x and z axes, sheet B along its y axis. The
    // shorter one is used only for sheet B's fade.
    bool const xIsLonger = size.x > size.z;
    Vector const longAxis = GetMatrixColumn(orient, xIsLonger ? 0 : 2);
    Vector const shortAxis = GetMatrixColumn(orient, xIsLonger ? 2 : 0);
    Vector const yAxis = GetMatrixColumn(orient, 1);
    Vector const look = Normalize(camPos - zonePos);

    // A sheet fades out when it is seen along its axis.
    float const fadeA = std::clamp(
        (1.0f - fabsf(Dot(longAxis, look)) - SHEET_A_FADE_START) * SHEET_A_FADE_SCALE, 0.0f, 1.0f);
    float fadeB = std::clamp(
        (1.0f - fabsf(Dot(yAxis, look)) - SHEET_B_FADE_START) * SHEET_B_FADE_SCALE, 0.0f, 1.0f);
    fadeB *= std::max<float>(
        (1.0f - fabsf(Dot(shortAxis, look)) - SHEET_B_FADE_START) * SHEET_B_FADE_SCALE, 0.0f);

    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DEnable(WIN3D_BLEND);
    Win3DBindTexture(shape->GetGPUHandle(0));
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    Win3DBegin(WIN3D_QUADS);

    if (fadeA > 0.0f)
    {
        Win3DColor4f(m_FogColor.r, m_FogColor.g, m_FogColor.b, fadeA);
        float const reach = (xIsLonger ? size.x : size.z) * FILL_SHEET_REACH_SCALE;
        DrawFillSheet(*shape, zonePos, FillSheetEdge(*zone, look, longAxis), longAxis * reach);
    }
    if (fadeB > 0.0f)
    {
        Win3DColor4f(m_FogColor.r, m_FogColor.g, m_FogColor.b, fadeB);
        DrawFillSheet(*shape, zonePos, FillSheetEdge(*zone, look, yAxis),
                      yAxis * (size.y * FILL_SHEET_REACH_SCALE));
    }

    // Lighting is left off.
    Win3DEnd();
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);
}

// Bubble sort by squared distance to the camera, farthest first. A pair swaps only when the later one
// is farther by more than the gap. The previous distance is cached only right after a swap -- the
// swapped-down record keeps its value; a pair left alone inside the gap keeps the flag as it was.
void CNebulaEffect::SortExteriorBits(Vector const& camPos, Vector const& zonePos)
{
    Vector const camFromZone = camPos - zonePos;
    int swapped = 0;
    do
    {
        swapped = 0;
        bool prevCached = false;
        float prevDistSq = 0.0f;
        for (size_t i = 1; i < m_ExteriorBits.size(); ++i)
        {
            NebulaExteriorBit* const prev = &m_ExteriorBits[i - 1];
            NebulaExteriorBit* const cur = &m_ExteriorBits[i];
            if (!prevCached)
            {
                Vector const toPrev = prev->Offset - camFromZone;
                prevDistSq = Dot(toPrev, toPrev);
            }
            Vector const toCur = cur->Offset - camFromZone;
            float const curDistSq = Dot(toCur, toCur);
            if (!(prevDistSq < curDistSq))
            {
                prevCached = false;
                continue;
            }
            if (curDistSq - prevDistSq <= EXTERIOR_SORT_MIN_GAP_SQUARED)
                continue;
            ++swapped;
            std::swap(*prev, *cur);
            prevCached = true;
        }
    } while (swapped > 0);
}

// Draw the exterior billboards back to front using the first shape's texture for the whole zone.
// Retail: 0x00507ed0
void CNebulaEffect::DrawExteriorBits(CSpaceCamera* camera)
{
    // The exterior bit billboards. Nothing once m_InsideFade is not below 1.0 (unordered also
    // exits).
    if (m_ExteriorBits.empty())
        return;
    if (!(m_InsideFade < 1.0))
        return;

    ICamera* const cam = camera;
    Transform const view = cam->GetTransform();
    Vector const camPos = view.translation;
    Vector const zonePos = m_Zone->GetPos();

    // Zone sphere in view space; a ClassifySphere result below 3 draws nothing.
    {
        Vector const center = InverseTransformPoint(view, zonePos);
        float const zoneRadius = m_Zone->GetRadius();
        if ((unsigned short)cam->ClassifySphere(&center, zoneRadius) < SPHERE_STRADDLING)
            return;
    }

    // m_ExteriorSortTimer is zeroed after the sort, including when there is only one bit.
    if (m_ExteriorSortTimer > EXTERIOR_SORT_INTERVAL_SECONDS)
    {
        SortExteriorBits(camPos, zonePos);
        m_ExteriorSortTimer = 0.0f;
    }

    Win3DDisable(WIN3D_LIGHTING_CAP);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DSetDepthWrite(false);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DEnable(WIN3D_BLEND);
    Win3DApplyCamera(cam);
    // The first shape (m_ExteriorShapes[0]) is bound for every bit.
    TexShape* const boundShape = m_ExteriorShapes[0];
    Win3DBindTexture(boundShape->GetGPUHandle(0));
    // Also picks the colour call per bit below.
    bool const hasAlpha = ShapeHasAlpha(*boundShape);
    if (hasAlpha)
        Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    else
        Win3DSetBlendFunc(WIN3D_BLEND_ONE, WIN3D_BLEND_ONE);

    int savedAlphaRef = 0;
    DALib::g_Pipeline->GetRenderState(D3DRS_ALPHAREF, &savedAlphaRef);
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, EXTERIOR_BIT_ALPHA_REF);

    // Base alpha m_BitAlpha, faded out over the second half of m_InsideFade.
    float const fade = m_InsideFade;
    float baseAlpha = m_BitAlpha;
    if (fade > 0.5f)
        baseAlpha *= 2.0f - 2.0f * fade;

    // Edge fade: an m_InsideFade above zero (or unordered) gives 0; only a non-positive one gets the
    // span ramp (0 below EXTERIOR_EDGE_FADE_START, 1 from EXTERIOR_EDGE_FADE_END, linear in
    // between).
    float edgeFade = 1.0f;
    if (!(fade <= 0.0f))
        edgeFade = 0.0f;
    else
    {
        float const span = m_FogStart - m_FogNear;
        if (span < EXTERIOR_EDGE_FADE_START)
            edgeFade = 0.0f;
        else if (span < EXTERIOR_EDGE_FADE_END)
            edgeFade = 1.0f - (EXTERIOR_EDGE_FADE_END - span) * EXTERIOR_EDGE_FADE_SCALE;
    }

    Win3DBegin(WIN3D_QUADS);

    Vector const toCam = Normalize(camPos - zonePos);

    for (NebulaExteriorBit const& bit : m_ExteriorBits)
    {
        float a = baseAlpha;

        Vector const center = zonePos + bit.Offset;
        Vector const fromCam = center - camPos;

        // A point on or behind the eye plane is skipped.
        float const depth = -InverseTransformPoint(view, center).z;
        if (depth <= 0.0f)
            continue;

        // Facing fade. Dot uses the bit's offset from the zone centre, not its axis.

        bool const cullBack = m_CullBackBits;
        if (cullBack || edgeFade < 1.0f)
        {
            float const dot = Dot(toCam, Normalize(bit.Offset));
            if (!cullBack)
            {
                if (dot < EXTERIOR_EDGE_DOT)
                    a = edgeFade * baseAlpha;
            }
            else
            {
                if (dot < 0.0f)
                    continue;
                if (dot < EXTERIOR_BACK_FADE_DOT)
                    a = dot * baseAlpha * EXTERIOR_BACK_FADE_SCALE;
            }
        }

        // Square to the view and as large as the bit's radius.
        Vector const side = Normalize(Cross(fromCam, bit.Axis)) * bit.Radius;
        Vector const up = Normalize(Cross(side, fromCam)) * bit.Radius;

        if (depth < bit.Radius)
            a *= depth / bit.Radius;
        if (a < EXTERIOR_MIN_ALPHA)
            continue;

        // The additive path premultiplies the colour.
        ColorRGB const color = hasAlpha ? m_ExteriorColor : m_ExteriorColor * a;
        if (hasAlpha)
            Win3DColor4f(color.r, color.g, color.b, a);
        else
            Win3DColor3f(color.r, color.g, color.b);

        TexShape const* const shape = bit.Shape;
        Vector const corners[4] = {center + side + up, center + side - up, center - side - up,
                                   center - side + up};
        Win3DTexCoord2f(shape->u0, shape->v0);
        Win3DVertex3f(corners[0].x, corners[0].y, corners[0].z);
        Win3DTexCoord2f(shape->u1, shape->v0);
        Win3DVertex3f(corners[1].x, corners[1].y, corners[1].z);
        Win3DTexCoord2f(shape->u1, shape->v1);
        Win3DVertex3f(corners[2].x, corners[2].y, corners[2].z);
        Win3DTexCoord2f(shape->u0, shape->v1);
        Win3DVertex3f(corners[3].x, corners[3].y, corners[3].z);
    }

    Win3DEnd();
    DALib::g_Pipeline->SetRenderState(D3DRS_ALPHAREF, savedAlphaRef);
    Win3DEnable(WIN3D_DEPTH_TEST);
    Win3DSetDepthWrite(true);
    Win3DDisable(WIN3D_BLEND);
    Win3DEnable(WIN3D_CULL_FACE);

    // The companion's effect, released by Shutdown.
    CEffectBase* const effect = m_Companion.Effect;
    if (effect != nullptr)
    {
        effect->SetIntensity(1.0f - m_InsideFade);
    }
}

// Free the cloud layers before their shared shapes.
// Retail: 0x00506cc0
void CNebulaEffect::Shutdown()
{
    if (!m_FlagLoaded)
        return;

    m_ExteriorShapeCount = 0;

    m_ExteriorBits.clear();

    m_Clouds.clear();

    if (m_ExclusionMgr != nullptr)
    {
        delete m_ExclusionMgr;
        m_ExclusionMgr = nullptr;
    }

    {
        for (std::pair<unsigned const, NebulaZoneShell*> const& entry : m_ZoneShells)
            delete entry.second;
        m_ZoneShells.clear();
    }

    m_Lightning.Disable();

    // The effect / sound / light companion m_Companion is stopped and released. Nothing in
    // this file ever fills it.
    CliEffectCompanionArmStop(&m_Companion);
    m_Companion.Clear();

    // m_DynamicLight is NOT cleared -- only a later Load with a positive period rewrites it.
    CGameLight* const ambient = m_DynamicLight;
    if (ambient != nullptr)
    {
        if ((ambient->GetFlags() & LIGHT_FLAG_ENABLED) != 0)
            GameLightVirtualDisable(ambient);
        m_DynamicLight->Release();
    }

    m_Shapes.Clear();
    m_Zone = nullptr;
    m_FlagLoaded = false;
}

// Retail: 0x00504cf0
CNebulaEffect::~CNebulaEffect()
{
    Shutdown();

    // Clouds, companion, zone-shell map and ShapeDB unwind in reverse member order.
}


// Draws the clouds list (m_Clouds) through NebulaClouds::DrawClouds.
// Retail: 0x005091a0
void CNebulaEffect::DrawCloudsPanels(CSpaceCamera* camera)
{
    if (!m_FlagLoaded)
        return;

    // Every registered light is turned off and depth writes stop.
    DALib::g_MaterialBatcher->SetBinOrder(1, -1);
    PipelineSetRenderState(DALib::g_Pipeline, D3DRS_LIGHTING, FALSE);
    CEngineLight::ClearRegisteredList();
    unsigned long savedAmbient = 0;
    PipelineGetRenderState(DALib::g_Pipeline, D3DRS_AMBIENT, &savedAmbient);
    PipelineSetRenderState(DALib::g_Pipeline, D3DRS_AMBIENT, (unsigned long)AMBIENT_WHITE);
    Win3DSetDepthWrite(false);

    FogApplyColorAndRange(&m_FogColor.r, m_FogStart, m_FogEnd);
    PipelineSetRenderState(DALib::g_Pipeline, D3DRS_CULLMODE, D3DCULL_NONE);

    for (NebulaClouds& clouds : m_Clouds)
        clouds.DrawClouds(camera, m_ExclusionMgr);

    // Depth writes resume and fog is disabled.
    DALib::g_MaterialBatcher->SetBinOrder(1, 1);
    PipelineSetRenderState(DALib::g_Pipeline, D3DRS_CULLMODE, D3DCULL_CW);
    PipelineSetRenderState(DALib::g_Pipeline, D3DRS_LIGHTING, TRUE);
    PipelineSetRenderState(DALib::g_Pipeline, D3DRS_AMBIENT, savedAmbient);
    Win3DSetDepthWrite(true);
    Win3DDisable(WIN3D_FOG);
}
