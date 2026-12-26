// CBtDetailMapMaterial: a lit texture times a detail texture.
// CBtDetailMapTwoMaterial also draws the back faces.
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
    // In the order of BtDetailParam. A material file cannot set
    // BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V.
    const ShadingPropertyRecord BT_DETAIL_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        ColorParameter("Ec", "Emissive Color", 0.0f),
        ColorParameter("Sc", "Specular Color", 0.0f),
        FloatParameter("Sp", "Specular Power", 0.0f, 0.0f, 1.0f),
        FloatParameter("Oc", "Opacity ", 1.0f, 0.0f, 1.0f),
        TextureNameParameter("Dt_name", "Texture Name"),
        WrapModeParameter("Dt_flags", "Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Texture U Address Mode"),
        AddressVParameter("Dt_flags", "Texture V Address Mode"),
        TextureNameParameter("Bt_name", "DetailTexture Name"),
        WrapModeParameter("Bt_flags", "DetailTexture Wrap Mode"),
        AddressUParameter("Bt_flags", "DetailTexture U Address Mode"),
    };
} // namespace

CBtDetailMapMaterial::CBtDetailMapMaterial()
    : m_SecondaryTextureEnabled(true), m_SecondaryTextureVerified(true)
{
}

// Retail: 0x06eb52b0
Genresult DACOM_API CBtDetailMapMaterial::ApplyVerify(const void* /*context*/, float /*extra*/)
{
    m_SecondaryTextureEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_SecondaryTextureVerified = true;
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    m_SecondaryTextureVerified = result >= 0;
    if (!m_SecondaryTextureVerified || !m_SecondaryTextureEnabled)
    {
        TexBlock& secondary = m_TexBlocks[1];
        if (secondary.TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(secondary.TextureID);
            secondary.TextureID = NO_TEXTURE_PLAYBACK;
        }
        Bind(nullptr);
        m_SecondaryTextureVerified = false;
        m_SecondaryTextureEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06eb5100
Genresult DACOM_API CBtDetailMapMaterial::Bind(const MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    PipelineApplyRsTable(m_Pipeline, RS_LIT_OPAQUE);
    BindDetailTexture(m_Pipeline, m_TexBlocks[0], 0);
    PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    unsigned long disabledStage = 1;
    if (m_SecondaryTextureVerified)
    {
        BindDetailTexture(m_Pipeline, m_TexBlocks[1], 1);
        PipelineApplyTssTable(m_Pipeline, 1, TSS_TEXTURE_TIMES_CURRENT_2X);
        disabledStage = 2;
    }
    PipelineApplyTssTable(m_Pipeline, disabledStage, TSS_DISABLE);
    return GR_OK;
}

// Retail: 0x06eb50a0
Genresult DACOM_API CBtDetailMapMaterial::Teardown(const MaterialSubmitContext* context)
{
    PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
    return CMaterial::Teardown(context);
}

// Retail: 0x06eb6150
Genresult DACOM_API CBtDetailMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

const char* __thiscall CBtDetailMapMaterial::ClassName() { return "BtDetailMapMaterial"; }

// Retail: 0x06eb4990
unsigned long __thiscall CBtDetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(BT_DETAIL_PARAMETERS, outBase);
}

// Retail: 0x06eb4fd0
MaterialParamTarget __thiscall CBtDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case BT_DETAIL_AMBIENT: return &m_Material.Ambient;
    case BT_DETAIL_DIFFUSE: return &m_Material.Diffuse;
    case BT_DETAIL_EMISSIVE: return &m_Material.Emissive;
    case BT_DETAIL_SPECULAR: return &m_Material.Specular;
    case BT_DETAIL_SPECULAR_POWER: return &m_Material.Power;
    case BT_DETAIL_OPACITY: return &m_Material.Diffuse.a;
    case BT_DETAIL_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case BT_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case BT_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case BT_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    case BT_DETAIL_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].Name;
    case BT_DETAIL_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].Flags;
    case BT_DETAIL_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].AddressU;
    case BT_DETAIL_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].AddressV;
    default: return {};
    }
}

// Retail: 0x06eb55b0
Genresult DACOM_API CBtDetailMapTwoMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    const Genresult result = SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
    return SubmitBackFacePass(result, context, primType, start, count, ibStart, indexSpan);
}

// Retail: 0x06eb5590
Genresult DACOM_API CBtDetailMapTwoMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x41 | (m_AlphaBlend ? MATERIAL_RENDER_TRANSLUCENT : 0);
    return GR_OK;
}

const char* __thiscall CBtDetailMapTwoMaterial::ClassName() { return "BtDetailMapTwoMaterial"; }
