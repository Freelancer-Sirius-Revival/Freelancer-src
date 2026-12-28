// CFLightMapMaterial: an unlit texture that darkens the picture behind it.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

// The light map is multiplied with the picture behind it.
// Retail: 0x06eba720
Genresult DACOM_API CFLightMapMaterial::Bind(MaterialSubmitContext const* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    PipelineApplyRsTable(m_Pipeline, RS_NO_VERTEX_COLOR);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_ONLY);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_UNLIT_MULTIPLY);
    return GR_OK;
}

// Retail: 0x06eba860
Genresult DACOM_API CFLightMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                              unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                              unsigned long flags)
{
    const SavedRenderState depthFunc(m_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return GR_OK;
}

// Retail: 0x06eba700
Genresult DACOM_API CFLightMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = MATERIAL_RENDER_LISTING_REUSE | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

const char* __thiscall CFLightMapMaterial::ClassName() { return "LightMap"; }

// Retail: 0x06eba540
unsigned long __thiscall CFLightMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(TEXTURE_PARAMETERS, outBase);
}

// Retail: 0x06ebc5a0
MaterialParamTarget __thiscall CFLightMapMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case NEBULA_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case NEBULA_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case NEBULA_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case NEBULA_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    default: return {};
    }
}
