// CDetailMap2PassMaterial: a base texture and a repeated detail texture, in two passes.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"
#include "Shading/ParameterRows.h"

// Constants local to this file.
namespace
{
    // In the order of DetailMapParam.
    const ShadingPropertyRecord DETAIL_2PASS_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f, 10.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode", ADDRESS_MODE_CLAMP),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip u", "Flip U ", 0, 1),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip v", "Flip V ", 0, 1),
        TextureNameParameter("Dm1_name", "Detail Texture Name"),
        WrapModeParameter("Dm1_flags", "Detail Texture Wrap Mode"),
        AddressUParameter("Dm1_flags", "Detail Texture U Address Mode"),
        AddressVParameter("Dm1_flags", "Detail Texture V Address Mode"),
        FloatParameter("TileRate", "Tile Rate ", DEFAULT_TILE_RATE),
    };
} // namespace

CDetailMap2PassMaterial::CDetailMap2PassMaterial() : m_DetailFlipU(0), m_DetailFlipV(0) {}

// The second pass draws the base texture.
// Retail: 0x06eb71f0
void CDetailMap2PassMaterial::ApplyPassState(unsigned long pass)
{
    if (m_DetailPassCount == 1 || pass == 0)
    {
        const bool bindDetail = m_DetailPassCount != 1 && m_DetailSecondStageVerified;
        m_Pipeline->SetMaterial(&m_Material);
        BindBaseAndDetail(m_Pipeline, m_TexBlocks[0], bindDetail ? &m_TexBlocks[1] : nullptr,
                          m_DetailTileRate0);
    }
    else if (m_DetailSecondStageVerified)
    {
        PipelineApplyTssTable(m_Pipeline, 1, TSS_DISABLE);
        PipelineApplyRsTable(m_Pipeline, RS_LIT_BLEND);
        m_Pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    }
}

const char* __thiscall CDetailMap2PassMaterial::ClassName() { return "DetailMap2Dm1Msk2PassMaterial"; }

// The flip flags become 0 or 1.
// Retail: 0x06eb6c40
Genresult __thiscall CDetailMap2PassMaterial::StoreParameterValue(unsigned long index,
                                                                  const ShadingPropertyRecord* entry,
                                                                  const ShadingPropertyValue* value)
{
    CMaterial::StoreParameterValue(index, entry, value);
    if (index == DETAIL_MAP_FLIP_U)
        m_DetailFlipU = (int)m_DetailFlipU > 0 ? 1UL : 0UL;
    else if (index == DETAIL_MAP_FLIP_V)
        m_DetailFlipV = (int)m_DetailFlipV > 0 ? 1UL : 0UL;
    return GR_OK;
}

// Retail: 0x06eb67c0
unsigned long __thiscall CDetailMap2PassMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(DETAIL_2PASS_PARAMETERS, outBase);
}

// Retail: 0x06eb6b80
MaterialParamTarget __thiscall CDetailMap2PassMaterial::GetParameterAddress(unsigned long index)
{
    switch (index)
    {
    case DETAIL_MAP_AMBIENT: return &m_Material.Ambient;
    case DETAIL_MAP_DIFFUSE: return &m_Material.Diffuse;
    case DETAIL_MAP_DIFFUSE_TEXTURE_NAME: return &m_TexBlocks[0].Name;
    case DETAIL_MAP_DIFFUSE_TEXTURE_WRAP: return &m_TexBlocks[0].Flags;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_U: return &m_TexBlocks[0].AddressU;
    case DETAIL_MAP_DIFFUSE_TEXTURE_ADDRESS_V: return &m_TexBlocks[0].AddressV;
    case DETAIL_MAP_FLIP_U: return &m_DetailFlipU;
    case DETAIL_MAP_FLIP_V: return &m_DetailFlipV;
    case DETAIL_MAP_DETAIL_TEXTURE_NAME: return &m_TexBlocks[1].Name;
    case DETAIL_MAP_DETAIL_TEXTURE_WRAP: return &m_TexBlocks[1].Flags;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_U: return &m_TexBlocks[1].AddressU;
    case DETAIL_MAP_DETAIL_TEXTURE_ADDRESS_V: return &m_TexBlocks[1].AddressV;
    case DETAIL_MAP_TILE_RATE: return &m_DetailTileRate0;
    default: return {};
    }
}
