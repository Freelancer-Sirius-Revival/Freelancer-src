// DllMain and component registration of the Shading module: the texture library, material
// library, material batcher, material animation and batched material services, and the sixteen
// material classes under their registered names.
//
// Retail: Shading.dll.

#include "Material.h"
#include "MaterialAnimation.h"
#include "MaterialBatcher.h"
#include "MaterialLibrary.h"
#include "ShadingInternal.h"
#include "TextureLibrary.h"
#include "DACOM/DacomComponentFactory.h"

// Helpers local to this file.
namespace
{
    template <class ComponentType, class InterfaceType>
    void RegisterService(const char* name)
    {
        using FactoryType = CComponentFactoryOf<ComponentType, InterfaceType>;
        RegisterComponentFactory<FactoryType>(name, DACOM_REGISTER_PRIORITY_HIGHER);
    }

    template <class MaterialType>
    void RegisterMaterial(const char* name)
    {
        RegisterService<CMaterialObject<MaterialType>, IMaterial>(name);
    }

    // Activate the global records between registrations.
    // Retail: 0x06ecf440
    void RegisterMaterialComponents()
    {
        RegisterService<CMaterialLibrary, IMaterialLibrary>("MaterialLibrary");
        RegisterService<CMaterialBatcher, IMaterialBatcher2>("MaterialBatcher");
        RegisterService<CMaterialAnimation, IMatAnimLibrary>("MaterialAnimation");
        RegisterService<CBatchedMaterial, IMaterial>("BatchedMaterial");
        RegisterMaterial<CSinglePassMaterial>("DcDtEcOcOt");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtEcOcOtTwo");
        RegisterMaterial<CSinglePassMaterial>("DcDtEc");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtEcTwo");
        RegisterMaterial<CDcDtEtMaterial>("DcDtEt");
        RegisterMaterial<CSinglePassMaterial>("DcDt");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtTwo");
        RegisterMaterial<CSinglePassMaterial>("DcDtOcOt");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtOcOtTwo");
        RegisterMaterial<CEcEtMaterial>("EcEt");
        RegisterMaterial<CEcEtTwoMaterial>("EcEtTwo");
        ActivateMaterialGlobalRecord(MATERIAL_RECORD_EMISSIVE_TEXTURES);
        ActivateMaterialGlobalRecord(MATERIAL_RECORD_ATMOSPHERE);

        RegisterMaterial<CAtmosphereMaterial>("AtmosphereMaterial");
        RegisterMaterial<CNebulaMaterial>("Nebula");
        RegisterMaterial<CNebulaTwoMaterial>("NebulaTwo");
        RegisterMaterial<CNullMaterial>("NullMaterial");
        RegisterMaterial<CFLightMapMaterial>("LightMap");
        ActivateMaterialGlobalRecord(3);

        RegisterMaterial<CDetailMapMaterial>("DetailMapMaterial");
        RegisterMaterial<CDetailMap2PassMaterial>("DetailMap2Dm1Msk2PassMaterial");
        RegisterMaterial<CMasked2DetailMapMaterial>("Masked2DetailMapMaterial");
        RegisterMaterial<CIllumDetailMapMaterial>("IllumDetailMapMaterial");
        ActivateMaterialGlobalRecord(MATERIAL_RECORD_DETAIL_TEXTURES);
        RegisterMaterial<CBtDetailMapMaterial>("BtDetailMapMaterial");
        RegisterMaterial<CBtDetailMapTwoMaterial>("BtDetailMapTwoMaterial");
    }
} // namespace

void RegisterShadingComponents()
{
    RegisterService<CTextureLibrary, ITextureLibrary2>("TextureLibrary");
    RegisterMaterialComponents();
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterShadingComponents();
    }
    return TRUE;
}
