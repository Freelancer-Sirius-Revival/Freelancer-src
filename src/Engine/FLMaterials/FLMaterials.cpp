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

void FlmVisibleCounterCopy(unsigned long* out3)
{
    out3[0] = g_VisibleSubmissionCount;
    out3[1] = g_VisibleIndexCount;
    out3[2] = g_VisibleVertexCount;
}

void FlmFdump(int flags, const char* file, int line, const char* kind, const char* message)
{
    (void)kind;
    if (g_Fdump != nullptr)
        FdumpAt(flags, file != nullptr ? file : "FLMaterials.cpp", line, TextOrEmpty(message));
}

// Types and helpers local to this file.
namespace
{
    // The part every flmaterials component factory shares. QueryInterface, AddRef and Release
    // are one body for all 16 factory classes; each class adds only its CreateInstance.
    using CComponentFactory = CDacomComponentFactory;

    // The fifteen material factory classes, one per material class. Each CreateInstance is this
    // body with its class's material object.
    template <class MaterialType>
    class CMaterialFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            // Checks size and name, constructs the object, sets up aggregation, then runs
            // InitializeFromDescriptor.
            if (desc->Size != sizeof(AggregatedComponentDesc))
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            if (std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* agg = static_cast<AggregatedComponentDesc*>(desc);

            CFlmMaterialObject<MaterialType>* object = new (std::nothrow) CFlmMaterialObject<MaterialType>();
            if (object == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            object->ConfigureAggregation(agg);
            const Genresult result = object->InitializeFromDescriptor(agg);
            if (result != GR_OK)
            {
                if (agg->InnerOut != nullptr)
                    *agg->InnerOut = nullptr;
                delete object;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterial*>(object);
            return result;
        }
    };

    // The factory of the "FLAppearance" component.
    class CAppearanceFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        // desc and instance are used with no null test.
        // Retail: 0x066fd830
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != sizeof(EngineComponentDesc))
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            if (std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            EngineComponentDesc* agg = static_cast<EngineComponentDesc*>(desc);
            return FlmCreateAppearanceInstance(agg, instance);
        }
    };

    // Each of retail's nineteen material registration functions is this body with its own
    // factory class and name.
    template <class MaterialType>
    bool RegisterMaterial(const char* name)
    {
        CMaterialFactory<MaterialType>* factory = new (std::nothrow) CMaterialFactory<MaterialType>(name);
        if (factory == nullptr)
            return false;
        ICOManager* manager = DACOM_Acquire();
        // Opaque priority token: keep const removal explicit.
        manager->RegisterComponent(factory, factory->Name, const_cast<void*>(REGISTER_PRIORITY));
        factory->Release();
        return true;
    }

    // Acquires the manager for the appearance factory before the material registrations.
    // Retail: 0x066fcf30
    void RegisterAll()
    {
        ICOManager* appearanceManager = DACOM_Acquire();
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

        if (appearanceManager == nullptr)
            return;

        CAppearanceFactory* appearance = new (std::nothrow) CAppearanceFactory(NAME_FL_APPEARANCE);
        if (appearance != nullptr)
        {
            // Opaque priority token: keep const removal explicit.
            appearanceManager->RegisterComponent(appearance, NAME_FL_APPEARANCE,
                                                 const_cast<void*>(REGISTER_PRIORITY));
            appearance->Release();
        }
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
