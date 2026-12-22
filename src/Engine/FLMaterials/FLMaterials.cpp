// DllMain and component registration of the flmaterials module (the material factories and the
// g_FLAppearance component), the visible geometry counters, and the FDUMP wrapper the materials
// use.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp.

#include "FLMaterialsInternal.h"
#include "DACOM/DacomComponentFactory.h"
#include "Decomp/TextOrEmpty.h"

#include <cstdio>
#include <cstring>
#include <new>

#pragma comment(lib, "dacom.lib")

unsigned long g_VisibleSubmissionCount = 0;
unsigned long g_VisibleIndexCount = 0;
unsigned long g_VisibleVertexCount = 0;

void FlmVisibleCounterReset()
{
    g_VisibleSubmissionCount = 0;
    g_VisibleIndexCount = 0;
    g_VisibleVertexCount = 0;
}

void FlmVisibleCounterCopy(VisibleGeometryCounts* out)
{
    out->Submissions = g_VisibleSubmissionCount;
    out->Indices = g_VisibleIndexCount;
    out->Vertices = g_VisibleVertexCount;
}

void FlmFdump(int flags, const char* file, int line, const char* kind, const char* message)
{
    (void)kind;
    if (g_Fdump != nullptr)
        FdumpAt(flags, file != nullptr ? file : __FILE__, line, TextOrEmpty(message));
}

// Helpers local to this file.
namespace
{
    template <class MaterialType>
    void RegisterMaterial(const char* name)
    {
        using FactoryType = CComponentFactoryOf<CFlmMaterialObject<MaterialType>, IMaterial>;
        RegisterComponentFactory<FactoryType>(name, DACOM_REGISTER_PRIORITY_HIGHER);
    }

    // Retail: 0x066fcf30
    void RegisterAll()
    {
        RegisterMaterial<CNomadMaterial>(NAME_NOMAD_MATERIAL);
        RegisterMaterial<CNomadMaterial>(NAME_NOMAD_NO_BENDY);
        RegisterMaterial<CHUDIconMaterial>(NAME_HUD_ICON_MATERIAL);
        RegisterMaterial<CHUDAnimMaterial>(NAME_HUD_ANIM_MATERIAL);
        RegisterMaterial<CColorizeMaterial>(NAME_COLORIZE_MATERIAL);
        RegisterMaterial<CCloakMaterial>(NAME_CLOAK_MATERIAL);
        RegisterMaterial<CWireMaterial>(NAME_WIRE_MATERIAL);
        RegisterMaterial<CWire2Material>(NAME_WIRE_MATERIAL2);
        RegisterMaterial<CExclusionZoneMaterial>(NAME_EXCLUSION_ZONE_MATERIAL);
        RegisterMaterial<CGlassMaterial>(NAME_GLASS_MATERIAL);
        RegisterMaterial<CGlassMaterial>(NAME_HIGH_GLASS_MATERIAL);
        RegisterMaterial<CGlassMaterial>(NAME_GF_GLASS_MATERIAL);
        RegisterMaterial<CEnvMapMaterial>(NAME_ENV_MAP_MATERIAL);
        RegisterMaterial<CBackdropMaterial>(NAME_BACKDROP_MATERIAL);
        RegisterMaterial<CBackdropMaterial>(NAME_STARSPHERE_MATERIAL);
        RegisterMaterial<CShadowMaterial>(NAME_SHADOW_MATERIAL);
        RegisterMaterial<CEngineGlowMaterial>(NAME_ENGINE_GLOW_MATERIAL);
        RegisterMaterial<CVisibleCounterMaterial>(NAME_VISIBLE_COUNTER_MATERIAL);
        RegisterMaterial<CPlanetWaterMaterial>(NAME_PLANET_WATER_MATERIAL);
        FlmRegisterAppearance();
    }
} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterAll();
    }
    return TRUE;
}
