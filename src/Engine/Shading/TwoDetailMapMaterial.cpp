// The materials with a base texture and two repeated detail textures, in two passes:
// CIllumDetailMapMaterial and CMasked2DetailMapMaterial, with their base CTwoDetailMapMaterial.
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
    // In the order of TwoDetailMapParam.
    const ShadingPropertyRecord TWO_DETAIL_MAP_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode", ADDRESS_MODE_CLAMP),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip u", "Flip U ", 0, 1),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip v", "Flip V ", 0, 1),
        TextureNameParameter("Dm0_name", "Detail Texture Alpha0 Name"),
        WrapModeParameter("Dm0_flags", "Detail Texture Alpha0 Wrap Mode"),
        AddressUParameter("Dm0_flags", "Detail Texture Alpha0 U Address Mode"),
        AddressVParameter("Dm0_flags", "Detail Texture Alpha0 V Address Mode"),
        FloatParameter("TileRate0", "Tile Rate Alpha0", DEFAULT_TILE_RATE),
        TextureNameParameter("Dm1_name", "Detail Texture Alpha1 Name"),
        WrapModeParameter("Dm1_flags", "Detail Texture Alpha1 Wrap Mode"),
        AddressUParameter("Dm1_flags", "Detail Texture Alpha1 U Address Mode"),
        AddressVParameter("Dm1_flags", "Detail Texture Alpha1 V Address Mode"),
        FloatParameter("TileRate1", "Tile Rate Alpha1", DEFAULT_TILE_RATE),
    };
} // namespace

CTwoDetailMapMaterial::CTwoDetailMapMaterial()
    : m_DetailFlipU(0), m_DetailFlipV(0), m_DetailTileRate1(DEFAULT_TILE_RATE)
{
}

// The flip flags become 0 or 1.
// Retail: 0x06ebb3f0
Genresult __thiscall CTwoDetailMapMaterial::StoreParameterValue(unsigned long index,
                                                                const ShadingPropertyRecord* entry,
                                                                const ShadingPropertyValue* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == TWO_DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == TWO_DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// Retail: 0x06ebb2e0
MaterialParamTarget __thiscall CTwoDetailMapMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case TWO_DETAIL_MAP_AMBIENT:
        return &m_Material.Ambient;
    case TWO_DETAIL_MAP_DIFFUSE:
        return &m_Material.Diffuse;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_NAME:
        return &m_TexBlocks[0].Name;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_WRAP:
        return &m_TexBlocks[0].Flags;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[0].AddressU;
    case TWO_DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[0].AddressV;
    case TWO_DETAIL_MAP_FLIP_U:
        return &m_DetailFlipU;
    case TWO_DETAIL_MAP_FLIP_V:
        return &m_DetailFlipV;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_NAME:
        return &m_TexBlocks[1].Name;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_WRAP:
        return &m_TexBlocks[1].Flags;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[1].AddressU;
    case TWO_DETAIL_MAP_ALPHA0_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[1].AddressV;
    case TWO_DETAIL_MAP_TILE_RATE0:
        return &m_DetailTileRate0;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_NAME:
        return &m_TexBlocks[2].Name;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_WRAP:
        return &m_TexBlocks[2].Flags;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_U:
        return &m_TexBlocks[2].AddressU;
    case TWO_DETAIL_MAP_ALPHA1_TEXTURE_ADDRESS_V:
        return &m_TexBlocks[2].AddressV;
    case TWO_DETAIL_MAP_TILE_RATE1:
        return &m_DetailTileRate1;
    default:
        return {};
    }
}

// Retail: 0x06eb9920
Genresult DACOM_API CIllumDetailMapMaterial::ApplyVerify(const void* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    bool firstVerified = false;
    bool secondVerified = false;
    m_DetailSecondStageVerified = true;
    if (m_DetailMultiPassEnabled)
    {
        ApplyPassState(0);
        firstVerified = m_Pipeline->VerifyState() >= 0;
        ApplyPassState(1);
        secondVerified = m_Pipeline->VerifyState() >= 0;
    }
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    Genresult result = GR_OK;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        m_DetailPassCount = 1;
        m_DetailSecondStageVerified = firstVerified;
        if (!firstVerified || !m_DetailMultiPassEnabled)
        {
            if (m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
            {
                m_TexLib->DecRefByID(m_TexBlocks[1].TextureID);
                m_TexBlocks[1].TextureID = NO_TEXTURE_PLAYBACK;
            }
            m_DetailSecondStageVerified = false;
            m_DetailMultiPassEnabled = false;
            ApplyPassState(0);
            result = m_Pipeline->VerifyState();
        }
    }
    Teardown(nullptr);
    return result;
}

// The second pass draws the base texture times the third texture, without lights.
// Retail: 0x06eb9b10
void CIllumDetailMapMaterial::ApplyPassState(unsigned long pass)
{
    if (pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindBaseAndDetail(m_Pipeline, m_TexBlocks[0],
                          m_DetailSecondStageVerified ? &m_TexBlocks[1] : nullptr, m_DetailTileRate0);
    }
    else
    {
        PipelineApplyTssTable(m_Pipeline, 0, TSS_TEXTURE_ONLY);
        PipelineApplyTssTable(m_Pipeline, 1, TSS_TEXTURE_TIMES_CURRENT_2X);
        PipelineApplyTssTable(m_Pipeline, 2, TSS_DISABLE);
        PipelineApplyRsTable(m_Pipeline, RS_UNLIT_BLEND);
        BindDetailTexture(m_Pipeline, m_TexBlocks[2], 1);
        SetDetailTileTransform(m_Pipeline, m_DetailTileRate1);
    }
}

// Retail: 0x06eb9e40
Genresult DACOM_API CIllumDetailMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    {
        const SavedRenderState alphaTest(m_Pipeline, D3DRS_ALPHATESTENABLE, FALSE);
        ApplyPassState(0);
        SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        if (m_DetailPassCount != 1)
        {
            m_Pipeline->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
            const SavedRenderState alphaRef(m_Pipeline, D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
            const SavedRenderState alphaFunc(m_Pipeline, D3DRS_ALPHAFUNC, D3DCMP_GREATER);
            const SavedRenderState depthFunc(m_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
            const SavedRenderState depthWrite(m_Pipeline, D3DRS_ZWRITEENABLE, FALSE);
            ApplyPassState(1);
            SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        }
    }
    Teardown(nullptr);
    return GR_OK;
}

const char* __thiscall CIllumDetailMapMaterial::ClassName() { return "IllumDetailMapMaterial"; }

// Retail: 0x06eb93c0
unsigned long __thiscall CIllumDetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(TWO_DETAIL_MAP_PARAMETERS, outBase);
}

// The second pass draws the base texture times the third texture.
// Retail: 0x06ebb890
void CMasked2DetailMapMaterial::ApplyPassState(unsigned long pass)
{
    if (m_DetailPassCount == 1 || pass == 0)
    {
        m_Pipeline->SetMaterial(&m_Material);
        BindBaseAndDetail(m_Pipeline, m_TexBlocks[0], m_DetailPassCount != 1 ? &m_TexBlocks[1] : nullptr,
                          m_DetailTileRate0);
    }
    else
    {
        BindTiledDetail(m_Pipeline, m_TexBlocks[2], m_DetailTileRate1);
        PipelineApplyTssTable(m_Pipeline, 2, TSS_DISABLE);
        PipelineApplyRsTable(m_Pipeline, RS_LIT_BLEND);
    }
}

const char* __thiscall CMasked2DetailMapMaterial::ClassName() { return "Masked2DetailMapMaterial"; }

// Retail: 0x06ebae00
unsigned long __thiscall CMasked2DetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(TWO_DETAIL_MAP_PARAMETERS, outBase);
}
