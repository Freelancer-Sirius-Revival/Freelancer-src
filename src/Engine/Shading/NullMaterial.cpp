// CNullMaterial: draws nothing.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"

// Retail: 0x06ebcf70
Genresult DACOM_API CNullMaterial::ApplyVerify(void const* /*context*/, float /*extra*/)
{
    return GR_OK;
}

// Retail: 0x06ec9560
Genresult DACOM_API CNullMaterial::Teardown(MaterialSubmitContext const* /*context*/)
{
    return GR_OK;
}

// Retail: 0x06ebcf80
Genresult DACOM_API CNullMaterial::Submit(MaterialSubmitContext* /*context*/, unsigned long /*primType*/, unsigned long /*start*/,
                                          unsigned long /*count*/, unsigned long /*ibStart*/, unsigned long /*indexSpan*/,
                                          unsigned long /*flags*/)
{
    return GR_OK;
}

// Retail: 0x06ebcf60
Genresult DACOM_API CNullMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 8;
    return GR_OK;
}

const char* __thiscall CNullMaterial::ClassName() { return "NullMaterial"; }

// Retail: 0x06eb3da0
unsigned long __thiscall CNullMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

// Retail: 0x06eb1a00
MaterialParamTarget __thiscall CNullMaterial::GetParameterAddress(unsigned long /*index*/)
{
    return {};
}
