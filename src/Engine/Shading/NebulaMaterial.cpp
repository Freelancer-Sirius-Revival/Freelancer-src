// CNebulaMaterial: an unlit texture that is added to the picture behind it. CNebulaTwoMaterial also
// draws the back faces.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

const ShadingPropertyRecord TEXTURE_PARAMETERS[TEXTURE_PARAMETER_COUNT] = {
    TextureNameParameter("Dt_name", "Texture Name"),
    WrapModeParameter("Dt_flags", "Texture Wrap Mode"),
    AddressUParameter("Dt_flags", "Texture U Address Mode"),
    AddressVParameter("Dt_flags", "Texture V Address Mode"),
};

// Retail: 0x06ebc600
Genresult DACOM_API CNebulaMaterial::Bind(const MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    PipelineApplyRsTable(m_Pipeline, RS_UNLIT_ADD_ALPHA);
    return GR_OK;
}

// Retail: 0x06eba700
Genresult DACOM_API CNebulaMaterial::GetRenderFlags(unsigned long* out)
{
    *out = MATERIAL_RENDER_LISTING_REUSE | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

const char* __thiscall CNebulaMaterial::ClassName() { return "Nebula"; }

// Retail: 0x06ebc3f0
unsigned long __thiscall CNebulaMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(TEXTURE_PARAMETERS, outBase);
}

// Retail: 0x06ebc5a0
MaterialParamTarget __thiscall CNebulaMaterial::GetParameterAddress(unsigned long index)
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

// Retail: 0x06ebc970
Genresult DACOM_API CNebulaTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                               unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                               unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Retail: 0x06ebc950
Genresult DACOM_API CNebulaTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = MATERIAL_RENDER_NO_LISTING_REUSE | MATERIAL_RENDER_TRANSLUCENT;
    return GR_OK;
}

const char* __thiscall CNebulaTwoMaterial::ClassName() { return "NebulaTwo"; }
