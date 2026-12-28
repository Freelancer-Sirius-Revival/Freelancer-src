// CEcEtMaterial: an emissive texture that is added to the picture behind it. CEcEtTwoMaterial also
// draws the back faces.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

// Constants local to this file.
namespace
{
    // In the order of EcEtParam.
    const ShadingPropertyRecord EC_ET_PARAMETERS[] = {
        ColorParameter("Ec", "Emissive Color", 1.0f, 1.0f, MATERIAL_PARAM_FLAG_REPORT_LOAD_FAILURE),
        TextureNameParameter("Et_name", "Emissive Texture Name"),
        WrapModeParameter("Et_flags", "Emissive Texture Wrap Mode"),
        AddressUParameter("Et_flags", "Emissive Texture U Address Mode"),
        AddressVParameter("Et_flags", "Emissive Texture V Address Mode"),
    };
} // namespace

// Retail: 0x06eb8a40
Genresult DACOM_API CEcEtMaterial::Bind(MaterialSubmitContext const* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_ADD);
    return GR_OK;
}

const char* __thiscall CEcEtMaterial::ClassName() { return "EcEt"; }

// Retail: 0x06eb8770
unsigned long __thiscall CEcEtMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(EC_ET_PARAMETERS, outBase);
}

// Retail: 0x06eb89e0
MaterialParamTarget __thiscall CEcEtMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case EC_ET_EMISSIVE:
        return &m_Material.Emissive;
    case EC_ET_EMISSIVE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case EC_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case EC_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    default:
        return {};
    }
}

// Retail: 0x06eb8d90
Genresult DACOM_API CEcEtTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                             unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                             unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Retail: 0x06ebdfa0
Genresult DACOM_API CEcEtTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = MATERIAL_RENDER_NO_LISTING_REUSE | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

const char* __thiscall CEcEtTwoMaterial::ClassName() { return "EcEtTwo"; }
