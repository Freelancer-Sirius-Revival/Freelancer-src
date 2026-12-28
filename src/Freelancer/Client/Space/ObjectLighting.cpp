// The lights of the objects in space.
//
// Retail: freelancer.exe, Client\space\Gamecam.cpp and Gameobj.cpp.

#include "ObjectLighting.h"

#include "Common/DecompExtended.h"
#include "Common/Graphics/EngineLight.h"
#include "Common/Graphics/GameLight.h"
#include "Common/Graphics/LightGrid.h"
#include "Common/Object.h"
#include "Core/GameOptions.h"
#include "Core/PerfOptions.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/Environment/NebulaEffect.h"
#include "Space/Environment/StarSys.h"
#include "Space/Objects/ClientObjDB.h"

#include "Common/Graphics/OpenGL.h"
#include "Decomp/EngineSettings.h"
#include "Render/IRenderPipeline.h"
#include "X86Math/X86Math.h"

#include <algorithm>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // Below this value of EffectPerfOneMinus() dynamic lights do not light objects.
    constexpr double FULL_EFFECT_PERF = 0.999;

    constexpr int MAX_SORTED_LIGHTS = 0x100;

    // The graphics device can lower the limit (DeviceLightLimit).
    constexpr int MAX_OBJECT_LIGHTS = 10;
    constexpr int USUAL_DEVICE_LIGHTS = 8;

    // [Lighting] object_light_count
    int s_ObjectLightCount = MAX_OBJECT_LIGHTS;

    const DecompExtended::Key LIGHTING_KEYS[] = {
        DecompExtended::Int("Lighting", "object_light_count", &s_ObjectLightCount,
                          MAX_OBJECT_LIGHTS, DecompExtended::SIDE_CLIENT, "lights",
                          "Maximum lights per object, at most what the graphics device supports "
                          "(8 on most). The client takes nearby system and effect lights by "
                          "range, longest first, so the light of shots and explosions is dropped "
                          "first. Original: 4.")
            .Range(1.0, MAX_OBJECT_LIGHTS),
    };

    DecompExtended::Registration s_LightingKeysRegistration(LIGHTING_KEYS);

    int DeviceLightLimit()
    {
        static int s_Limit = 0;
        if (s_Limit != 0)
            return s_Limit;
        HMODULE const rp9 = GetModuleHandleA("RP9.dll");
        decltype(&Rp9GetMaxActiveLights) const query =
            rp9 != nullptr ? reinterpret_cast<decltype(&Rp9GetMaxActiveLights)>(
                                 GetProcAddress(rp9, "Rp9GetMaxActiveLights"))
                           : nullptr;
        if (query == nullptr)
        {
            s_Limit = USUAL_DEVICE_LIGHTS;
            return s_Limit;
        }
        unsigned long const deviceLights = query();
        if (deviceLights == 0)
            return USUAL_DEVICE_LIGHTS;
        s_Limit = (int)std::min<unsigned long>(deviceLights, MAX_OBJECT_LIGHTS);
        return s_Limit;
    }

    // Descending by range, each light once. With MAX_SORTED_LIGHTS in the list the light with the
    // shortest range drops out.
    void InsertLightByRange(LightGridPayload** sorted, int& sortedCount, LightGridPayload* pay)
    {
        for (int j = 0; j < sortedCount; ++j)
        {
            if (sorted[j]->Light == pay->Light)
                return;
        }

        int lo = 0;
        int hi = sortedCount;
        while (lo < hi)
        {
            int const mid = (lo + hi) / 2;
            if (pay->Range < sorted[mid]->Range)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (sortedCount < MAX_SORTED_LIGHTS)
            ++sortedCount;
        LightGridPayload* carry = pay;
        for (int k = hi; k < sortedCount; ++k)
        {
            LightGridPayload* const next = sorted[k];
            sorted[k] = carry;
            carry = next;
        }
    }
} // namespace

// Retail: 0x004f70c0
double EffectPerfOneMinus()
{
    return 1.0 - GetPerfGenericEffectPerf();
}

// The lights with the longest range first. With more than maxSlots lights in reach, lights
// that a later test removes still use up slots.
// Retail: 0x00537f40
int CollectNearbyLights(CEngineLight** outSlots, int maxSlots, float const* pos3, float radius,
                        bool includeDynamicLights)
{
    LightGridNode* nodes[LIGHT_GRID_MAX_NODES];
    int const nodeCount = LightGridFindNodes((int)pos3[0], (int)pos3[2], (int)radius, nodes);

    LightGridPayload* sorted[MAX_SORTED_LIGHTS];
    int sortedCount = 0;
    for (int i = 0; i < nodeCount; ++i)
    {
        for (LightGridPayload* pay = nodes[i]->Payload; pay != nullptr; pay = pay->Next)
            InsertLightByRange(sorted, sortedCount, pay);
    }

    // The distance is measured in the xz plane.
    int filterCount = 0;
    for (int i = 0; i < sortedCount; ++i)
    {
        if (filterCount >= maxSlots)
            break;
        LightGridPayload* const pay = sorted[i];
        if (!includeDynamicLights && (pay->Light->GetFlags() & LIGHT_FLAG_DYNAMIC) != 0)
            continue;
        float const dx = pos3[0] - pay->Ix;
        float const dz = pos3[2] - pay->Iz;
        float const reach = pay->Range + radius;
        if (reach * reach > dx * dx + dz * dz)
        {
            outSlots[filterCount] = pay->Light;
            ++filterCount;
        }
    }

    int outCount = 0;
    for (int i = 0; i < filterCount; ++i)
    {
        CEngineLight* const light = outSlots[i];
        if (light->AffectsPoint(pos3, radius))
        {
            outSlots[outCount] = light;
            ++outCount;
        }
    }
    return outCount;
}

// fogFactor is the part of the nebula's ambient colour.
// Retail: 0x005554d0
void StarSysApplyObjectLighting(Vector const* pos, float radius, ICamera* camera,
                                CNebulaEffect* nebula, float fogFactor,
                                bool includeDynamicLights)
{
    Win3DDisable(WIN3D_FOG);

    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        CEngineLight::ClearRegisteredList();
        unsigned char white[3] = {0xff, 0xff, 0xff};
        EngineLightSetAmbientRGBBytes(white);
        return;
    }

    unsigned char ambient[3];
    StarSysGetAmbientColor(ambient);
    if (nebula != nullptr)
    {
        unsigned char const* const src = nebula->GetAmbientBytes();
        if (src != nullptr)
        {
            // Not clamped: only the low byte is kept.
            for (int c = 0; c < 3; ++c)
            {
                int const system = (int)ambient[c];
                int const diff = (int)src[c] - system;
                ambient[c] = (unsigned char)(int)(diff * fogFactor + system + 0.5f);
            }
        }

        // FogFactor returns the fog end for a position.
        float const fogEnd = nebula->FogFactor(pos);
        float const fogStart = nebula->GetFogStart();
        ColorRGB fogColor;
        float const* const fogRGB = nebula->CopyFogRGB(&fogColor.r);
        FogApplyColorAndRange(fogRGB, fogStart, fogEnd);
    }

    EngineLightSetAmbientRGBBytes(ambient);

    CEngineLight* lightSlots[MAX_OBJECT_LIGHTS] = {};
    int const lightLimit = std::min<int>(s_ObjectLightCount, DeviceLightLimit());
    int const count = CollectNearbyLights(lightSlots, lightLimit, &pos->x, radius,
                                          includeDynamicLights);
    EngineLightApplyList(lightSlots, (unsigned)count, camera, &pos->x);
}

// Lights the object by its physical radius, but around its position and not the centre of the
// radius. Planets, suns and jump holes get no dynamic lights.
// Retail: 0x00539b40
void CClientGameobj::UpdateDrawLighting(CSpaceCamera* camera)
{
    Vector center;
    float const radius = GetPhysicalRadiusAndCenter(center);

    unsigned type;
    GetType(type);
    bool includeDynamicLights =
        (type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_JUMP_HOLE)) == 0;
    if (EffectPerfOneMinus() < FULL_EFFECT_PERF)
        includeDynamicLights = false;

    Vector const& pos = GetPosition();
    StarSysApplyObjectLighting(&pos, radius, camera, m_CurrentNebula, m_NebulaFogFactor,
                               includeDynamicLights);
}
