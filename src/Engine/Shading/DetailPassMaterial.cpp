// CDetailPassMaterial, the base of the detail materials that draw twice, and the texture stages of all
// materials with a repeated detail texture.
//
// Retail: Shading.dll, Src\Shading\Materials.

#include "Material.h"
#include "MaterialLibrary.h"
#include "Render/RenderPipeline.h"
#include "Render/StateTables.h"

// Constants local to this file.
namespace
{
    // In the first pass a pixel is drawn when its alpha is below this.
    constexpr unsigned long MASK_FIRST_PASS_ALPHA_REFERENCE = 0xFE;
} // namespace

void SetDetailTileTransform(IRenderPipeline* pipeline, float tileRate)
{
    float matrix[UV_MATRIX_ELEMENTS] = {};
    matrix[UV_MATRIX_U_SCALE] = tileRate;
    matrix[UV_MATRIX_V_SCALE] = tileRate;
    pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
    pipeline->SetTextureStageTransform(1, matrix);
}

void BindTiledDetail(IRenderPipeline* pipeline, const TexBlock& detail, float tileRate)
{
    BindDetailTexture(pipeline, detail, 1);
    PipelineApplyTssTable(pipeline, 1, TSS_TEXTURE_TIMES_CURRENT_2X);
    pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 0);
    SetDetailTileTransform(pipeline, tileRate);
}

void BindBaseAndDetail(IRenderPipeline* pipeline, const TexBlock& base, const TexBlock* detail,
                       float tileRate)
{
    BindDetailTexture(pipeline, base, 0);
    PipelineApplyTssTable(pipeline, 0, TSS_TEXTURE_TIMES_DIFFUSE);
    if (detail != nullptr)
        BindTiledDetail(pipeline, *detail, tileRate);
    PipelineApplyTssTable(pipeline, detail != nullptr ? 2 : 1, TSS_DISABLE);
    PipelineApplyRsTable(pipeline, RS_LIT_OPAQUE);
}

void ResetDetailStages(IRenderPipeline* pipeline)
{
    PipelineApplyTssTable(pipeline, 1, TSS_DISABLE);
    pipeline->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    pipeline->SetTextureStageState(1, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    pipeline->SetTextureStageState(1, D3DTSS_TEXCOORDINDEX, 1);
}

CDetailPassMaterial::CDetailPassMaterial()
    : m_DetailTileRate0(DEFAULT_TILE_RATE),
      m_DetailPassCount(2),
      m_DetailMultiPassEnabled(true),
      m_DetailSecondStageVerified(true)
{
}

// Retail: 0x06eb6ef0 (CDetailMap2PassMaterial), 0x06ebb680 (CMasked2DetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::ApplyVerify(void const* /*context*/, float /*extra*/)
{
    m_DetailPassCount = 2;
    m_DetailMultiPassEnabled = GetMaterialGlobalRecordValue(MATERIAL_RECORD_DETAIL_TEXTURES) >= 1;
    Setup();
    m_DetailSecondStageVerified = true;
    ApplyPassState(0);
    const bool firstVerified = m_Pipeline->VerifyState() >= 0;
    ApplyPassState(1);
    Genresult result = m_Pipeline->VerifyState();
    const bool secondVerified = result >= 0;
    m_DetailSecondStageVerified = firstVerified && secondVerified;
    if (!firstVerified || !secondVerified || !m_DetailMultiPassEnabled)
    {
        if (m_TexBlocks[1].TextureID != NO_TEXTURE_PLAYBACK)
        {
            m_TexLib->DecRefByID(m_TexBlocks[1].TextureID);
            m_TexBlocks[1].TextureID = NO_TEXTURE_PLAYBACK;
        }
        m_DetailSecondStageVerified = false;
        m_DetailMultiPassEnabled = false;
        m_DetailPassCount = 1;
        ApplyPassState(0);
        result = m_Pipeline->VerifyState();
    }
    Teardown(nullptr);
    return result;
}

// Retail: 0x06eb6e80 (CDetailMap2PassMaterial), 0x06eb98b0 (CIllumDetailMapMaterial),
// 0x06ebb610 (CMasked2DetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::Teardown(MaterialSubmitContext const* /*context*/)
{
    ResetDetailStages(m_Pipeline);
    return GR_OK;
}

// Retail: 0x06eb7560 (CDetailMap2PassMaterial), 0x06ebbc40 (CMasked2DetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                unsigned long flags)
{
    {
        const SavedRenderState alphaTest(m_Pipeline, D3DRS_ALPHATESTENABLE,
                                         m_DetailPassCount == 1 ? FALSE : TRUE);
        if (m_DetailPassCount == 1)
        {
            ApplyPassState(0);
            SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        }
        else
        {
            const SavedRenderState alphaRef(m_Pipeline, D3DRS_ALPHAREF, MASK_FIRST_PASS_ALPHA_REFERENCE);
            const SavedRenderState alphaFunc(m_Pipeline, D3DRS_ALPHAFUNC, D3DCMP_LESS);
            ApplyPassState(0);
            SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);

            m_Pipeline->SetRenderState(D3DRS_ALPHAREF, MASK_SECOND_PASS_ALPHA_REFERENCE);
            m_Pipeline->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATER);
            const SavedRenderState depthFunc(m_Pipeline, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
            ApplyPassState(1);
            SubmitKernel(context, primType, start, count, ibStart, indexSpan, flags);
        }
    }
    Teardown(nullptr);
    return GR_OK;
}

// Retail: 0x06eb6e60 (CDetailMap2PassMaterial), 0x06ec9a50 (CTwoDetailMapMaterial)
Genresult DACOM_API CDetailPassMaterial::GetPassCount(int* out)
{
    *out = (int)m_DetailPassCount;
    return GR_OK;
}

// Retail: 0x06ebb3e0
Genresult DACOM_API CDetailPassMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x48;
    return GR_OK;
}
