// CDcDtEtMaterial: a lit texture plus an emissive texture.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "MaterialLibrary.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

// Constants local to this file.
namespace
{
    // In the order of DcDtEtParam.
    const ShadingPropertyRecord DC_DT_ET_PARAMETERS[] = {
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode"),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode"),
        TextureNameParameter("Et_name", "Emissive Texture Name"),
        WrapModeParameter("Et_flags", "Emissive Texture Wrap Mode"),
        AddressUParameter("Et_flags", "Emissive Texture U Address Mode"),
        AddressVParameter("Et_flags", "Emissive Texture V Address Mode"),
    };
} // namespace

CDcDtEtMaterial::CDcDtEtMaterial() : m_SecondaryTextureEnabled(true) {}

// Retail: 0x06eb63b0
Genresult DACOM_API CDcDtEtMaterial::ApplyVerify(void const* /*context*/, float /*extra*/)
{
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_EMISSIVE_TEXTURES) >= 1;
    Setup();
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    if (result < 0 || !m_SecondaryTextureEnabled)
    {
        TexBlock& secondary = m_TexBlocks[1];
        if (secondary.TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(secondary.TextureID);
            secondary.TextureID = NO_TEXTURE_PLAYBACK;
        }
        if (m_SecondaryTextureEnabled)
        {
            Bind(nullptr);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06eb6170
Genresult DACOM_API CDcDtEtMaterial::ResolveTextures(float delta)
{
    CMaterial::ResolveTextures(delta);
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_EMISSIVE_TEXTURES) >= 1;
    return GR_OK;
}

// Retail: 0x06eb61e0
Genresult DACOM_API CDcDtEtMaterial::Bind(MaterialSubmitContext const* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_OPAQUE);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureEnabled && m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
    {
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        PipelineApplyTssTable(m_Pipeline, 1, TSS_TEXTURE_PLUS_CURRENT);
        disabledStage = 2;
    }
    PipelineApplyTssTable(m_Pipeline, disabledStage, TSS_DISABLE);
    return GR_OK;
}

// Retail: 0x06eb6150
Genresult DACOM_API CDcDtEtMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

const char* __thiscall CDcDtEtMaterial::ClassName() { return "DcDtEt"; }

// Retail: 0x06eb5db0
unsigned long __thiscall CDcDtEtMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(DC_DT_ET_PARAMETERS, outBase);
}

// Retail: 0x06eb60b0
MaterialParamTarget __thiscall CDcDtEtMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case DC_DT_ET_DIFFUSE:
        return &m_Material.Diffuse;
    case DC_DT_ET_DIFFUSE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case DC_DT_ET_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case DC_DT_ET_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case DC_DT_ET_EMISSIVE_TEXTURE_NAME:
        return &m_TexBlocks[1].Name;
    case DC_DT_ET_EMISSIVE_TEXTURE_WRAP:
        return &m_TexBlocks[1].Flags;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].AddressU;
    case DC_DT_ET_EMISSIVE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].AddressV;
    default:
        return {};
    }
}
