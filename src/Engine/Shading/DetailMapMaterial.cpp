// CDetailMapMaterial: a lit texture times a repeated detail texture, in one pass.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "MaterialLibrary.h"
#include "Shading/ParameterRows.h"

// Constants local to this file.
namespace
{
    // In the order of DetailMapParam. DetailMap2PassMaterial.cpp has another name for the
    // detail texture.
    const ShadingPropertyRecord DETAIL_MAP_PARAMETERS[] = {
        ColorParameter("Ac", "Ambient Color", 1.0f),
        ColorParameter("Dc", "Diffuse Color", 1.0f, 10.0f),
        TextureNameParameter("Dt_name", "Diffuse Texture Name"),
        WrapModeParameter("Dt_flags", "Diffuse Texture Wrap Mode"),
        AddressUParameter("Dt_flags", "Diffuse Texture U Address Mode", ADDRESS_MODE_CLAMP),
        AddressVParameter("Dt_flags", "Diffuse Texture V Address Mode", ADDRESS_MODE_CLAMP),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip u", "Flip U ", 0, 1),
        IntegerParameter(MATERIAL_PARAM_INTEGER, 0, "flip v", "Flip V ", 0, 1),
        TextureNameParameter("Dm_name", "Detail Texture Name"),
        WrapModeParameter("Dm_flags", "Detail Texture Wrap Mode"),
        AddressUParameter("Dm_flags", "Detail Texture U Address Mode"),
        AddressVParameter("Dm_flags", "Detail Texture V Address Mode"),
        FloatParameter("TileRate", "Tile Rate ", DEFAULT_TILE_RATE),
    };
} // namespace

CDetailMapMaterial::CDetailMapMaterial()
    : m_DetailFlipU(0),
      m_DetailFlipV(0),
      m_DetailTileRate0(DEFAULT_TILE_RATE),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

// Retail: 0x06eb80d0
Genresult DACOM_API CDetailMapMaterial::ApplyVerify(const void* /*context*/, float /*extra*/)
{
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    Bind(nullptr);
    Genresult result = m_Pipeline->VerifyState();
    m_DetailSecondStageVerified = result >= 0;
    if (!m_DetailSecondStageVerified || !m_DetailMultiPassEnabled)
    {
        TexBlock& detail = m_TexBlocks[1];
        if (detail.TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(detail.TextureID);
            detail.TextureID = NO_TEXTURE_PLAYBACK;
        }
        Bind(nullptr);
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06eb81e0
Genresult DACOM_API CDetailMapMaterial::Bind(const MaterialSubmitContext* context)
{
    BindMaterialAndContext(m_Pipeline, &m_Material, context);
    BindBaseAndDetail(m_Pipeline, m_TexBlocks[0], m_DetailSecondStageVerified ? &m_TexBlocks[1] : nullptr,
                      m_DetailTileRate0);
    return GR_OK;
}

// Retail: 0x06eb8170
Genresult DACOM_API CDetailMapMaterial::Teardown(const MaterialSubmitContext* /*context*/)
{
    ResetDetailStages(m_Pipeline);
    return GR_OK;
}

const char* __thiscall CDetailMapMaterial::ClassName() { return "DetailMapMaterial"; }

// The flip flags become 0 or 1.
// Retail: 0x06eb6c40
Genresult __thiscall CDetailMapMaterial::StoreParameterValue(unsigned long index,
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

// Retail: 0x06eb7ce0
unsigned long __thiscall CDetailMapMaterial::GetParameterTable(const ShadingPropertyRecord** outBase) const
{
    return ReturnParameterTable(DETAIL_MAP_PARAMETERS, outBase);
}

// Retail: 0x06eb6b80
MaterialParamTarget __thiscall CDetailMapMaterial::GetParameterAddress(unsigned long index)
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
